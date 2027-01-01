// Selection and cup retention share the prepared family roster with prediction.
// Included by LOAD_Assets.c and by the focused roster test.
#include <spectator_race.h>
#include <game/twin-turbo/TwinTurbo.h>
#include <game/league/LeagueSession.h>

static b32 LOAD_IsRandomBotSelectionEnabled(void)
{
	if (SpectatorRace_TrialField(GAME_TRACKER))
	{
		return false;
	}
	if (GAME_TRACKER->leagueRace) { return true; }
	int mode = g_config.botSelectionMode;
	return mode == BOT_SELECTION_RANDOM_UNLOCKED || mode == BOT_SELECTION_RANDOM_ALL;
}

static bool LOAD_OnlyUnlockedBots(void)
{
	return !GAME_TRACKER->leagueRace && g_config.botSelectionMode == BOT_SELECTION_RANDOM_UNLOCKED;
}

static int LOAD_SelectRaceBots(int playerCount, int racerCount, int previousCount)
{
	if (GAME_TRACKER->leagueRace==LEAGUE_SCHEDULED) { return LeagueSession_LoadBots(playerCount,racerCount); }
	struct LOAD_Roster roster;
	const b32 random = LOAD_IsRandomBotSelectionEnabled();
	const b32 unlockedOnly = random && LOAD_OnlyUnlockedBots();
	LOAD_RosterPrepareAvailable(&roster, playerCount, random, unlockedOnly, MM_Characters_IsCharacterUnlocked);
	if (g_twin.crew) { Twin_FilterRoster(&roster); }
	int next = playerCount;
	// Keep the eligible prefix in later cup rounds so points remain attached to
	// the same racers. A restart reuses the loaded models without selecting again.
	if (random && LOAD_ContinuesCup(GAME_TRACKER))
	{
		while (next < racerCount && next < previousCount && LOAD_RosterRetainDriver(&roster, next))
		{
			next++;
		}
	}
	struct RngDeadCoedState leagueDraw;
	struct RngDeadCoedState *rng = &sdata->advRng;
	if (random && next < racerCount)
	{
		if (GAME_TRACKER->leagueRace)
		{
			const u32 seed = LeagueSession_DrawSeed();
			leagueDraw = (struct RngDeadCoedState){seed, seed * 0x85ebca6bu};
			rng = &leagueDraw;
		}
		LOAD_ShuffleRoster(&roster, rng);
		if (GAME_TRACKER->leagueRace) { LeagueSession_Match(&roster, playerCount, racerCount-next); }
	}

	// A random draw races any member of each family; predetermined bots stay retail.
	for (int i = 0; i < roster.count && next < racerCount; i++)
	{
		struct LOAD_RosterEntry entry = roster.entries[i];
		if (random)
		{
			entry = LOAD_RosterMember(&entry, (int)((u32)RngDeadCoed(rng) % (u32)LOAD_RosterMemberCount(&entry)));
		}
		LOAD_RosterSelectDriver(&entry, next++);
	}
	LOAD_RosterRelease(&roster);
	return next;
}
