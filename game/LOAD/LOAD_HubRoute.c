#include <common.h>

// Mirrors retail rdata 0x80011180, which is not exposed here.
static const int s_advHubConnectedLevID[LOAD_ADV_HUB_COUNT][LOAD_ADV_HUB_CONNECTION_COUNT] = {
    {N_SANITY_BEACH, THE_LOST_RUINS, -1},
    {GEM_STONE_VALLEY, GLACIER_PARK, -1},
    {GEM_STONE_VALLEY, GLACIER_PARK, -1},
    {N_SANITY_BEACH, THE_LOST_RUINS, CITADEL_CITY},
    {GLACIER_PARK, -1, -1},
};

static void LOAD_Hub_Preload(struct GameTracker *gGT, struct BigHeader *bigfile, int hub)
{
	if (gGT->hubLoadTrigger == LOAD_HUB_TRIGGER_NONE)
	{
		return;
	}

	const int destination = s_advHubConnectedLevID[hub][gGT->hubLoadTrigger - LOAD_HUB_TRIGGER_ID_BIAS];
	if (destination != LOAD_NO_LEVEL_IN_MEMPACK)
	{
		LOAD_Hub_ReadFile(bigfile, destination, LOAD_HUB_MEMPACK_PAIR_INDEX_SUM - gGT->activeMempackIndex);
	}
}

void LOAD_Hub_Main(struct BigHeader *bigfile)
{
	if (sdata->Loading.stage != LOAD_IDLE)
	{
		return;
	}

	struct GameTracker *gGT = sdata->gGT;
	const u32 hub = gGT->levelID - GEM_STONE_VALLEY;
	for (int i = 0; i < gGT->numPlyrCurrGame; i++)
	{
		const CollStepFlags flags = gGT->drivers[i]->stepFlagSet;
		const int trigger = (flags & COLL_STEP_TRIGGER_HUB_LEVEL_ID_MASK) >> COLL_STEP_TRIGGER_HUB_LEVEL_ID_SHIFT;
		const bool swap = (flags & COLL_STEP_TRIGGER_HUB_SWAP_NOW_MASK) || gGT->bool_AdvHub_NeedToSwapLEV;
		if (hub < LOAD_ADV_HUB_COUNT)
		{
			// A hint can evict a hub even after the kart leaves the preload trigger.
			if (trigger != LOAD_HUB_TRIGGER_NONE)
			{
				gGT->hubLoadTrigger = trigger;
			}
			if (sdata->AkuAkuHintState != 0)
			{
				gGT->bool_AdvHub_NeedToSwapLEV = swap;
				return;
			}
			LOAD_Hub_Preload(gGT, bigfile, hub);
		}

		// Scripted cutscenes also use the swap, without a hub route.
		if (trigger != LOAD_HUB_TRIGGER_NONE || !swap)
		{
			continue;
		}
		gGT->hubLoadTrigger = LOAD_HUB_TRIGGER_NONE;
		gGT->bool_AdvHub_NeedToSwapLEV = 0;
		LOAD_Hub_SwapNow();
		return;
	}
}
