#include <common.h>
#include "RB_ChaosDemoCamera.h"
#include "RB_ChaosRuntime.h"

enum
{
	CHAOS_DEMO_MODE_CHASE = 0,
	CHAOS_DEMO_MODE_LOOK_AT = 4,

	// Retail lists hold 10 to 24 cameras, one per 7 to 9 checkpoints.
	CHAOS_DEMO_MIN_CHECKPOINTS = 8,
	CHAOS_DEMO_CHECKPOINTS_PER_SHOT = 8,
	CHAOS_DEMO_MIN_STRETCH = 4,
	CHAOS_DEMO_MIN_SHOTS = 10,
	CHAOS_DEMO_MAX_SHOTS = 24,

	CHAOS_DEMO_KART_HEIGHT = 40,
	CHAOS_DEMO_CLEARANCE = 200,
	CHAOS_DEMO_SHOT_SPACING = 800,
	CHAOS_DEMO_GROUND_DEPTH = 3000,
	CHAOS_DEMO_IDEAL_DISTANCE = 1800,
	CHAOS_DEMO_HIGH = 700,

	// Scores are in hundredths of a percent of the stretch that stays in view.
	CHAOS_DEMO_FULL_VIEW = 10000,
	CHAOS_DEMO_MIN_VIEW = 7500,
	CHAOS_DEMO_HIGH_PENALTY = 300,
	CHAOS_DEMO_NO_GROUND_PENALTY = 500,
	CHAOS_DEMO_DISTANCE_PENALTY_DIVISOR = 4,

	// Pending nodes COLL_SearchBSP_CallbackPARAM can hold before it reaches the search bounds at 0x108.
	CHAOS_DEMO_BSP_PENDING_MAX = (0x108 - 0x70) / sizeof(BspChildId),
};

CTR_STATIC_ASSERT(sizeof(struct ChaosDemoShot) == 4 * sizeof(s16));

struct ChaosSightLine
{
	Vec3 from;
	Vec3 to;
	const struct LevVertex *vertices;
	bool blocked;
};

// The BSP walk hands its callback only the collision scratchpad.
static struct ChaosSightLine s_sightLine;

struct ChaosDemoStretch
{
	u8 checkpoints[CHAOS_DEMO_CHECKPOINT_MAX];
	int count;
};

static s64 Chaos_Dot(const s64 a[3], const s64 b[3])
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static void Chaos_Cross(const s64 a[3], const s64 b[3], s64 out[3])
{
	out[0] = a[1] * b[2] - a[2] * b[1];
	out[1] = a[2] * b[0] - a[0] * b[2];
	out[2] = a[0] * b[1] - a[1] * b[0];
}

// Exact for 16-bit coordinates. Both faces count, so a view through the back of a wall is refused.
static bool Chaos_SightLineHitsTriangle(const struct ChaosSightLine *line, const SVec3 *a, const SVec3 *b, const SVec3 *c)
{
	const s64 along[3] = {line->to.x - line->from.x, line->to.y - line->from.y, line->to.z - line->from.z};
	const s64 edge1[3] = {b->x - a->x, b->y - a->y, b->z - a->z};
	const s64 edge2[3] = {c->x - a->x, c->y - a->y, c->z - a->z};
	const s64 offset[3] = {line->from.x - a->x, line->from.y - a->y, line->from.z - a->z};
	s64 p[3];
	s64 q[3];
	Chaos_Cross(along, edge2, p);
	Chaos_Cross(offset, edge1, q);
	const s64 determinant = Chaos_Dot(edge1, p);
	if (determinant == 0)
	{
		return false;
	}
	const int sign = determinant < 0 ? -1 : 1;
	const s64 u = Chaos_Dot(offset, p) * sign;
	const s64 v = Chaos_Dot(along, q) * sign;
	const s64 t = Chaos_Dot(edge2, q) * sign;
	return u >= 0 && v >= 0 && u + v <= determinant * sign && t > 0 && t < determinant * sign;
}

