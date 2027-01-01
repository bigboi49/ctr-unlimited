#include <common.h>
#include <platform/native_launch.h>
#include <game/twin-turbo/TwinTurbo.h>
#include <game/custom-characters/character_policy.h>
#include <game/custom-characters/character_podium.h>
#include <platform/native_log.h>

// ---------------------------------------------------------------------------
// Development aid hack. Enabled by the "Quick Race" option in the
// Developer Hacks section;
//
// Reaching a race from a cold boot means the intro, then five menus: mode, race
// type, player count, difficulty, character, track. While enabled, R3 in the main
// menu skips all of it and drops straight into a 1P arcade race in Crash
// Cove as Crash, on the easiest bot difficulty and the default lap count.
// ---------------------------------------------------------------------------

// Leaves the main menu through the shared title transition, so the fade-out, camera
// reset and title thread teardown match every other route out of the menu. MM_Title
// loads the level once the transition has finished.
void MM_QuickRace_RequestStart(struct RectMenu *mainMenu)
{
	if (!g_config.quickRace)
	{
		return;
	}

	// funcPtr also runs with RECTMENU_FUNC_STATE_INPUT on the frame a row is
	// confirmed, which is the player already committed to a menu flow.
	if (mainMenu->funcState != RECTMENU_FUNC_STATE_UPDATE)
	{
		return;
	}

	// Set for as long as a submenu of the main menu is open.
	if ((mainMenu->state & DRAW_NEXT_MENU_IN_HIERARCHY) != 0)
	{
		return;
	}

	// IN_MENU is the only state where the main menu is fully faded in and idle. It
	// also excludes the intro and a race this hack already sent on its way.
	if (MM_TITLE_MENU_STATE != TITLE_MENU_STATE_IN_MENU)
	{
		return;
	}

	if (NativeLaunch_TakePendingCharacterSelect())
	{
        // The no-driver controller check exercises the actual Arcade row
        // and all its submenus instead of jumping to the assembly view.
        if (NativeLaunch_Get()->twinCheck && !NativeLaunch_Get()->character[0])
        {
            for (int i=0;mainMenu->rows[i].stringIndex!=RECTMENU_STRING_NONE;i++)
            {
                if (mainMenu->rows[i].stringIndex==LNG_ARCADE)
                {
                    mainMenu->funcState=RECTMENU_FUNC_STATE_INPUT;
                    mainMenu->rowSelected=i;
                    return;
                }
            }
            return;
        }
		MM_QuickRace_SetupRace();
		CustomCharacter_BackupSelections();
		MM_TITLE_MENU_STATE = TITLE_MENU_STATE_EXITING;
		MM_DESIRED_MENU_INDEX = MM_EXIT_ROUTE_CHARACTER_SELECT;
		return;
	}

	if (!NativeLaunch_TakePendingRace() && (GAMEPADS->anyoneTapped & BTN_R3) == 0)
	{
		return;
	}

	MM_TITLE_MENU_STATE = TITLE_MENU_STATE_EXITING;
	MM_DESIRED_MENU_INDEX = MM_EXIT_ROUTE_QUICK_RACE;
}

