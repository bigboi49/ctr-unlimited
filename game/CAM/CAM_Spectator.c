#include "CAM_Spectator.h"
#include <game/Vehicle/VehStages.h>
#include <platform/native_launch.h>
#include <spectator_race.h>
#include <math.h>
#include <platform/custom-tracks/native_track_capacity.h>
#include <platform/custom-tracks/native_track_registry.h>

// The union of authored PVS masks admits every renderable surface while
// preserving collision-only floors/walls. Rebuilt once per loaded race.
static u32 s_spectatorFaces[(NATIVE_TRACK_MAX_COLLISION_QUADS + 31) / 32];
static bool s_spectatorFacesReady;

enum
{
	SPECTATOR_SWITCH_MS = 10000,
	SPECTATOR_GROUP_SWITCH_MS = 4000,
	SPECTATOR_GROUP_RADIUS = 2200,
	SPECTATOR_GROUP_HEIGHT = 500,
	SPECTATOR_CELL_RADIUS = 750,
	SPECTATOR_RISE_ALLOWANCE = 125,
	SPECTATOR_EYE_MIN_DISTANCE = 680,
	SPECTATOR_EYE_MAX_DISTANCE = 2850,
	SPECTATOR_ANGLE_CHECK_MS = 1600,
	SPECTATOR_SHOT_VARIATION_MS = 8000,
	// Saved with CameraDC so restoring a watched camera can relinquish it.
	SPECTATOR_CAMERA_OWNED = 0x20000
};
// Debug camera preferences are transient host UI state, not race simulation.
static struct
{
	bool enabled, automatic, viewChosen, groupReady, reselect;
	int target, switchedAt, groupCount, angleCheckedAt, shotAngle;
	enum SpectatorView view;
	float focus[3], eye[3], yaw, angleOffset;
} s_spectator;

static bool Spectator_Available(void)
{
	const struct GameTracker *g = GAME_TRACKER;
	return g && g->numPlyrCurrGame == 1 && g->level1 && g->drivers[0] && !IS_BOSS_RACE(g->gameMode1) &&
	       !(g->gameMode1 & (MAIN_MENU | GAME_CUTSCENE | LOADING | ADVENTURE_ARENA | BATTLE_MODE | TIME_TRIAL | RELIC_RACE | CRYSTAL_CHALLENGE | END_OF_RACE));
}

void CAM_Spectator_Reset(void)
{
	s_spectatorFacesReady = false;
	const bool watch = SpectatorRace_Active(GAME_TRACKER);
	s_spectator.enabled = NativeLaunch_Get()->spectate || watch;
	s_spectator.automatic = true;
	s_spectator.target = watch ? 0 : 1;
	s_spectator.switchedAt = 0;
	s_spectator.groupReady = false;
	s_spectator.reselect = true;
	if (!s_spectator.viewChosen)
	{
		s_spectator.view = watch ? SPECTATOR_PACK : SPECTATOR_CHASE;
	}
}

static void Spectator_Step(int direction)
{
	const struct GameTracker *g = GAME_TRACKER;
	const int first = SpectatorRace_Active(g) ? 0 : 1;
	const int count = RACE_FIELD_CONFIG_MAX_RACERS - first;
	for (int step = 1; step <= count; step++)
	{
		int slot = first + (s_spectator.target - first + direction * step + count) % count;
		if (g->drivers[slot])
		{
			s_spectator.target = slot;
			break;
		}
	}
	s_spectator.switchedAt = g->elapsedEventTime;
}

