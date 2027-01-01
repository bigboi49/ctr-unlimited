// Exercise the actual 16-bit generator, rank mapping, retail tables and inventory.
#include <shared/ctr_test.h>
#include <common.h>
#include <string.h>
#include <game/MixRNG/RngDeadCoed.c>
#include <game/MixRNG/MixRNG.c>
#include <game/Vehicle/VehRaceItems.c>
#include <game/Vehicle/VehPhysProc_Items.c>

struct sData sdata_static;
NativeConfig g_config;
struct Data data = {
#include <game/Vehicle/VehRaceItemTables.inc>
};
static struct GameTracker s_tracker;
static struct Driver s_driver;

int OtherFX_Play(u32 sound, int flags)
{
	(void)sound;
	(void)flags;
	CtrTest_Fail("roulette assignment should not play sound");
	return 0;
}

int GAMEPROG_AdventureBossLosses(int losses)
{
	return losses;
}

b32 VehPickupItem_ApplyMaskMode(struct Driver *driver)
{
	(void)driver;
	return true;
}

static int Award(int flags, int racers, int rank, int lap, int seed, int slot)
{
	s_tracker.gameMode1 = flags;
	s_tracker.numPlyrCurrGame = 1;
	s_tracker.numBotsNextGame = (u8)(racers - 1);
	sdata->randomNumber = seed;
	s_driver.driverID = (u8)slot;
	s_driver.driverRank = (s16)rank;
	s_driver.lapIndex = (s8)lap;
	s_driver.heldItemID = HELD_ITEM_ROULETTE;
	s_driver.numHeldItems = 0;
	VehPhysGeneral_SetHeldItem(&s_driver);
	return s_driver.heldItemID;
}

static void CheckStandings(void)
{
	CTR_TEST_SECTION("Standings and first lap protection");
	static const char *const tiers[] = { "122334", "1222334", "12223344", "1222222233333444" };
	static const int sizes[] = { 6, 7, 8, 16 };
	for (int i = 0; i < (int)len(sizes); i++)
	{
		for (int rank = 0; rank < sizes[i]; rank++)
		{
			int pool = tiers[i][rank] - '1';
			CTR_TEST_CHECK_EQ(VehRaceItems_Pool(sizes[i], rank, 1), pool, "later lap uses the expected pool");
			CTR_TEST_CHECK_EQ(VehRaceItems_Pool(sizes[i], rank, 0), pool == ITEMSET_Race4 ? ITEMSET_Race3 : pool,
			                  "last pool waits until lap two");
		}
	}
	for (int size = RACE_FIELD_CONFIG_MIN_RACERS; size <= RACE_FIELD_CONFIG_MAX_RACERS; size++)
	{
		CTR_TEST_CHECK_EQ(VehRaceItems_Pool(size, -1, 1), ITEMSET_Race1, "unranked driver gets a safe race item");
		CTR_TEST_CHECK_EQ(VehRaceItems_Pool(size, size, 1), ITEMSET_Race1, "invalid rank cannot index a battle pool");
	}
}

static void CheckDistribution(int racers, int rank, int lap, int clocks, int orbs, int masks)
{
	int counts[HELD_ITEM_ID_COUNT] = { 0 };
	int mismatch = 0;
	for (int seed = 0; seed <= UINT16_MAX; seed++)
	{
		int human = Award(ARCADE_MODE, racers, rank, lap, seed, 0);
		int bot = Award(ARCADE_MODE, racers, rank, lap, seed, racers - 1);
		if (human != bot || !VehRaceItems_Enabled((u8)human) || sdata->randomNumber != (int)MixRNG_GetValue(seed))
		{
			mismatch++;
			continue;
		}
		counts[human]++;
	}
	CTR_TEST_CHECK_EQ(mismatch, 0, "human and bot get the same valid item with one roll");
	CTR_TEST_CHECK_EQ(counts[HELD_ITEM_MASK], masks, "number of mask outcomes");
	CTR_TEST_CHECK_EQ(counts[HELD_ITEM_CLOCK], clocks, "number of clock outcomes");
	CTR_TEST_CHECK_EQ(counts[HELD_ITEM_WARPBALL], orbs, "number of available orb outcomes");
}

