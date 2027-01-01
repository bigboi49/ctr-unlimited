#ifndef SPECTATOR_RACE_H
#define SPECTATOR_RACE_H

// Spectator events keep one render/menu viewport. Its slot-zero kart is AI
// controlled too; the legacy viewport count must not decide race completion.
static inline bool SpectatorRace_Supported(int mode1, int mode2)
{
	return (mode1 & ARCADE_MODE) && !IS_BOSS_RACE(mode1) &&
	       !(mode1 & (ADVENTURE_MODE | ADVENTURE_CUP | BATTLE_MODE | TIME_TRIAL | RELIC_RACE | CRYSTAL_CHALLENGE)) && !(mode2 & TOKEN_RACE);
}

static inline bool SpectatorRace_Active(const struct GameTracker *game)
{
	return game && game->spectatorRace && game->numPlyrCurrGame == 1 && SpectatorRace_Supported(game->gameMode1, game->gameMode2) &&
	       !(game->gameMode1 & (MAIN_MENU | GAME_CUTSCENE | ADVENTURE_ARENA));
}

// A time-trial field has one viewport and ordinary multi-driver race
// clocks. It never enters the solo ghost recording or leaderboard code.
static inline bool SpectatorRace_TrialField(const struct GameTracker *game)
{
	return game && game->trialFieldSeed && SpectatorRace_Active(game) && !(game->gameMode2 & CUP_ANY_KIND);
}

static inline bool SpectatorRace_TrialRules(const struct GameTracker *game)
{
	return (game->gameMode1 & TIME_TRIAL) || SpectatorRace_TrialField(game);
}

static inline bool SpectatorRace_AllFinished(const struct GameTracker *game)
{
	int count = 0;
	for (int i = 0; i < len(game->drivers); i++)
	{
		const struct Driver *driver = game->drivers[i];
		if (driver)
		{
			count++;
			if (!(driver->actionsFlagSet & ACTION_RACE_FINISHED))
			{
				return false;
			}
		}
	}
	return count > 0;
}
#endif