bool CAM_Spectator_Command(enum SpectatorCommand command)
{
	if (!Spectator_Available())
	{
		return false;
	}
	if (command == SPECTATOR_TOGGLE && !SpectatorRace_Active(GAME_TRACKER))
	{
		s_spectator.enabled = !s_spectator.enabled;
	}
	else
	{
		if (!s_spectator.enabled)
		{
			return false;
		}
		if (command == SPECTATOR_AUTO)
		{
			s_spectator.automatic = !s_spectator.automatic;
		}
		else if (command == SPECTATOR_VIEW || command == SPECTATOR_TOGGLE)
		{
			s_spectator.view = (s_spectator.view + 1) % SPECTATOR_VIEW_COUNT;
			s_spectator.viewChosen = true;
			s_spectator.reselect = true;
			s_spectator.groupReady = false;
		}
		else
		{
			s_spectator.view = SPECTATOR_CHASE;
			s_spectator.viewChosen = true;
			s_spectator.automatic = false;
			Spectator_Step(command == SPECTATOR_NEXT ? 1 : -1);
		}
	}
	s_spectator.switchedAt = GAME_TRACKER->elapsedEventTime;
	fprintf(stderr, "Spectator: enabled=%d auto=%d target=%d\n", s_spectator.enabled, s_spectator.automatic, s_spectator.target);
	return true;
}

struct Driver *CAM_Spectator_Target(void)
{
	if (!s_spectator.enabled || !Spectator_Available())
	{
		return NULL;
	}
	return GAME_TRACKER->drivers[s_spectator.target];
}

bool CAM_Spectator_Automatic(void)
{
	return s_spectator.automatic;
}

enum SpectatorView CAM_Spectator_View(void)
{
	return s_spectator.view;
}
const char *CAM_Spectator_ViewName(void)
{
	static const char *names[] = {"CHASE", "LEADERS", "BUSIEST PACK"};
	return names[s_spectator.view];
}
int CAM_Spectator_GroupCount(void)
{
	return s_spectator.groupCount;
}

