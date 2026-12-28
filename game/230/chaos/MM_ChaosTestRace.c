#include <common.h>
#include "MM_ChaosTestRace.h"

enum
{
	CHAOS_TEST_DURATION_SECONDS = 5,
	CHAOS_TEST_INTERVAL_SECONDS = 10,
};

// Developer shortcut: Start on an effect launches an Arcade race.
void MM_ChaosTestRace_Start(ChaosEffectId effect)
{
	struct GameTracker *gGT = sdata->gGT;
	sdata->chaosSettings = (struct ChaosSettings){
		.durationSeconds = CHAOS_TEST_DURATION_SECONDS,
		.triggerIntervalSeconds = CHAOS_TEST_INTERVAL_SECONDS,
		.trigger = CHAOS_TRIGGER_INTERVAL,
		.armed = true,
		.enabledCount = 1,
	};
	sdata->chaosSettings.effects[effect] = true;
	MM_TITLE_MENU_STATE = TITLE_MENU_STATE_IN_MENU;
	sdata->newLoad.previousMenu = NULL;
	MM_Title_CameraReset();
	MM_Title_KillThread();
	MM_QuickRace_SetupRace();
	gGT->podiumRewardID = NOFUNC;
	RECTMENU_ClearInput();
	sdata->ptrDesiredMenu = NULL;
	RECTMENU_Hide(&sdata->chaosMenu.menu);
	MainRaceTrack_RequestLoad(CRASH_COVE);
}

