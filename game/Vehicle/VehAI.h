#ifndef VEH_AI_H
#define VEH_AI_H

#include <common.h>
#include "VehStages.h"
#include "VehAIStyle.h"

static inline u32 VehAI_NextRandom(u32 *state)
{
	u32 value = *state;
	if (!value)
	{
		value = 0x9e3779b9u;
	}
	value ^= value << 13;
	value ^= value >> 17;
	value ^= value << 5;
	*state = value;
	return value;
}

static inline u32 VehAI_Random(struct Driver *driver)
{
	return VehAI_NextRandom(&driver->drivingAI.decisionRng);
}

static inline int VehAI_AngleDelta(int target, int current)
{
	return ((target - current + ANG_PI) & (ANG_TWO_PI - 1)) - ANG_PI;
}

static inline Vec3 VehAI_Position(const struct Driver *driver)
{
	return (Vec3){driver->posCurr.x / 256, driver->posCurr.y / 256, driver->posCurr.z / 256};
}

static inline bool VehAI_KeepSuperFire(const struct Driver *driver)
{
	// Original CTR super-pad fire is replaced by an ordinary boost off-pad.
	// Bank reserves before the pad and avoid voluntarily downgrading its fire.
	return driver->const_SacredFireSpeed > 0 && driver->fireSpeedCap > driver->const_SacredFireSpeed && driver->reserves > 512 &&
	       !(driver->stepFlagSet & COLL_STEP_TRIGGER_SUPER_TURBO_PAD);
}

bool VehAI_CrowdedLanding(const struct Driver *driver);

enum
{
	VEH_AI_NAV_JUMP = 0x400,
	VEH_AI_NAV_RAMP = 0x10,
	VEH_AI_STICK_CENTER = 128
};
// Retail stores approximate speed in a signed halfword. Super pads can wrap
// it while the kart is still moving forward; distinguish that from reversing
// using the actual world velocity. Read-only perception, never a physics fix.
static inline int VehAI_ForwardSpeed(const struct Driver *driver)
{
	const int speed = driver->speedApprox;
	if (speed >= 0)
	{
		return speed;
	}
	const int64_t forward = (int64_t)driver->velocity.x * rsin(driver->angle) + (int64_t)driver->velocity.z * rcos(driver->angle);
	// A slow rebound can briefly point the opposite way to the previous
	// speed sample. Only unwrap when there is substantial forward motion.
	return forward > ((int64_t)8192 << 12) ? (u16)speed : speed;
}
// Leave headroom between the normal Super Hard spread (79..85) and
// Ultra Hard (97..100). League profiles can opt in per driving skill.
enum { VEH_AI_EXPERT_ABILITY = 94 };
static inline bool VehAI_ExpertTurn(const struct Driver *driver)
{
	return driver->drivingAI.abilitiesReady && driver->drivingAI.abilities.turning >= VEH_AI_EXPERT_ABILITY;
}
static inline bool VehAI_ExpertSlide(const struct Driver *driver)
{
	return driver->drivingAI.abilitiesReady && driver->drivingAI.abilities.powerslide >= VEH_AI_EXPERT_ABILITY;
}
struct Driver *VehAI_Spawn(int driverID, int path);
struct Driver *VehAI_MissileTarget(const struct Driver *driver);
void VehAI_Enable(struct Driver *driver, int path);
const char *VehAI_DifficultyName(void);
enum DifficultyLevel VehAI_CurrentDifficulty(void);
void VehAI_ArcadeGrid(struct GameTracker *game);
void VehAI_DrawArcadeProfiles(VehAIRaceProfile *const *fresh, int count, u32 *rng, enum DifficultyLevel difficulty);
const VehAIRaceProfile *VehAI_RaceProfile(const struct Driver *driver);
// Call after spawning to supply a league/profile override. Copied into the
// driver; rescue and checkpoints preserve it, a new race generates defaults.
void VehAI_SetAbilities(struct Driver *driver, VehAIAbilities abilities);
// Both modes bind a prepared snapshot. Keep the same input stream through
// rescues and use the identity seed for persistent passing preference.
static inline void VehAI_BindProfile(struct Driver *driver, const VehAIRaceProfile *profile,
                                     VehAIAbilities abilities, VehAIStyle style)
{
	VehAI_SetAbilities(driver, abilities);
	driver->drivingAI.style = style;
	driver->drivingAI.personaSeed = driver->drivingAI.decisionRng = profile->raceSeed;
	driver->drivingAI.skillBias = 0;
	driver->drivingAI.preferredSide = profile->seed & 1 ? 1 : -1;
}
VehAIAbilities VehAI_GetAbilities(const struct Driver *driver);
int VehAI_ShortcutChance(const struct Driver *driver, int difficulty);
const char *VehAI_TacticName(const struct Driver *driver);
const char *VehAI_SlideDecision(const struct Driver *driver);
typedef struct
{
	Vec3 target, further;
	int error, bend;
	bool guided;
	int previewBend, previewDistance;
	bool manoeuvre;
	int plannedSpeed;
	bool waitingForFruit;
} VehAIObservation;
VehAIObservation VehAI_Observe(const struct Driver *driver);