// The builder exports a conservative instance list per surface with a
// 12 m camera margin. Wide views can cross cells. Keep both the watched
// kart's list and the one nearest the eye, without drawing actors twice.
static struct Instance **Spectator_RoomInstances(struct CameraDC *camera, struct Level *level)
{
	struct Instance **all = (struct Instance **)level->ptrInstDefPtrArray;
	struct mesh_info *mesh = level->ptr_mesh_info;
	if (GAME_TRACKER->levelID < NATIVE_TRACK_CUSTOM_ID_BASE || !camera->pushBuffer ||
	    !camera->driverToFollow || !mesh->ptrQuadBlockArray || level->numInstances > NATIVE_TRACK_MAX_INSTANCES)
	{
		return all;
	}
	const struct QuadBlock *road = camera->driverToFollow->underDriver;
	if (VehStages_IsStaged(GAME_TRACKER))
	{
		// A wide pack camera can be suspended over the void, or still
		// crossing a portal. Use the target's local room, never all stages.
		if (!road || (road->quadFlags & QUADBLOCK_FLAG_KILL_PLANE) || !road->pvs || !road->pvs->visInstSrc) { road = camera->driverToFollow->lastValid; }
		if (!road || !road->pvs || !road->pvs->visInstSrc) { road = camera->ptrQuadBlock; }
		return road && road->pvs ? road->pvs->visInstSrc : NULL;
	}
	if (!road || !road->pvs || !road->pvs->visInstSrc) { return all; }
	const SVec3 eye = camera->pushBuffer->pos;
	const struct PVS *cell = NULL;
	// A high pack shot can rise above the road as the group crosses a
	// slope. Allow 2 m of extra lift over drivable ground only. Rank by
	// true 3D distance so the normal nearest cell always wins.
	const int maxRise = SPECTATOR_CELL_RADIUS + SPECTATOR_RISE_ALLOWANCE;
	int best = maxRise * maxRise + 1;
	for (int i=0; i<mesh->numQuadBlock; i++)
	{
		const struct QuadBlock *q = &mesh->ptrQuadBlockArray[i];
		const struct BoundingBox *b = &q->bbox;
		int x = eye.x < b->min.x ? b->min.x-eye.x : eye.x > b->max.x ? eye.x-b->max.x : 0;
		if (x>SPECTATOR_CELL_RADIUS || x*x>=best) { continue; }
		int z = eye.z < b->min.z ? b->min.z-eye.z : eye.z > b->max.z ? eye.z-b->max.z : 0;
		if (z>SPECTATOR_CELL_RADIUS || x*x+z*z>=best) { continue; }
		int y = eye.y < b->min.y ? b->min.y-eye.y : eye.y > b->max.y ? eye.y-b->max.y : 0;
		if (y>maxRise || !q->pvs || !q->pvs->visInstSrc) { continue; }
		const int distanceSq = x*x + y*y + z*z;
		if (distanceSq >= best) { continue; }
		if (distanceSq > SPECTATOR_CELL_RADIUS * SPECTATOR_CELL_RADIUS)
		{
			const int rise = y - SPECTATOR_RISE_ALLOWANCE;
			if (eye.y <= b->max.y || rise < 0 ||
			    (q->quadFlags & (QUADBLOCK_FLAG_GROUND | QUADBLOCK_FLAG_KILL_PLANE)) != QUADBLOCK_FLAG_GROUND ||
			    x*x + z*z + rise*rise > SPECTATOR_CELL_RADIUS * SPECTATOR_CELL_RADIUS)
			{
				continue;
			}
		}
		cell=q->pvs;
		best=distanceSq;
		if (!best) { break; }
	}
	if (!cell) { return all; }
	struct Instance **lists[] = { road->pvs->visInstSrc, cell->visInstSrc };
	if (lists[0] == lists[1]) { return lists[0]; }
	static struct Instance *merged[NATIVE_TRACK_MAX_INSTANCES+1];
	static struct Instance *seen[2*NATIVE_TRACK_MAX_INSTANCES];
	memset(seen,0,sizeof(seen));
	int n=0;
	for (int list=0; list<2; list++)
	{
		for (struct Instance **p=lists[list]; *p; p++)
		{
			unsigned slot=(((u32)(uintptr_t)*p >> 2)*2654435761u) % len(seen);
			while (seen[slot] && seen[slot]!=*p) { slot=(slot+1)%len(seen); }
			if (seen[slot]) { continue; }
			if (n==NATIVE_TRACK_MAX_INSTANCES) { return all; }
			seen[slot]=*p;
			merged[n++]=*p;
		}
	}
	merged[n]=NULL;
	return merged;
}

void CAM_Spectator_ApplyVisibility(struct CameraDC *camera, struct VisMem *visibility, struct Level *level)
{
	if (camera->cameraID || !CAM_Spectator_Target() || s_spectator.view == SPECTATOR_CHASE)
	{
		return;
	}
	// Retail PVS cells assume an eye close to one kart. The wide camera still
	// uses frustum/distance culling, but must admit geometry beyond that cell.
	struct mesh_info *mesh = level->ptr_mesh_info;
	const size_t faceWords = (mesh->numQuadBlock + 31) / 32;
	if (faceWords > len(s_spectatorFaces))
	{
		return;
	}
	if (!s_spectatorFacesReady)
	{
		memset(s_spectatorFaces, 0, faceWords * sizeof(u32));
		const int *previous = NULL;
		bool hasSource = false;
		for (int i = 0; mesh->ptrQuadBlockArray && i < mesh->numQuadBlock; ++i)
		{
			const struct PVS *pvs = mesh->ptrQuadBlockArray[i].pvs;
			const int *source = pvs ? pvs->visFaceSrc : NULL;
			if (source && source != previous)
			{
				for (size_t word = 0; word < faceWords; ++word)
				{
					s_spectatorFaces[word] |= (u32)source[word];
				}
				hasSource = true;
			}
			previous = source;
		}
		if (!hasSource)
		{
			memset(s_spectatorFaces, 0xff, faceWords * sizeof(u32));
		}
		s_spectatorFacesReady = true;
	}
	memset(visibility->visLeafList[0], 0xff, ((mesh->numBspNodes + 31) >> 5) * sizeof(u32));
	memcpy(visibility->visFaceList[0], s_spectatorFaces, faceWords * sizeof(u32));
	visibility->visLeafSrc[0] = visibility->visFaceSrc[0] = NULL;
	camera->visInstSrc = Spectator_RoomInstances(camera, level);
}