static bool Chaos_SightLineHitsQuadBlock(const struct ChaosSightLine *line, const struct QuadBlock *block)
{
	// High-detail triangles, as in COLL_FIXED_QUADBLK_TestTriangles, with the face that textures each.
	static const u8 triangles[][4] = {
		{0, 4, 5, 0}, {4, 6, 5, 0}, {6, 4, 1, 1}, {5, 6, 2, 2},
		{8, 6, 7, 3}, {7, 3, 8, 3}, {1, 7, 6, 1}, {2, 6, 8, 2},
	};
	const int numTriangles = block->index[2] == block->index[3] ? 4 : (int)len(triangles);
	for (int i = 0; i < numTriangles; i++)
	{
		const u8 *triangle = triangles[i];
		// Faces without a texture are not drawn.
		if (block->ptr_texture_mid[triangle[3]] != NULL &&
		    Chaos_SightLineHitsTriangle(line, &line->vertices[block->index[triangle[0]]].pos,
		                                &line->vertices[block->index[triangle[1]]].pos,
		                                &line->vertices[block->index[triangle[2]]].pos))
		{
			return true;
		}
	}
	return false;
}

static void Chaos_TestSightLineLeaf(struct BSP *leaf, struct ScratchpadStruct *sps)
{
	for (int i = 0; i < leaf->data.leaf.numQuads && !s_sightLine.blocked; i++)
	{
		const struct QuadBlock *block = &leaf->data.leaf.ptrQuadBlockArray[i];
		if (block->bbox.min.x <= sps->bbox.max.x && block->bbox.max.x >= sps->bbox.min.x &&
		    block->bbox.min.y <= sps->bbox.max.y && block->bbox.max.y >= sps->bbox.min.y &&
		    block->bbox.min.z <= sps->bbox.max.z && block->bbox.max.z >= sps->bbox.min.z)
		{
			s_sightLine.blocked = Chaos_SightLineHitsQuadBlock(&s_sightLine, block);
		}
	}
}

static s16 Chaos_ClampS16(int value)
{
	return (s16)(value < INT16_MIN ? INT16_MIN : value > INT16_MAX ? INT16_MAX : value);
}

static bool Chaos_IsSightBlocked(const struct mesh_info *mesh, Vec3 from, Vec3 to)
{
	struct ScratchpadStruct *sps = CTR_SCRATCHPAD_PTR(struct ScratchpadStruct, 0x108);
	sps->bbox.min.x = Chaos_ClampS16(from.x < to.x ? from.x : to.x);
	sps->bbox.min.y = Chaos_ClampS16(from.y < to.y ? from.y : to.y);
	sps->bbox.min.z = Chaos_ClampS16(from.z < to.z ? from.z : to.z);
	sps->bbox.max.x = Chaos_ClampS16(from.x < to.x ? to.x : from.x);
	sps->bbox.max.y = Chaos_ClampS16(from.y < to.y ? to.y : from.y);
	sps->bbox.max.z = Chaos_ClampS16(from.z < to.z ? to.z : from.z);
	s_sightLine = (struct ChaosSightLine){from, to, mesh->ptrVertexArray, false};
	COLL_SearchBSP_CallbackPARAM(mesh->bspRoot, &sps->bbox, Chaos_TestSightLineLeaf, sps);
	return s_sightLine.blocked;
}

static bool Chaos_IsQuadBlockUsable(const struct mesh_info *mesh, const struct QuadBlock *block)
{
	// The corner and midpoints that only a full quad uses come last.
	static const u8 order[] = {0, 1, 2, 4, 5, 6, 3, 7, 8};
	const int used = block->index[2] == block->index[3] ? 6 : (int)len(order);
	for (int i = 0; i < used; i++)
	{
		if (block->index[order[i]] >= mesh->numVertex)
		{
			return false;
		}
	}
	return true;
}

static bool Chaos_IsLeafUsable(const struct mesh_info *mesh, const struct BSP *leaf)
{
	const struct QuadBlock *blocks = leaf->data.leaf.ptrQuadBlockArray;
	const struct QuadBlock *end = &mesh->ptrQuadBlockArray[mesh->numQuadBlock];
	if (leaf->data.leaf.numQuads > 0 && (blocks < mesh->ptrQuadBlockArray || blocks >= end || leaf->data.leaf.numQuads > end - blocks))
	{
		return false;
	}
	for (int i = 0; i < leaf->data.leaf.numQuads; i++)
	{
		if (!Chaos_IsQuadBlockUsable(mesh, &blocks[i]))
		{
			return false;
		}
	}
	return true;
}

