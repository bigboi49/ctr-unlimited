#include <shared/ctr_test.h>
#include <game/CollPlayerSearch.c>

static struct GameTracker tracker;
struct sData sdata_static;
static u8 scratchpad[CTR_SCRATCHPAD_SIZE];
u8 *gCTRNativeScratchpadBase = scratchpad;

enum { COPY_COUNT = 20 };
static struct BSP boxes[COPY_COUNT];
static struct Instance crate;
static struct InstDef definition;
static struct QuadBlock ground;
static struct Driver driver;
static int boxCount, response, callbacks, impacts;
static s32 fraction, contactX;
static bool withGround, relocate;
static u32 surface;

static int Touch(struct Instance *inst, struct Thread *thread, struct ScratchpadStruct *sps)
{
	(void)inst;
	(void)thread;
	(void)sps;
	callbacks++;
	contactX = driver.posCurr.x;
	if (relocate)
	{
		driver.posCurr.z = 0;
		driver.velocity = (Vec3){0};
	}
	return response;
}

struct MetaDataMODEL *COLL_LevModelMeta(u32 id)
{
	(void)id;
	static struct MetaDataMODEL meta = {.LInC = Touch};
	return &meta;
}

// Supply deterministic contacts while the game runs the entire player movement loop.
void COLL_SearchBSP_CallbackPARAM(struct BSP *root, struct BoundingBox *bbox, CollBspLeafCallback callback, struct ScratchpadStruct *sps)
{
	(void)root;
	(void)bbox;
	(void)callback;
	if (withGround)
	{
		sps->boolDidTouchQuadblock = 1;
		sps->hit.ptrQuadblock = &ground;
		sps->hitFraction = COLL_FRACTION_ONE / 2;
	}
	for (int i = 0; i < boxCount; i++)
	{
		if (!Coll_AlreadyHit(sps, &boxes[i]))
		{
			sps->boolDidTouchHitbox = 1;
			sps->bspHitbox = &boxes[i];
			sps->hitFraction = fraction;
			return;
		}
	}
}

void COLL_MOVED_BSPLEAF_TestQuadblocks(struct BSP *node, struct ScratchpadStruct *sps)
{
	(void)node;
	(void)sps;
}

void COLL_MOVED_FindScrub(struct QuadBlock *quad, s32 triangle, struct ScratchpadStruct *sps)
{
	(void)quad;
	(void)triangle;
	(void)sps;
}

struct Scrub *VehAfterColl_GetSurface(u32 id)
{
	surface = id;
	return NULL;
}

u32 COLL_MOVED_ScrubImpact(struct Driver *d, struct Thread *t, struct ScratchpadStruct *sps, struct Scrub *scrub, Vec3 *velocity)
{
	(void)d;
	(void)t;
	(void)sps;
	(void)scrub;
	(void)velocity;
	impacts++;
	return 2;
}

int VehPhysForce_ScaleValue(const struct Driver *d, int value)
{
	(void)d;
	return value;
}

s16 Chaos_PlayerSweepRadius(const struct Driver *d, s16 radius)
{
	(void)d;
	return radius;
}

u32 Chaos_PlayerSearchFlags(const struct Driver *d, u32 flags)
{
	(void)d;
	return flags;
}

static void RunStep(void)
{
	driver = (struct Driver){0};
	driver.velocity = (Vec3){.x = 25600, .y = 5120, .z = -12800};
	callbacks = impacts = 0;
	surface = UINT32_MAX;
	COLL_MOVED_PlayerSearch(NULL, &driver);
}