static bool Spectator_Near(const struct Driver *anchor, const struct Driver *other)
{
	if (!other || other->kartState == KS_MASK_GRABBED || (other->actionsFlagSet & ACTION_RACE_FINISHED))
	{
		return false;
	}
	const float x = (other->posCurr.x - anchor->posCurr.x) / 256.0f;
	const float y = (other->posCurr.y - anchor->posCurr.y) / 256.0f;
	const float z = (other->posCurr.z - anchor->posCurr.z) / 256.0f;
	const int heading = abs(((other->angle - anchor->angle + ANG_PI) & (ANG_TWO_PI - 1)) - ANG_PI);
	return fabsf(y) < SPECTATOR_GROUP_HEIGHT && x * x + z * z < SPECTATOR_GROUP_RADIUS * SPECTATOR_GROUP_RADIUS && heading < ANG_PI / 2;
}

static void Spectator_SelectGroup(void)
{
	const struct GameTracker *game = GAME_TRACKER;
	int best = s_spectator.target, bestScore = -10000;
	for (int i = SpectatorRace_Active(game) ? 0 : 1; i < len(game->drivers); i++)
	{
		const struct Driver *driver = game->drivers[i];
		if (!driver || driver->kartState == KS_MASK_GRABBED || (driver->actionsFlagSet & ACTION_RACE_FINISHED))
		{
			continue;
		}
		int count = 0;
		for (int j = 0; j < len(game->drivers); j++)
		{
			count += Spectator_Near(driver, game->drivers[j]);
		}
		const int score = s_spectator.view == SPECTATOR_LEADERS ? -driver->driverRank : count * 100 - driver->driverRank + (i == s_spectator.target ? 40 : 0);
		if (score > bestScore)
		{
			bestScore = score;
			best = i;
		}
	}
	s_spectator.target = best;
	s_spectator.reselect = false;
	s_spectator.switchedAt = game->elapsedEventTime;
}

static float Spectator_Clamp(float value, float low, float high)
{
	return value < low ? low : value > high ? high : value;
}

static SVec3 Spectator_ClipEye(SVec3 focus, SVec3 eye)
{
	if (GAME_TRACKER->level1->ptr_mesh_info)
	{
		struct ScratchpadStruct probe = {0};
		probe.ptr_mesh_info = GAME_TRACKER->level1->ptr_mesh_info;
		probe.Union.QuadBlockColl.quadFlagsWanted = QUADBLOCK_FLAG_GROUND | QUADBLOCK_FLAG_COLLISION_SURFACE;
		// A workshop ceiling can stop the boom without blocking the kart.
		if (GAME_TRACKER->levelID >= NATIVE_TRACK_CUSTOM_ID_BASE)
		{
			probe.Union.QuadBlockColl.quadFlagsWanted |= QUADBLOCK_FLAG_CAMERA_SEARCH;
		}
		probe.Union.QuadBlockColl.quadFlagsIgnored = QUADBLOCK_FLAG_NO_COLLISION_RESPONSE | QUADBLOCK_FLAG_TRIGGER | QUADBLOCK_FLAG_KILL_PLANE;
		probe.Union.QuadBlockColl.searchFlags = COLL_SEARCH_HIGH_LOD;
		COLL_SearchBSP_CallbackQUADBLK(&eye, &focus, &probe, 40);
		if (probe.boolDidTouchQuadblock)
		{
			const SVec3 hit = probe.Union.QuadBlockColl.hitPos;
			return (SVec3){focus.x + (hit.x - focus.x) * 9 / 10, focus.y + (hit.y - focus.y) * 9 / 10, focus.z + (hit.z - focus.z) * 9 / 10};
		}
	}
	return eye;
}