// Custom levels can hold anything. Walks all nodes once, in the order and with the stack of the collision search.
static bool Chaos_IsMeshUsable(const struct mesh_info *mesh)
{
	if (mesh == NULL || mesh->bspRoot == NULL || mesh->ptrVertexArray == NULL || mesh->ptrQuadBlockArray == NULL ||
	    mesh->numBspNodes <= 0 || mesh->numQuadBlock <= 0)
	{
		return false;
	}
	u16 pending[CHAOS_DEMO_BSP_PENDING_MAX];
	int count = 0;
	const struct BSP *node = mesh->bspRoot;
	// More steps than nodes means the tree loops.
	for (int steps = 0; steps < mesh->numBspNodes; steps++)
	{
		for (int i = 0; node != NULL && i < 2; i++)
		{
			const u16 child = (u16)node->data.branch.childID[i];
			if (child == BSP_CHILD_ID_NONE)
			{
				continue;
			}
			if (count == CHAOS_DEMO_BSP_PENDING_MAX || (child & BSP_CHILD_ID_INDEX_MASK) >= mesh->numBspNodes)
			{
				return false;
			}
			pending[count++] = child;
		}
		if (count == 0)
		{
			return true;
		}
		const u16 next = pending[--count];
		node = &mesh->bspRoot[next & BSP_CHILD_ID_INDEX_MASK];
		if ((next & BSP_CHILD_ID_LEAF_FLAG) != 0)
		{
			if (!Chaos_IsLeafUsable(mesh, node))
			{
				return false;
			}
			node = NULL;
		}
	}
	return false;
}

static bool Chaos_IsShotCramped(const struct mesh_info *mesh, Vec3 eye)
{
	static const s8 directions[][3] = {
		{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1},
		{1, 1, 1}, {1, 1, -1}, {1, -1, 1}, {1, -1, -1}, {-1, 1, 1}, {-1, 1, -1}, {-1, -1, 1}, {-1, -1, -1},
	};
	for (int i = 0; i < (int)len(directions); i++)
	{
		const Vec3 end = {eye.x + directions[i][0] * CHAOS_DEMO_CLEARANCE, eye.y + directions[i][1] * CHAOS_DEMO_CLEARANCE,
		                  eye.z + directions[i][2] * CHAOS_DEMO_CLEARANCE};
		if (Chaos_IsSightBlocked(mesh, eye, end))
		{
			return true;
		}
	}
	return false;
}

// Share of the checkpoints a shot can see, or zero as soon as it cannot see enough of them.
static int Chaos_ScoreView(const struct Level *level, Vec3 eye, const struct ChaosDemoStretch *stretch, int next)
{
	const int total = stretch->count + (next < level->cnt_restart_points);
	const int allowedMisses = total * (CHAOS_DEMO_FULL_VIEW - CHAOS_DEMO_MIN_VIEW) / CHAOS_DEMO_FULL_VIEW;
	int misses = 0;
	for (int i = 0; i < total; i++)
	{
		const SVec3 *kart = &level->ptr_restart_points[i < stretch->count ? stretch->checkpoints[i] : next].pos;
		const Vec3 target = {kart->x, kart->y + CHAOS_DEMO_KART_HEIGHT, kart->z};
		if (Chaos_IsSightBlocked(level->ptr_mesh_info, eye, target) && ++misses > allowedMisses)
		{
			return 0;
		}
	}
	return (total - misses) * CHAOS_DEMO_FULL_VIEW / total;
}

static bool Chaos_IsNearPreviousShot(const struct ChaosDemoShots *shots, Vec3 eye)
{
	if (shots->shots[shots->count - 1].mode != CHAOS_DEMO_MODE_LOOK_AT)
	{
		return false;
	}
	const SVec3 *previous = &shots->shots[shots->count - 1].pos;
	const s64 offset[3] = {eye.x - previous->x, eye.y - previous->y, eye.z - previous->z};
	return Chaos_Dot(offset, offset) < CHAOS_DEMO_SHOT_SPACING * CHAOS_DEMO_SHOT_SPACING;
}

