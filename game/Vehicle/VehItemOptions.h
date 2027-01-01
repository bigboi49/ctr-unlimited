#ifndef VEH_ITEM_OPTIONS_H
#define VEH_ITEM_OPTIONS_H

#include <common.h>

enum
{
	VEH_ITEM_ROLL_FAST_STOP_FRAMES = 70,
	VEH_ITEM_THREE_MISSILES_MIN_PLAYERS = 3,
	VEH_ITEM_THREE_MISSILES_HELD_LIMIT = 2,
};

static inline bool VehItem_MissileLimitApplies(void)
{
	return GAME_TRACKER->numPlyrCurrGame >= VEH_ITEM_THREE_MISSILES_MIN_PLAYERS &&
	       !(GAME_TRACKER->gameMode1 & BATTLE_MODE);
}

static inline u8 VehItem_InventoryResult(u8 item)
{
	if (item == HELD_ITEM_WARPBALL && (GAME_TRACKER->gameMode1 & WARPBALL_HELD))
	{
		item = HELD_ITEM_MISSILE_3X;
	}
	if (item == HELD_ITEM_MISSILE_3X && VehItem_MissileLimitApplies() &&
	    GAME_TRACKER->numPlayersWith3Missiles >= VEH_ITEM_THREE_MISSILES_HELD_LIMIT)
	{
		return HELD_ITEM_MISSILE_1X;
	}
	return item;
}

static const u8 s_raceBoxIDs[RACE_BOX_COUNT] = {
#define RACE_BOX_OPTION(id, key) [RACE_BOX_##id] = HELD_ITEM_##id,
#include <race_item_options.inc>
#undef RACE_BOX_OPTION
};

static inline bool VehRaceItems_Standard(void)
{
	return (GAME_TRACKER->gameMode1 & (ADVENTURE_BOSS | BATTLE_MODE | CRYSTAL_CHALLENGE | RELIC_RACE | TIME_TRIAL | ADVENTURE_ARENA)) == 0;
}

static inline bool VehRaceItems_Enabled(u8 item)
{
	for (int option = 0; option < RACE_BOX_COUNT; option++)
	{
		if (s_raceBoxIDs[option] == item)
		{
			return g_config.raceBoxEnabled[option];
		}
	}
	return false;
}

static inline bool VehRaceItems_Any(void)
{
	for (int option = 0; option < RACE_BOX_COUNT; option++)
	{
		if (g_config.raceBoxEnabled[option])
		{
			return true;
		}
	}
	return false;
}

// Cosmetic only. Disabled race items should never flash past in roulette.
static inline u8 VehRaceItems_Preview(unsigned int frame)
{
	int count = 0;
	u8 enabled[RACE_BOX_COUNT];
	for (int option = 0; option < RACE_BOX_COUNT; option++)
	{
		if (g_config.raceBoxEnabled[option])
		{
			enabled[count++] = s_raceBoxIDs[option];
		}
	}
	return count ? enabled[frame % count] : HELD_ITEM_NONE;
}
#endif
