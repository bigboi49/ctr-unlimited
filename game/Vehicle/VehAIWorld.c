#include "VehItemOptions.h"
#include "VehItemEffects.h"
#include "VehAIWorld.h"
#include <game/twin-turbo/TwinTurbo.h>
#include "VehAIItems.h"
#include <game/CollRoadProbe.h>
#include "VehAIMotion.h"
#include <spectator_race.h>
#include "VehAI.h"
#include "VehPhysJump.h"
#include "VehPhysForce.h"
#include <game/231/RB_Plant.h>
#include <game/231/RB_Pickup.h>
#include <platform/custom-tracks/native_track_hazards.h>
#include <platform/custom-tracks/native_track_registry.h>
#include <math.h>

enum
{
	AI_WORLD_HEIGHT_CLEARANCE = 220,
	AI_WORLD_KART_RADIUS = 80,
	AI_WORLD_SMOKE_REACTION = 2 * AI_WORLD_KART_RADIUS,
	AI_WORLD_OBSTACLE_MARGIN = 100,
	AI_WORLD_FLOOR_ABOVE = 180,
	AI_WORLD_FLOOR_BELOW = 280,
	AI_WORLD_WALL_HEIGHT = 100,
	AI_WORLD_IMMINENT_TICKS = 5,
	AI_WORLD_LIP_PROBE_HEIGHT = 80,
	AI_WORLD_LIP_DROP = 8,
	AI_WORLD_TRAFFIC_COST_MAX = 60,
	AI_WORLD_TRAFFIC_PREVIEW = 24,
	AI_WORLD_DANGER_MARGIN = 70,
	AI_WORLD_SHOT_MAX_STEP = 280,
	AI_WORLD_SHOT_COST = 480,
	AI_WORLD_SHOT_RADIUS = 100,
	AI_WORLD_MAX_PICKUPS = 256,
	AI_WORLD_PICKUP_DETOUR = 280,
	AI_WORLD_PICKUP_RADIUS = 110,
	AI_WORLD_PICKUP_MIN_APPROACH = 350,
	AI_WORLD_PICKUP_LOOKAHEAD = 2200,
	AI_WORLD_PICKUP_MAX_VALUE = 6,
	AI_WORLD_LAUNCH_SUPPORT_STEPS = 3,
};
typedef struct
{
	Vec3 position;
	int radius;
	const struct Instance *instance;
	const struct BSP *hitbox;
	const VehAIMotion *motion;
	bool projectile;
	Vec3 step;
} VehAIObstacle;
// Rebuilt before controller decisions; never retained across ticks or states.
static VehAIObstacle s_aiWorldObstacles[AI_WORLD_MAX_OBSTACLES];
static int s_aiWorldObstacleCount;
static const struct NativeTrackHazards *s_aiWorldHazards;
static const struct Instance *s_aiWorldPickups[AI_WORLD_MAX_PICKUPS];
static int s_aiWorldPickupCount;
static struct RaceSmokeCloud s_aiWorldSmoke[RACE_FIELD_CONFIG_MAX_RACERS * len(((struct Driver *)0)->raceItems.clouds)];
static int s_aiWorldSmokeCount;

static VehAIMotionHistory s_aiWorldMotion;
static int s_aiWorldMovingCount;

const VehAIMotionHistory *VehAIWorld_MotionHistory(void)
{
	return &s_aiWorldMotion;
}

void VehAIWorld_RestoreMotion(const VehAIMotionHistory *history)
{
	s_aiWorldMotion = *history;
}

static const VehAIMotion *VehAIWorld_ObserveMotion(const struct Instance *inst, Vec3 position)
{
	switch (inst->model->id)
	{
	case DYNAMIC_SEAL:
	case ARMADILLO:
	case DYNAMIC_MINE_CART:
	case DYNAMIC_SPIDER:
	case DYNAMIC_BARREL:
	case DYNAMIC_DRUM:
	case DYNAMIC_SNOWBALL:
	case DYNAMIC_FIREBALL:
		break;
	default:
		return NULL;
	}
	VehAIMotion *available = NULL;
	const u32 tick = s_aiWorldMotion.tick;
	for (int i = 0; i < AI_MOTION_CAPACITY; i++)
	{
		VehAIMotion *track = &s_aiWorldMotion.tracks[i];
		if (track->instance == inst && track->model == inst->model->id && tick - track->observed == 1)
		{
			track->observed = tick;
			VehAIMotion_Record(track, position);
			s_aiWorldMovingCount++;
			return track;
		}
		if (!available && (!track->instance || tick - track->observed > 1))
		{
			available = track;
		}
	}
	if (!available) { return NULL; }
	available->count = available->period = available->index = 0;
	available->instance = inst;
	available->model = inst->model->id;
	available->observed = tick;
	VehAIMotion_Record(available, position);
	s_aiWorldMovingCount++;
	return available;
}

int VehAIWorld_ObservedPositions(Vec3 *positions)
{
	for (int i = 0; i < s_aiWorldObstacleCount; i++)
	{
		positions[i] = s_aiWorldObstacles[i].position;
	}
	return s_aiWorldObstacleCount;
}

static int VehAIWorld_ObstacleRadius(int model)
{
	switch (model)
	{
	case STATIC_BEAKER_RED:
	case STATIC_BEAKER_GREEN:
	case STATIC_CRATE_TNT:
	case PU_EXPLOSIVE_CRATE:
	case STATIC_CRATE_NITRO:
	case DYNAMIC_EXPLOSIVE_CRATE:
	case DYNAMIC_POISON:
		return 100;
	case DYNAMIC_SMALL_BOMB:
	case DYNAMIC_LARGE_BOMB:
	case DYNAMIC_MISSILE:
	case DYNAMIC_FIREBALL:
		return 100;
	case FLAME_JET:
		return 80;
	case DYNAMIC_SEAL:
	case ARMADILLO:
		return 150;
	case DYNAMIC_BARREL:
	case DYNAMIC_DRUM:
	case DYNAMIC_SNOWBALL:
	case DYNAMIC_MINE_CART:
	case DYNAMIC_SPIDER:
		return 210;
	case PIRANHA_PLANT:
		return 260;
	default:
		return 0;
	}
}

static void VehAIWorld_StaticObstacles(const struct mesh_info *mesh)
{
	if (!mesh || !mesh->bspRoot)
	{
		return;
	}
	for (int leaf = 0; leaf < mesh->numBspNodes; leaf++)
	{
		const struct BSP *node = &mesh->bspRoot[leaf];
		if (!(node->flag & BSP_NODE_FLAG_LEAF) || !node->data.leaf.bspHitboxArray)
		{
			continue;
		}
		for (const struct BSP *box = node->data.leaf.bspHitboxArray; box->flag; box++)
		{
			const struct InstDef *definition = box->data.hitbox.instDef;
			// Generic scenery has no gameplay collision callback. Named moving
			// hazards and pickups retain their existing thread/trigger policy.
			if ((box->flag >> 8) == BSP_HITBOX_CLASS_TOUCH || box->data.hitbox.radius <= 0 || (definition && definition->modelID >= 0))
			{
				continue;
			}
			if ((box->flag & BSP_HITBOX_COLLIDABLE) && definition && definition->ptrInstance && !(definition->ptrInstance->flags & DRAW_COLLISION_MASK))
			{
				continue;
			}
			bool duplicate = false;
			for (int i = 0; i < s_aiWorldObstacleCount; i++)
			{
				duplicate |= s_aiWorldObstacles[i].hitbox == box;
			}
			if (duplicate)
			{
				continue;
			}
			if (s_aiWorldObstacleCount == AI_WORLD_MAX_OBSTACLES)
			{
				return;
			}
			s_aiWorldObstacles[s_aiWorldObstacleCount++] =
			    (VehAIObstacle){.position = {box->data.hitbox.center.x, box->data.hitbox.center.y, box->data.hitbox.center.z},
			                    .radius = box->data.hitbox.radius,
			                    .hitbox = box};
		}
	}
}

