#include <shared/ctr_test.h>
#include <common.h>

struct sData sdata_static;
static struct GameTracker tracker;
static struct Driver driver;
static int loaded;
static int swaps;

void LOAD_Hub_ReadFile(struct BigHeader *bigfile, int level, int pack)
{
	(void)bigfile;
	CTR_TEST_CHECK_EQ(pack, LOAD_HUB_MEMPACK_PAIR_INDEX_SUM - tracker.activeMempackIndex, "only the inactive pack is reused");
	loaded = level;
}

static void LOAD_Hub_SwapNow(void)
{
	swaps++;
}

#include <game/LOAD/LOAD_HubRoute.c>

static void Tick(int trigger, bool swap)
{
	driver.stepFlagSet = (trigger << COLL_STEP_TRIGGER_HUB_LEVEL_ID_SHIFT) | (swap << COLL_STEP_TRIGGER_HUB_SWAP_NOW_SHIFT);
	LOAD_Hub_Main(NULL);
}

int main(void)
{
	sdata->gGT = &tracker;
	sdata->Loading.stage = LOAD_IDLE;
	tracker.levelID = N_SANITY_BEACH;
	tracker.activeMempackIndex = LOAD_FIRST_SUBPACK_INDEX;
	tracker.numPlyrCurrGame = 1;
	tracker.drivers[0] = &driver;
	loaded = LOAD_NO_LEVEL_IN_MEMPACK;

	CTR_TEST_SECTION("Hint before preload");
	sdata->AkuAkuHintState = 1;
	Tick(1, false);
	Tick(0, true);
	CTR_TEST_CHECK_EQ(loaded, LOAD_NO_LEVEL_IN_MEMPACK, "the hint keeps its pack");
	CTR_TEST_CHECK_EQ(swaps, 0, "the swap waits for the hint");
	sdata->AkuAkuHintState = 0;
	Tick(0, false);
	CTR_TEST_CHECK_EQ(loaded, GEM_STONE_VALLEY, "the preload survives leaving the trigger");
	CTR_TEST_CHECK_EQ(swaps, 1, "the deferred swap runs");
	loaded = LOAD_NO_LEVEL_IN_MEMPACK;
	Tick(0, false);
	CTR_TEST_CHECK_EQ(loaded, LOAD_NO_LEVEL_IN_MEMPACK, "the previous route is forgotten");
	CTR_TEST_CHECK_EQ(swaps, 1, "the swap is consumed once");

	CTR_TEST_SECTION("Hint after preload");
	Tick(2, false);
	CTR_TEST_CHECK_EQ(loaded, GLACIER_PARK, "ordinary traversal preloads immediately");
	loaded = LOAD_NO_LEVEL_IN_MEMPACK;
	sdata->AkuAkuHintState = 1;
	Tick(0, false);
	CTR_TEST_CHECK_EQ(loaded, LOAD_NO_LEVEL_IN_MEMPACK, "the evicted hub stays out during speech");
	sdata->AkuAkuHintState = 0;
	Tick(0, false);
	CTR_TEST_CHECK_EQ(loaded, GLACIER_PARK, "the evicted hub is restored");
	Tick(1, false);
	Tick(0, true);
	CTR_TEST_CHECK_EQ(loaded, GEM_STONE_VALLEY, "changing tunnels replaces the destination");
	CTR_TEST_CHECK_EQ(swaps, 2, "ordinary traversal swaps immediately");

	CTR_TEST_SECTION("Outside adventure hubs");
	tracker.levelID = NITRO_COURT;
	loaded = LOAD_NO_LEVEL_IN_MEMPACK;
	Tick(1, false);
	CTR_TEST_CHECK_EQ(loaded, LOAD_NO_LEVEL_IN_MEMPACK, "battle collision flags cannot preload hubs");
	tracker.levelID = INTRO_SPACE;
	tracker.bool_AdvHub_NeedToSwapLEV = 1;
	Tick(0, false);
	CTR_TEST_CHECK_EQ(swaps, 3, "the intro still swaps without a route");
	return CtrTest_Summary();
}
