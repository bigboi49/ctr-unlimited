#include "VehCommon.h"
#include "VehItemOptions.h"
#include <race_field.h>

enum ItemSet
{
	ITEMSET_Invalid = -1,
	ITEMSET_Race1 = 0,
	ITEMSET_Race2,
	ITEMSET_Race3,
	ITEMSET_Race4,
	ITEMSET_BattleDefault,
	ITEMSET_BattleCustom,
	ITEMSET_CrystalChallenge,
	ITEMSET_BossRace,
	ITEMSET_Count,
	ITEMSET_RNG_BUCKET_COUNT = 0xc8,
	ITEMSET_FALLBACK_ITEM_COUNT = HELD_ITEM_MISSILE_3X + 1,
	ITEMSET_WEAPON_COUNT_RACE1 = 0x14,
	ITEMSET_WEAPON_COUNT_RACE2 = 0x34,
	ITEMSET_WEAPON_COUNT_RACE3 = 0x14,
	ITEMSET_WEAPON_COUNT_RACE4 = 0x13,
	ITEMSET_WEAPON_COUNT_BATTLE_DEFAULT = 0x14,
	ITEMSET_WEAPON_COUNT_BOSS = 0x14,
	ITEMSET_RNG_RANDOM_SHIFT = 3,
	ITEMSET_BOSS_LOSSES_REPLACE_MASK_CLOCK_WARPBALL = 3,
	ITEMSET_BOSS_LOSSES_REPLACE_MASK_CLOCK = 4,
	ITEMSET_BOSS_LOSSES_REPLACE_CLOCK = 5,
	ITEMSET_ACQUIRED_NORMAL_FX = 0x5e,
	ITEMSET_ACQUIRED_JUICED_FX = 0x41,
};

// One-based positions on an eight-kart grid use pools 1 / 2-4 / 5-6 / 7-8.
// With seven karts the last pool has only one racer. Never let an undecided
// standing spill into a battle table or the uniform fallback.
static int VehRaceItems_Pool(int racers, int rank, int lap)
{
	if (racers < RACE_FIELD_CONFIG_MIN_RACERS || racers > RACE_FIELD_CONFIG_MAX_RACERS)
	{
		return ITEMSET_Invalid;
	}
	if (rank <= 0 || rank >= racers)
	{
		return ITEMSET_Race1;
	}

	int pool;
	switch (racers)
	{
	case 2:
		return ITEMSET_BossRace;
	case 3:
		if (rank == 1)
		{
			return (MixRNG_Scramble() & 1) ? ITEMSET_Race2 : ITEMSET_Race3;
		}
		pool = ITEMSET_Race4;
		break;
	case 4:
	case 5:
		pool = rank > ITEMSET_Race4 ? ITEMSET_Race4 : rank;
		break;
	case 6:
		pool = ITEMSET_Race2 + (rank - 1) / 2;
		break;
	default:
		rank = RaceField_ExpandedItemRank(rank, racers);
		pool = rank == 1 ? ITEMSET_Race2 : rank / 2;
		break;
	}
	return (pool == ITEMSET_Race4 && lap == 0) ? ITEMSET_Race3 : pool;
}

enum
{
	// Share of the original special rolls retained through eight karts.
	RACE_ITEM_CLOCK_KEEP_PERCENT = 20,
	RACE_ITEM_ORB_KEEP_PERCENT = 15,
	RACE_ITEM_MASK_KEEP_PERCENT = 40,
	// Shares of eligible single and triple turbos, in a 16-kart field.
	RACE_ITEM_REAR_GRID_SIZE = 16,
	RACE_ITEM_TURBO_MASK_PER_1000 = 130,
	RACE_ITEM_TURBO_OPENING_ORB_PER_1000 = 8,
	RACE_ITEM_TURBO_ORB_PER_1000 = 15,
};

// Percent of normal 16-kart retention after selecting the lap's pool.
static const struct { u32 clockAndOrb, mask; } s_rearPercent[] = {
	{200, 125}, // 14th
	{250, 150}, // 15th
	{300, 175}, // 16th
};

static int VehRaceItems_RearIndex(int racers, int rank)
{
	const int index = rank - (racers - (int)len(s_rearPercent));
	return racers == RACE_ITEM_REAR_GRID_SIZE && index >= 0 && index < (int)len(s_rearPercent) ? index : -1;
}