static bool VehAIWorld_IsShot(int model)
{
	return model == DYNAMIC_ROCKET || model == DYNAMIC_BOMB || model == DYNAMIC_SHIELD || model == DYNAMIC_SHIELD_GREEN;
}

static Vec3 VehAIWorld_ShotStep(const struct Instance *inst, Vec3 now)
{
	const u32 tick = s_aiWorldMotion.tick;
	VehAIShot *vacant = NULL;
	for (int i = 0; i < len(s_aiWorldMotion.shots); i++)
	{
		VehAIShot *track = &s_aiWorldMotion.shots[i];
		if (track->instance == inst && track->model == inst->model->id && tick - track->observed == 1)
		{
			const Vec3 old = track->position;
			track->observed = tick;
			track->position = now;
			const Vec3 step = {now.x - old.x, now.y - old.y, now.z - old.z};
			if (abs(step.x) <= AI_WORLD_SHOT_MAX_STEP && abs(step.y) <= AI_WORLD_SHOT_MAX_STEP && abs(step.z) <= AI_WORLD_SHOT_MAX_STEP)
			{
				return step;
			}
			return (Vec3){0};
		}
		if (!vacant && (!track->instance || tick - track->observed > 1))
		{
			vacant = track;
		}
	}
	if (vacant)
	{
		*vacant = (VehAIShot){inst, tick, inst->model->id, now};
	}
	return (Vec3){0};
}

static void VehAIWorld_ObserveShot(const struct Instance *inst)
{
	if (s_aiWorldObstacleCount == AI_WORLD_MAX_OBSTACLES) { return; }
	int radius = AI_WORLD_SHOT_RADIUS;
	if (inst->model->id == DYNAMIC_BOMB && inst->thread && inst->thread->object)
	{
		const struct TrackerWeapon *bomb = inst->thread->object;
		const bool charged = (bomb->flags & TRACKER_FLAG_POWERED_UP) != 0;
		const int blast = (int)VehAIItem_BombRadius(charged, g_config.bombExplosionRadiusMultiplier);
		if (blast > radius) { radius = blast; }
	}
	const Vec3 point = {inst->matrix.t[0], inst->matrix.t[1], inst->matrix.t[2]};
	s_aiWorldObstacles[s_aiWorldObstacleCount++] = (VehAIObstacle){
	    .position = point, .radius = radius, .instance = inst, .projectile = true, .step = VehAIWorld_ShotStep(inst, point)};
}

void VehAIWorld_BeginFrame(struct GameTracker *game)
{
	const u32 tick = (u32)game->timer;
	if (s_aiWorldMotion.level != game->level1 || tick - s_aiWorldMotion.tick != 1)
	{
		// Never reuse observations across loads, restarts or a clock rewind.
		for (int i = 0; i < AI_MOTION_CAPACITY; i++) { s_aiWorldMotion.tracks[i].instance = NULL; }
		memset(s_aiWorldMotion.shots, 0, sizeof(s_aiWorldMotion.shots));
		s_aiWorldMotion.level = game->level1;
	}
	s_aiWorldMotion.tick = tick;
	s_aiWorldMovingCount = 0;
	s_aiWorldObstacleCount = 0;
	s_aiWorldPickupCount = 0;
	// All candidates and racers see the same drops during this decision tick.
	s_aiWorldSmokeCount = 0;
	for (int i = 0; i < len(game->drivers); ++i)
	{
		const struct Driver *driver = game->drivers[i];
		if (!driver) { continue; }
		// Thrown bombs are children of the kart thread, outside the root
		// buckets below. Observe their visible motion just like missiles.
		const struct Instance *bomb = driver->instBombThrow;
		if (bomb && bomb->model && bomb->model->id == DYNAMIC_BOMB && bomb->thread && bomb->thread->parentThread &&
		    !(bomb->flags & HIDE_MODEL) && !(bomb->thread->flags & (THREAD_FLAG_DEAD | THREAD_FLAG_DISABLE_COLLISION)))
		{
			VehAIWorld_ObserveShot(bomb);
		}
		for (int j = 0; j < len(driver->raceItems.clouds); ++j)
		{
			const struct RaceSmokeCloud *cloud = &driver->raceItems.clouds[j];
			if (cloud->remainingMS > 0) { s_aiWorldSmoke[s_aiWorldSmokeCount++] = *cloud; }
		}
	}
	if (game->level1 && game->level1->ptrInstDefs && !(game->gameMode1 & RELIC_RACE) && !SpectatorRace_TrialRules(game))
	{
		for (u32 i = 0; i < game->level1->numInstances && s_aiWorldPickupCount < AI_WORLD_MAX_PICKUPS; i++)
		{
			const struct Instance *inst = game->level1->ptrInstDefs[i].ptrInstance;
			if (RB_Pickup_IsAvailable(inst))
			{
				s_aiWorldPickups[s_aiWorldPickupCount++] = inst;
			}
		}
	}
	s_aiWorldHazards = game->levelID >= NATIVE_TRACK_CUSTOM_ID_BASE && game->level1 ? game->level1->null1 : NULL;
	const int buckets[] = {STATIC, MINE, TRACKING, SPIDER, FOLLOWER, OTHER};
	for (int b = 0; b < len(buckets); b++)
	{
		for (const struct Thread *thread = game->threadBuckets[buckets[b]].thread; thread; thread = thread->siblingThread)
		{
			const struct Instance *inst = thread->inst;
			if (!inst || !inst->model || (inst->flags & HIDE_MODEL) || (thread->flags & (THREAD_FLAG_DEAD | THREAD_FLAG_DISABLE_COLLISION)))
			{
				continue;
			}
			if (VehAIWorld_IsShot(inst->model->id))
			{
				VehAIWorld_ObserveShot(inst);
				continue;
			}
			const int radius = VehAIWorld_ObstacleRadius(inst->model->id);
			if (!radius || s_aiWorldObstacleCount == AI_WORLD_MAX_OBSTACLES)
			{
				continue;
			}
			VehAIObstacle *obstacle = &s_aiWorldObstacles[s_aiWorldObstacleCount++];
			*obstacle = (VehAIObstacle){.position = {inst->matrix.t[0], inst->matrix.t[1], inst->matrix.t[2]}, .radius = radius, .instance = inst};
			obstacle->motion = VehAIWorld_ObserveMotion(inst, obstacle->position);
			if (inst->model->id == FLAME_JET)
			{
				// The visible nozzle projects a flame 320 units into the road.
				// Aim for the lane beyond the middle of its local attack box.
				obstacle->position.x += inst->matrix.m[0][2] * 160 / 4096;
				obstacle->position.z += inst->matrix.m[2][2] * 160 / 4096;
				obstacle->position.y += 32;
			}
			if (inst->model->id == PIRANHA_PLANT)
			{
				// The bite extends forward from the stem; its centre is not the
				// model origin. Observe the same local volume as the hazard owner.
				const struct BoundingBox bounds = RB_Plant_AttackBounds();
				const int forward = (bounds.min.z + bounds.max.z) / 2;
				obstacle->position.x += inst->matrix.m[0][2] * forward / 4096;
				obstacle->position.z += inst->matrix.m[2][2] * forward / 4096;
				obstacle->position.y += (bounds.min.y + bounds.max.y) / 2;
				obstacle->radius = (int)ceilf(hypotf(bounds.max.x, (bounds.max.z - bounds.min.z) / 2));
			}
		}
	}
	if (game->level1)
	{
		VehAIWorld_StaticObstacles(game->level1->ptr_mesh_info);
	}
}