static bool Spectator_RoomShot(void)
{
	return GAME_TRACKER->levelID >= NATIVE_TRACK_CUSTOM_ID_BASE && GAME_TRACKER->level1->numInstances > 1000;
}

static void Spectator_SelectAngle(float yaw, float distance, float height, struct Driver **members, int count, bool snap)
{
	const int now = GAME_TRACKER->elapsedEventTime;
	if (!snap && ((GAME_TRACKER->gameMode1 & PAUSE_ALL) || now - s_spectator.angleCheckedAt < SPECTATOR_ANGLE_CHECK_MS))
	{
		return;
	}
	const int openAngles[] = {850, -850, 1500, -1500, ANG_PI, 0};
	const int roomAngles[] = {ANG_PI, -260, 1790, -1790, 260, 0};
	const bool rooms = Spectator_RoomShot();
	const int *angles = rooms ? roomAngles : openAngles;
	const int shots = rooms ? len(roomAngles) : len(openAngles);
	const int preferred = (now / SPECTATOR_SHOT_VARIATION_MS) % (shots - 1);
	const SVec3 focus = {s_spectator.focus[0], s_spectator.focus[1] + 110, s_spectator.focus[2]};
	float best = -1e20f;
	int bestAngle = 0;
	for (int shot = 0; shot < shots; shot++)
	{
		const float view = yaw + angles[shot] * (6.28318530718f / ANG_TWO_PI);
		const float rightX = cosf(view), rightZ = -sinf(view);
		SVec3 eye = {Spectator_Clamp(focus.x - sinf(view) * distance, -32700, 32700), Spectator_Clamp(s_spectator.focus[1] + height, -32700, 32700),
		             Spectator_Clamp(focus.z - cosf(view) * distance, -32700, 32700)};
		const SVec3 clipped = Spectator_ClipEye(focus, eye);
		float score = -(abs(clipped.x - eye.x) + abs(clipped.y - eye.y) + abs(clipped.z - eye.z));
		float left = 1e20f, right = -1e20f;
		for (int i = 0; i < count; i++)
		{
			const struct Driver *driver = members[i];
			const SVec3 racer = {driver->posCurr.x / 256, driver->posCurr.y / 256 + 90, driver->posCurr.z / 256};
			const float across = (racer.x - focus.x) * rightX + (racer.z - focus.z) * rightZ;
			if (across < left)
			{
				left = across;
			}
			if (across > right)
			{
				right = across;
			}
			// At most four representative visibility rays per candidate shot.
			if (i % ((count + 3) / 4) == 0)
			{
				const SVec3 seen = Spectator_ClipEye(racer, clipped);
				if (abs(seen.x - clipped.x) + abs(seen.y - clipped.y) + abs(seen.z - clipped.z) < 80)
				{
					score += 600;
				}
			}
		}
		score += (right - left) * .18f;
		score += shot == preferred ? (rooms ? 230 : 130) : 0;
		// Open along the grid instead of looking through the trackside flags.
		if (rooms && now < 2700 && angles[shot] == ANG_PI) { score += 1200; }
		score += !snap && angles[shot] == s_spectator.shotAngle ? 70 : 0;
		score -= angles[shot] == 0 ? 80 : 0;
		if (score > best)
		{
			best = score;
			bestAngle = angles[shot];
		}
	}
	s_spectator.shotAngle = bestAngle;
	s_spectator.angleCheckedAt = now;
	if (snap)
	{
		s_spectator.angleOffset = bestAngle;
	}
}