static void CheckRearBoosts(void)
{
	CTR_TEST_SECTION("Personal boosts in the rear quarter, including the opening lap");
	for (int lap = 0; lap < 2; ++lap)
	{
		int speed[3] = {0}, triple[3] = {0};
		const int ranks[] = {11, 12, 15};
		for (int i = 0; i < (int)len(ranks); ++i)
		{
			for (int seed = 0; seed <= UINT16_MAX; ++seed)
			{
				const int item = Award(ARCADE_MODE, 16, ranks[i], lap, seed, 0);
				speed[i] += item == HELD_ITEM_TURBO || item == HELD_ITEM_TURBO_3X || item == HELD_ITEM_MASK;
				triple[i] += item == HELD_ITEM_TURBO_3X;
			}
		}
		CTR_TEST_CHECK(speed[0] < speed[1] && speed[1] < speed[2], "13th and 16th get progressively more personal boosts including masks");
		CTR_TEST_CHECK(triple[0] < triple[1] && triple[1] < triple[2], "16th still gets more triple turbos than 13th");
	}
}

static void CheckRearTurboTrade(void)
{
	CTR_TEST_SECTION("Last three places exchange turbos for masks and a smaller share of orbs");
	int errors = 0;
	for (int lap = 0; lap < 2; ++lap)
	{
		for (int rank = 13; rank < 16; ++rank)
		{
			int boosts[2] = {0}, masks[2] = {0}, orbs[2] = {0};
			const int pool = VehRaceItems_Pool(16, rank, lap);
			const int rear = VehRaceItems_RearIndex(16, rank);
			for (u32 seed = 0; seed <= UINT16_MAX; ++seed)
			{
				const int item = Award(ARCADE_MODE, 16, rank, lap, seed, 0);
				const u32 roll = MixRNG_GetValue(seed);
				const u8 base = VehRaceItems_Base(pool, roll);
				const u8 balanced = VehRaceItems_Balance(base, 16, rear, roll);
				const u8 original = VehRaceItems_Extras(&s_driver, 16, pool, balanced, roll * 0x9e3779b1u);
				if (original != HELD_ITEM_TURBO && original != HELD_ITEM_TURBO_3X)
				{
					errors += item != original;
					continue;
				}

				const int triple = original == HELD_ITEM_TURBO_3X;
				boosts[triple]++;
				if (item == original)
				{
					continue;
				}
				masks[triple] += item == HELD_ITEM_MASK;
				orbs[triple] += item == HELD_ITEM_WARPBALL;
				errors += item != HELD_ITEM_MASK && item != HELD_ITEM_WARPBALL;

				const int option = item == HELD_ITEM_MASK ? RACE_BOX_MASK : RACE_BOX_WARPBALL;
				g_config.raceBoxEnabled[option] = false;
				errors += Award(ARCADE_MODE, 16, rank, lap, seed, 0) != original;
				g_config.raceBoxEnabled[option] = true;
				if (item == HELD_ITEM_WARPBALL)
				{
					const int busy = ARCADE_MODE | WARPBALL_HELD;
					errors += Award(busy, 16, rank, lap, seed, 0) != HELD_ITEM_MISSILE_3X;
					g_config.raceBoxEnabled[RACE_BOX_MISSILE_3X] = false;
					errors += Award(busy, 16, rank, lap, seed, 0) != original;
					g_config.raceBoxEnabled[RACE_BOX_MISSILE_3X] = true;
				}
			}
			for (int i = 0; i < 2; ++i)
			{
				CTR_TEST_CHECK(masks[i] * 100 > boosts[i] * 12 && masks[i] * 100 < boosts[i] * 14,
				               "about 13 percent of each turbo type becomes a mask");
				const int perThousand = lap ? 15 : 8;
				CTR_TEST_CHECK(abs(orbs[i] * 1000 - boosts[i] * perThousand) < boosts[i] * 3,
				               "the smaller orb share is reduced on lap one");
			}
		}
	}
	CTR_TEST_CHECK_EQ(errors, 0, "only turbos change, switches and the one-orb limit still apply");
}