static float VehAIWorld_ClosestTime(float x, float z, float dx, float dz)
{
	const float length = dx * dx + dz * dz;
	float time = length > 0 ? -(x * dx + z * dz) / length : 0;
	return time < 0 ? 0 : time > 1 ? 1 : time;
}

static bool VehAIWorld_SmokeHides(const struct Driver *driver, Vec3 target);

static float VehAIWorld_PickupNeed(const struct Driver *driver, const struct Instance *inst)
{
	if (!RB_Pickup_IsAvailable(inst) || (GAME_TRACKER->gameMode1 & RELIC_RACE) || SpectatorRace_TrialRules(GAME_TRACKER) || driver->drivingAI.reverseTicks ||
	    driver->drivingAI.slideHopTicks || !(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) ||
	    (driver->kartState != KS_NORMAL && driver->kartState != KS_DRIFTING))
	{
		return 0;
	}
	if (inst->model->id == PU_RANDOM_CRATE)
	{
		return (!VehRaceItems_Standard() || VehRaceItems_Any()) && !driver->itemRollTimer && RB_Pickup_AcceptsWeapon(driver) &&
		               (!driver->clockReceive || g_config.allowWeaponsDuringClock)
		           ? AI_WORLD_PICKUP_MAX_VALUE : 0;
	}
	int missing = DRIVER_WUMPA_JUICED_COUNT - driver->numWumpas - driver->PickupWumpaHUD.numCollected;
	if (g_twin.racing && inst->model->id == PU_FRUIT_CRATE)
	{
		const int rider = TWIN_FRUIT_LIMIT - g_twin.teams[driver->driverID].meter.fruit;
		if (rider > missing) { missing = rider; }
	}
	return missing > 0 ? (inst->model->id == PU_FRUIT_CRATE ? 2 + fminf(4, missing) : 2) : 0;
}

// Estimate a reachable pickup on our current approach without steering
// toward it. A spent crate, an adjacent lane or a different deck is not
// a reason to wait. The normal collision code still owns the reward.
static bool VehAIWorld_PickupAhead(const struct Driver *driver, int missing, int ticks)
{
	enum { MAX_DISTANCE = 1200, MIN_BOX = 170, MIN_FRUIT = 10, MAX_OFFSET = 190, FRUIT_OFFSET = 145 };
	const bool fruit = missing > 0;
	const int nearLimit = fruit ? MIN_FRUIT : MIN_BOX;
	if (SpectatorRace_TrialRules(GAME_TRACKER) || (GAME_TRACKER->gameMode1 & RELIC_RACE) ||
	    !(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) || (driver->clockReceive && !g_config.allowWeaponsDuringClock))
	{
		return false;
	}
	const Vec3 step = VehAIMotion_Step(driver);
	const float length = hypotf(step.x, step.z);
	const float reach = fminf(length * ticks, MAX_DISTANCE);
	if (reach < nearLimit)
	{
		return false;
	}
	const Vec3 origin = {driver->posCurr.x / 256, driver->posCurr.y / 256, driver->posCurr.z / 256};
	for (int i = 0; i < s_aiWorldPickupCount; i++)
	{
		const struct Instance *inst = s_aiWorldPickups[i];
		const int type = inst->model->id;
		const bool useful = fruit ? type == PU_FRUIT_CRATE || (missing == 1 && type == PU_WUMPA_FRUIT) : type == PU_RANDOM_CRATE;
		if (!useful || !RB_Pickup_IsAvailable(inst))
		{
			continue;
		}
		const Vec3 at = {inst->matrix.t[0], inst->matrix.t[1], inst->matrix.t[2]};
		const float x = at.x - origin.x, z = at.z - origin.z;
		if (abs(at.y - origin.y) >= AI_WORLD_HEIGHT_CLEARANCE || fabsf(x) > MAX_DISTANCE || fabsf(z) > MAX_DISTANCE)
		{
			continue;
		}
		const float along = (x * step.x + z * step.z) / length;
		const int offset = fruit ? FRUIT_OFFSET : MAX_OFFSET;
		if (along >= nearLimit && along <= reach && fabsf(x * step.z - z * step.x) <= offset * length &&
		    !(s_aiWorldSmokeCount && VehAIWorld_SmokeHides(driver, at)) && VehAIWorld_ClearShot(origin, at))
		{
			return true;
		}
	}
	return false;
}

bool VehAIWorld_BoxAhead(const struct Driver *driver)
{
	return VehAIWorld_PickupAhead(driver, 0, 20);
}

bool VehAIWorld_FruitAhead(const struct Driver *driver, int missing, int ticks)
{
	return missing > 0 && missing <= 5 && VehAIWorld_PickupAhead(driver, missing, ticks);
}

static float VehAIWorld_NearPickup(Vec3 pickup, const Vec3 *path, int count, Vec3 *projection, float *along)
{
	float nearest = 1e20f, travelled = 0;
	for (int i = 1; i < count; i++)
	{
		const Vec3 a = path[i - 1], b = path[i];
		const float length = hypotf(b.x - a.x, b.z - a.z);
		const float t = VehAIWorld_ClosestTime(a.x - pickup.x, a.z - pickup.z, b.x - a.x, b.z - a.z);
		const Vec3 point = {a.x + (int)((b.x - a.x) * t), a.y + (int)((b.y - a.y) * t), a.z + (int)((b.z - a.z) * t)};
		const float distance = hypotf(point.x - pickup.x, point.z - pickup.z);
		if (abs(point.y - pickup.y) < AI_WORLD_HEIGHT_CLEARANCE && distance < nearest)
		{
			nearest = distance;
			*projection = point;
			*along = travelled + length * t;
		}
		travelled += length;
	}
	return nearest;
}

VehAIPickup VehAIWorld_Pickup(const struct Driver *driver, const Vec3 *path, int count)
{
	VehAIPickup best = {0};
	if (count < 2)
	{
		return best;
	}
	float length = 0, bestScore = 0;
	for (int i = 1; i < count; i++)
	{
		length += hypotf(path[i].x - path[i - 1].x, path[i].z - path[i - 1].z);
	}
	for (int i = 0; i < s_aiWorldPickupCount; i++)
	{
		const struct Instance *inst = s_aiWorldPickups[i];
		const float value = VehAIWorld_PickupNeed(driver, inst);
		const Vec3 position = {inst->matrix.t[0], inst->matrix.t[1], inst->matrix.t[2]};
		if (!value || abs(position.x - path[0].x) > AI_WORLD_PICKUP_LOOKAHEAD || abs(position.z - path[0].z) > AI_WORLD_PICKUP_LOOKAHEAD)
		{
			continue;
		}
		Vec3 projection = {0};
		float along = 0;
		const float distance = VehAIWorld_NearPickup(position, path, count, &projection, &along);
		if (distance > AI_WORLD_PICKUP_DETOUR || along < AI_WORLD_PICKUP_MIN_APPROACH || along > AI_WORLD_PICKUP_LOOKAHEAD || length - along < 200)
		{
			continue;
		}
		const float score = value - distance / 100 - along / 2200;
		if (score > bestScore && !(s_aiWorldSmokeCount && VehAIWorld_SmokeHides(driver, position)) &&
		    VehAIWorld_ClearShot(projection, (Vec3){position.x, projection.y, position.z}))
		{
			bestScore = score;
			best = (VehAIPickup){inst, position, {position.x - projection.x, 0, position.z - projection.z}, along, length, value};
		}
	}
	return best;
}