void CAM_Spectator_ApplyGroup(struct CameraDC *camera)
{
	struct Driver *anchor = CAM_Spectator_Target();
	if (camera->cameraID || !anchor || s_spectator.view == SPECTATOR_CHASE || (GAME_TRACKER->gameMode1 & START_OF_RACE))
	{
		return;
	}
	float center[3] = {0}, spread = 0;
	struct Driver *members[RACE_FIELD_CONFIG_MAX_RACERS];
	int count = 0;
	for (int i = 0; i < len(GAME_TRACKER->drivers); i++)
	{
		const struct Driver *driver = GAME_TRACKER->drivers[i];
		if (driver != anchor && (!Spectator_Near(anchor, driver) || (s_spectator.view == SPECTATOR_LEADERS && driver->driverRank > anchor->driverRank + 4)))
		{
			continue;
		}
		center[0] += driver->posCurr.x / 256.0f;
		center[1] += driver->posCurr.y / 256.0f;
		center[2] += driver->posCurr.z / 256.0f;
		members[count] = GAME_TRACKER->drivers[i];
		count++;
	}
	if (!count)
	{
		return;
	}
	s_spectator.groupCount = count;
	for (int axis = 0; axis < 3; axis++)
	{
		center[axis] /= count;
	}
	for (int i = 0; i < len(GAME_TRACKER->drivers); i++)
	{
		const struct Driver *driver = GAME_TRACKER->drivers[i];
		if (!Spectator_Near(anchor, driver) || (s_spectator.view == SPECTATOR_LEADERS && driver->driverRank > anchor->driverRank + 4))
		{
			continue;
		}
		float x = driver->posCurr.x / 256.0f - center[0], z = driver->posCurr.z / 256.0f - center[2];
		float radius = sqrtf(x * x + z * z);
		if (radius > spread)
		{
			spread = radius;
		}
	}
	const bool snap = !s_spectator.groupReady || fabsf(center[0] - s_spectator.focus[0]) + fabsf(center[2] - s_spectator.focus[2]) > 5000;
	const float blend = snap ? 1.0f : (GAME_TRACKER->gameMode1 & PAUSE_ALL) ? 0.0f : .2f;
	for (int axis = 0; axis < 3; axis++)
	{
		s_spectator.focus[axis] += (center[axis] - s_spectator.focus[axis]) * blend;
	}
	const int yawDelta = ((anchor->angle - (int)s_spectator.yaw + ANG_PI) & (ANG_TWO_PI - 1)) - ANG_PI;
	s_spectator.yaw = snap ? anchor->angle : s_spectator.yaw + yawDelta * blend * .6f;
	const float yaw = s_spectator.yaw * (6.28318530718f / ANG_TWO_PI);
	// On large room imports, a distant side shot can cross the next
	// doorway or leave the spectator outside the bridge parapet.
	const bool rooms = Spectator_RoomShot();
	const float distance = rooms ? Spectator_Clamp(520 + spread*.72f, 520, 1125) :
	    Spectator_Clamp(SPECTATOR_EYE_MIN_DISTANCE + spread * 1.35f, SPECTATOR_EYE_MIN_DISTANCE, SPECTATOR_EYE_MAX_DISTANCE);
	const float height = rooms ? Spectator_Clamp(320 + spread*.25f, 320, 610) : Spectator_Clamp(380 + spread * .42f, 380, 1250);
	Spectator_SelectAngle(yaw, distance, height, members, count, snap);
	const int angleDelta = ((s_spectator.shotAngle - (int)s_spectator.angleOffset + ANG_PI) & (ANG_TWO_PI - 1)) - ANG_PI;
	// Cut between front and rear shots in narrow corridors rather than
	// sweeping the eye through a nearby column or the wall of the room.
	const bool cut = rooms && abs(angleDelta)>ANG_PI/2 && blend>0;
	s_spectator.angleOffset += cut ? angleDelta : angleDelta * blend * .3f;
	const float viewYaw = yaw + s_spectator.angleOffset * (6.28318530718f / ANG_TWO_PI);
	float desired[3] = {s_spectator.focus[0] - sinf(viewYaw) * distance, s_spectator.focus[1] + height, s_spectator.focus[2] - cosf(viewYaw) * distance};
	for (int axis = 0; axis < 3; axis++)
	{
		s_spectator.eye[axis] += (desired[axis] - s_spectator.eye[axis]) * (cut ? 1.0f : blend);
	}
	s_spectator.groupReady = true;
	SVec3 eye = {(s16)Spectator_Clamp(s_spectator.eye[0], -32700, 32700), (s16)Spectator_Clamp(s_spectator.eye[1], -32700, 32700),
	             (s16)Spectator_Clamp(s_spectator.eye[2], -32700, 32700)};
	SVec3 focus = {(s16)s_spectator.focus[0], (s16)(s_spectator.focus[1] + 110), (s16)s_spectator.focus[2]};
	eye = Spectator_ClipEye(focus, eye);
	const float x = eye.x - focus.x, y = eye.y - focus.y, z = eye.z - focus.z;
	camera->pushBuffer->pos = eye;
	camera->pushBuffer->rot = (SVec3){ANG_PI - ratan2((int)y, (int)sqrtf(x * x + z * z)), ratan2((int)x, (int)z), 0};
	camera->cameraPos = (Vec3){eye.x, eye.y, eye.z};
}

