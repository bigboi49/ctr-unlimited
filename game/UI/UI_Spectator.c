#include <common.h>
#include <game/CAM/CAM_Spectator.h>
#include <game/Vehicle/VehAI.h>
#include <spectator_race.h>

void UI_Spectator_Draw(struct Driver *driver)
{
	// These 3D HUD models are queued after the 2D HUD. Their own ticks reveal
	// them normally again as soon as the viewer returns to the player.
	struct Driver *human = GAME_TRACKER->drivers[0];
	if (human->instFruitDisp)
	{
		human->instFruitDisp->flags |= HIDE_MODEL;
	}
	if (human->instBigNum)
	{
		human->instBigNum->flags |= HIDE_MODEL;
		if (human->instBigNum->thread->childThread)
		{
			human->instBigNum->thread->childThread->inst->flags |= HIDE_MODEL;
		}
	}
	char line[128];
	struct GameTracker *g = GAME_TRACKER;
	const int center = g->pushBuffer[0].rect.x + g->pushBuffer[0].rect.w / 2;
	int lap = driver->lapIndex + 1;
	if (lap > g->numLaps)
	{
		lap = g->numLaps;
	}
	if (CAM_Spectator_View() == SPECTATOR_CHASE)
	{
		snprintf(line, sizeof(line), "SPECTATING RACER %d  %s", driver->driverID + 1, CAM_Spectator_Automatic() ? "AUTO" : "HOLD");
	}
	else
	{
		snprintf(line, sizeof(line), "%s   %d RACERS   %s", CAM_Spectator_ViewName(), CAM_Spectator_GroupCount(), CAM_Spectator_Automatic() ? "AUTO" : "HOLD");
	}
	DecalFont_DrawLine(line, center, 12, FONT_SMALL, JUSTIFY_CENTER | ORANGE);
	snprintf(line, sizeof(line), "POSITION %d   LAP %d/%d   WUMPA %d%s", driver->driverRank + 1, lap, g->numLaps, driver->numWumpas,
	         (driver->actionsFlagSet & ACTION_RACE_FINISHED) ? "  FINISHED" : "");
	DecalFont_DrawLine(line, center, 26, FONT_SMALL, JUSTIFY_CENTER | WHITE);
	int path = driver->botData.botPath;
	if (driver->drivingAI.roadArea)
	{
		snprintf(line, sizeof(line), "%s   %s   %s %d", VehAI_DifficultyName(), VehAI_TacticName(driver), driver->drivingAI.roadPhase ? "JUMP ROUTE" : "ROAD",
		         driver->drivingAI.roadArea);
	}
	else
	{
		snprintf(line, sizeof(line), "%s   %s   PATH %d", VehAI_DifficultyName(), VehAI_TacticName(driver), path + 1);
	}
	DecalFont_DrawLine(line, center, 40, FONT_SMALL, JUSTIFY_CENTER | WHITE);
	snprintf(line, sizeof(line), "STEER %d  %s%s%s  RESERVES %d", driver->drivingAI.steer - 128, (driver->drivingAI.held & BTN_SQUARE) ? "BRAKE " : "",
	         driver->drivingAI.reverseTicks ? "REVERSE " : "", driver->kartState == KS_DRIFTING ? "DRIFT" : "DRIVE", driver->reserves);
	DecalFont_DrawLine(line, center, 165, FONT_SMALL, JUSTIFY_CENTER | WHITE);
	if (g_config.nitroKartGauge && CAM_Spectator_View() == SPECTATOR_CHASE)
	{
		UI_DrawNitroGauge(driver, &GAME_TRACKER->pushBuffer[0].rect, 185);
	}
	else
	{
		UI_DrawClassicSlideMeter(center - 24, 185, driver);
	}
	DecalFont_DrawLine("[ / ] RACER   INSERT VIEW   BACKSLASH AUTO", center, 192, FONT_SMALL, JUSTIFY_CENTER | ORANGE);
}