bool VehAIWorld_PickupCurve(VehAIPickup pickup, const Vec3 *base, int count, Vec3 *curve)
{
	if (!pickup.instance || count < 3)
	{
		return false;
	}
	float travelled = 0;
	for (int i = 0; i < count; i++)
	{
		if (i)
		{
			travelled += hypotf(base[i].x - base[i - 1].x, base[i].z - base[i - 1].z);
		}
		// Gradual approach and return to the same exit. No late hard swerve.
		const float weight = fmaxf(0, fminf(travelled / pickup.along, (pickup.length - travelled) / (pickup.length - pickup.along)));
		curve[i] = (Vec3){base[i].x + (int)(pickup.offset.x * weight), base[i].y, base[i].z + (int)(pickup.offset.z * weight)};
	}
	return true;
}

float VehAIWorld_PickupReward(const struct Driver *driver, VehAIPickup pickup, const Vec3 *path, int count)
{
	const float value = VehAIWorld_PickupNeed(driver, pickup.instance);
	if (!value)
	{
		return 0;
	}
	Vec3 projection;
	float along;
	return VehAIWorld_NearPickup(pickup.position, path, count, &projection, &along) <= AI_WORLD_PICKUP_RADIUS ? value : 0;
}

// Check sight from the kart, never from a future waypoint. A glance past
// the rim gives more warning than looking through the centre. With dense
// cover the racer can only react within one kart length.
static bool VehAIWorld_SmokeHides(const struct Driver *driver, Vec3 target)
{
	const Vec3 eye = {driver->posCurr.x >> 8, (driver->posCurr.y >> 8) + AI_WORLD_KART_RADIUS, driver->posCurr.z >> 8};
	const float x = target.x - eye.x, y = target.y - eye.y, z = target.z - eye.z;
	const float range2 = x * x + y * y + z * z;
	const float reaction2 = AI_WORLD_SMOKE_REACTION * AI_WORLD_SMOKE_REACTION;
	if (range2 <= reaction2) { return false; }
	for (int i = 0; i < s_aiWorldSmokeCount; ++i)
	{
		const struct RaceSmokeCloud *cloud = &s_aiWorldSmoke[i];
		const int radius = VehSmoke_Radius(cloud);
		const float distance2 = VehSmoke_DistanceSquared(cloud, eye, target);
		if (distance2 < radius * radius)
		{
			const float cover = 1 - distance2 / (radius * radius);
			if (range2 * cover * cover > reaction2) { return true; }
		}
	}
	return false;
}

// Assess the nearest edge of a floor warning at its current location.
// A concealed far side must not hide an exposed edge or trap a kart inside.
static bool VehAIWorld_ZoneHidden(const struct Driver *driver, const struct NativeHazardZone *zone,
                                  const struct NativeHazardBehavior *behavior, int now)
{
	if (!s_aiWorldSmokeCount) { return false; }
	int offset[3];
	NativeTrackHazards_Movement(behavior, zone, now, offset);
	const int x = (driver->posCurr.x >> 8) - offset[0];
	const int y = (driver->posCurr.y >> 8) - offset[1];
	const int z = (driver->posCurr.z >> 8) - offset[2];
	if (NativeTrackHazards_Contains(zone, x, y, z)) { return false; }
	const int height = y < zone->minY ? zone->minY : y > zone->maxY ? zone->maxY : y;
	Vec3 nearest = {0, height + offset[1], 0};
	float best = 1e20f;
	for (u32 i = 0; i < zone->pointCount; ++i)
	{
		const int32_t *a = zone->points[i], *b = zone->points[(i + 1) % zone->pointCount];
		const float dx = b[0] - a[0], dz = b[1] - a[1];
		const float t = VehAIWorld_ClosestTime(a[0] - x, a[1] - z, dx, dz);
		const float px = a[0] + t * dx, pz = a[1] + t * dz;
		const float distance2 = (px - x) * (px - x) + (pz - z) * (pz - z);
		if (distance2 < best)
		{
			best = distance2;
			nearest.x = (int)px + offset[0];
			nearest.z = (int)pz + offset[2];
		}
	}
	return VehAIWorld_SmokeHides(driver, nearest);
}


// Choose a small steering adjustment to a learned approach. Sample the
// route and the moving object at the SAME time. Each candidate returns to
// the original exit. No knowledge of the next race tick is required.
int VehAIWorld_PatrolLane(const struct Driver *driver, const Vec3 *line, int count, int width, int spacing, int clearance)
{
	if (!width || count < 2 || !s_aiWorldMovingCount) { return 0; }
	enum { SIDE_STEPS = 4, LANES = SIDE_STEPS * 2 + 1 };
	float danger[LANES] = {0};
	bool conflict = false;
	for (int h = 0; h < s_aiWorldObstacleCount; h++)
	{
		const VehAIObstacle *o = &s_aiWorldObstacles[h];
		if (!o->motion || o->motion->count < 2 || (s_aiWorldSmokeCount && VehAIWorld_SmokeHides(driver, o->position)))
		{
			continue;
		}
		float peak[LANES] = {0};
		const float range = clearance + (o->radius > 150 ? o->radius - 150 : 0);
		for (int i = 1; i < count; i++)
		{
			const Vec3 at = line[i], before = line[i - 1];
			const Vec3 hazard = VehAIMotion_Predict(o->motion, i * spacing);
			const float x = hazard.x - at.x, z = hazard.z - at.z;
			if (abs(hazard.y - at.y) > AI_WORLD_HEIGHT_CLEARANCE + 80 ||
			    fabsf(x) > width + range || fabsf(z) > width + range) { continue; }
			const float dx = at.x - before.x, dz = at.z - before.z;
			const float inverse = 1 / sqrtf(fmaxf(1, dx * dx + dz * dz));
			const float sideways = (x * dz - z * dx) * inverse;
			const float along = (x * dx + z * dz) * inverse;
			if (fabsf(along) > range) { continue; }
			for (int k = 0; k < LANES; k++)
			{
				const float lane = (k - SIDE_STEPS) * width / (float)SIDE_STEPS;
				const float side = sideways - lane;
				const float cost = 1 - (along * along + side * side) / (range * range);
				peak[k] = fmaxf(peak[k], cost);
			}
		}
		if (peak[SIDE_STEPS] > 0) { conflict = true; }
		for (int k = 0; k < LANES; k++) { danger[k] += peak[k]; }
	}
	if (!conflict) { return 0; }
	const Vec3 position = {driver->posCurr.x / 256, driver->posCurr.y / 256, driver->posCurr.z / 256};
	const float dx = line[1].x - line[0].x, dz = line[1].z - line[0].z;
	const float current = ((position.x - line[0].x) * dz - (position.z - line[0].z) * dx) / fmaxf(1, hypotf(dx, dz));
	float best = danger[SIDE_STEPS] + fabsf(current) / 2200;
	int chosen = 0;
	for (int k = 0; k < LANES; k++)
	{
		const int offset = (k - SIDE_STEPS) * width / SIDE_STEPS;
		const float score = danger[k] + abs(offset) / 1800.f + fabsf(current - offset) / 2200.f;
		if (score < best)
		{
			best = score;
			chosen = offset;
		}
	}
	return chosen;
}