// Builds the race state the menu flow would have produced. Only driver slot 0 is
// set: a 1P race fills the rest of the grid with bots during the load.
void MM_QuickRace_SetupRace(void)
{
	struct GameTracker *gGT = GAME_TRACKER;

	// The main menu clears these before every row selection, and this route skips it.
	gGT->gameMode1 &= ~(BATTLE_MODE | ADVENTURE_MODE | TIME_TRIAL | ADVENTURE_ARENA | ARCADE_MODE | ADVENTURE_CUP);
	gGT->gameMode2 &= ~CUP_ANY_KIND;
	gGT->gameMode1 |= ARCADE_MODE;

	// Single race, three laps, easiest bots, Crash.
	gGT->numPlyrNextGame = 1;
	gGT->numLaps = MM_DEFAULT_LAP_COUNT;
	gGT->arcadeDifficulty = MM_CUP_DIFFICULTY_SPEED[0]; // o is easy
	GAME_CHARACTER_IDS[0] = CRASH_BANDICOOT;
	CustomCharacter_ClearDriversFrom(0);
	const struct NativeLaunchOptions *launch = NativeLaunch_Get();
    if (launch->testCharacterSelect) { gGT->numPlyrNextGame = (u8)launch->previewPlayers; }
	gGT->leagueRace = false;
	gGT->spectatorRace = launch->testRace && launch->spectateOnly && !launch->validationSplit;
	if (launch->validationSplit && !launch->twinLocal)
	{
		gGT->numPlyrNextGame = 2;
		GAME_CHARACTER_IDS[1] = NEO_CORTEX;
	}
	gGT->trialFieldSeed = gGT->spectatorRace ? (u16)launch->trialFieldSeed : 0;
	if (launch->testRace) { gGT->arcadeDifficulty = launch->difficulty; }
	if (launch->trafficFieldSeed)
	{
		// Seed the regular roster/personality and roulette streams once. Item
		// rolls still depend on the actual order of pickups and current ranks.
		const u32 seed = (u32)launch->trafficFieldSeed;
		sdata->advRng = (struct RngDeadCoedState){seed * 0x9e3779b9u, seed * 0x85ebca6bu};
		sdata->randomNumber = seed;
	}
	if (launch->validationTrial)
	{
		gGT->gameMode1 &= ~ARCADE_MODE;
		gGT->gameMode1 |= TIME_TRIAL;
		sdata->boolReplayHumanGhost = 0;
		// Match the ordinary track-select setup: an empty human ghost still
		// owns a header, even when no replay has been selected.
		sdata->ptrGhostTapePlaying = MEMPACK_AllocHighMem(0x3e00, NULL);
		if (sdata->ptrGhostTapePlaying)
		{
			memset(sdata->ptrGhostTapePlaying, 0, 0x3e00);
		}
	}
	if ((launch->testRace || launch->testCharacterSelect) && launch->character[0] != '\0')
	{
		const struct NativeCharacterMetadata *entry = NativeCharacterLibrary_Find(launch->character);
		int base = entry != NULL ? CustomCharacter_GetBaseID(entry->base) : CustomCharacter_GetBaseID(launch->character);
		if (base >= 0)
		{
			GAME_CHARACTER_IDS[0] = (s16)base;
			CustomCharacter_Select(0, entry);
		}
		else { Platform_LogWarn("[Test Race] Character '%s' unavailable; using Crash\n", launch->character); }
	}

    Twin_Quit();
    if (launch->twinRider[0])
    {
        const struct NativeCharacterMetadata *rider=NativeCharacterLibrary_Find(launch->twinRider);
        int base=CustomCharacter_GetBaseID(rider ? rider->base : launch->twinRider);
        struct CharacterReference ref={base,rider ? rider->identity : NULL};
        if (Twin_Eligible(ref) && Twin_Eligible(Character_FromDriver(0)))
        {
            Twin_Select(launch->twinLocal ? TWIN_LOCAL : launch->twinRide ? TWIN_RIDE : TWIN_WITH_AI);
            if (launch->twinBody) { g_twin.body=launch->twinBody-1; }
            Twin_ChooseRider(ref);
            if (launch->testCharacterSelect)
            {
                gGT->numPlyrNextGame=2;
                g_twin.quickGarage=true;
                GAME_CHARACTER_IDS[1]=(s16)base;
                CustomCharacter_Select(1,rider);
            }
        }
        else { Platform_LogWarn("[Twin Turbo] Rider unavailable, retaining single race\n"); }
    }

	// A fresh event timer, as QueueLoadTrack gives every non-battle race that
	// reaches it through the menus.
	gGT->originalEventTime = TITLE_INITIAL_EVENT_TIME;

	// An idle main menu launches demo races by itself, and the flag outlives them.
	// Left set, it would take the camera and the input away in the requested race.
	gGT->boolDemoMode = 0;

	if (launch->testPodium)
	{
		// Preview the real ceremony without awarding progress or running a cup.
		gGT->gameMode1 = ARCADE_MODE | ADVENTURE_ARENA;
		gGT->gameMode2 = 0;
		gGT->podiumRewardID = STATIC_BIG1;
		gGT->podium_modelIndex_First = (u8)(STATIC_CRASHDANCE + GAME_CHARACTER_IDS[0]);
		gGT->podium_modelIndex_Second = STATIC_CRASHDANCE;
		gGT->podium_modelIndex_Third = STATIC_CORTEXDANCE;
		gGT->podium_modelIndex_tawna = STATIC_TAWNA2;
		gGT->podium_secondPlaceCelebrates = false;
		CustomCharacter_ClearPodium();
		CustomCharacter_CapturePodium(0, 0);
	}
}
