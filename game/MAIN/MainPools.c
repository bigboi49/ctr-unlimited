#include <common.h>
#include <game/twin-turbo/TwinTurbo.h>
#include <game/ParticleBudget.h>
#include <race_field.h>
#include <platform/custom-tracks/native_track_library.h>
#include <platform/custom-tracks/native_track_capacity.h>
#include <render_bucket_queue.h>

enum
{
	MAIN_INIT_POOL_COUNT = 8,
	MAIN_EXTRA_RACER_INSTANCES = 7,
	MAIN_EXTRA_RACER_THREADS = 5,
	MAIN_EXTRA_RACER_SMALL_STACKS = 4,
	MAIN_EXTRA_RACER_MEDIUM_STACKS = 3,
};

struct MainInitPoolSpec
{
	struct JitPool *pool;
	int count;
	int itemSize;
	char *name;
};

// Flame jets and fireballs deal damage even when their particles cannot be
// allocated. Each active emitter produces one sprite per tick, including the
// tick before the previous generation expires at -1 in Particle_UpdateList.
static int MainInit_HazardParticleSlots(const struct GameTracker *game)
{
	const struct Level *level = game->level1;
	// Cutscenes and hubs create their pools before loading the new level.
	if ((game->gameMode1 & (MAIN_MENU | GAME_CUTSCENE | ADVENTURE_ARENA)) != 0 ||
	    (game->gameMode2 & CREDITS) != 0 || level == NULL || level->ptrInstDefs == NULL)
	{
		return 0;
	}

	int slots = 0;
	for (u32 i = 0; i < level->numInstances; i++)
	{
		const struct InstDef *actor = &level->ptrInstDefs[i];
		const int id = actor->model != NULL ? actor->model->id : actor->modelID;
		if (id == FLAME_JET)
		{
			slots += PARTICLE_FLAME_LIFE + 1;
			if (game->numPlyrCurrGame == 1)
			{
				slots += PARTICLE_HEAT_LIFE + 1;
			}
		}
		else if (id == DYNAMIC_FIREBALL)
		{
			slots += PARTICLE_FIREBALL_LIFE + 1;
		}
	}
	return slots;
}

static void MainInit_GetPoolSpecs(struct GameTracker *gGT, struct MainInitPoolSpec *specs)
{
	u32 gameMode = gGT->gameMode1;
	int poolScale = 0x800;
	int renderBucketSize = 0x800;
	if ((gameMode & ADVENTURE_ARENA) == 0)
	{
		poolScale = (gameMode & MAIN_MENU) != 0 ? 0x400 : 0x1000;
		renderBucketSize = poolScale;
		if ((gameMode & MAIN_MENU) != 0 && gGT->levelID == ADVENTURE_GARAGE)
		{
			renderBucketSize = 0x800;
		}
	}

	const int extraRacers = RaceField_ExtraPoolSlots(sdata->loadedRaceFieldSize);
	// Each crew can buy five mines or three grenades at a time.
    // Reserve the throw, blast and trap slots independently of normal items.
    const int crews = g_twin.crew && (gameMode & ARCADE_MODE) && !(gameMode & MAIN_MENU)
                        ? sdata->loadedRaceFieldSize : 0;
    const int crewObjects = 9 * crews;
	const int extraRankDigits = sdata->loadedRaceFieldSize >= 10 ? gGT->numPlyrCurrGame : 0;
	// Kart, wake, two turbo flames and three projectiles. Player-physics AI
	// needs the same effect/weapon capacity as the original field.
	int instanceCount = (renderBucketSize >> 5) + MAIN_EXTRA_RACER_INSTANCES * extraRacers + extraRankDigits + crewObjects;
	if (gGT->level1 != NULL && NativeTrackRegistry_Get(NativeTrackLibrary_Current(), gGT->levelID) != NULL)
	{
		u32 count = gGT->level1->numInstances;
		instanceCount += (int)(count < NATIVE_TRACK_MAX_INSTANCES ? count : NATIVE_TRACK_MAX_INSTANCES);
	}
	int numDriver = (gameMode & MAIN_MENU) != 0 ? 4 : poolScale >> 9;
	const int numParticle = (gameMode & (MAIN_MENU | ADVENTURE_ARENA)) != 0 ? poolScale >> 5 : PARTICLE_RACE_CAPACITY;
	const int hazardSlots = MainInit_HazardParticleSlots(gGT);
	const struct MainInitPoolSpec layout[MAIN_INIT_POOL_COUNT] = {
		{&gGT->JitPools.thread, ((renderBucketSize * 3) >> 7) + MAIN_EXTRA_RACER_THREADS * extraRacers + extraRankDigits + crewObjects, sizeof(struct Thread), rdata.s_ThreadPool},
		{&gGT->JitPools.instance, instanceCount, sizeof(struct Instance) + sizeof(struct InstDrawPerPlayer) * Twin_Views(gGT), rdata.s_InstancePool},
		{&gGT->JitPools.smallStack, ((poolScale * 0x19) >> 10) + MAIN_EXTRA_RACER_SMALL_STACKS * extraRacers + extraRankDigits + 3 * crews, THREAD_SMALL_STACK_SIZE, rdata.s_SmallStackPool},
		{&gGT->JitPools.mediumStack, (poolScale >> 7) + MAIN_EXTRA_RACER_MEDIUM_STACKS * extraRacers + 6 * crews, THREAD_MEDIUM_STACK_SIZE, rdata.s_MediumStackPool},
		{&gGT->JitPools.largeStack, numDriver + extraRacers, THREAD_LARGE_STACK_SIZE, rdata.s_LargeStackPool},
		{&gGT->JitPools.particle, numParticle + hazardSlots, sizeof(struct Particle), rdata.s_ParticlePool},
		{&gGT->JitPools.oscillator, numParticle, 0x18, rdata.s_OscillatorPool},
		{&gGT->JitPools.rain, (poolScale >> 9) + extraRacers, sizeof(struct RainLocal), rdata.s_RainPool},
	};
	memcpy(specs, layout, sizeof(layout));
}