static void VehAIWorld_AddRisk(VehAIRisk *risk, Vec3 start, Vec3 end, Vec3 other, Vec3 travel,
                               int radius, int horizon, bool traffic, const struct Driver *observer, Vec3 observed)
{
	float x = start.x - other.x, z = start.z - other.z;
	float dx = end.x - start.x - travel.x, dz = end.z - start.z - travel.z;
	const float clearance = radius + AI_WORLD_KART_RADIUS + (traffic ? 0 : AI_WORLD_OBSTACLE_MARGIN);
	// Relative motion is linear over the preview window. A segment wholly
	// beyond the same side of the bounds cannot intersect the safety radius.
	if ((x > clearance && x + dx > clearance) || (x < -clearance && x + dx < -clearance) ||
	    (z > clearance && z + dz > clearance) || (z < -clearance && z + dz < -clearance))
	{
		return;
	}
	const float time = VehAIWorld_ClosestTime(x, z, dx, dz);
	if (fabsf(start.y - other.y + (end.y - start.y - travel.y) * time) > AI_WORLD_HEIGHT_CLEARANCE)
	{
		return;
	}
	float nearX = x + dx * time, nearZ = z + dz * time;
	const float distance = sqrtf(nearX * nearX + nearZ * nearZ);
	if (distance >= clearance)
	{
		return;
	}
	// Defer sight tests until a hazard would actually affect this path.
	if (observer && s_aiWorldSmokeCount && VehAIWorld_SmokeHides(observer, observed))
	{
		return;
	}
	// A kart already alongside may safely diverge; do not lock both racers in
	// a brake/reverse loop because their initial separation was small.
	const float endDistance = sqrtf((x + dx) * (x + dx) + (z + dz) * (z + dz));
	if (traffic && time < .05f && endDistance > clearance && endDistance > sqrtf(x * x + z * z) + 40)
	{
		return;
	}
	// A hazard may cross a stopped kart or an impact may leave us
	// inside its clearance. Preserve the cost for choice of line, but
	// let the driver accelerate out instead of waiting under the hazard.
	if (!traffic && observer && x * x + z * z < clearance * clearance &&
	    abs(start.y - other.y) <= AI_WORLD_HEIGHT_CLEARANCE)
	{
		risk->insideHazard = true;
	}
	risk->cost += (traffic ? 500.0f : 1400.0f) * (1 - distance / clearance);
	risk->imminent |= time * horizon < AI_WORLD_IMMINENT_TICKS;
	risk->traffic |= traffic;
}

VehAIRisk VehAIWorld_Risk(const struct Driver *driver, Vec3 start, Vec3 end, int horizonTicks)
{
	return VehAIWorld_RiskAt(driver, start, end, 0, horizonTicks);
}

// A visible attack can damage us on contact. Ordinary bumping is cheap,
// particularly if we're the kart carrying protection.
static bool VehAIWorld_DangerousContact(const struct Driver *driver, const struct Driver *other)
{
	if (driver->invincibleTimer || driver->instBubbleHold || (driver->actionsFlagSet & ACTION_MASK_WEAPON))
	{
		return false;
	}
	return other->instBubbleHold || (g_config.maskDamagesOthers && (other->actionsFlagSet & ACTION_MASK_WEAPON)) ||
	       (!driver->reserves && other->reserves && (other->actionsFlagSet & ACTION_TURBO_ITEM));
}

static int VehAIWorld_ShotPreview(const struct Driver *driver)
{
	const VehAIItemSkills skills = VehAIItem_Skills(driver->drivingAI.abilities, &driver->drivingAI.style);
	// Defence reads danger, item knowledge predicts the fuse, and
	// traffic skill estimates where the kart will meet the shot.
	const int read = (2 * VehAIItem_Guard(skills) + skills.aim + driver->drivingAI.abilities.traffic) / 4;
	return 3 + (read * 8 + 50) / 100;
}

// A missile can change its heading. Only trust a few observed frames, and
// favour a free adjacent lane rather than braking on its projected line.
static void VehAIWorld_ShotRisk(VehAIRisk *risk, const struct Driver *driver, const VehAIObstacle *shot,
                                Vec3 start, Vec3 end, int arrival, int horizon, bool defending)
{
	const int preview = VehAIWorld_ShotPreview(driver);
	if (arrival >= preview || horizon <= 0 || driver->invincibleTimer ||
	    (driver->actionsFlagSet & ACTION_MASK_WEAPON) || (!shot->step.x && !shot->step.z))
	{
		return;
	}
	const int ticks = horizon < preview - arrival ? horizon : preview - arrival;
	const Vec3 point = {shot->position.x + shot->step.x * arrival, shot->position.y + shot->step.y * arrival,
	                    shot->position.z + shot->step.z * arrival};
	const Vec3 travel = {shot->step.x * ticks, shot->step.y * ticks, shot->step.z * ticks};
	const Vec3 at = {start.x + (end.x - start.x) * ticks / horizon, start.y + (end.y - start.y) * ticks / horizon,
	                 start.z + (end.z - start.z) * ticks / horizon};
	VehAIRisk crossing = {0};
	// Keep protection through the possible blast, but don't swerve
	// across a whole road for a detonation we can't predict.
	const int radius = AI_WORLD_SHOT_RADIUS + (defending ? (shot->radius - AI_WORLD_SHOT_RADIUS) * (preview - 3) / 8 : 0);
	VehAIWorld_AddRisk(&crossing, start, at, point, travel, radius, ticks, true, driver, shot->position);
	if (crossing.cost <= 0)
	{
		return;
	}
	const Vec3 eye = {driver->posCurr.x / 256, driver->posCurr.y / 256, driver->posCurr.z / 256};
	if (VehAIWorld_ClearShot(eye, shot->position))
	{
		// A shot already on top of us warrants defence but a desperate
		// swerve can lose the landing without escaping the hit.
		const float weight = (!arrival && crossing.imminent ? .15f : 1) * preview / 11;
		risk->cost += fminf(AI_WORLD_SHOT_COST, crossing.cost) * (preview - arrival) / preview * weight;
		risk->incomingShot = true;
	}
}

// Item decisions can ask whether it is safe to let go of a shield.
// Look only at projectile observations along the kart's current motion.
bool VehAIWorld_IncomingShot(const struct Driver *driver)
{
	const Vec3 from = {driver->posCurr.x / 256, driver->posCurr.y / 256, driver->posCurr.z / 256};
	const Vec3 step = VehAIMotion_Step(driver);
	const int ticks = VehAIWorld_ShotPreview(driver);
	const Vec3 end = {from.x + step.x * ticks, from.y + step.y * ticks, from.z + step.z * ticks};
	VehAIRisk risk = {0};
	for (int i = 0; i < s_aiWorldObstacleCount; i++)
	{
		const VehAIObstacle *shot = &s_aiWorldObstacles[i];
		if (!shot->projectile || shot->instance == driver->instBombThrow)
		{
			continue;
		}
		VehAIWorld_ShotRisk(&risk, driver, shot, from, end, 0, ticks, true);
		if (risk.incomingShot)
		{
			return true;
		}
	}
	return false;
}

