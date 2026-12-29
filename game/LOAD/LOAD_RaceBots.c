// Selection and cup retention share the prepared family roster with prediction.
// Included by LOAD_Assets.c and by the focused roster test.

static int LOAD_PrepareRaceField(struct LOAD_Roster *roster, int gameMode1, s32 cupID, int playerCount)
{
	int mode = g_config.botSelectionMode;
	LOAD_RosterPrepareAvailable(roster, playerCount, mode, MM_Characters_IsCharacterUnlocked);
	if (mode == BOT_SELECTION_RANDOM_CUSTOM && roster->count == 0)
	{
		LOAD_RosterRelease(roster);
		LOAD_RosterPrepareAvailable(roster, playerCount, BOT_SELECTION_DEFAULT, MM_Characters_IsCharacterUnlocked);
	}
	return RaceField_ConfiguredRacerCount(gameMode1, cupID, playerCount, g_config.extendedMultiplayer,
	                                      g_config.raceKartCount, roster->count);
}

int LOAD_PredictRaceFieldSize(int gameMode1, s32 cupID, int playerCount)
{
	struct LOAD_Roster roster;
	int racers = LOAD_PrepareRaceField(&roster, gameMode1, cupID, playerCount);
	LOAD_RosterRelease(&roster);
	return racers;
}

static void LOAD_ShuffleRoster(struct LOAD_Roster *roster)
{
	for (int i = roster->count - 1; i > 0; i--)
	{
		int swapIndex = (u32)RngDeadCoed(&sdata->advRng) % (i + 1);
		struct LOAD_RosterEntry entry = roster->entries[i];
		roster->entries[i] = roster->entries[swapIndex];
		roster->entries[swapIndex] = entry;
	}
}

static b32 LOAD_ShouldPreserveRandomBotRoster(void)
{
	struct GameTracker *gGT = sdata->gGT;
	b32 cupRace = (gGT->gameMode1 & ADVENTURE_CUP) != 0 || (gGT->gameMode2 & CUP_ANY_KIND) != 0;

	return cupRace && gGT->cup.trackIndex > 0;
}

static int LOAD_SelectRaceBots(int playerCount, int previousCount)
{
	struct GameTracker *gGT = sdata->gGT;
	struct LOAD_Roster roster;
	int racerCount = LOAD_PrepareRaceField(&roster, gGT->gameMode1, gGT->cup.cupID, playerCount);
	const b32 random = roster.mode != BOT_SELECTION_PREDETERMINED;
	int next = playerCount;
	// Keep the eligible prefix in later cup rounds so points remain attached to
	// the same racers. A restart reuses the loaded models without selecting again.
	if (random && LOAD_ShouldPreserveRandomBotRoster())
	{
		while (next < racerCount && next < previousCount && LOAD_RosterRetainDriver(&roster, next))
		{
			next++;
		}
	}
	if (random && next < racerCount)
	{
		LOAD_ShuffleRoster(&roster);
	}

	// A random draw races any member of each family; predetermined bots stay retail.
	for (int i = 0; i < roster.count && next < racerCount; i++)
	{
		struct LOAD_RosterEntry entry = roster.entries[i];
		if (random)
		{
			entry = LOAD_RosterMember(&entry, (int)((u32)RngDeadCoed(&sdata->advRng) % (u32)LOAD_RosterMemberCount(&entry)));
		}
		LOAD_RosterSelectDriver(&entry, next++);
	}
	LOAD_RosterRelease(&roster);
	return next;
}