static int MainInit_GetRenderQueueBytes(struct GameTracker *gGT, int instanceCount)
{
	if (!g_twin.crew && NativeTrackRegistry_Get(NativeTrackLibrary_Current(), gGT->levelID) == NULL)
	{
		return 0;
	}
	// Bound both the visible level list and the live instance list for every
	// viewport, plus their terminator. The resident scratch is too small for
	// large imported levels. Keep this allocation in the pool bookmark lifetime.
	return (2 * instanceCount * Twin_Views(gGT) + 1) * sizeof(struct RenderBucketEntry);
}

// Called after level assets are loaded, before pools and viewport lists are created.
int MainInit_GetPlayerModelMemoryReserve(struct GameTracker *gGT)
{
	struct MainInitPoolSpec specs[MAIN_INIT_POOL_COUNT];
	MainInit_GetPoolSpecs(gGT, specs);
	int bytes = 0;
	for (int i = 0; i < MAIN_INIT_POOL_COUNT; i++)
	{
		bytes += MEMPACK_ALIGN_SIZE(specs[i].count * specs[i].itemSize);
		if (specs[i].pool == &gGT->JitPools.thread || specs[i].pool == &gGT->JitPools.particle)
		{
			// Chaos attribution allocates one owner byte for each of these slots.
			bytes += MEMPACK_ALIGN_SIZE(specs[i].count);
		}
	}
	bytes += MEMPACK_ALIGN_SIZE(MainInit_GetRenderQueueBytes(gGT, specs[1].count));
	int numPlayers = Twin_Views(gGT);
	bytes += numPlayers * MEMPACK_ALIGN_SIZE(MainDB_GetClipSize(gGT->levelID, numPlayers) << 2);
	if (gGT->level1 != NULL && gGT->level1->ptr_mesh_info != NULL &&
	    gGT->level1->visMem != NULL)
	{
		struct Level *level = gGT->level1;
		struct mesh_info *mesh = level->ptr_mesh_info;
		if (mesh->bspRoot != NULL && ((gGT->gameMode1 & ADVENTURE_ARENA) == 0 || numPlayers > 2))
		{
			bytes += numPlayers * MEMPACK_ALIGN_SIZE(mesh->numBspNodes * sizeof(struct VisMemBspListNode));
		}
		if (sdata->highDetailSplitScreenLevel && numPlayers >= 2)
		{
			bytes += numPlayers * (MEMPACK_ALIGN_SIZE(((mesh->numBspNodes + 0x1f) >> 5) << 2) +
			                      MEMPACK_ALIGN_SIZE(((mesh->numQuadBlock + 0x1f) >> 5) << 2) +
			                      MEMPACK_ALIGN_SIZE(((level->numWaterVertices + 0x1f) >> 5) << 2) +
			                      MEMPACK_ALIGN_SIZE(((level->numSCVert + 0x1f) >> 5) << 2));
		}
	}
	return bytes;
}

void MainInit_JitPoolsReset(struct GameTracker *gGT)
{
	JitPool_Clear(&gGT->JitPools.thread);
	JitPool_Clear(&gGT->JitPools.instance);
	JitPool_Clear(&gGT->JitPools.smallStack);
	JitPool_Clear(&gGT->JitPools.mediumStack);
	JitPool_Clear(&gGT->JitPools.largeStack);
	JitPool_Clear(&gGT->JitPools.particle);
	JitPool_Clear(&gGT->JitPools.oscillator);
	JitPool_Clear(&gGT->JitPools.rain);
}

void MainInit_JitPoolsNew(struct GameTracker *gGT)
{
	struct MainInitPoolSpec specs[MAIN_INIT_POOL_COUNT];
	MainInit_GetPoolSpecs(gGT, specs);
	MEMPACK_PushState();
	for (int i = 0; i < MAIN_INIT_POOL_COUNT; i++)
	{
		JitPool_Init(specs[i].pool, specs[i].count, specs[i].itemSize, specs[i].name);
		if (specs[i].pool == &gGT->JitPools.thread)
		{
			Chaos_InitThreadOwners();
		}
		if (specs[i].pool == &gGT->JitPools.particle)
		{
			Chaos_InitParticleOwners();
		}
	}

	int queueBytes = MainInit_GetRenderQueueBytes(gGT, specs[1].count);
	gGT->ptrRenderBucketInstance = queueBytes != 0 ? MEMPACK_AllocMem(queueBytes, "custom track render queue") :
	    (void *)((u32)&rdata.s_STATIC_GNORMALZ[0] + 148);
	for (int i = 0; i < 3; i++)
	{
		struct JitPool *pool = (struct JitPool *)((char *)&gGT->JitPools.smallStack + sizeof(struct JitPool) * i);
		int *pointer = (int *)pool->free.first;
		while (pointer != NULL)
		{
			*(int **)(pointer + 2) = pointer + 2;
			pointer = (int *)*pointer;
		}
	}
	for (int i = 0; i < Twin_Views(gGT); i++)
	{
		data.PtrClipBuffer[i] = MEMPACK_AllocMem(MainDB_GetClipSize(gGT->levelID, Twin_Views(gGT)) << 2, NULL);
	}
}