VehAIRisk VehAIWorld_RiskAt(const struct Driver *driver, Vec3 start, Vec3 end, int arrivalTicks, int horizonTicks)
{
	VehAIRisk risk = {0};
	// Beyond a short preview a rival may have taken a different line. Recheck
	// on the next decision instead of treating their current position as parked.
	const int preview = driver->drivingAI.abilitiesReady ? 9 + driver->drivingAI.abilities.traffic * 15 / 100 : AI_WORLD_TRAFFIC_PREVIEW;
	const int trafficSlots = arrivalTicks >= preview || SpectatorRace_TrialField(GAME_TRACKER) ? 0 : len(GAME_TRACKER->drivers);
	for (int i = 0; i < trafficSlots; i++)
	{
		const struct Driver *other = GAME_TRACKER->drivers[i];
		if (!other || other == driver || other->kartState == KS_MASK_GRABBED || other->invisibleTimer || (other->actionsFlagSet & ACTION_RACE_FINISHED))
		{
			continue;
		}
		Vec3 position = {other->posCurr.x / 256, other->posCurr.y / 256, other->posCurr.z / 256};
		const Vec3 step = VehAIMotion_Step(other);
		const Vec3 predicted = {position.x + step.x * arrivalTicks, position.y + step.y * arrivalTicks, position.z + step.z * arrivalTicks};
		const Vec3 travel = {step.x * horizonTicks, step.y * horizonTicks, step.z * horizonTicks};
		const bool danger = VehAIWorld_DangerousContact(driver, other);
		const int radius = AI_WORLD_KART_RADIUS + (danger ? AI_WORLD_DANGER_MARGIN : 0);
		const float before = risk.cost;
		VehAIWorld_AddRisk(&risk, start, end, predicted, travel, radius, horizonTicks, true, driver, position);
		if (risk.cost > before)
		{
			risk.dangerousContact |= danger;
			const float urgency = danger ? 2.5f : (driver->instBubbleHold || (driver->actionsFlagSet & ACTION_MASK_WEAPON)) ? .25f : 1;
			risk.cost = before + (risk.cost - before) * urgency * (preview - arrivalTicks) / preview;
		}
	}
	// Kart contact is a racing tradeoff, not a hazard requiring a cancelled
	// jump or slide. Keep passing preferences, even in a packed takeoff lane.
	risk.cost = fminf(AI_WORLD_TRAFFIC_COST_MAX, risk.cost * .1f);
	risk.contactCost = risk.cost;
	risk.imminent = false;
	for (int i = 0; i < s_aiWorldObstacleCount; i++)
	{
		const VehAIObstacle *obstacle = &s_aiWorldObstacles[i];
		// A carried TNT moves with its victim. Braking for that same crate
		// cannot create clearance and would prevent the victim escaping it.
		// The thrower's bowling bomb is under their own remote control.
		// Avoid treating the projectile leaving the nose as a stopped kart.
		if (obstacle->instance && (obstacle->instance == driver->instTntRecv || obstacle->instance == driver->instBombThrow))
		{
			continue;
		}
		if (obstacle->projectile)
		{
			if (!driver->instBubbleHold)
			{
				VehAIWorld_ShotRisk(&risk, driver, obstacle, start, end, arrivalTicks, horizonTicks, false);
			}
			continue;
		}
		Vec3 position = obstacle->position;
		Vec3 future = position;
		if (obstacle->motion && obstacle->motion->count >= 2)
		{
			// A later bend is reached after the earlier segments. Check visibility
			// at the actual location before forecasting anything through smoke.
			if (s_aiWorldSmokeCount && VehAIWorld_SmokeHides(driver, position)) { continue; }
			position = VehAIMotion_Predict(obstacle->motion, arrivalTicks);
			future = VehAIMotion_Predict(obstacle->motion, arrivalTicks + horizonTicks);
		}
		const int margin = obstacle->radius + AI_WORLD_KART_RADIUS + AI_WORLD_OBSTACLE_MARGIN;
		if ((position.x + margin < start.x && future.x + margin < end.x) ||
		    (position.x - margin > start.x && future.x - margin > end.x) ||
		    (position.z + margin < start.z && future.z + margin < end.z) ||
		    (position.z - margin > start.z && future.z - margin > end.z))
		{
			continue;
		}
		if (obstacle->hitbox)
		{
			const float time = VehAIWorld_ClosestTime(start.x - position.x, start.z - position.z, end.x - start.x, end.z - start.z);
			const int height = start.y + (int)((end.y - start.y) * time);
			if (height + AI_WORLD_KART_RADIUS < obstacle->hitbox->box.min.y || height - AI_WORLD_KART_RADIUS > obstacle->hitbox->box.max.y)
			{
				continue;
			}
			position.y = height;
			const float clearance = obstacle->radius + AI_WORLD_KART_RADIUS;
			if (time < .05f && hypotf(end.x - position.x, end.z - position.z) > clearance &&
			    hypotf(end.x - position.x, end.z - position.z) > hypotf(start.x - position.x, start.z - position.z) + 40)
			{
				// A racer already touching scenery must be allowed to steer out.
				continue;
			}
		}
		const Vec3 travel = {future.x - position.x, obstacle->hitbox ? 0 : future.y - position.y, future.z - position.z};
		VehAIWorld_AddRisk(&risk, start, end, position, travel, obstacle->radius, horizonTicks, false,
		                   obstacle->instance ? driver : NULL, obstacle->position);
	}
	if (!s_aiWorldHazards)
	{
		return risk;
	}
	const struct NativeHazardZone *zones = (const void *)(s_aiWorldHazards + 1);
	const int now = GAME_TRACKER->elapsedEventTime;
	const int from[3] = {start.x, start.y, start.z}, to[3] = {end.x, end.y, end.z};
	for (u32 i = 0; i < s_aiWorldHazards->zoneCount; i++)
	{
		const struct NativeHazardBehavior *behavior = NativeTrackHazards_Behavior(s_aiWorldHazards, &zones[i]);
		if (behavior && behavior->kind == NATIVE_HAZARD_GLASS) { continue; }
		// Skip other floors before predicting patrols or evaluating their clocks.
		if ((!behavior || !behavior->movement[1]) &&
		    ((start.y < zones[i].minY && end.y < zones[i].minY) ||
		     (start.y > zones[i].maxY && end.y > zones[i].maxY)))
		{
			continue;
		}
		if (behavior && behavior->kind == NATIVE_HAZARD_CRITTER)
		{
			// Minor contact warrants a small lane preference, never an emergency manoeuvre.
			if (NativeTrackHazards_Intersects(s_aiWorldHazards, &zones[i], from, to, now + horizonTicks * 16) &&
			    !VehAIWorld_ZoneHidden(driver, &zones[i], behavior, now))
			{
				risk.cost += 55;
			}
			continue;
		}
		int pulse;
		const int phase = NativeTrackHazards_ZonePhase(s_aiWorldHazards, &zones[i], now, &pulse);
		if (phase != NATIVE_HAZARD_WARNING && phase != NATIVE_HAZARD_ERUPTION)
		{
			continue;
		}
		const bool inside = NativeTrackHazards_Intersects(s_aiWorldHazards, &zones[i], from, from, now);
		const bool endsInside = NativeTrackHazards_Intersects(s_aiWorldHazards, &zones[i], to, to, now + horizonTicks * 32);
		const bool crosses = NativeTrackHazards_Intersects(s_aiWorldHazards, &zones[i], from, to, now + horizonTicks * 16);
		if ((!inside && !endsInside && !crosses) || VehAIWorld_ZoneHidden(driver, &zones[i], behavior, now))
		{
			continue;
		}
		risk.insideHazard |= inside;
		// When caught in a cloud, prefer escaping it rather than stopping inside.
		risk.cost += inside && !endsInside ? 100 : phase == NATIVE_HAZARD_WARNING ? 900 : 1800;
		const int near[3] = {start.x + (end.x - start.x) / 3, start.y + (end.y - start.y) / 3, start.z + (end.z - start.z) / 3};
		risk.imminent |= !inside && NativeTrackHazards_Intersects(s_aiWorldHazards, &zones[i], from, near, now);
	}
	return risk;
}

static bool VehAIWorld_InBounds(Vec3 point)
{
	return abs(point.x) <= 32700 && abs(point.y) <= 32700 && abs(point.z) <= 32700;
}

static u32 s_floorGeneration;
static bool s_cacheFloor;