int main(void)
{
	static struct mesh_info mesh;
	static struct Level level;
	sdata->gGT = &tracker;
	tracker.level1 = &level;
	level.ptr_mesh_info = &mesh;
	mesh.bspRoot = boxes;
	tracker.elapsedTimeMS = 32;
	crate.flags = DRAW_COLLISION_MASK;
	definition.ptrInstance = &crate;
	boxes[0].flag = (BSP_HITBOX_CLASS_TOUCH << 8) | BSP_HITBOX_COLLIDABLE;
	boxes[0].data.hitbox.instDef = &definition;
	RunStep();
	const Vec3 baseline = driver.posCurr;
	CTR_TEST_CHECK_EQ(baseline.x, 25600, "unobstructed movement");

	CTR_TEST_SECTION("Pickup contact preserves the complete movement step");
	boxCount = 1;
	for (response = 0; response <= 1; response++)
	{
		for (fraction = 0; fraction <= COLL_FRACTION_ONE; fraction += COLL_FRACTION_ONE / 4)
		{
			RunStep();
			CTR_TEST_CHECK_EQ(callbacks, 1, "active or spent pickup processed once");
			CTR_TEST_CHECK_EQ(contactX, baseline.x * fraction / COLL_FRACTION_ONE, "callback sees contact position");
			CTR_TEST_CHECK_EQ(driver.posCurr.x, baseline.x, "no extra forward movement");
			CTR_TEST_CHECK_EQ(driver.posCurr.y, baseline.y, "jump height unchanged");
			CTR_TEST_CHECK_EQ(driver.posCurr.z, baseline.z, "negative movement unchanged");
			CTR_TEST_CHECK_EQ(impacts, 0, "pickup has no solid response");
		}
	}

	CTR_TEST_SECTION("Custom track copies and distinct pickups");
	response = 1;
	fraction = COLL_FRACTION_ONE / 4;
	boxCount = COPY_COUNT;
	for (int i = 1; i < boxCount; i++)
	{
		boxes[i] = boxes[0];
	}
	RunStep();
	CTR_TEST_CHECK_EQ(callbacks, 1, "duplicate BSP leaves share a single pickup");
	CTR_TEST_CHECK_EQ(driver.posCurr.x, baseline.x, "duplicate does not change travel");
	boxes[1].data.hitbox.center.x++;
	RunStep();
	CTR_TEST_CHECK_EQ(callbacks, 2, "distinct hitboxes both processed");
	CTR_TEST_CHECK_EQ(driver.posCurr.x, baseline.x, "multiple pickups do not accumulate travel");

	CTR_TEST_SECTION("Surface and solid contacts");
	boxCount = 1;
	relocate = true;
	RunStep();
	CTR_TEST_CHECK_EQ(driver.posCurr.x, baseline.x / 4, "pickup relocation preserves the new origin");
	CTR_TEST_CHECK_EQ(driver.posCurr.z, 0, "pickup relocation is not undone");
	relocate = false;
	ground.quadFlags = QUADBLOCK_FLAG_GROUND;
	withGround = true;
	RunStep();
	CTR_TEST_CHECK_EQ(impacts, 1, "ground still receives impact after pickup");
	CTR_TEST_CHECK_EQ(driver.posCurr.x, baseline.x / 2, "ground contact remains at original distance");
	CTR_TEST_CHECK(driver.currBlockTouching == &ground, "ground state preserved");
	withGround = false;
	response = COLL_HITBOX_FORCE_SOLID;
	RunStep();
	CTR_TEST_CHECK_EQ(impacts, 1, "hard crate blocks the kart");
	CTR_TEST_CHECK_EQ(surface, COLL_SCRUB_SOLID, "hard crate selects solid surface");
	CTR_TEST_CHECK_EQ(driver.posCurr.x, baseline.x / 4, "hard crate retains impact position");
	boxes[0].flag = BSP_HITBOX_COLLIDABLE;
	response = 1;
	RunStep();
	CTR_TEST_CHECK_EQ(impacts, 1, "ordinary solid hitbox still blocks");
	CTR_TEST_CHECK_EQ(driver.posCurr.x, baseline.x / 4, "solid retains impact position");
	response = COLL_HITBOX_HANDLED;
	RunStep();
	CTR_TEST_CHECK_EQ(callbacks, 1, "special callback runs once");
	CTR_TEST_CHECK_EQ(impacts, 0, "handled obstacle bypasses solid response");
	CTR_TEST_CHECK_EQ(driver.posCurr.x, baseline.x + baseline.x / 4, "handled obstacle keeps its original movement");
	return CtrTest_Summary();
}