static void CheckRetainedItems(void)
{
	CTR_TEST_SECTION("Only clock, orb and mask candidates are rerouted");
	int errors = 0;
	for (int size = RACE_FIELD_CONFIG_MIN_RACERS; size <= RACE_FIELD_CONFIG_MAX_RACERS; size++)
	{
		for (int item = HELD_ITEM_TURBO; item <= HELD_ITEM_MISSILE_3X; item++)
		{
			for (u32 roll = 0; roll <= UINT16_MAX; roll++)
			{
				int next = VehRaceItems_Balance((u8)item, size, -1, roll);
				if (next != item)
				{
					bool maskSwap = item == HELD_ITEM_MASK &&
					                (next == HELD_ITEM_TURBO || next == HELD_ITEM_BOMB_1X || next == HELD_ITEM_MISSILE_1X);
					bool globalSwap = (item == HELD_ITEM_CLOCK || item == HELD_ITEM_WARPBALL) &&
					                  (next == HELD_ITEM_TURBO || next == HELD_ITEM_SHIELD);
					if (!maskSwap && !globalSwap)
					{
						errors++;
					}
				}
				if (size > RACE_FIELD_FULL_GRID_RACERS && next == item &&
				    VehRaceItems_Balance((u8)item, size - 1, -1, roll) != item)
				{
					errors++;
				}
			}
		}
	}
	CTR_TEST_CHECK_EQ(errors, 0, "larger fields only reduce specials, with the intended replacement items");
}

static void CheckExceptions(void)
{
	CTR_TEST_SECTION("Special modes and occupied orbs");
	int blocked = 0;
	int orbs = 0;
	int bosses = 0;
	int bossMasks = 0;
	s_tracker.battleSetup.enabledWeapons = 0;
	s_tracker.battleSetup.numWeapons = 1;
	s_tracker.battleSetup.RNG_itemSetCustom[0] = HELD_ITEM_CLOCK;
	GAME_ADV_PROGRESS.timesLostBossRace[0] = 5;
	for (int seed = 0; seed <= UINT16_MAX; seed++)
	{
		int item = Award(ARCADE_MODE, 16, 15, 1, seed, 0);
		if (item == HELD_ITEM_WARPBALL)
		{
			orbs++;
			blocked += Award(ARCADE_MODE | WARPBALL_HELD, 16, 15, 1, seed, 0) == HELD_ITEM_MISSILE_3X;
		}
		int bossItem = Award(ADVENTURE_MODE | ADVENTURE_BOSS, 2, 1, 1, seed, 0);
		if (bossItem == HELD_ITEM_MASK)
		{
			bossMasks++;
		}
		if (bossItem == HELD_ITEM_CLOCK)
		{
			bosses++;
		}
	}
	CTR_TEST_CHECK_EQ(blocked, orbs, "each occupied orb still yields the existing triple missile fallback");
	CTR_TEST_CHECK_EQ(bossMasks, 16400, "scripted boss races keep their original mask odds");
	CTR_TEST_CHECK_EQ(bosses, 6496, "scripted boss races keep their original clock odds");
	int custom = Award(BATTLE_MODE, 2, 1, 1, 216, 0);
	CTR_TEST_CHECK_EQ(custom, HELD_ITEM_CLOCK, "custom battle weapon selection is untouched");
}

static void CheckItemSwitches(void)
{
	CTR_TEST_SECTION("Single-item races, inventory limits and shared box switches");
	for (int option = 0; option < RACE_BOX_COUNT; option++)
	{
		memset(g_config.raceBoxEnabled, false, sizeof(g_config.raceBoxEnabled));
		g_config.raceBoxEnabled[option] = true;
		int expected = s_raceBoxIDs[option];
		CTR_TEST_CHECK_EQ(Award(ARCADE_MODE, 16, 0, 0, 0, 0), expected, "only enabled item reaches player in first");
		CTR_TEST_CHECK_EQ(Award(ARCADE_MODE, 16, 15, 1, 3821, 15), expected, "same item reaches AI in last");
		CTR_TEST_CHECK_EQ(VehRaceItems_Preview(72), expected, "roulette respects item switches");
		if (expected == HELD_ITEM_TURBO_3X)
		{
			CTR_TEST_CHECK_EQ(s_driver.numHeldItems, 3, "triple turbo starts with three charges");
		}
		if (expected == HELD_ITEM_WARPBALL)
		{
			CTR_TEST_CHECK_EQ(Award(ARCADE_MODE | WARPBALL_HELD, 16, 4, 0, 0, 0), HELD_ITEM_NONE,
			                  "occupied orb does not leak disabled missiles");
		}
	}
	memset(g_config.raceBoxEnabled, false, sizeof(g_config.raceBoxEnabled));
	CTR_TEST_CHECK_EQ(Award(ARCADE_MODE, 8, 1, 1, 0, 0), HELD_ITEM_NONE, "all off gives no reward");
	CTR_TEST_CHECK(!VehRaceItems_Any() && VehRaceItems_Preview(0) == HELD_ITEM_NONE, "empty roulette is safe");
	g_config.raceBoxEnabled[RACE_BOX_SMOKE] = true;
	g_config.raceBoxEnabled[RACE_BOX_TURBO_3X] = true;
	int leaks = 0;
	for (int seed = 0; seed <= UINT16_MAX; seed++)
	{
		int item = Award(ARCADE_MODE, 16, seed % 16, 1, seed, 0);
		if (item != HELD_ITEM_SMOKE && item != HELD_ITEM_TURBO_3X)
		{
			leaks++;
		}
	}
	CTR_TEST_CHECK_EQ(leaks, 0, "restricted set never rolls disabled items");
	memset(g_config.raceBoxEnabled, true, sizeof(g_config.raceBoxEnabled));
	s_driver.numWumpas = 10;
	int wasted = 0;
	for (int seed = 0; seed <= UINT16_MAX; seed++)
	{
		if (Award(ARCADE_MODE, 8, 7, 1, seed, 0) == HELD_ITEM_WUMPA_DRIP)
		{
			wasted++;
		}
	}
	CTR_TEST_CHECK_EQ(wasted, 0, "a juiced racer gets no redundant refill in normal racing");
	s_driver.numWumpas = 0;
}