// Best of a grid of spots on both sides of the stretch; false when none shows enough of it.
static bool Chaos_FindShotPosition(const struct Level *level, const struct ChaosDemoShots *shots,
                                   const struct ChaosDemoStretch *stretch, SVec3 *position)
{
	static const s16 distances[] = {1800, 1200, 2400, 900, 600};
	static const s16 heights[] = {250, 400, 700, 1000, 1500};
	static const s16 percentsAlong[] = {60, 100, 20};
	const struct CheckpointNode *nodes = level->ptr_restart_points;
	const struct CheckpointNode *first = &nodes[stretch->checkpoints[0]];
	const struct CheckpointNode *last = &nodes[stretch->checkpoints[stretch->count - 1]];
	const int next = last->nextIndex_forward;
	if (stretch->count == 1 && next < level->cnt_restart_points)
	{
		last = &nodes[next];
	}
	const int alongX = last->pos.x - first->pos.x;
	const int alongZ = last->pos.z - first->pos.z;
	if (alongX == 0 && alongZ == 0)
	{
		return false;
	}
	const int yaw = ratan2(alongX, alongZ);
	const int sideX = MATH_Cos(yaw);
	const int sideZ = -MATH_Sin(yaw);
	int top = first->pos.y;
	for (int i = 1; i < stretch->count; i++)
	{
		const int y = nodes[stretch->checkpoints[i]].pos.y;
		top = y > top ? y : top;
	}
	int best = 0;
	for (int side = -1; side <= 1; side += 2)
	{
		for (int spot = 0; spot < (int)(len(distances) * len(heights) * len(percentsAlong)); spot++)
		{
			const int distance = distances[spot / (len(heights) * len(percentsAlong))];
			const int height = heights[spot / len(percentsAlong) % len(heights)];
			const int percent = percentsAlong[spot % len(percentsAlong)];
			const Vec3 eye = {
				first->pos.x + alongX * percent / 100 + ((sideX * side * distance) >> 12),
				top + height,
				first->pos.z + alongZ * percent / 100 + ((sideZ * side * distance) >> 12),
			};
			const int penalty = abs(distance - CHAOS_DEMO_IDEAL_DISTANCE) / CHAOS_DEMO_DISTANCE_PENALTY_DIVISOR +
			                    (height > CHAOS_DEMO_HIGH ? CHAOS_DEMO_HIGH_PENALTY : 0);
			if (CHAOS_DEMO_FULL_VIEW - penalty <= best || eye.x != (s16)eye.x || eye.y != (s16)eye.y || eye.z != (s16)eye.z ||
			    Chaos_IsNearPreviousShot(shots, eye))
			{
				continue;
			}
			int score = Chaos_ScoreView(level, eye, stretch, next) - penalty;
			if (score <= best || Chaos_IsShotCramped(level->ptr_mesh_info, eye))
			{
				continue;
			}
			const Vec3 ground = {eye.x, eye.y - CHAOS_DEMO_GROUND_DEPTH, eye.z};
			score -= Chaos_IsSightBlocked(level->ptr_mesh_info, eye, ground) ? 0 : CHAOS_DEMO_NO_GROUND_PENALTY;
			if (score > best)
			{
				best = score;
				*position = (SVec3){(s16)eye.x, (s16)eye.y, (s16)eye.z};
			}
		}
	}
	return best > 0;
}

// Halves a stretch no single spot can cover; what remains uncovered keeps the normal camera.
static void Chaos_PlaceShots(const struct Level *level, struct ChaosDemoShots *shots, const struct ChaosDemoStretch *stretch)
{
	if (shots->count == CHAOS_DEMO_SHOT_MAX)
	{
		return;
	}
	struct ChaosDemoShot shot = {.mode = CHAOS_DEMO_MODE_LOOK_AT};
	if (!Chaos_FindShotPosition(level, shots, stretch, &shot.pos))
	{
		if (stretch->count < CHAOS_DEMO_MIN_STRETCH)
		{
			return;
		}
		struct ChaosDemoStretch half = {.count = stretch->count / 2};
		memcpy(half.checkpoints, stretch->checkpoints, half.count);
		Chaos_PlaceShots(level, shots, &half);
		half.count = stretch->count - stretch->count / 2;
		memcpy(half.checkpoints, &stretch->checkpoints[stretch->count / 2], half.count);
		Chaos_PlaceShots(level, shots, &half);
		return;
	}
	for (int i = 0; i < stretch->count; i++)
	{
		shots->shotAtCheckpoint[stretch->checkpoints[i]] = (u8)shots->count;
	}
	shots->shots[shots->count++] = shot;
}

static void Chaos_PlaceShotsFrom(const struct Level *level, struct ChaosDemoShots *shots, bool *visited, int checkpoint, int stretchLength)
{
	while (checkpoint < level->cnt_restart_points && !visited[checkpoint])
	{
		struct ChaosDemoStretch stretch = {.count = 0};
		while (stretch.count < stretchLength && checkpoint < level->cnt_restart_points && !visited[checkpoint])
		{
			visited[checkpoint] = true;
			stretch.checkpoints[stretch.count++] = (u8)checkpoint;
			checkpoint = level->ptr_restart_points[checkpoint].nextIndex_forward;
		}
		Chaos_PlaceShots(level, shots, &stretch);
	}
}