void VehAI_UpdateAll(struct GameTracker *game);

void VehAI_RunStage(struct GameTracker *game, int stage);

static inline void VehAI_Reset(struct Driver *driver)
{
	const u32 seed = driver->drivingAI.personaSeed;
	const u32 decisionRng = driver->drivingAI.decisionRng;
	const s8 bias = driver->drivingAI.skillBias, side = driver->drivingAI.preferredSide;
	const VehAIAbilities abilities = driver->drivingAI.abilities;
	const VehAIStyle style = driver->drivingAI.style;
	const bool abilitiesReady = driver->drivingAI.abilitiesReady;
	memset(&driver->drivingAI, 0, sizeof(driver->drivingAI));
	driver->drivingAI.personaSeed = seed;
	driver->drivingAI.decisionRng = decisionRng;
	driver->drivingAI.skillBias = bias;
	driver->drivingAI.preferredSide = side;
	driver->drivingAI.abilities = abilities;
	driver->drivingAI.style = style;
	driver->drivingAI.abilitiesReady = abilitiesReady;
	driver->drivingAI.enabled = true;
	driver->drivingAI.steer = VEH_AI_STICK_CENTER;
}

static inline void VehAI_ResetForSpawn(struct Driver *driver, bool newRace)
{
	const s16 attemptLap = driver->drivingAI.roadAttemptLap;
	const u8 rescuePlan = driver->drivingAI.rescuePlan, rescueTicks = driver->drivingAI.rescueTicks;
	const u16 attempts = driver->drivingAI.shortcutAttempts, successes = driver->drivingAI.shortcutSuccesses, aborts = driver->drivingAI.shortcutAborts;
	VehAI_Reset(driver);
	if (newRace)
	{
		driver->drivingAI.personaSeed = 0;
		driver->drivingAI.abilitiesReady = false;
		driver->drivingAI.style = (VehAIStyle){0};
	}
	else
	{
		// A mask rescue resets controls, not the race's learned failed approach
		// or its telemetry. The whole driver is still snapshot-owned.
		driver->drivingAI.rescuePlan = rescuePlan;
		driver->drivingAI.rescueTicks = rescueTicks;
		driver->drivingAI.slideCooldown = VehAI_ExpertTurn(driver) && rescuePlan != 3 ? 60 : 0;
		driver->drivingAI.roadAttemptLap = attemptLap;
		driver->drivingAI.shortcutAttempts = attempts;
		driver->drivingAI.shortcutSuccesses = successes;
		driver->drivingAI.shortcutAborts = aborts;
	}
}

static inline struct GamepadBuffer VehAI_GetInput(const struct Driver *driver)
{
	if ((driver->actionsFlagSet & ACTION_RACE_FINISHED) && VehStages_Get(GAME_TRACKER))
	{
		// Brake normally on the runout. Releasing at low speed prevents
		// the reverse input from carrying a stopped kart back over the line.
		struct GamepadBuffer finish = {0};
		finish.stickLX = finish.stickLY = finish.stickRX = finish.stickRY = VEH_AI_STICK_CENTER;
		if (VehAI_ForwardSpeed(driver) > 550) { finish.buttonsHeldCurrFrame = BTN_SQUARE; }
		return finish;
	}
	if (!driver->drivingAI.enabled && driver->driverID < len(GAMEPADS->gamepad))
	{
		return GAMEPADS->gamepad[driver->driverID];
	}
	struct GamepadBuffer pad = {0};
	pad.stickLX = pad.stickLY = pad.stickRX = pad.stickRY = VEH_AI_STICK_CENTER;
	if (driver->drivingAI.enabled)
	{
		pad.stickLX = driver->drivingAI.steer;
		pad.buttonsHeldCurrFrame = driver->drivingAI.held;
		pad.buttonsTapped = driver->drivingAI.held & ~driver->drivingAI.previousHeld;
		pad.buttonsReleased = driver->drivingAI.previousHeld & ~driver->drivingAI.held;
		pad.buttonsHeldPrevFrame = driver->drivingAI.previousHeld;
		// Only the driving manoeuvre requests the stick. A rear item
		// uses the down button alone and must not engage reverse.
		if (driver->drivingAI.reverseTicks || driver->drivingAI.arc.airBrake)
		{
			pad.stickLY = 255;
		}
	}
	return pad;
}

#endif