// CSV for the offline balance sheet. Each rank starts with an available orb.
// The three-kart runner-up consumes a second RNG draw inside the real selector.
static void PrintOdds(void)
{
	puts("racers,lap,place,turbo,bomb,missile,tnt,potion,spring,shield,mask,clock,orb,bombs,missiles,invisibility,super_engine,triple_turbo,empty,roulette,smoke,drip");
	for (int size = RACE_FIELD_CONFIG_MIN_RACERS; size <= RACE_FIELD_CONFIG_MAX_RACERS; size++)
	{
		for (int lap = 0; lap < 2; lap++)
		{
			for (int rank = 0; rank < size; rank++)
			{
				int counts[HELD_ITEM_ID_COUNT] = { 0 };
				for (int seed = 0; seed <= UINT16_MAX; seed++)
				{
					int item = Award(ARCADE_MODE, size, rank, lap, seed, 0);
					if (item < 0 || item >= (int)len(counts))
					{
						CtrTest_Bail("unexpected roulette outcome");
					}
					counts[item]++;
				}
				printf("%d,%d,%d", size, lap + 1, rank + 1);
				for (int item = 0; item < (int)len(counts); item++)
				{
					printf(",%d", counts[item]);
				}
				puts("");
			}
		}
	}
}

int main(int argc, char **argv)
{
	sdata->gGT = &s_tracker;
	memset(g_config.raceBoxEnabled, true, sizeof(g_config.raceBoxEnabled));
	if (argc == 2 && (strcmp(argv[1], "--odds") == 0 || strcmp(argv[1], "--odds-full") == 0))
	{
		// At ten fruit, unused Drip rolls can also become masks or orbs.
		s_driver.numWumpas = strcmp(argv[1], "--odds-full") == 0 ? DRIVER_WUMPA_MAX_COUNT : 0;
		PrintOdds();
		return 0;
	}
	CheckStandings();
	CheckRearBoosts();
	CTR_TEST_SECTION("Exhaustive roulette over all 65536 states");
	CheckDistribution(2, 1, 1, 1304, 1470, 6550);
	CheckDistribution(7, 0, 1, 0, 0, 0);
	CheckDistribution(8, 0, 1, 0, 0, 0);
	CheckDistribution(8, 1, 1, 192, 980, 3522);
	CheckDistribution(8, 4, 1, 644, 1470, 6550);
	CheckDistribution(8, 6, 1, 1370, 2548, 11004);
	CheckDistribution(16, 0, 1, 0, 0, 0);
	CheckDistribution(16, 1, 1, 96, 500, 1772);
	CheckDistribution(16, 8, 1, 322, 750, 3300);
	CheckDistribution(16, 12, 1, 322, 750, 3300);
	CTR_TEST_SECTION("14th to 16th keep progressively more clocks, warp orbs and masks");
	CheckDistribution(16, 13, 0, 644, 1685, 7791);
	CheckDistribution(16, 14, 0, 804, 2112, 9320);
	CheckDistribution(16, 15, 0, 964, 2462, 10039);
	CheckDistribution(16, 13, 1, 1370, 3018, 10751);
	CheckDistribution(16, 14, 1, 1706, 3728, 12515);
	CheckDistribution(16, 15, 1, 2042, 4322, 13712);
	CheckRearTurboTrade();
	CheckRetainedItems();
	CheckExceptions();
	CheckItemSwitches();
	return CtrTest_Summary();
}