static void Chaos_GenerateDemoShots(const struct Level *level, struct ChaosDemoShots *shots)
{
	const int count = level->cnt_restart_points;
	if (level->ptr_restart_points == NULL || count < CHAOS_DEMO_MIN_CHECKPOINTS || count > CHAOS_DEMO_CHECKPOINT_MAX ||
	    !Chaos_IsMeshUsable(level->ptr_mesh_info))
	{
		return;
	}
	bool visited[CHAOS_DEMO_CHECKPOINT_MAX] = {false};
	bool entered[CHAOS_DEMO_CHECKPOINT_MAX] = {false};
	int lap = 0;
	for (int i = 0; i < count && !visited[i]; i = level->ptr_restart_points[i].nextIndex_forward)
	{
		visited[i] = true;
		lap++;
	}
	memset(visited, 0, sizeof(visited));
	for (int i = 0; i < count; i++)
	{
		const int next = level->ptr_restart_points[i].nextIndex_forward;
		if (next < count)
		{
			entered[next] = true;
		}
	}
	int wanted = lap / CHAOS_DEMO_CHECKPOINTS_PER_SHOT;
	wanted = wanted < CHAOS_DEMO_MIN_SHOTS ? CHAOS_DEMO_MIN_SHOTS : wanted > CHAOS_DEMO_MAX_SHOTS ? CHAOS_DEMO_MAX_SHOTS : wanted;
	const int spacing = (lap + wanted / 2) / wanted;
	const int stretchLength = spacing > CHAOS_DEMO_MIN_STRETCH ? spacing : CHAOS_DEMO_MIN_STRETCH;
	// The lap first, then each side route from its entrance, then anything left.
	Chaos_PlaceShotsFrom(level, shots, visited, 0, stretchLength);
	for (int i = 0; i < count; i++)
	{
		if (!entered[i])
		{
			Chaos_PlaceShotsFrom(level, shots, visited, i, stretchLength);
		}
	}
	for (int i = 0; i < count; i++)
	{
		Chaos_PlaceShotsFrom(level, shots, visited, i, stretchLength);
	}
}

// LOAD_CheckEndCameras has already refused broken lists; one with only chase cameras has nothing to show.
static bool Chaos_HasLevelCameras(const struct Level *level)
{
	const s16 *cameras = CAM_EndOfRace_Cameras(level);
	if (cameras == NULL || level->ptr_restart_points == NULL)
	{
		return false;
	}
	const s16 *camera = &cameras[1];
	for (int i = 0; i < cameras[0]; i++)
	{
		if (camera[1] != CHAOS_DEMO_MODE_CHASE)
		{
			return true;
		}
		camera += 2;
	}
	return false;
}

void Chaos_PrepareDemoCamera(const struct Level *level)
{
	struct ChaosRuntime *runtime = &sdata->chaosRuntime;
	runtime->demoUsesLevelCameras = level != NULL && Chaos_HasLevelCameras(level);
	if (runtime->demoUsesLevelCameras)
	{
		memset(runtime->demoCameraOffsets, 0, sizeof(runtime->demoCameraOffsets));
		return;
	}
	// Every checkpoint starts on the shared chase shot.
	runtime->demoShots = (struct ChaosDemoShots){.shots[CHAOS_DEMO_SHOT_CHASE].mode = CHAOS_DEMO_MODE_CHASE, .count = 1};
	if (level != NULL && !(level->configFlags & TRACK_NO_GENERATED_CAMERAS))
	{
		Chaos_GenerateDemoShots(level, &runtime->demoShots);
	}
}

bool Chaos_HasDemoShots(void)
{
	const struct ChaosRuntime *runtime = &sdata->chaosRuntime;
	return runtime->demoUsesLevelCameras || runtime->demoShots.count > 1;
}

static bool Chaos_WantsDemoCamera(const struct CameraDC *camera)
{
	const struct Driver *driver = camera->driverToFollow;
	return sdata->chaosRuntime.raceInitialized && driver != NULL && (driver->actionsFlagSet & ACTION_BOT) == 0 &&
	       Chaos_HasEffectForDriver(CHAOS_EFFECT_DEMO_CAMERA, driver);
}

