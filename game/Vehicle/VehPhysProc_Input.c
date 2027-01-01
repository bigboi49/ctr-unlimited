#include <common.h>

enum
{
	VEH_PHYS_PROC_JUMP_BUTTON_MASK = BTN_R1 | BTN_L1,
	VEH_PHYS_PROC_DEFAULT_DRIFT_BUTTON = BTN_R1,
	VEH_PHYS_PROC_JUMP_BUFFER_FRAMES = 10,
	VEH_PHYS_PROC_STICK_CENTER = 0x80,
	VEH_PHYS_PROC_REVERSE_STICK_THRESHOLD = 100,
};

// Supply only the held accelerator to the local driving calculation. Keep
// remapped inputs, button edges, menu controls and manual revs intact. The
// mask uses the same rev/overheat window as the starting grid.
static bool VehPhysProc_CanAutoAccelerate(const struct GameTracker *game, const struct Driver *driver, const struct GamepadBuffer *pad)
{
	if (driver->driverID >= game->numPlyrCurrGame || driver->drivingAI.enabled ||
	    (driver->actionsFlagSet & (ACTION_BOT | ACTION_RACE_FINISHED)) || game->boolDemoMode ||
	    driver->kartState == KS_MASK_GRABBED || driver->kartState == KS_ENGINE_REVVING ||
	    (game->gameMode1 & (LOADING | MAIN_MENU | GAME_CUTSCENE | ADVENTURE_ARENA | START_OF_RACE | END_OF_RACE | PAUSE_ALL)) ||
	    game->trafficLightsTimer > 0 || !pad->ptrControllerPacket || pad->ptrControllerPacket->plugged != PLUGGED ||
	    (pad->buttonsHeldCurrFrame & (BTN_SQUARE_one | BTN_DOWN)))
	{
		return false;
	}

	// The right stick controls variable throttle in both directions. Match
	// the left stick's reverse engagement and its lower release threshold.
	if (VehPhysJoystick_ReturnToRest(pad->stickRY, VEH_PHYS_PROC_STICK_CENTER, NULL) != 0)
	{
		return false;
	}
	const int down = VehPhysJoystick_ReturnToRest(pad->stickLY, VEH_PHYS_PROC_STICK_CENTER, NULL);
	return down < VEH_PHYS_PROC_REVERSE_STICK_THRESHOLD && !(down > 0 && (driver->actionsFlagSet & ACTION_REVERSING_ENGINE));
}

static u32 VehPhysProc_JumpInput(struct Driver *driver, u32 tapped, u32 held, int rainCloudEffect, u32 actions)
{
	const u32 jumpTapped = tapped & VEH_PHYS_PROC_JUMP_BUTTON_MASK;
	if (jumpTapped != 0 && driver->kartState != KS_DRIFTING)
	{
		driver->buttonUsedToStartDrift = jumpTapped == VEH_PHYS_PROC_JUMP_BUTTON_MASK
		                                    ? VEH_PHYS_PROC_DEFAULT_DRIFT_BUTTON : jumpTapped;
		if (rainCloudEffect != RAIN_CLOUD_EFFECT_JUMP_LOCKOUT)
		{
			driver->jump_TenBuffer = VEH_PHYS_PROC_JUMP_BUFFER_FRAMES;
			return actions | ACTION_JUMP_BUTTON_HELD;
		}
		return actions;
	}
	if ((held & VEH_PHYS_PROC_JUMP_BUTTON_MASK) != 0 && rainCloudEffect != RAIN_CLOUD_EFFECT_JUMP_LOCKOUT)
	{
		if ((actions & ACTION_JUMP_BUTTON_HELD) == 0)
		{
			driver->jump_TenBuffer = VEH_PHYS_PROC_JUMP_BUFFER_FRAMES;
		}
		return actions | ACTION_JUMP_BUTTON_HELD;
	}
	if (driver->jump_TenBuffer > 0)
	{
		driver->jump_TenBuffer = 0;
	}
	return actions & ~ACTION_JUMP_BUTTON_HELD;
}