// Preserve every ordinary roll and the RNG sequence. Each retail bucket occurs
// in 40 or 41 groups of eight in the 16-bit RNG domain. Index those outcomes
// within the selected bucket so the second decision needs no extra draw.
static u8 VehRaceItems_Balance(u8 item, int racers, int rearIndex, u32 roll)
{
	u32 percent;
	switch (item)
	{
	case HELD_ITEM_CLOCK:
		percent = RACE_ITEM_CLOCK_KEEP_PERCENT;
		break;
	case HELD_ITEM_WARPBALL:
		percent = RACE_ITEM_ORB_KEEP_PERCENT;
		break;
	case HELD_ITEM_MASK:
		percent = RACE_ITEM_MASK_KEEP_PERCENT;
		break;
	default:
		return item;
	}

	const u32 group = 1u << ITEMSET_RNG_RANDOM_SHIFT;
	const u32 stride = group * ITEMSET_RNG_BUCKET_COUNT;
	const u32 offset = (roll % stride) / group * group;
	const u32 count = ((UINT16_MAX - offset) / stride + 1) * group;
	const u32 ticket = (roll / stride) * group + roll % group;

	const u32 field = racers > RACE_FIELD_FULL_GRID_RACERS ? racers : RACE_FIELD_FULL_GRID_RACERS;
	u32 numerator = count * percent * RACE_FIELD_FULL_GRID_RACERS;
	u32 denominator = 100 * field;
	// Apply the full adjustment before rounding these rare rolls.
	if (rearIndex >= 0)
	{
		numerator *= item == HELD_ITEM_MASK ? s_rearPercent[rearIndex].mask : s_rearPercent[rearIndex].clockAndOrb;
		denominator *= 100;
	}
	const u32 keep = (numerator + denominator / 2) / denominator;
	if (ticket < keep)
	{
		return item;
	}
	if (item == HELD_ITEM_MASK)
	{
		// Split removed masks evenly between speed and single shots.
		const u32 quarter = (ticket - keep) * 4 / (count - keep);
		if (quarter < 2)
		{
			return HELD_ITEM_TURBO;
		}
		return quarter == 2 ? HELD_ITEM_BOMB_1X : HELD_ITEM_MISSILE_1X;
	}
	// Removed clocks and orbs still become two thirds turbo, one third shield.
	return (ticket - keep) * 3 < count - keep ? HELD_ITEM_SHIELD : HELD_ITEM_TURBO;
}

static u8 VehRaceItems_Base(int pool, u32 roll)
{
	const u32 bucket = (roll >> ITEMSET_RNG_RANDOM_SHIFT) % ITEMSET_RNG_BUCKET_COUNT;
	switch (pool)
	{
	case ITEMSET_Race1:
		return VEH_ITEM_SET_RACE1[bucket * ITEMSET_WEAPON_COUNT_RACE1 / ITEMSET_RNG_BUCKET_COUNT];
	case ITEMSET_Race2:
		return VEH_ITEM_SET_RACE2[bucket * ITEMSET_WEAPON_COUNT_RACE2 / ITEMSET_RNG_BUCKET_COUNT];
	case ITEMSET_Race3:
		return VEH_ITEM_SET_RACE3[bucket * ITEMSET_WEAPON_COUNT_RACE3 / ITEMSET_RNG_BUCKET_COUNT];
	case ITEMSET_Race4:
		// Retail samples 19 entries even though there are 20 in storage.
		return VEH_ITEM_SET_RACE4[bucket * ITEMSET_WEAPON_COUNT_RACE4 / ITEMSET_RNG_BUCKET_COUNT];
	case ITEMSET_BossRace:
		return VEH_ITEM_SET_BOSS_RACE[bucket * ITEMSET_WEAPON_COUNT_BOSS / ITEMSET_RNG_BUCKET_COUNT];
	default:
		return HELD_ITEM_NONE;
	}
}