void Chaos_EndDemoCamera(struct CameraDC *camera)
{
	bool *active = &sdata->chaosRuntime.demoCameraActive[camera->cameraID];
	if (!*active)
	{
		return;
	}
	*active = false;
	sdata->chaosRuntime.cameraBlendPending[camera->cameraID] = false;
	sdata->chaosRuntime.restart[camera->cameraID].cameraBlendPending = false;
	camera->flags &= ~(CAMERA_FLAG_ARCADE_END_OF_RACE_REQUESTED | CAMERA_FLAG_ARCADE_END_OF_RACE_ACTIVE |
	                   CAMERA_FLAG_TRACK_PATH_FACE_DRIVER);
	camera->flags |= CAMERA_FLAG_DIRECTION_CHANGED | CAMERA_FLAG_RESET_RAIN_POS;
	camera->cameraMode = CHAOS_DEMO_MODE_CHASE;
	camera->currEOR = NULL;
	memset(&camera->BlastedLerp, 0, sizeof(camera->BlastedLerp));
	camera->heightSmoothing = (struct CameraHeightSmoothing){0};
}

static bool Chaos_HoldsDemoShot(const struct CameraDC *camera)
{
	const struct Driver *driver = camera->driverToFollow;
	return driver != NULL && driver->kartState == KS_MASK_GRABBED && camera->cameraMode != CHAOS_DEMO_MODE_CHASE;
}

void Chaos_UpdateDemoCamera(struct CameraDC *camera)
{
	if (!Chaos_WantsDemoCamera(camera))
	{
		// The chase camera cannot leave the shot's position during a mask grab.
		if (!Chaos_HoldsDemoShot(camera))
		{
			Chaos_EndDemoCamera(camera);
		}
		return;
	}
	bool *active = &sdata->chaosRuntime.demoCameraActive[camera->cameraID];
	if (!*active)
	{
		*active = true;
		camera->flags |= CAMERA_FLAG_ARCADE_END_OF_RACE_REQUESTED;
		camera->currEOR = NULL;
	}
}

static s16 *Chaos_FindShot(const struct CameraDC *camera)
{
	struct ChaosRuntime *runtime = &sdata->chaosRuntime;
	const struct Level *level = GAME_TRACKER->level1;
	int checkpoint = camera->driverToFollow->checkpoint.currentIndex;
	if (!runtime->demoUsesLevelCameras)
	{
		const int index = checkpoint < CHAOS_DEMO_CHECKPOINT_MAX ? runtime->demoShots.shotAtCheckpoint[checkpoint] : CHAOS_DEMO_SHOT_CHASE;
		return &runtime->demoShots.shots[index].mode;
	}
	// The effect can start between two cameras, so look back for the one this stretch belongs to.
	s16 *cameras = CAM_EndOfRace_Cameras(level);
	s32 *offset = &runtime->demoCameraOffsets[checkpoint];
	if (*offset == 0)
	{
		*offset = -1;
		for (int i = 0; i < level->cnt_restart_points && checkpoint < level->cnt_restart_points; i++)
		{
			s16 *shot = CAM_EndOfRace_FindCamera(level, cameras, checkpoint);
			if (shot != NULL)
			{
				*offset = shot - cameras;
				break;
			}
			checkpoint = level->ptr_restart_points[checkpoint].nextIndex_backward;
			if (runtime->demoCameraOffsets[checkpoint] != 0)
			{
				*offset = runtime->demoCameraOffsets[checkpoint];
				break;
			}
		}
	}
	return *offset < 0 ? NULL : cameras + *offset;
}

bool Chaos_FindDemoCamera(const struct CameraDC *camera, s16 **shot)
{
	if (!sdata->chaosRuntime.demoCameraActive[camera->cameraID])
	{
		return false;
	}
	*shot = Chaos_HoldsDemoShot(camera) ? NULL : Chaos_FindShot(camera);
	// The chase camera would start inside the kart and stay there until the grab ends.
	if (*shot != NULL && **shot == CHAOS_DEMO_MODE_CHASE && camera->driverToFollow->kartState == KS_MASK_GRABBED)
	{
		*shot = NULL;
	}
	return true;
}

bool Chaos_ShowsPlacedShot(const struct CameraDC *camera)
{
	return sdata->chaosRuntime.demoCameraActive[camera->cameraID] && !sdata->chaosRuntime.demoUsesLevelCameras &&
	       camera->cameraMode == CHAOS_DEMO_MODE_LOOK_AT;
}