void CAM_Spectator_Update(struct CameraDC *camera)
{
	if (camera->cameraID != 0)
	{
		return;
	}
	const bool available = Spectator_Available();
	if (!available && !(camera->flags & SPECTATOR_CAMERA_OWNED))
	{
		return;
	}
	if (!s_spectator.enabled && !(camera->flags & SPECTATOR_CAMERA_OWNED))
	{
		return;
	}
	struct GameTracker *g = GAME_TRACKER;
	if (g->elapsedEventTime < s_spectator.switchedAt)
	{
		s_spectator.switchedAt = g->elapsedEventTime;
		s_spectator.groupReady = false;
	}
	if (available && s_spectator.enabled && s_spectator.view != SPECTATOR_CHASE &&
	    (s_spectator.reselect || !g->drivers[s_spectator.target] ||
	     (s_spectator.automatic && !(g->gameMode1 & PAUSE_ALL) && g->elapsedEventTime - s_spectator.switchedAt >= SPECTATOR_GROUP_SWITCH_MS)))
	{
		Spectator_SelectGroup();
	}
	if (available && s_spectator.enabled &&
	    (!g->drivers[s_spectator.target] || (s_spectator.view == SPECTATOR_CHASE && s_spectator.automatic && !(g->gameMode1 & PAUSE_ALL) &&
	                                         g->elapsedEventTime - s_spectator.switchedAt >= SPECTATOR_SWITCH_MS)))
	{
		Spectator_Step(1);
	}
	struct Driver *target = CAM_Spectator_Target();
	if (!target)
	{
		target = g->drivers[0];
	}
	if (available && s_spectator.enabled)
	{
		camera->flags |= SPECTATOR_CAMERA_OWNED;
	}
	else
	{
		camera->flags &= ~SPECTATOR_CAMERA_OWNED;
	}
	if (camera->driverToFollow != target)
	{
		camera->driverToFollow = target;
		camera->cameraMode = 0;
		camera->flags &=
		    ~(CAMERA_FLAG_MASK_GRAB | CAMERA_FLAG_ARCADE_END_OF_RACE_REQUESTED | CAMERA_FLAG_ARCADE_END_OF_RACE_ACTIVE | CAMERA_FLAG_TRANSITION_AWAY);
		camera->flags |= CAMERA_FLAG_DIRECTION_CHANGED | CAMERA_FLAG_RESET_RAIN_POS;
		camera->heightSmoothing = (struct CameraHeightSmoothing){0};
		memset(&camera->BlastedLerp, 0, sizeof(camera->BlastedLerp));
		camera->ptrQuadBlock = target->underDriver;
		camera->visLeafSrc = camera->visFaceSrc = camera->visOVertSrc = camera->visSCVertSrc = NULL;
		camera->visInstSrc = NULL;
	}
}