// Split traps and personal boosts only. Multiplicative hashing spreads the
// secondary choice over the original table buckets without advancing the RNG.
static u8 VehRaceItems_Extras(const struct Driver *driver, int racers, int pool, u8 item, u32 mixed)
{
	const u32 percent = (mixed >> 16) * 100 >> 16;
	// Keep the first-lap protection from global weapons. The rear quarter
	// can trade traps and single shots for personal speed on every lap.
	const int fromBack = racers - driver->driverRank;
	const bool rear = racers >= 4 && fromBack > 0 && fromBack * 4 <= racers &&
	                  (pool == ITEMSET_Race3 || pool == ITEMSET_Race4);
	const bool tail = rear && fromBack <= (racers + 7) / 8;
	if (rear && (item == HELD_ITEM_POTION || item == HELD_ITEM_TNT ||
	             item == HELD_ITEM_BOMB_1X || item == HELD_ITEM_MISSILE_1X))
	{
		const u32 speedShare = tail ? 75 : 50;
		if (percent < speedShare)
		{
			if (percent < speedShare * 2 / 5 && g_config.raceBoxEnabled[RACE_BOX_TURBO_3X])
			{
				return HELD_ITEM_TURBO_3X;
			}
			if (g_config.raceBoxEnabled[RACE_BOX_TURBO])
			{
				return HELD_ITEM_TURBO;
			}
		}
	}
	if ((item == HELD_ITEM_POTION || item == HELD_ITEM_TNT) && percent < 20 &&
	    g_config.raceBoxEnabled[RACE_BOX_SMOKE])
	{
		return HELD_ITEM_SMOKE;
	}
	if (item != HELD_ITEM_TURBO || pool == ITEMSET_Race1)
	{
		return item;
	}

	const int triple = tail ? 55 : rear ? 45 : pool == ITEMSET_Race2 ? 20 : pool == ITEMSET_Race3 ? 25 : 30;
	const int drip = tail ? 10 : rear ? 15 : pool == ITEMSET_Race2 ? 20 : 25;
	if (percent < (u32)triple)
	{
		return g_config.raceBoxEnabled[RACE_BOX_TURBO_3X] ? HELD_ITEM_TURBO_3X : item;
	}
	if (percent < (u32)(triple + drip) && g_config.raceBoxEnabled[RACE_BOX_WUMPA_DRIP] &&
	    driver->numWumpas < DRIVER_WUMPA_MAX_COUNT && !driver->raceItems.drops)
	{
		return HELD_ITEM_WUMPA_DRIP;
	}
	return item;
}

// Resolve the two inventory limits before filtering so neither can leak a
// disabled item. AssignHeldItem still owns the actual inventory bookkeeping.
static u8 VehRaceItems_Available(u8 item)
{
	if (!VehRaceItems_Enabled(item))
	{
		return HELD_ITEM_NONE;
	}
	item = VehItem_InventoryResult(item);
	return VehRaceItems_Enabled(item) ? item : HELD_ITEM_NONE;
}

// The upper half of mixed chose the extras. Use the lower half for two
// disjoint shares of eligible turbos. Each switch controls only its share.
static u8 VehRaceItems_RearTurbo(u8 turbo, int pool, u32 mixed)
{
	const u32 ticket = (mixed & UINT16_MAX) * 1000 >> 16;
	const u32 orbShare = pool == ITEMSET_Race4 ? RACE_ITEM_TURBO_ORB_PER_1000 : RACE_ITEM_TURBO_OPENING_ORB_PER_1000;
	if (ticket >= RACE_ITEM_TURBO_MASK_PER_1000 + orbShare)
	{
		return turbo;
	}

	const u8 candidate = ticket < RACE_ITEM_TURBO_MASK_PER_1000 ? HELD_ITEM_MASK : HELD_ITEM_WARPBALL;
	const u8 award = VehRaceItems_Available(candidate);
	return award == HELD_ITEM_NONE ? turbo : award;
}

static u8 VehRaceItems_Award(const struct Driver *driver, int racers, int pool, u32 roll)
{
	int count = 0;
	u8 only = HELD_ITEM_NONE;
	for (int option = 0; option < RACE_BOX_COUNT; option++)
	{
		if (g_config.raceBoxEnabled[option])
		{
			count++;
			only = s_raceBoxIDs[option];
		}
	}
	// Testing a single item bypasses standings, but never the shared orb limit.
	if (count <= 1)
	{
		return count ? VehRaceItems_Available(only) : HELD_ITEM_NONE;
	}

	// Re-sample the same position pool if a switch rules out an award.
	// Never draw a second game RNG value or loop forever on a sparse pool.
	enum { MAX_ATTEMPTS = 32 };
	const int rearIndex = VehRaceItems_RearIndex(racers, driver->driverRank);
	u32 sample = roll;
	for (int attempt = 0; attempt < MAX_ATTEMPTS; attempt++)
	{
		u8 base = VehRaceItems_Base(pool, sample);
		u8 balanced = VehRaceItems_Balance(base, racers, rearIndex, sample);
		const u32 mixed = sample * 0x9e3779b1u;
		u8 item = VehRaceItems_Available(VehRaceItems_Extras(driver, racers, pool, balanced, mixed));
		if (rearIndex >= 0 && (item == HELD_ITEM_TURBO || item == HELD_ITEM_TURBO_3X))
		{
			return VehRaceItems_RearTurbo(item, pool, mixed);
		}
		if (item != HELD_ITEM_NONE)
		{
			return item;
		}
		sample = (sample * 25173u + 13849u) & UINT16_MAX;
	}
	// A custom set can exclude every item normally granted in this place.
	u8 options[RACE_BOX_COUNT];
	count = 0;
	for (int i = 0; i < RACE_BOX_COUNT; i++)
	{
		u8 item = VehRaceItems_Available(s_raceBoxIDs[i]);
		if (item != HELD_ITEM_NONE)
		{
			options[count++] = item;
		}
	}
	return count ? options[sample % count] : HELD_ITEM_NONE;
}