static bool VehAIWorld_Probe(Vec3 from, Vec3 to, u32 wanted, struct ScratchpadStruct *probe)
{
	if (!GAME_TRACKER->level1 || !GAME_TRACKER->level1->ptr_mesh_info)
	{
		return false;
	}
	if (!VehAIWorld_InBounds(from) || !VehAIWorld_InBounds(to))
	{
		return false;
	}
	memset(probe, 0, sizeof(*probe));
	probe->ptr_mesh_info = GAME_TRACKER->level1->ptr_mesh_info;
	probe->Union.QuadBlockColl.quadFlagsWanted = wanted;
	probe->Union.QuadBlockColl.quadFlagsIgnored =
	    QUADBLOCK_FLAG_NO_COLLISION_RESPONSE | QUADBLOCK_FLAG_KILL_PLANE | ((wanted & QUADBLOCK_FLAG_TRIGGER) ? 0 : QUADBLOCK_FLAG_TRIGGER);
	probe->Union.QuadBlockColl.searchFlags = COLL_SEARCH_HIGH_LOD;
	SVec3 a = {(s16)from.x, (s16)from.y, (s16)from.z}, b = {(s16)to.x, (s16)to.y, (s16)to.z};
	// The retail query traces its second endpoint toward its first.
	if (s_cacheFloor) { COLL_SearchBSP_RoadProbe(&b, &a, probe, s_floorGeneration); }
	else { COLL_SearchBSP_CallbackQUADBLK(&b, &a, probe, 0); }
	return probe->boolDidTouchQuadblock != 0;
}

static bool VehAIWorld_TestLip(Vec3 position, Vec3 ahead, bool uphill)
{
	struct ScratchpadStruct probe;
	Vec3 top = position, bottom = position;
	top.y += AI_WORLD_LIP_PROBE_HEIGHT;
	bottom.y -= AI_WORLD_LIP_PROBE_HEIGHT;
	if (!VehAIWorld_Probe(top, bottom, QUADBLOCK_FLAG_GROUND, &probe) || probe.hit.plane.normal.y < 1024)
	{
		return false;
	}
	// Compare the floor ahead with continuation of the current ramp plane.
	// This finds the crest/lip, not the beginning of an authored ramp section.
	const SVec3 normal = probe.hit.plane.normal;
	const float expected = probe.Union.QuadBlockColl.hitPos.y - (normal.x * (ahead.x - position.x) + normal.z * (ahead.z - position.z)) / (float)normal.y;
	if (uphill && expected - probe.Union.QuadBlockColl.hitPos.y < 12)
	{
		return false;
	}
	top = bottom = ahead;
	top.y = expected + AI_WORLD_LIP_PROBE_HEIGHT;
	bottom.y = expected - AI_WORLD_LIP_PROBE_HEIGHT;
	if (!VehAIWorld_Probe(top, bottom, QUADBLOCK_FLAG_GROUND, &probe))
	{
		return true;
	}
	return probe.hit.plane.normal.y > 0 && probe.Union.QuadBlockColl.hitPos.y < expected - AI_WORLD_LIP_DROP;
}

bool VehAIWorld_RampLip(Vec3 position, Vec3 ahead)
{
	return VehAIWorld_TestLip(position, ahead, false);
}

bool VehAIWorld_RisingLip(Vec3 position, Vec3 ahead)
{
	return VehAIWorld_TestLip(position, ahead, true);
}

u32 VehAIWorld_BoostAt(Vec3 point)
{
	struct ScratchpadStruct probe = {0};
	Vec3 top = point, bottom = point;
	top.y += AI_WORLD_FLOOR_ABOVE;
	bottom.y -= AI_WORLD_FLOOR_BELOW;
	VehAIWorld_Probe(top, bottom, QUADBLOCK_FLAG_TRIGGER, &probe);
	// Trigger queries populate this local result without executing pickups,
	// damage or turbo application. Only real driving can award the boost.
	return probe.collision.stepFlags & COLL_STEP_TRIGGER_TURBO_PAD_MASK;
}

// Steering, terrain cost and clearance often ask exactly the same vertical
// question. Reuse only full-coordinate hits within one controller pass. A
// checkpoint restore, new level or moving gate can never reuse old ground.
typedef struct
{
	int height, terrainScale;
	bool supports;
} VehAIWorldFloor;

typedef struct
{
	Vec3 point;
	VehAIWorldFloor floor;
	u32 generation;
} VehAIWorldSample;

static VehAIWorldSample s_floorSamples[512];

void VehAIWorld_CacheFloor(bool enabled)
{
	s_cacheFloor = enabled;
	if (enabled && ++s_floorGeneration == 0)
	{
		memset(s_floorSamples, 0, sizeof(s_floorSamples));
		s_floorGeneration = 1;
	}
}

static VehAIWorldFloor VehAIWorld_FloorAt(Vec3 point)
{
	VehAIWorldSample *slot = NULL;
	if (s_cacheFloor)
	{
		const u32 hash = (u32)point.x * 0x9e3779b9u ^ (u32)point.y * 0x85ebca6bu ^ (u32)point.z * 0x27d4eb2du;
		slot = &s_floorSamples[(hash ^ (hash >> 16)) % len(s_floorSamples)];
		if (slot->generation == s_floorGeneration && slot->point.x == point.x && slot->point.y == point.y && slot->point.z == point.z)
		{
			return slot->floor;
		}
	}
	VehAIWorldFloor floor = {.terrainScale = 256};
	struct ScratchpadStruct probe;
	Vec3 top = point, bottom = point;
	top.y += AI_WORLD_FLOOR_ABOVE;
	bottom.y -= AI_WORLD_FLOOR_BELOW;
	if (VehAIWorld_Probe(top, bottom, QUADBLOCK_FLAG_GROUND, &probe))
	{
		floor.supports = probe.hit.plane.normal.y > 0;
		floor.height = probe.Union.QuadBlockColl.hitPos.y;
		if (probe.hit.ptrQuadblock)
		{
			const u8 terrain = probe.hit.ptrQuadblock->terrain_type;
			const int scale = terrain < len(data.MetaDataTerrain) ? data.MetaDataTerrain[terrain].speedMultiplier : 256;
			floor.terrainScale = scale > 0 ? scale : 256;
		}
	}
	if (slot)
	{
		*slot = (VehAIWorldSample){point, floor, s_floorGeneration};
	}
	return floor;
}

bool VehAIWorld_Supports(Vec3 point)
{
	return VehAIWorld_FloorAt(point).supports;
}

int VehAIWorld_TerrainScale(Vec3 point)
{
	return VehAIWorld_FloorAt(point).terrainScale;
}

bool VehAIWorld_CanCarryOffroad(const struct Driver *driver, float distance)
{
	if (VehAI_ForwardSpeed(driver) < driver->const_Speed_ClassStat * 11 / 10 || VehAI_ForwardSpeed(driver) <= 0 || driver->clockReceive > 0 || driver->instTntRecv ||
	    driver->drivingAI.reverseTicks || (driver->kartState != KS_NORMAL && driver->kartState != KS_DRIFTING))
	{
		return false;
	}
	// Budget the approach and rough section at observed speed, with time to
	// settle after the hop. Never credit an item or boost not yet earned.
	const float needed = distance * (256.0f * 32.0f) / VehAI_ForwardSpeed(driver) + 320;
	return driver->reserves >= fmaxf(640, needed);
}

bool VehAIWorld_ClearShot(Vec3 start, Vec3 end)
{
	if (!GAME_TRACKER->level1 || !GAME_TRACKER->level1->ptr_mesh_info)
	{
		return false;
	}
	struct ScratchpadStruct probe;
	start.y += AI_WORLD_WALL_HEIGHT;
	end.y += AI_WORLD_WALL_HEIGHT;
	return VehAIWorld_InBounds(start) && VehAIWorld_InBounds(end) &&
	       !VehAIWorld_Probe(start, end, QUADBLOCK_FLAG_GROUND | QUADBLOCK_FLAG_COLLISION_SURFACE, &probe);
}