void VehPhysGeneral_SetHeldItem(struct Driver *driver)
{
	const int racers = GAME_TRACKER->numPlyrCurrGame + GAME_TRACKER->numBotsNextGame;
	const int flags = GAME_TRACKER->gameMode1;
	const int pool = (flags & (BATTLE_MODE | CRYSTAL_CHALLENGE)) ? ITEMSET_Invalid
	                  : VehRaceItems_Pool(racers, driver->driverRank, driver->lapIndex);
	const u32 roll = (u32)MixRNG_Scramble();
	const u32 bucket = (roll >> ITEMSET_RNG_RANDOM_SHIFT) % ITEMSET_RNG_BUCKET_COUNT;
	if (flags & BATTLE_MODE)
	{
		if (GAME_TRACKER->battleSetup.enabledWeapons == BATTLE_DEFAULT_WEAPON_FLAGS)
		{
			driver->heldItemID = VEH_ITEM_SET_BATTLE_DEFAULT[bucket * ITEMSET_WEAPON_COUNT_BATTLE_DEFAULT / ITEMSET_RNG_BUCKET_COUNT];
		}
		else
		{
			driver->heldItemID = GAME_TRACKER->battleSetup.RNG_itemSetCustom[bucket * GAME_TRACKER->battleSetup.numWeapons / ITEMSET_RNG_BUCKET_COUNT];
		}
	}
	else if (flags & CRYSTAL_CHALLENGE)
	{
		driver->heldItemID = (GAME_TRACKER->levelID == SKULL_ROCK || GAME_TRACKER->levelID == RAMPAGE_RUINS)
		                         ? HELD_ITEM_TURBO : HELD_ITEM_BOMB_1X;
	}
	else if (pool == ITEMSET_Invalid)
	{
		driver->heldItemID = (u8)(MixRNG_Scramble() % ITEMSET_FALLBACK_ITEM_COUNT);
	}
	else
	{
		driver->heldItemID = VehRaceItems_Standard() ? VehRaceItems_Award(driver, racers, pool, roll)
		                                            : VehRaceItems_Base(pool, roll);
	}

	// In Boss race
	if (GAME_TRACKER->gameMode1 & ADVENTURE_BOSS)
	{
		int bossFails = GAMEPROG_AdventureBossLosses(GAME_ADV_PROGRESS.timesLostBossRace[GAME_TRACKER->bossID]);

		if (bossFails < ITEMSET_BOSS_LOSSES_REPLACE_MASK_CLOCK_WARPBALL)
		{
			// Replace Clock, Mask,  with 3 Missiles
			if ((u32)driver->heldItemID - HELD_ITEM_MASK < (HELD_ITEM_WARPBALL - HELD_ITEM_MASK + 1))
			{
				driver->heldItemID = HELD_ITEM_MISSILE_3X;
			}
		}

		else if (bossFails < ITEMSET_BOSS_LOSSES_REPLACE_MASK_CLOCK)
		{
			// Replace Clock, Mask with 3 Missiles
			if ((u32)driver->heldItemID - HELD_ITEM_MASK < (HELD_ITEM_CLOCK - HELD_ITEM_MASK + 1))
			{
				driver->heldItemID = HELD_ITEM_MISSILE_3X;
			}
		}

		else if (bossFails < ITEMSET_BOSS_LOSSES_REPLACE_CLOCK && driver->heldItemID == HELD_ITEM_CLOCK)
		{
			// Replace Clock with 3 Missiles
			driver->heldItemID = HELD_ITEM_MISSILE_3X;
		}

		// Replace 3 Missiles with 1 Missile if racing Komodo Joe
		if (GAME_TRACKER->levelID == DRAGON_MINES && driver->heldItemID == HELD_ITEM_MISSILE_3X)
		{
			driver->heldItemID = HELD_ITEM_MISSILE_1X;
		}
	}

	// Replace unused Spring item with Turbo
	if (driver->heldItemID == HELD_ITEM_SPRING)
	{
		driver->heldItemID = HELD_ITEM_TURBO;
	}

	VehPhysProc_AssignHeldItem(driver, driver->heldItemID);
	if (driver->heldItemID == HELD_ITEM_MASK)
	{
		driver->maskIsAku = (s8)VehPickupItem_ApplyMaskMode(driver);
	}
	else
	{
		driver->maskIsAku = -1;
	}
}