static bool VehAIWorld_Corridor(Vec3 start, Vec3 end, bool jump, int margin)
{
	if (!GAME_TRACKER->level1 || !GAME_TRACKER->level1->ptr_mesh_info)
	{
		return false;
	}
	float dx = end.x - start.x, dz = end.z - start.z, length = sqrtf(dx * dx + dz * dz);
	if (length < 1)
	{
		return true;
	}
	float sideX = dz / length, sideZ = -dx / length;
	struct ScratchpadStruct probe;
	// Start from the actual kart centre and grow tyre clearance ahead.
	// A wheel already against a wall must not invalidate every escape.
	Vec3 origin = {start.x, start.y + AI_WORLD_WALL_HEIGHT, start.z};
	if (!jump)
	{
		const VehAIWorldFloor floor = VehAIWorld_FloorAt(start);
		if (!floor.supports)
		{
			return false;
		}
		// Predicted points use an approximate height. Trace walls from the
		// actual local floor, otherwise an uphill surface looks like a wall.
		origin.y = floor.height + AI_WORLD_WALL_HEIGHT;
	}
	// Both tyre edges need a floor at mid-approach and at the planned target.
	// Stay near its expected height: a lower road under a bridge is not safety.
	for (int side = -1; side <= 1; side += 2)
	{
		Vec3 previous = origin;
		for (int step = 1; step <= 2; step++)
		{
			// Extra planning margin grows ahead of the kart. Demanding it at
			// the current position would reject every route away from a wall.
			const int clearance = AI_WORLD_KART_RADIUS + (margin - AI_WORLD_KART_RADIUS) * step / 2;
			Vec3 point = {start.x + (end.x - start.x) * step / 2 + (int)(sideX * side * clearance), start.y + (end.y - start.y) * step / 2,
			              start.z + (end.z - start.z) * step / 2 + (int)(sideZ * side * clearance)};
			const VehAIWorldFloor floor = VehAIWorld_FloorAt(point);
			if (!floor.supports && (!jump || step == 2))
			{
				return false;
			}
			point.y = (jump ? point.y : floor.height) + AI_WORLD_WALL_HEIGHT;
			if (VehAIWorld_Probe(previous, point, QUADBLOCK_FLAG_GROUND | QUADBLOCK_FLAG_COLLISION_SURFACE, &probe))
			{
				return false;
			}
			previous = point;
		}
	}
	return true;
}

bool VehAIWorld_ClearCorridor(Vec3 start, Vec3 end)
{
	return VehAIWorld_Corridor(start, end, false, AI_WORLD_KART_RADIUS);
}

bool VehAIWorld_ClearSlideCorridor(Vec3 start, Vec3 end)
{
	// Countersteering/releasing a slide does not erase lateral velocity.
	return VehAIWorld_Corridor(start, end, false, AI_WORLD_KART_RADIUS * 2);
}

bool VehAIWorld_ClearJump(Vec3 start, Vec3 landing)
{
	// A short crest/gap may lack a middle floor, but both landing tyres and
	// the line through the air must still be clear.
	return VehAIWorld_Corridor(start, landing, true, AI_WORLD_KART_RADIUS);
}

bool VehAIWorld_CanMakeJump(const struct Driver *driver, Vec3 takeoff, Vec3 landing)
{
	const float distance = hypotf(landing.x - takeoff.x, landing.z - takeoff.z);
	const int speed = (int)fminf(VehAI_ForwardSpeed(driver), VEH_PHYS_FORCE_MAX_SPEED);
	const int gravity = Chaos_GravityForDriver(driver);
	if (distance < 1 || speed <= 0 || gravity <= 0 || !GAME_TRACKER->level1)
	{
		return false;
	}
	struct ScratchpadStruct gateProbe;
	Vec3 gateTop = takeoff, gateBottom = takeoff;
	gateTop.y += AI_WORLD_FLOOR_ABOVE;
	gateBottom.y -= AI_WORLD_FLOOR_BELOW;
	const bool gateSupported = VehAIWorld_Probe(gateTop, gateBottom, QUADBLOCK_FLAG_GROUND, &gateProbe);
	// Authored takeoff gates span a lip rather than an exact collision triangle.
	// Include the recent support behind a coyote-hop gate. The search is
	// bounded below the player's five-tick grace window, on every track.
	for (int sample = gateSupported ? -1 : -AI_WORLD_LAUNCH_SUPPORT_STEPS; sample <= 1; sample++)
	{
		const float step = speed / 256.0f;
		Vec3 launch = takeoff;
		launch.x += (int)((landing.x - takeoff.x) * step * sample / distance);
		launch.z += (int)((landing.z - takeoff.z) * step * sample / distance);
		struct ScratchpadStruct probe;
		Vec3 top = launch, bottom = launch;
		top.y += AI_WORLD_FLOOR_ABOVE;
		bottom.y -= AI_WORLD_FLOOR_BELOW;
		if (!VehAIWorld_Probe(top, bottom, QUADBLOCK_FLAG_GROUND, &probe) || probe.hit.plane.normal.y < 21)
		{
			continue;
		}
		const SVec3 normal = probe.hit.plane.normal;
		// speedApprox is speed along the support plane. Its uphill component
		// cannot also be counted as horizontal travel through the air.
		const float grade = (normal.x * (landing.x - takeoff.x) + normal.z * (landing.z - takeoff.z)) /
		                    (normal.y * distance);
		float horizontalSpeed = speed / sqrtf(1 + grade * grade);
		const int vx = (int)((landing.x - takeoff.x) * horizontalSpeed / distance);
		const int vz = (int)((landing.z - takeoff.z) * horizontalSpeed / distance);
		const int slope = CTR_MipsDiv(CTR_MipsAddLo(CTR_MipsMulLo(vx, normal.x), CTR_MipsMulLo(vz, normal.z)), normal.y);
		float impulse =
		    VehPhysJump_VerticalSpeed(slope, Chaos_JumpForceForDriver(driver, driver->const_JumpForce), GAME_TRACKER->level1->jumpVerticalSpeedCap);
		const int flightGravity = VehPhysJump_Gravity(gravity, probe.hit.ptrQuadblock ? probe.hit.ptrQuadblock->quadFlags : 0);
		// OnApplyForces caps the magnitude, not just forward speed. A fast
		// takeoff therefore cannot keep both uncapped horizontal and vertical
		// velocity. This query only predicts; it never writes driver physics.
		const float scale = fminf(1, VEH_PHYS_FORCE_MAX_SPEED / hypotf(horizontalSpeed, impulse));
		horizontalSpeed *= scale;
		impulse *= scale;
		// A gate just past a lip uses the player's short coyote-hop window.
		// The supporting triangle is behind it, but the kart carries its
		// uphill velocity to the gate rather than jumping a step backwards.
		const float advance = !gateSupported && sample < 0 ? -step * sample : 0;
		const float coastTicks = !gateSupported && sample < 0 ? -sample : 0;
		const float ticks = fmaxf(0, distance - step * sample - advance) * 256.0f / horizontalSpeed;
		const float height = probe.Union.QuadBlockColl.hitPos.y - grade * advance -
		                     flightGravity * coastTicks * (coastTicks + 1) / 512 +
		                     (impulse * ticks - flightGravity * ticks * (ticks + 1) * .5f) / 256;
		if (height >= landing.y + 24)
		{
			return true;
		}
	}
	return false;
}
