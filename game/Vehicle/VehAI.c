#include <common.h>
#include "VehAI.h"
#include "VehRev.h"
#include "VehAIProfile.h"
#include <spectator_race.h>
#include "VehAIItems.h"
#include "VehAICombat.h"
#include "VehStages.h"
#include "VehAIWorld.h"
#include "VehAIRoad.h"
#include "VehAIArc.h"
#include "VehAIManoeuvre.h"
#include <platform/native_perf.h>
#include <platform/native_launch.h>
#include <platform/custom-tracks/native_track_registry.h>
#include <platform/custom-tracks/native_track_library.h>
#include <math.h>

enum
{
	VEH_AI_ROUTE_SEARCH_BACK = 8,
	VEH_AI_ROUTE_SEARCH_AHEAD = 48,
	VEH_AI_STUCK_TICKS = 55,
	VEH_AI_REVERSE_TICKS = 42,
	VEH_AI_REVERSE_STRAIGHT_TICKS = 20,
	VEH_AI_LOOKAHEAD_MAX = 800,
	VEH_AI_STEER_DEADZONE = 48,
	VEH_AI_STEER_RANGE = 79,
	VEH_AI_STRAIGHT_TOLERANCE = 10,
	VEH_AI_COAST_ERROR = 650,
	VEH_AI_COAST_SPEED = 1800,
	VEH_AI_MIN_PROGRESS = 5,
	VEH_AI_HOP_STUCK_TICKS = 15,
	VEH_AI_HOP_ALIGNMENT = 500,
	VEH_AI_REJOIN_HEIGHT = 200,
	VEH_AI_REJOIN_HEIGHT_WEIGHT = 64,
	VEH_AI_SLIDE_HOP_TICKS = 50,
	VEH_AI_SLIDE_MAX_CORNER = 330,
	VEH_AI_SLIDE_MAX_ERROR = 300,
	VEH_AI_SLIDE_ABORT_ERROR = 500,
	VEH_AI_SLIDE_MAX_HEIGHT = 120,
	VEH_AI_NAV_RECOVERY = 0x4000,
	VEH_AI_NAV_KILLPLANE = 0x200,
	VEH_AI_RECOVERY_HOP_INTERVAL = 30,
	VEH_AI_IMPACT_LOCK = 255,
	VEH_AI_RESTART_TICKS = 36,
	VEH_AI_RESTART_ALIGN = 270,
	VEH_AI_RESTART_NOSE = 210,
	VEH_AI_STALL_HOP_WINDOW = 3,
	VEH_AI_STALL_HOP_DISTANCE = 320,
	VEH_AI_REJOIN_LINE_RADIUS = 800,
	VEH_AI_NO_PROGRESS_TICKS = 120,
	VEH_AI_PROGRESS_DISTANCE = 50,
	VEH_AI_REJOIN_CHECKPOINT_WINDOW = 8,
	VEH_AI_PERSONALITY_SPREAD = 4,
	VEH_AI_LANE_STEP = 24,
	VEH_AI_PASS_COMMIT_TICKS = 24,
	VEH_AI_TURN_HOP_COOLDOWN = 18,
	VEH_AI_JUDGEMENT_MIN_TICKS = 64,
	VEH_AI_JUDGEMENT_VARIATION_TICKS = 80,
	VEH_AI_SLIDE_CHECK_INTERVAL = 6,
	VEH_AI_SLIDE_PREVIEW_TICKS = 18,
	VEH_AI_SLIDE_STEER_TICKS = 12,
	VEH_AI_SLIDE_PREVIEW_STEPS = 3,
	VEH_AI_SLIDE_RETRY_TICKS = 12,
	VEH_AI_RAMP_ALIGNMENT = 300,
	VEH_AI_RAMP_LINE_DISTANCE = 280,
	VEH_AI_SLIDE_EXIT_ERROR = 220,
	VEH_AI_RESERVE_BUFFER = 2400,
	VEH_AI_PLAN_MIN_TICKS = 6,
	VEH_AI_PLAN_HALF_WIDTH = 640,
	VEH_AI_PLAN_SAMPLE_STEP = 180,
	VEH_AI_NAV_PAD = 0x1,
	VEH_AI_NAV_SUPER_PAD = 0x100,
	VEH_AI_REV_MARGIN = 512,
	VEH_AI_REV_FINAL_CHARGE = 448,
	VEH_AI_HOP_PREVIEW_TICKS = 10,
};

// Controller skills, never vehicle stats or leader-relative targets. Boost
// timing is the fraction of the real warning window left before tapping.
typedef struct
{
	const char *name;
	int lookahead, fullSteerError, brakeError, brakeCorner, brakeSpeedPercent;
	int slideMinCorner, slideMinError, slideCooldown, slideChance, doubleChance, tripleChance, windowPercent, reactionTicks;
	bool turnHops;
	int lineError, lapseChance;
	bool adaptiveSlides;
	int tntReaction, tntTapInterval, tntMissChance;
	int rampLeadTicks, rampMissChance;
	bool straightSlides;
	int itemInterval, itemChance;
} VehAISkill;

static const VehAISkill s_vehAISkills[DIFFICULTY_COUNT] = {
    [DIFFICULTY_EASY] = {"EASY", 250, 256, 300, 360, 75, 100, 80, 60, 0, 0, 0, 75, 10, false, 90, 24, true, 24, 12, 48, 5, 45, false, 60, 65},
    [DIFFICULTY_NORMAL] = {"NORMAL", 290, 248, 360, 420, 90, 60, 50, 30, 40, 35, 10, 40, 7, false, 60, 16, true, 15, 8, 30, 4, 25, false, 42, 78},
    [DIFFICULTY_HARD] = {"HARD", 330, 220, 420, 480, 100, 20, 20, 2, 100, 100, 100, 22, 4, true, 24, 4, true, 8, 4, 12, 3, 12, false, 28, 90},
    [DIFFICULTY_SUPER_HARD] = {"SUPER HARD", 350, 220, 420, 480, 100, 12, 12, 2, 100, 100, 100, 15, 3, true, 20, 4, true, 5, 3, 6, 2, 5, true, 20, 96},
    [DIFFICULTY_ULTRA_HARD] = {"ULTRA HARD", 370, 220, 420, 480, 100, 0, 0, 2, 100, 100, 100, 10, 2, true, 12, 3, true, 2, 2, 2, 2, 1, true, 14, 99},
};

// Current control intent, exposed read-only to race diagnostics. These frame
// values are refreshed before slide steering and never serialized as physics.
static const char *s_vehAISlideDecision[RACE_FIELD_CONFIG_MAX_RACERS];
static VehAIObservation s_vehAIObservation[RACE_FIELD_CONFIG_MAX_RACERS];
VehAIObservation VehAI_Observe(const struct Driver *driver)
{
	return driver->driverID < len(s_vehAIObservation) ? s_vehAIObservation[driver->driverID] : (VehAIObservation){0};
}
const char *VehAI_SlideDecision(const struct Driver *driver)
{
	return driver->driverID < len(s_vehAISlideDecision) && s_vehAISlideDecision[driver->driverID] ? s_vehAISlideDecision[driver->driverID] : "DRIVE";
}

static void VehAI_InitAbilities(struct Driver *driver);

static void VehAI_InitPersonality(struct Driver *driver)
{
	if (driver->drivingAI.personaSeed)
	{
		return;
	}
	u32 seed = (u32)RngDeadCoed(&sdata->advRng) ^ ((u32)(driver->driverID + 1) * 0x9e3779b9u);
	if (SpectatorRace_TrialField(GAME_TRACKER))
	{
		// Repeatable driving variation, independent of the camera and
		// cosmetic RNG. Never change the character's actual engine.
		seed = (u32)GAME_TRACKER->trialFieldSeed * 0x85ebca6bu ^ ((u32)(driver->driverID + 1) * 0x9e3779b9u);
	}
	if (!seed)
	{
		seed = 1;
	}
	driver->drivingAI.personaSeed = driver->drivingAI.decisionRng = seed;
	driver->drivingAI.skillBias = (s8)(VehAI_Random(driver) % (2 * VEH_AI_PERSONALITY_SPREAD + 1)) - VEH_AI_PERSONALITY_SPREAD;
	driver->drivingAI.preferredSide = (VehAI_Random(driver) & 1) ? 1 : -1;
	// Explicit practice only. Preserve the regular seeded field for paired
	// regression tests and never replace a League driver's saved strengths.
	if (SpectatorRace_TrialField(GAME_TRACKER) && NativeLaunch_Get()->perfectAI)
	{
		driver->drivingAI.skillBias = 0;
		VehAI_SetAbilities(driver, (VehAIAbilities){100, 100, 100, 100, 100, 100, 100, 100});
	}
	else if (!driver->drivingAI.abilitiesReady)
	{
		VehAI_InitAbilities(driver);
	}
}

enum DifficultyLevel VehAI_CurrentDifficulty(void)
{
	enum DifficultyLevel difficulty = sdata->advDifficulty;
	if (GAME_TRACKER->gameMode1 & (ARCADE_MODE | TIME_TRIAL))
	{
		const int selected = GAME_TRACKER->arcadeDifficulty;
		difficulty = selected >= ARCADE_DIFFICULTY_ULTRA_HARD   ? DIFFICULTY_ULTRA_HARD
		             : selected >= ARCADE_DIFFICULTY_SUPER_HARD ? DIFFICULTY_SUPER_HARD
		             : selected >= ARCADE_DIFFICULTY_HARD       ? DIFFICULTY_HARD
		             : selected >= ARCADE_DIFFICULTY_NORMAL     ? DIFFICULTY_NORMAL
		                                                        : DIFFICULTY_EASY;
	}
	if (difficulty < 0 || difficulty >= DIFFICULTY_COUNT)
	{
		difficulty = DIFFICULTY_NORMAL;
	}
	if (!GAME_TRACKER->leagueRace && (GAME_TRACKER->gameMode2 & CHEAT_SUPERHARD) && difficulty != DIFFICULTY_ULTRA_HARD)
	{
		difficulty = DIFFICULTY_SUPER_HARD;
	}
	return difficulty;
}

static const VehAISkill *VehAI_Skill(void)
{
	return &s_vehAISkills[VehAI_CurrentDifficulty()];
}

static const struct
{
	enum DifficultyLevel difficulty;
	int value;
} s_vehAIAbilityTiers[] = {{DIFFICULTY_EASY, 0}, {DIFFICULTY_NORMAL, 35}, {DIFFICULTY_HARD, 65}, {DIFFICULTY_SUPER_HARD, 82}, {DIFFICULTY_ULTRA_HARD, 100}};

void VehAI_SetAbilities(struct Driver *driver, VehAIAbilities abilities)
{
	u8 *values = (u8 *)&abilities;
	for (int i = 0; i < sizeof(abilities); i++)
	{
		values[i] = values[i] > 100 ? 100 : values[i];
	}
	driver->drivingAI.abilities = abilities;
	driver->drivingAI.abilitiesReady = true;
}

VehAIAbilities VehAI_GetAbilities(const struct Driver *driver)
{
	return driver->drivingAI.abilities;
}

static void VehAI_InitAbilities(struct Driver *driver)
{
	const int difficulty = (int)(VehAI_Skill() - s_vehAISkills);
	int anchor = 0;
	for (int i = 0; i < len(s_vehAIAbilityTiers); i++)
	{
		if (s_vehAIAbilityTiers[i].difficulty == difficulty)
		{
			anchor = s_vehAIAbilityTiers[i].value;
		}
	}
	VehAIAbilities abilities;
	u8 *values = (u8 *)&abilities;
	u32 random = driver->drivingAI.personaSeed;
	for (int i = 0; i < sizeof(abilities); i++)
	{
		VehAI_NextRandom(&random);
		const int value = anchor + (int)(random % 7) - 3;
		values[i] = value < 0 ? 0 : value > 100 ? 100 : value;
	}
	if (difficulty == DIFFICULTY_EASY)
	{
		abilities.powerslide = abilities.shortcuts = 0;
	}
	VehAI_SetAbilities(driver, abilities);
}

static int VehAI_AbilityBracket(int value)
{
	int lower = 0;
	while (lower < DIFFICULTY_COUNT - 2 && value > s_vehAIAbilityTiers[lower + 1].value)
	{
		lower++;
	}
	return lower;
}

static int VehAI_AbilityField(int value, size_t offset)
{
	const int lower = VehAI_AbilityBracket(value);
	const int a = *(const int *)((const char *)&s_vehAISkills[s_vehAIAbilityTiers[lower].difficulty] + offset);
	const int b = *(const int *)((const char *)&s_vehAISkills[s_vehAIAbilityTiers[lower + 1].difficulty] + offset);
	return (int)lroundf(a + (b - a) * (float)(value - s_vehAIAbilityTiers[lower].value) /
	                            (s_vehAIAbilityTiers[lower + 1].value - s_vehAIAbilityTiers[lower].value));
}

static const VehAISkill *VehAI_SkillFor(const struct Driver *driver)
{
	const VehAISkill *preset = VehAI_Skill();
	if (!driver->drivingAI.abilitiesReady || driver->driverID >= RACE_FIELD_CONFIG_MAX_RACERS)
	{
		return preset;
	}
	// Derived cache only: restoring a driver's abilities reconstructs the same
	// settings. No decisions, RNG or borrowed track pointers live here.
	static VehAISkill cache[RACE_FIELD_CONFIG_MAX_RACERS];
	static VehAIAbilities keys[RACE_FIELD_CONFIG_MAX_RACERS];
	static const VehAISkill *presets[RACE_FIELD_CONFIG_MAX_RACERS];
	const int id = driver->driverID;
	VehAIAbilities abilities = driver->drivingAI.abilities;
	// Route knowledge and steering precision scale independently. Key the
	// cache on the effective steering value, including after a restart.
	const VehAIRaceProfile *profile = VehAI_RaceProfile(driver);
	if (profile)
	{
		abilities.turning = profile->precision;
	}
	if (presets[id] == preset && !memcmp(&keys[id], &abilities, sizeof(abilities)))
	{
		return &cache[id];
	}
	VehAISkill result = *preset;
#define VEH_AI_ABILITY_FIELD(field, dimension) result.field = VehAI_AbilityField(abilities.dimension, offsetof(VehAISkill, field))
	VEH_AI_ABILITY_FIELD(lookahead, turning);
	VEH_AI_ABILITY_FIELD(fullSteerError, turning);
	VEH_AI_ABILITY_FIELD(brakeError, turning);
	VEH_AI_ABILITY_FIELD(brakeCorner, turning);
	VEH_AI_ABILITY_FIELD(brakeSpeedPercent, turning);
	VEH_AI_ABILITY_FIELD(slideMinCorner, powerslide);
	VEH_AI_ABILITY_FIELD(slideMinError, powerslide);
	VEH_AI_ABILITY_FIELD(slideCooldown, powerslide);
	VEH_AI_ABILITY_FIELD(slideChance, powerslide);
	VEH_AI_ABILITY_FIELD(doubleChance, powerslide);
	VEH_AI_ABILITY_FIELD(tripleChance, powerslide);
	VEH_AI_ABILITY_FIELD(windowPercent, boostTiming);
	VEH_AI_ABILITY_FIELD(reactionTicks, traffic);
	VEH_AI_ABILITY_FIELD(lineError, consistency);
	VEH_AI_ABILITY_FIELD(lapseChance, consistency);
	VEH_AI_ABILITY_FIELD(tntReaction, jumps);
	VEH_AI_ABILITY_FIELD(tntTapInterval, jumps);
	VEH_AI_ABILITY_FIELD(tntMissChance, jumps);
	VEH_AI_ABILITY_FIELD(rampLeadTicks, jumps);
	VEH_AI_ABILITY_FIELD(rampMissChance, jumps);
	VEH_AI_ABILITY_FIELD(itemInterval, items);
	VEH_AI_ABILITY_FIELD(itemChance, items);
#undef VEH_AI_ABILITY_FIELD
	result.turnHops = abilities.turning >= (s_vehAIAbilityTiers[1].value + s_vehAIAbilityTiers[2].value) / 2;
	result.straightSlides = abilities.powerslide >= (s_vehAIAbilityTiers[2].value + s_vehAIAbilityTiers[3].value) / 2;
	keys[id] = abilities;
	presets[id] = preset;
	cache[id] = result;
	return &cache[id];
}

int VehAI_ShortcutChance(const struct Driver *driver, int difficulty)
{
	const int chance[DIFFICULTY_COUNT] = {
	    [DIFFICULTY_EASY] = 0, [DIFFICULTY_NORMAL] = 20, [DIFFICULTY_HARD] = 65, [DIFFICULTY_SUPER_HARD] = 85, [DIFFICULTY_ULTRA_HARD] = 97};
	if (difficulty < 0 || difficulty >= DIFFICULTY_COUNT)
	{
		return 0;
	}
	if (!driver->drivingAI.abilitiesReady)
	{
		return chance[difficulty];
	}
	const int value = driver->drivingAI.abilities.shortcuts;
	if (value == 100 && !driver->drivingAI.style.enabled) { return 100; }
	const int lower = VehAI_AbilityBracket(value);
	const int base = chance[s_vehAIAbilityTiers[lower].difficulty] + (chance[s_vehAIAbilityTiers[lower + 1].difficulty] - chance[s_vehAIAbilityTiers[lower].difficulty]) *
	                                                           (value - s_vehAIAbilityTiers[lower].value) /
	                                                           (s_vehAIAbilityTiers[lower + 1].value - s_vehAIAbilityTiers[lower].value);
	return VehAIStyle_ShortcutChance(driver, base);
}

const char *VehAI_DifficultyName(void)
{
	return VehAI_Skill()->name;
}

const char *VehAI_TacticName(const struct Driver *driver)
{
	static const char *names[] = {"FOLLOW", "PASS", "AVOID", "YIELD"};
	return driver->drivingAI.tactic < len(names) ? names[driver->drivingAI.tactic] : names[0];
}

static int VehAI_SlideCooldown(const struct Driver *driver, const VehAISkill *skill)
{
	int cooldown = skill->slideCooldown - driver->drivingAI.skillBias / 2;
	const VehAIRaceProfile *profile = VehAI_RaceProfile(driver);
	if (profile && profile->chainRecovery)
	{
		return profile->chainRecovery;
	}
	return VehAI_ExpertSlide(driver) ? 1 : cooldown < 2 ? 2 : cooldown;
}

static bool VehAI_ChooseSlide(struct Driver *driver, const VehAISkill *skill)
{
	if (!skill->slideChance)
	{
		return false;
	}
	const int bias = driver->drivingAI.skillBias;
	// Recognising an opening is easier than committing to all three boosts.
	// Route clearance and exit checks can still cut a planned chain short.
	const int gap = driver->drivingAI.style.enabled ? driver->drivingAI.style.slideGap : 0;
	const VehAIRaceProfile *profile = VehAI_RaceProfile(driver);
	const int entryChance = profile ? profile->entryChance : skill->slideChance + bias - gap * 3 / 4;
	if ((int)(VehAI_Random(driver) % 100) >= entryChance)
	{
		// Declining a window must cost time. Rolling again every tick
		// would turn even a small chance into near-certain entry.
		int wait = profile && profile->entryChance >= 80 ? 7 : 12;
		if (profile && profile->chainRecovery && profile->chainRecovery + 4 < wait)
		{
			// Quick setups can spot the next opening on a short run-up.
			wait = profile->chainRecovery + 4;
		}
		driver->drivingAI.slideCooldown = wait + VehAI_Random(driver) % (wait + 1);
		return false;
	}
	const int roll = VehAI_Random(driver) % 100;
	const int triple = profile ? profile->tripleChance : skill->tripleChance ? skill->tripleChance + bias / 2 - gap * 3 / 2 : 0;
	const int twice = profile ? profile->doubleChance : skill->doubleChance ? skill->doubleChance + bias - gap * 2 / 3 : 0;
	driver->drivingAI.slideGoal = roll < triple ? 3 : roll < twice ? 2 : 1;
	// Timing varies per slide, while remaining inside the real boost window.
	driver->drivingAI.slideWindowPercent = (u8)(skill->windowPercent - bias + (int)(VehAI_Random(driver) % 7) - 3);
	return true;
}

static bool VehAI_HasExit(Vec3 target, Vec3 further)
{
	// The last two lookahead samples clamp to the same endpoint on a
	// short plan. Its zero vector has no heading and cannot be an apex.
	return abs(further.x - target.x) + abs(further.z - target.z) >= 64;
}

static Vec3 VehAI_OffsetTarget(Vec3 target, float sideX, float sideZ, int offset)
{
	target.x += (int)(sideX * offset);
	target.z += (int)(sideZ * offset);
	return target;
}

static void VehAI_Judgement(struct Driver *driver, const VehAISkill *skill)
{
	if (driver->drivingAI.judgementTicks > 0)
	{
		driver->drivingAI.judgementTicks--;
		return;
	}
	driver->drivingAI.judgementTicks = VEH_AI_JUDGEMENT_MIN_TICKS + VehAI_Random(driver) % VEH_AI_JUDGEMENT_VARIATION_TICKS;
	const VehAIStyle *style = &driver->drivingAI.style;
	const int pressure = style->enabled && (driver->lapIndex + 1 == GAME_TRACKER->numLaps || driver->thTrackingMe)
	                         ? (100 - style->composure) / 14 : 0;
	const bool lapse = (int)(VehAI_Random(driver) % 100) < skill->lapseChance - driver->drivingAI.skillBias + pressure;
	int lineError = skill->lineError + (style->enabled ? (70 - style->line) / 5 : 0);
	const bool precise = driver->drivingAI.abilities.consistency == 100 && !style->enabled;
	const VehAIRaceProfile *profile = VehAI_RaceProfile(driver);
	if (profile && !lapse)
	{
		// Experienced racers reproduce the learned line more closely.
		const int focus = (2 * profile->skills.talent.consistency + style->line + style->composure) / 4;
		if (focus > 80)
		{
			lineError = lineError * (100 - focus) / 20;
		}
	}
	const int spread = precise ? 0 : (lineError - driver->drivingAI.skillBias) * (lapse ? 2 : 1);
	driver->drivingAI.lineBias = (s16)((int)(VehAI_Random(driver) % (2 * spread + 1)) - spread);
	driver->drivingAI.reactionDelay = precise ? 0 : lapse ? 4 + VehAI_Random(driver) % 5 : VehAI_Random(driver) % 3;
	// Confidence changes which imperfect gaps seem worth trying. Physical
	// floor/wall checks still apply; mistakes are inputs, never forced damage.
	driver->drivingAI.riskTolerance = 100 + (driver->drivingAI.personaSeed % 9) * 5 + (!precise && lapse ? 30 : 0);
	if (style->enabled) { driver->drivingAI.riskTolerance += (style->risk - 50) / 3; }
}

static float VehAI_PadValue(const struct Driver *driver, u32 pad)
{
	return pad & COLL_STEP_TRIGGER_SUPER_TURBO_PAD ? 220 : pad & COLL_STEP_TRIGGER_TURBO_PAD ? (driver->reserves < VEH_AI_RESERVE_BUFFER ? 140 : 60) : 0;
}

bool VehAI_CrowdedLanding(const struct Driver *driver)
{
	// A landing uses the immediate approach rather than the longer exit.
	return VehAI_TrafficWithin(driver, 1000);
}

static int VehAI_PlanOffset(float offset)
{
	return (int)fmaxf(-VEH_AI_PLAN_HALF_WIDTH, fminf(VEH_AI_PLAN_HALF_WIDTH, offset));
}

static Vec3 VehAI_PlanTraffic(struct Driver *driver, Vec3 position, Vec3 target, Vec3 road, Vec3 exit, bool allow, const VehAISkill *skill)
{
	float dx = target.x - road.x, dz = target.z - road.z, length = sqrtf(dx * dx + dz * dz);
	if (length < 1)
	{
		return target;
	}
	const float forwardX = dx / length, forwardZ = dz / length;
	const float sideX = forwardZ, sideZ = -forwardX;
	if (driver->drivingAI.commitTicks > 0)
	{
		driver->drivingAI.commitTicks--;
	}
	if (driver->drivingAI.tacticTicks > 0)
	{
		driver->drivingAI.tacticTicks--;
	}
	if (!allow)
	{
		driver->drivingAI.laneTarget = driver->drivingAI.laneOffset = 0;
		driver->drivingAI.yieldAction = VEH_AI_KEEP_THROTTLE;
		driver->drivingAI.tactic = VEH_AI_FOLLOW;
		return target;
	}
	if (!driver->drivingAI.tacticTicks)
	{
		// Bounded, staggered local planning; no full mesh search per kart/tick.
		int interval = skill->reactionTicks - driver->drivingAI.skillBias / 4 + (driver->driverID & 1) + driver->drivingAI.reactionDelay;
		driver->drivingAI.tacticTicks = interval < VEH_AI_PLAN_MIN_TICKS ? VEH_AI_PLAN_MIN_TICKS : interval;
		const float travel = hypotf(target.x - position.x, target.z - position.z);
		const float step = fmaxf(20, abs(VehAI_ForwardSpeed(driver)) / 256.0f);
		const int horizon = (int)fmaxf(6, fminf(18, travel / step));
		const float lateral = (position.x - road.x) * sideX + (position.z - road.z) * sideZ;
		const float ahead = (target.x - position.x) * forwardX + (target.z - position.z) * forwardZ;
		const float angle = driver->angle * (6.28318530718f / ANG_TWO_PI);
		const float facing = sinf(angle) * forwardX + cosf(angle) * forwardZ;
		const float sideways = sinf(angle) * sideX + cosf(angle) * sideZ;
		const int natural = VehAI_PlanOffset(lateral + (facing > .5f ? sideways * ahead / facing : 0));
		const float exitForward = (exit.x - position.x) * forwardX + (exit.z - position.z) * forwardZ;
		const float exitSide = (exit.x - position.x) * sideX + (exit.z - position.z) * sideZ;
		const int chord = VehAI_PlanOffset(lateral + (exitForward > 1 ? exitSide * ahead / exitForward : 0) + driver->drivingAI.lineBias);
		const Vec3 pickupBase[] = {position, target, exit};
		Vec3 pickupCurve[3];
		const VehAIPickup pickup = VehAIWorld_Pickup(driver, pickupBase, len(pickupBase));
		const bool seekPickup = VehAIWorld_PickupCurve(pickup, pickupBase, len(pickupBase), pickupCurve);
		const int pickupOffset = seekPickup ? VehAI_PlanOffset((pickupCurve[1].x - target.x) * sideX + (pickupCurve[1].z - target.z) * sideZ) : 0;
		// Candidates follow the kart's actual approach and corner exit, rather
		// than assigning one of three recorded lanes. The recording supplies
		// progress gates; connected road clearance decides usable local space.
		const int offsets[] = {driver->drivingAI.laneTarget,
		                       VehAI_PlanOffset(lateral),
		                       natural,
		                       chord,
		                       0,
		                       VehAI_PlanOffset(chord - VEH_AI_PLAN_SAMPLE_STEP),
		                       VehAI_PlanOffset(chord + VEH_AI_PLAN_SAMPLE_STEP),
		                       VehAI_PlanOffset(chord - 2 * VEH_AI_PLAN_SAMPLE_STEP),
		                       VehAI_PlanOffset(chord + 2 * VEH_AI_PLAN_SAMPLE_STEP),
		                       -VEH_AI_PLAN_HALF_WIDTH,
		                       VEH_AI_PLAN_HALF_WIDTH,
		                       pickupOffset};
		const VehAIRisk center = VehAIWorld_Risk(driver, position, target, horizon);
		VehAIRisk bestRisk = center;
		float bestScore = 1e20f;
		int bestOffset = 0;
		bool found = false;
		const float exitLength = hypotf(exit.x - target.x, exit.z - target.z);
		for (int i = 0; i < len(offsets); i++)
		{
			bool duplicate = false;
			for (int j = 0; j < i; j++)
			{
				duplicate |= offsets[i] == offsets[j];
			}
			if (duplicate)
			{
				continue;
			}
			const int offset = offsets[i];
			const Vec3 candidate = VehAI_OffsetTarget(target, sideX, sideZ, offset);
			const Vec3 departure =
			    exitLength > 1 ? VehAI_OffsetTarget(exit, (exit.z - target.z) / exitLength, -(exit.x - target.x) / exitLength, offset / 2) : exit;
			const int approach = ratan2(candidate.x - position.x, candidate.z - position.z);
			const int leaving = ratan2(departure.x - candidate.x, departure.z - candidate.z);
			const int correction = VehAI_AngleDelta(approach, driver->angle);
			const VehAIRisk risk = offset ? VehAIWorld_Risk(driver, position, candidate, horizon) : center;
			float score = risk.cost + risk.contactCost * VehAIStyle_ContactWeight(driver) + abs(correction) * .07f + abs(VehAI_AngleDelta(leaving, approach)) * .09f;
			// See a prop beyond the immediate target before entering its lane.
			score += VehAIWorld_Risk(driver, candidate, departure, horizon).cost * .5f;
			const Vec3 midpoint = {(position.x + candidate.x) / 2, (position.y + candidate.y) / 2, (position.z + candidate.z) / 2};
			const float routeLength = hypotf(candidate.x - position.x, candidate.z - position.z) + hypotf(departure.x - candidate.x, departure.z - candidate.z);
			const int terrainScale = (VehAIWorld_TerrainScale(midpoint) + VehAIWorld_TerrainScale(candidate)) / 2;
			if (terrainScale < 256)
			{
				score += (256 - terrainScale) * (VehAIWorld_CanCarryOffroad(driver, routeLength) ? .2f : 4.0f);
			}
			score -= VehAI_PadValue(driver, VehAIWorld_BoostAt(candidate) | VehAIWorld_BoostAt(midpoint));
			const Vec3 pickupPath[] = {position, candidate, departure};
			score -= VehAIWorld_PickupReward(driver, pickup, pickupPath, len(pickupPath)) * 12;
			score += (hypotf(candidate.x - position.x, candidate.z - position.z) + hypotf(departure.x - candidate.x, departure.z - candidate.z)) * .025f;
			score += abs(offset - driver->drivingAI.laneTarget) * .015f + abs(offset - driver->drivingAI.lineBias) * .005f;
			// Keep an efficient path through the exit. Otherwise the cheap
			// heading correction rewards following our own drift sideways,
			// moving the target toward the edge again at every planning step.
			score += abs(offset - chord) * .1f;
			if (driver->kartState == KS_DRIFTING && correction * (driver->multDrift < 0 ? -1 : 1) < 0)
			{
				// Countersteering can flatten a drift, but cannot reverse it.
				score += abs(correction) * .15f;
			}
			if (offset * driver->drivingAI.preferredSide < 0)
			{
				score += 2;
			}
			if (driver->drivingAI.commitTicks && offset * driver->drivingAI.laneTarget < 0)
			{
				score += VehAIStyle_CommitCost(driver, 35);
			}
			if (score >= bestScore || !VehAIWorld_ClearCorridor(position, candidate) || !VehAIWorld_ClearCorridor(candidate, departure))
			{
				continue;
			}
			// Prefer room to keep steering/boosting, rather than a tyre-width
			// path that passes the binary collision test but hugs the wall.
			if (!VehAIWorld_ClearSlideCorridor(position, candidate) || !VehAIWorld_ClearSlideCorridor(candidate, departure))
			{
				continue;
			}
			found = true;
			bestScore = score;
			bestOffset = offset;
			bestRisk = risk;
		}
		if (bestOffset && bestOffset != driver->drivingAI.laneTarget && center.cost > 1)
		{
			driver->drivingAI.commitTicks = VEH_AI_PASS_COMMIT_TICKS;
		}
		driver->drivingAI.laneTarget = (s16)bestOffset;
		driver->drivingAI.yieldAction = VEH_AI_KEEP_THROTTLE;
		driver->drivingAI.tactic = bestOffset && center.cost > 1 ? (center.traffic ? VEH_AI_PASS : VEH_AI_AVOID) : VEH_AI_FOLLOW;
		const int tolerance = driver->drivingAI.riskTolerance ? driver->drivingAI.riskTolerance : 120;
		if (bestRisk.cost > tolerance && !bestRisk.insideHazard)
		{
			driver->drivingAI.tactic = VEH_AI_YIELD;
			driver->drivingAI.yieldAction = bestRisk.imminent ? VEH_AI_BRAKE : VEH_AI_COAST;
		}
		// Selecting an empty lane does not move the kart into it. Check its
		// observed momentum while it turns, particularly beside biting hazards.
		const Vec3 motion = {(driver->posCurr.x - driver->posPrev.x) / 256, (driver->posCurr.y - driver->posPrev.y) / 256,
		                     (driver->posCurr.z - driver->posPrev.z) / 256};
		if (abs(motion.x) + abs(motion.z) < 300)
		{
			const Vec3 projected = {position.x + motion.x * 8, position.y + motion.y * 8, position.z + motion.z * 8};
			const VehAIRisk momentum = VehAIWorld_Risk(driver, position, projected, 8);
			if (momentum.imminent && !momentum.insideHazard && momentum.cost > tolerance)
			{
				driver->drivingAI.tactic = VEH_AI_YIELD;
				driver->drivingAI.yieldAction = VEH_AI_BRAKE;
			}
		}
		if (!found)
		{
			driver->drivingAI.laneTarget = 0;
			// A failed search is not clearance. Marked jump commitments bypass
			// this ground planner; ordinary corners must slow before a wall.
			if (!VehAIWorld_ClearCorridor(position, target))
			{
				driver->drivingAI.tactic = VEH_AI_YIELD;
				driver->drivingAI.yieldAction = VEH_AI_BRAKE;
			}
			else if (!VehAIWorld_ClearCorridor(target, exit))
			{
				driver->drivingAI.tactic = VEH_AI_YIELD;
				driver->drivingAI.yieldAction = VEH_AI_COAST;
			}
		}
	}
	int delta = driver->drivingAI.laneTarget - driver->drivingAI.laneOffset;
	const int laneStep =
	    driver->drivingAI.tactic == VEH_AI_AVOID ? (int)fmaxf(VEH_AI_LANE_STEP, fminf(96, abs(VehAI_ForwardSpeed(driver)) / 256.0f)) : VEH_AI_LANE_STEP;
	if (delta > laneStep)
	{
		delta = laneStep;
	}
	if (delta < -laneStep)
	{
		delta = -laneStep;
	}
	driver->drivingAI.laneOffset += (s16)delta;
	return VehAI_OffsetTarget(target, sideX, sideZ, driver->drivingAI.laneOffset);
}

static u32 VehAI_YieldInput(const struct Driver *driver, Vec3 position, Vec3 target, int speed, int error)
{
	// Brake doubles as reverse at low speed. A prolonged yield can pin a
	// kart even after the space immediately in front of it is clear.
	if (driver->drivingAI.stuckTicks >= 10 && speed < VEH_AI_COAST_SPEED &&
	    driver->kartState == KS_NORMAL && abs(error) < VEH_AI_HOP_ALIGNMENT)
	{
		const float reach = fminf(1, 240 / fmaxf(1, hypotf(target.x - position.x, target.z - position.z)));
		const Vec3 step = {position.x + (int)((target.x - position.x) * reach),
		                   position.y + (int)((target.y - position.y) * reach),
		                   position.z + (int)((target.z - position.z) * reach)};
		if (VehAIWorld_ClearCorridor(position, step) && !VehAIWorld_Risk(driver, position, step, 8).imminent)
		{
			return BTN_CROSS;
		}
	}
	if (driver->drivingAI.yieldAction == VEH_AI_BRAKE)
	{
		return BTN_SQUARE;
	}
	// A blocked exit can request coasting while the approach is clear.
	// Uphill, a slow pack rolls back together and never reaches that exit.
	// An unclear exit can be the far side of a bank. At walking pace
	// advance to the verified target instead of coasting to a stop forever.
	const bool crawl = VehAI_ExpertTurn(driver) && driver->drivingAI.roadArea && abs(error) < 300;
	if (speed < VEH_AI_COAST_SPEED && (target.y > position.y || crawl) && abs(error) < VEH_AI_HOP_ALIGNMENT &&
	    driver->kartState == KS_NORMAL && VehAIWorld_ClearCorridor(position, target))
	{
		return BTN_CROSS;
	}
	return 0;
}

static bool VehAI_CornerTooFast(const struct Driver *driver, Vec3 position, Vec3 target, Vec3 further, int error)
{
	const float ax = target.x - position.x, az = target.z - position.z;
	const float bx = further.x - target.x, bz = further.z - target.z;
	const float a = hypotf(ax, az), b = hypotf(bx, bz), chord = hypotf(ax + bx, az + bz);
	const float cross = fabsf(ax * bz - az * bx);
	if (a < 100 || b < 100 || chord < 100 || cross < 1 || abs(error) < 60 || driver->const_TurnRate == 0)
	{
		return false;
	}
	// Curvature through the approach and exit predicts the turn before the
	// kart faces the wall. Use this kart's steering ability, never a track ID.
	const float radius = a * b * chord / (2 * cross);
	const float limit = fmaxf(driver->const_Speed_ClassStat * .55f, radius * driver->const_TurnRate * (6.28318530718f / ANG_TWO_PI) * 256);
	return VehAI_ForwardSpeed(driver) > limit + 800;
}

static bool VehAI_NeedsBrake(const struct Driver *driver, int error, int corner)
{
	const VehAISkill *skill = VehAI_SkillFor(driver);
	// A bend in the distance is not a reason to brake while still aligned on
	// its approach. Slow only when the steering correction also warrants it.
	return abs(VehAI_ForwardSpeed(driver)) > driver->const_Speed_ClassStat * skill->brakeSpeedPercent / 100 &&
	       (abs(error) > skill->brakeError || (corner > skill->brakeCorner && abs(error) > VEH_AI_SLIDE_MAX_ERROR));
}

static int VehAI_Wrap(int value, int count)
{
	value %= count;
	return value < 0 ? value + count : value;
}


struct Driver *VehAI_Spawn(int driverID, int path)
{
	struct Thread *thread = PROC_BirthWithObject(SIZE_RELATIVE_POOL_BUCKET(sizeof(struct Driver), NONE, LARGE, ROBOT), NULL, 0, 0);
	if (!thread)
	{
		return NULL;
	}
	VehBirth_NonGhost(thread, driverID);
	struct Driver *driver = thread->object;
	GAME_TRACKER->drivers[driverID] = driver;
	driver->botData.botPath = path;
	driver->botData.botNavFrame = sdata->NavPath_ptrNavFrameArray[path];
	VehAI_Reset(driver);
	VehBirth_TeleportSelf(driver, VEH_BIRTH_SPAWN_RACE_START, 0);
	GAME_TRACKER->numBotsNextGame++;
	return driver;
}

void VehAI_Enable(struct Driver *driver, int path)
{
	driver->botData.botPath = path;
	driver->botData.botNavFrame = sdata->NavPath_ptrNavFrameArray[path];
	VehAI_Reset(driver);
	driver->drivingAI.personaSeed = 0;
}

static Vec3 VehAI_LookAhead(const struct NavFrame *route, int count, int index, float distance)
{
	for (int step = 0; step < count; step++)
	{
		const struct NavFrame *a = &route[index], *b = &route[(index + 1) % count];
		if (VehStages_Discontinuity(VehStages_Get(GAME_TRACKER), index))
		{
			// Aim through the opening along the approach rather than steering
			// over an imaginary cross-dungeon segment.
			const int yaw = a->rot[1] * 16;
			return (Vec3){a->pos.x + (int)(distance * rsin(yaw) / 4096), a->pos.y,
			              a->pos.z + (int)(distance * rcos(yaw) / 4096)};
		}
		float dx = b->pos.x - a->pos.x, dz = b->pos.z - a->pos.z;
		float length = sqrtf(dx * dx + dz * dz);
		if (length > 0 && distance <= length)
		{
			float t = distance / length;
			return (Vec3){a->pos.x + (int)(dx * t), a->pos.y + (int)((b->pos.y - a->pos.y) * t), a->pos.z + (int)(dz * t)};
		}
		distance -= length;
		index = (index + 1) % count;
	}
	return (Vec3){route[index].pos.x, route[index].pos.y, route[index].pos.z};
}

// A ray to a much lower landing cuts through the takeoff floor. For a
// grounded rejoin on a marked room route, test the opening at kart height
// instead. Keep the regular recovery when either side runs into a post.
static bool VehAI_OpenDrop(Vec3 position, Vec3 road, Vec3 landing)
{
	if (road.y - landing.y < 500 || abs(position.y - road.y) > 125) { return false; }
	const float dx = landing.x - position.x, dz = landing.z - position.z;
	const float distance = hypotf(dx, dz);
	if (distance < 80 || distance > 1000) { return false; }
	const int sideX = (int)(80.f * dz / distance), sideZ = (int)(-80.f * dx / distance);
	for (int i = -1; i <= 1; i++)
	{
		Vec3 end = {landing.x + i * sideX, position.y, landing.z + i * sideZ};
		if (!VehAIWorld_ClearShot(position, end) || !VehAIWorld_ClearShot(end, position)) { return false; }
	}
	return true;
}

// On a room route, the usual racing lookahead can be on the far side
// of a pillar. Test a short rejoin at wheel height, including the previous
// lane segment when the nearest point is behind a rail. Only aim the kart.
static Vec3 VehAI_RejoinRoom(const struct NavFrame *route, int count, int closest, float along,
                            Vec3 position, float lookahead, Vec3 road)
{
	// A short lateral return onto a turbo pad sends a kart across the
	// road before it can straighten. Aim beyond the pad when that longer
	// diagonal has room for both tyres. A blocked exit still uses the
	// ordinary short rejoin below. Only probe after a substantial deviation.
	const float lateral = hypotf(position.x-road.x,position.z-road.z);
	if (lateral > 185)
	{
		const Vec3 entry = VehAI_LookAhead(route,count,closest,along+lookahead);
		const Vec3 approach = VehAI_LookAhead(route,count,closest,along+230);
		if (VehAIWorld_BoostAt(entry) || VehAIWorld_BoostAt(approach) || VehAIWorld_BoostAt(road))
		{
			const float distance = fminf(1150, fmaxf(600, 2.0f*lateral));
			const Vec3 exit = VehAI_LookAhead(route,count,closest,along+distance);
			if (VehAIWorld_ClearCorridor(position,exit) && VehAIWorld_ClearShot(exit,position)) { return exit; }
		}
	}
	const int offsets[] = { 0, -2, -5, -9, -14 };
	for (int i=0; i<len(offsets); i++)
	{
		const int index=VehAI_Wrap(closest+offsets[i],count);
		const float ahead=i==0 ? along+lookahead : 0;
		Vec3 aim=VehAI_LookAhead(route,count,index,ahead);
		Vec3 start=position, end=aim;
		start.y-=62;
		end.y-=62;
		if (VehAIWorld_ClearShot(start,end) && VehAIWorld_ClearShot(end,start)) { return aim; }
	}
	// When every segment is behind a long rail, run alongside it
	// towards its entry instead of pressing the nose into the same wall.
	// Look for a reachable opening farther ahead before retreating. On a
	// dense guide, five samples can be shorter than a single kart length.
	// Do not aim through a wall or leap across a missing floor to get there.
	for (int distance = 320; distance <= 960; distance += 320)
	{
		const Vec3 ahead = VehAI_LookAhead(route, count, closest, along + distance);
		if (VehAIWorld_ClearCorridor(position, ahead) && VehAIWorld_ClearShot(ahead, position))
		{
			return ahead;
		}
	}
	const Vec3 parallel = VehAI_LookAhead(route, count, closest, along + 390);
	const Vec3 alongside = {position.x + parallel.x - road.x, position.y, position.z + parallel.z - road.z};
	if (VehAIWorld_ClearCorridor(position, alongside) && VehAIWorld_ClearShot(alongside, position))
	{
		return alongside;
	}
	Vec3 prior=VehAI_LookAhead(route,count,VehAI_Wrap(closest-5,count),0);
	Vec3 escape={position.x+prior.x-road.x, position.y, position.z+prior.z-road.z};
	return VehAIWorld_ClearShot(position,escape) ? escape : road;
}

static bool VehAI_RecoveryAhead(const struct NavFrame *route, int count, int index, float along)
{
	float remaining = along + VEH_AI_LOOKAHEAD_MAX;
	for (int step = 0; step < count && remaining >= 0; step++)
	{
		const struct NavFrame *a = &route[index], *b = &route[(index + 1) % count];
		if (VehStages_Discontinuity(VehStages_Get(GAME_TRACKER), index)) { return false; }
		if ((a->flags | b->flags) & VEH_AI_NAV_RECOVERY)
		{
			return true;
		}
		const float dx = b->pos.x - a->pos.x, dz = b->pos.z - a->pos.z;
		remaining -= sqrtf(dx * dx + dz * dz);
		index = (index + 1) % count;
	}
	return false;
}

// Project onto the route, not just its sampled vertices. Retail recordings can
// leave two thousand units between samples; aiming from the previous vertex
// would otherwise put the steering target behind a kart halfway along one.
static int VehAI_FindSegment(const struct NavFrame *route, int count, int first, int last, Vec3 position, float heightWeight, bool skipRecovery, int checkpoint,
                             float *along, float *height)
{
	float nearest = 1e30f;
	int closest = -1;
	const struct TrackStages *course = VehStages_Get(GAME_TRACKER);
	for (int candidate = first; candidate <= last; candidate++)
	{
		int i = VehAI_Wrap(candidate, count);
		if (VehStages_Discontinuity(course, i)) { continue; }
		if (checkpoint >= 0 && GAME_TRACKER->level1 && GAME_TRACKER->level1->cnt_restart_points > 0)
		{
			const int checkpoints = GAME_TRACKER->level1->cnt_restart_points;
			int difference = abs((int)route[i].goBackCount - checkpoint);
			if (difference > checkpoints / 2)
			{
				difference = checkpoints - difference;
			}
			// Nearby opposing lanes can belong to entirely different parts of
			// the lap. They are not recovery candidates across a divider.
			if (difference > VEH_AI_REJOIN_CHECKPOINT_WINDOW)
			{
				continue;
			}
		}
		if (skipRecovery && ((route[i].flags | route[(i + 1) % count].flags) & VEH_AI_NAV_RECOVERY))
		{
			continue;
		}
		const SVec3 a = route[i].pos, b = route[(i + 1) % count].pos;
		float dx = b.x - a.x, dz = b.z - a.z;
		float length2 = dx * dx + dz * dz;
		float t = length2 > 0 ? ((position.x - a.x) * dx + (position.z - a.z) * dz) / length2 : 0;
		if (t < 0)
		{
			t = 0;
		}
		if (t > 1)
		{
			t = 1;
		}
		float y = a.y + (b.y - a.y) * t;
		float ex = a.x + dx * t - position.x, ey = y - position.y, ez = a.z + dz * t - position.z;
		// Airborne NAV samples store kill-plane heights, sometimes -16000,
		// rather than the road. They still describe the intended XZ trajectory.
		const bool killplane = (route[i].flags | route[(i + 1) % count].flags) & VEH_AI_NAV_KILLPLANE;
		float distance = ex * ex + (killplane ? 0 : heightWeight * ey * ey) + ez * ez;
		if (distance < nearest)
		{
			nearest = distance;
			closest = i;
			*along = sqrtf(length2) * t;
			*height = y;
		}
	}
	return closest;
}

typedef struct
{
	struct NavFrame *route;
	int path, count, index;
	float along, height;
} VehAIRouteChoice;

static float VehAI_RouteScore(const struct Driver *driver, VehAIRouteChoice choice, Vec3 position)
{
	const Vec3 road = VehAI_LookAhead(choice.route, choice.count, choice.index, choice.along);
	const Vec3 target = VehAI_LookAhead(choice.route, choice.count, choice.index, choice.along + 700);
	const Vec3 exit = VehAI_LookAhead(choice.route, choice.count, choice.index, choice.along + 1200);
	const int heading = ratan2(target.x - position.x, target.z - position.z);
	const int bend = abs(VehAI_AngleDelta(ratan2(exit.x - target.x, exit.z - target.z), heading));
	float score = abs(VehAI_AngleDelta(heading, driver->angle)) * .3f + bend * .2f;
	score += (abs(road.x - position.x) + abs(road.z - position.z)) * .25f;
	score += VehAIWorld_Risk(driver, position, target, 12).cost;
	float remaining = choice.along + 1400;
	for (int step = 0, index = choice.index; step < choice.count && remaining > 0; step++, index = (index + 1) % choice.count)
	{
		const struct NavFrame *a = &choice.route[index], *b = &choice.route[(index + 1) % choice.count];
		// Recorded turbo flags are hints only; verify a physical pad exists.
		if (a->flags & (VEH_AI_NAV_PAD | VEH_AI_NAV_SUPER_PAD))
		{
			const float value = VehAI_PadValue(driver, VehAIWorld_BoostAt((Vec3){a->pos.x, a->pos.y, a->pos.z}));
			if (value > 0)
			{
				score -= value;
				break;
			}
		}
		const float dx = b->pos.x - a->pos.x, dz = b->pos.z - a->pos.z;
		remaining -= sqrtf(dx * dx + dz * dz);
	}
	return score;
}

// Editor branches have corresponding station numbers even on different
// elevations. A kart already on the other bank should follow that bank to
// its merge, instead of aiming back at a distant point on the upper shelf.
static VehAIRouteChoice VehAI_NearestBank(VehAIRouteChoice current, Vec3 position)
{
	const Vec3 at = VehAI_LookAhead(current.route, current.count, current.index, current.along);
	const float dx = at.x - position.x, dz = at.z - position.z, dy = current.height - position.y;
	float distance = dx * dx + dz * dz + 2 * dy * dy;
	if (distance < 300 * 300) { return current; }
	VehAIRouteChoice best = current;
	for (int path = 0; path < len(sdata->NavPath_ptrHeader); path++)
	{
		const struct NavHeader *header = sdata->NavPath_ptrHeader[path];
		struct NavFrame *route = sdata->NavPath_ptrNavFrameArray[path];
		if (path == current.path || !header || !route || header->numPoints != current.count) { continue; }
		const SVec3 a = route[current.index].pos, b = current.route[current.index].pos;
		if (abs(a.x - b.x) + abs(a.z - b.z) < 160) { continue; }
		VehAIRouteChoice option = {.route = route, .path = path, .count = current.count};
		option.index = VehAI_FindSegment(route, current.count, current.index - 14, current.index + 18,
		                                 position, 2, true, -1, &option.along, &option.height);
		if (option.index < 0 || fabsf(option.height - position.y) > 180) { continue; }
		const Vec3 bank = VehAI_LookAhead(route, option.count, option.index, option.along);
		const float x = bank.x - position.x, z = bank.z - position.z, y = option.height - position.y;
		const float error = x * x + z * z + 2 * y * y;
		if (error < 850 * 850 && error + 180 * 180 < distance * .65f)
		{
			best = option;
			distance = error;
		}
	}
	return best;
}

// The track editor can author two banks at the same checkpoint. Use its
// synchronized stations at those forks only. The road graph remains the
// authority for independent checkpoint branches and optional jump links.
typedef struct
{
	u16 start, end;
	u8 alternate, preferred, secondAlternate;
} VehAILaneFork;

typedef struct
{
	const char *identity;
	int stations;
	const VehAILaneFork *forks;
	int count;
	s8 sight[NUM_CLASSES]; // Legacy navigation only, superseded by a compiled road.
	bool guardOpenDeck; // Authored NAV covers a suspended road with no runoff.
} VehAILaneCourse;

#include "navigation/lanes.inc"

static const VehAILaneCourse *s_laneCourse;

static const VehAILaneCourse *VehAI_LaneCourse(int level)
{
	if (level < NATIVE_TRACK_CUSTOM_ID_BASE) { return NULL; }
	const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(NativeTrackLibrary_Current(), level);
	if (!track || !track->identity) { return NULL; }
	for (int i = 0; i < len(s_laneCourses); ++i)
	{
		if (!strcmp(s_laneCourses[i].identity, track->identity)) { return &s_laneCourses[i]; }
	}
	return NULL;
}

enum { VEH_LANE_APPROACH = 15, VEH_LANE_CLEARANCE = 5, VEH_LANE_STEP = 5 };

static const VehAILaneFork *VehAI_LaneAt(int station, int count)
{
	if (!s_laneCourse || count != s_laneCourse->stations) { return NULL; }
	for (int i = 0; i < s_laneCourse->count; ++i)
	{
		const VehAILaneFork *f = &s_laneCourse->forks[i];
		if (station < f->start - VEH_LANE_APPROACH || station > f->end + VEH_LANE_CLEARANCE) { continue; }
		if (sdata->NavPath_ptrHeader[0] && sdata->NavPath_ptrNavFrameArray[0] &&
		    sdata->NavPath_ptrHeader[0]->numPoints == count &&
		    sdata->NavPath_ptrHeader[f->alternate] && sdata->NavPath_ptrNavFrameArray[f->alternate] &&
		    sdata->NavPath_ptrHeader[f->alternate]->numPoints == count &&
		    (!f->secondAlternate || (sdata->NavPath_ptrHeader[f->secondAlternate] &&
		     sdata->NavPath_ptrNavFrameArray[f->secondAlternate] &&
		     sdata->NavPath_ptrHeader[f->secondAlternate]->numPoints == count))) { return f; }
	}
	return NULL;
}

static VehAIRouteChoice VehAI_ChooseBank(struct Driver *driver, VehAIRouteChoice current, Vec3 position, const VehAILaneFork *fork)
{
	if (current.index >= fork->start || driver->drivingAI.reverseTicks || driver->drivingAI.rescueTicks)
	{
		// Respect the actual bank after a hit. Never cut across the divider.
		return VehAI_NearestBank(current, position);
	}
	const u32 seed = driver->drivingAI.personaSeed ^ (u32)(driver->lapIndex + 1) * 0x85ebca6bu ^ fork->start * 0xc2b2ae35u;
	// Stable for this lap. More experienced drivers tend to stick with
	// the measured line, but can still try a different route in traffic.
	const unsigned variation = 15 + (100 - driver->drivingAI.abilities.shortcuts) / 4;
	const unsigned roll = (seed ^ (seed >> 16)) % 100;
	int path = fork->preferred;
	if (!SpectatorRace_TrialRules(GAME_TRACKER))
	{
		if (roll < variation) { path = fork->preferred ? 0 : fork->alternate; }
		else if (fork->secondAlternate && roll < variation * 2) { path = fork->secondAlternate; }
	}
	if (current.path == path) { return current; }
	VehAIRouteChoice option = {.path = path, .count = current.count, .route = sdata->NavPath_ptrNavFrameArray[path]};
	option.index = VehAI_FindSegment(option.route, current.count, current.index - 4, current.index + 4,
	                                 position, VEH_AI_REJOIN_HEIGHT_WEIGHT, true, -1, &option.along, &option.height);
	if (option.index < 0 || fabsf(option.height - position.y) > 150) { return current; }
	const Vec3 point = VehAI_LookAhead(option.route, current.count, option.index, option.along);
	if (abs(point.x - position.x) + abs(point.z - position.z) > 480) { return current; }
	const Vec3 ahead = VehAI_LookAhead(option.route, current.count, option.index, option.along + 480);
	const VehAIRisk risk = VehAIWorld_Risk(driver, position, ahead, 12);
	if (risk.insideHazard || risk.imminent || !VehAIWorld_ClearCorridor(position, ahead)) { return current; }
	driver->drivingAI.manoeuvre.count = driver->drivingAI.manoeuvre.ticks = 0;
	return option;
}

static void VehAI_BankCorridor(VehAIRoadPlan *plan, VehAIRouteChoice lane, Vec3 position, Vec3 target, Vec3 further)
{
	// Use the same steering, speed planning, hazard tests and passing as
	// an ordinary corridor. The main-bank guide is invalid on this side.
	*plan = (VehAIRoadPlan){.active=true, .manoeuvres=true, .road=position, .target=target, .further=further};
	plan->path[plan->pathCount++] = position;
	for (int i = 1; i < len(plan->path); ++i)
	{
		const SVec3 p = lane.route[(lane.index + i * VEH_LANE_STEP) % lane.count].pos;
		plan->path[plan->pathCount++] = (Vec3){p.x,p.y,p.z};
	}
}

static VehAIRouteChoice VehAI_ChooseRoute(struct Driver *driver, VehAIRouteChoice current, Vec3 position)
{
	const VehAISkill *skill = VehAI_SkillFor(driver);
	if (!(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) || driver->kartState != KS_NORMAL || driver->drivingAI.reverseTicks ||
	    driver->drivingAI.slideHopTicks || (GAME_TRACKER->timer + driver->driverID * 7) % (skill->reactionTicks * 4 + 12))
	{
		return current;
	}
	VehAIRouteChoice best = current;
	float bestScore = VehAI_RouteScore(driver, current, position) - 65;
	const struct TrackStages *stages = VehStages_Get(GAME_TRACKER);
	for (int path = 0; path < len(sdata->NavPath_ptrHeader); path++)
	{
		const struct NavHeader *header = sdata->NavPath_ptrHeader[path];
		struct NavFrame *route = sdata->NavPath_ptrNavFrameArray[path];
		if (path == current.path || !header || !route || header->numPoints < 2)
		{
			continue;
		}
		VehAIRouteChoice choice = {.route = route, .path = path, .count = header->numPoints};
		const bool synced = stages && (stages->options & TRACK_OPEN_DECK_CORNERS) && choice.count == current.count;
		if (synced)
		{
			// Don't send the whole pack across a crest just because the
			// lower line looks straighter in plan view. A displaced kart
			// can still acquire its own bank via VehAI_NearestBank.
			const int ahead = (current.index + 14) % current.count;
			if (abs(route[ahead].pos.y - current.route[ahead].pos.y) > 100) { continue; }
		}
		choice.index = VehAI_FindSegment(route, choice.count, synced ? current.index - 14 : 0, synced ? current.index + 18 : choice.count - 1,
		                                 position, VEH_AI_REJOIN_HEIGHT_WEIGHT, true, driver->checkpoint.currentIndex,
		                                 &choice.along, &choice.height);
		if (choice.index < 0 || fabsf(choice.height - position.y) > 100 ||
		    abs((int)route[choice.index].goBackCount - current.route[current.index].goBackCount) > 1 ||
		    VehAI_RecoveryAhead(route, choice.count, choice.index, choice.along))
		{
			continue;
		}
		const Vec3 road = VehAI_LookAhead(route, choice.count, choice.index, choice.along);
		if (abs(road.x - position.x) + abs(road.z - position.z) > 500)
		{
			continue;
		}
		const float score = VehAI_RouteScore(driver, choice, position);
		const Vec3 target = VehAI_LookAhead(route, choice.count, choice.index, choice.along + 700);
		if (score < bestScore && VehAIWorld_ClearCorridor(position, target))
		{
			best = choice;
			bestScore = score;
		}
	}
	return best;
}

static u32 VehAI_UseItem(struct Driver *driver, int headingError, int corner, const VehAIRoadPlan *roadPlan)
{
	const bool gate = driver->drivingAI.style.enabled && roadPlan && roadPlan->breakable;
	const VehAISkill *skill = gate ? VehAI_Skill() : VehAI_SkillFor(driver);
	const VehAIItemPolicy preset = {.interval = skill->itemInterval, .chance = skill->itemChance + driver->drivingAI.skillBias};
	return VehAICombat_Decide(driver, headingError, corner, roadPlan, preset, &s_vehAIObservation[driver->driverID].waitingForFruit);
}

// Predict ordinary steering inertia over a short horizon. Reading the same
// stats as the player avoids assuming countersteer takes effect instantly.
static float VehAI_DriftHeading(const struct Driver *driver, int stick, int ticks)
{
	const int sign = driver->multDrift < 0 ? -1 : 1;
	int range = driver->const_TurnRate + driver->turnConst * 2 / 5;
	if (range < 1)
	{
		range = 1;
	}
	const int input = -VehPhysJoystick_GetStrengthAbsolute(stick, range, NULL);
	const int response = input * sign >= 0 ? driver->const_SteerVel_DriftStandard : driver->const_SteerVel_DriftSwitchWay;
	const float goal = sign * abs(input) * response * 256.0f / range;
	float spin = driver->rotationSpinRate, heading = 0;
	const int ramp = (u8)driver->const_DriftTurnRampFrames * 32;
	const float initial = driver->multDrift * driver->const_DriftTurnStartupScale / 256.0f;
	for (int tick = 0; tick < ticks; tick++)
	{
		const bool flip = goal < 0 || (goal == 0 && spin < 0);
		float current = flip ? -spin : spin, target = fabsf(goal);
		if (current > target)
		{
			current -= driver->const_DriftSpinRateDecel;
			if (current < target)
			{
				current = target;
			}
		}
		else
		{
			current += driver->const_DriftSpinRateAccel;
			if (current > target)
			{
				current = target;
			}
		}
		spin = flip ? -current : current;
		const int elapsed = driver->KartStates.Drifting.driftTotalTimeMS + tick * 32;
		const float drift = ramp && elapsed < ramp ? initial + (driver->multDrift - initial) * elapsed / ramp : driver->multDrift;
		if (drift > 0 && spin < -drift)
		{
			spin = -drift;
		}
		if (drift < 0 && spin > -drift)
		{
			spin = -drift;
		}
		heading += (drift + spin) / 256.0f;
	}
	return heading;
}

static int VehAI_SlipAngle(const struct Driver *driver)
{
	const int x = (driver->posCurr.x - driver->posPrev.x) / 256, z = (driver->posCurr.z - driver->posPrev.z) / 256;
	if (abs(x) + abs(z) < 12 || abs(x) + abs(z) > 300)
	{
		return 0;
	}
	const int slip = VehAI_AngleDelta(ratan2(x, z), driver->angle);
	return abs(slip) < 512 ? slip : 0;
}

static float VehAI_DriftRequestedYaw(const struct Driver *driver, int error)
{
	const Vec3 target = s_vehAIObservation[driver->driverID].target;
	const Vec3 position = VehAI_Position(driver);
	const float distance = fmaxf(180, hypotf(target.x - position.x, target.z - position.z));
	int velocityError = error - VehAI_SlipAngle(driver) * (VehAI_ExpertSlide(driver) ? 3 : 4) / 4;
	if (VehAI_ExpertSlide(driver) && driver->kartState == KS_DRIFTING)
	{
		const VehAIObservation *obs = &s_vehAIObservation[driver->driverID];
		if (obs->manoeuvre && VehAI_HasExit(obs->target, obs->further))
		{
			const int tangent = ratan2(obs->further.x - target.x, obs->further.z - target.z);
			const int sweep = VehAI_AngleDelta(tangent, driver->angle + error);
			if (abs(sweep) < 1250)
			{
				const int anticipation = sweep - 2 * velocityError;
				const int lead = (int)fminf(abs(anticipation)*.175f, 90);
				velocityError += anticipation > 0 ? lead : -lead;
			}
		}
	}
	// Pursue the same geometric arc at the current speed. A fixed multiple of
	// aim error understeers boosted corners and oversteers slow approaches.
	return 2 * sinf(velocityError * (6.28318530718f / ANG_TWO_PI)) * abs(VehAI_ForwardSpeed(driver)) /
	       (256 * distance) * (ANG_TWO_PI / 6.28318530718f) * VEH_AI_SLIDE_STEER_TICKS;
}

static int VehAI_DriftSteer(const struct Driver *driver, int error)
{
	const float requested = VehAI_DriftRequestedYaw(driver, error) * (VehAI_ExpertSlide(driver) ? .95f : 1);
	int bestStick = VEH_AI_STICK_CENTER;
	float bestError = fabsf(requested - VehAI_DriftHeading(driver, bestStick, VEH_AI_SLIDE_STEER_TICKS));
	const int sticks[] = {1, 9, 17, 25, 33, 41, 49, 65, 191, 207, 215, 223, 231, 239, 247, 255};
	for (int i = 0; i < len(sticks); i++)
	{
		const float difference = fabsf(requested - VehAI_DriftHeading(driver, sticks[i], VEH_AI_SLIDE_STEER_TICKS));
		if (difference < bestError)
		{
			bestError = difference;
			bestStick = sticks[i];
		}
	}
	return bestStick;
}

static bool VehAI_SlideSpaceForTicks(const struct Driver *driver, int error, int height, int steer, int previewTicks)
{
	Vec3 start = {driver->posCurr.x / 256, driver->posCurr.y / 256, driver->posCurr.z / 256};
	Vec3 previous = start;
	const int ticks = previewTicks / VEH_AI_SLIDE_PREVIEW_STEPS;
	const float distance = abs(VehAI_ForwardSpeed(driver)) / 256.0f * ticks;
	// A short rolling estimate, refreshed during the slide. Real collision and
	// changing traffic can invalidate it; a boost goal is never a commitment.
	float turn = error / (float)previewTicks;
	if (driver->kartState == KS_DRIFTING)
	{
		turn = VehAI_DriftHeading(driver, steer, previewTicks) / previewTicks;
	}
	const bool airborne = !(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED);
	const float slip = VehAI_SlipAngle(driver);
	bool corridor = true;
	for (int step = 1; step <= VEH_AI_SLIDE_PREVIEW_STEPS; step++)
	{
		const float heading = (driver->angle + slip * (1 - step * .15f) + turn * ticks * (step - .5f)) * (6.28318530718f / ANG_TWO_PI);
		Vec3 next = {previous.x + (int)(sinf(heading) * distance), start.y + height * step / VEH_AI_SLIDE_PREVIEW_STEPS,
		             previous.z + (int)(cosf(heading) * distance)};
		if (!airborne && !VehAIWorld_ClearSlideCorridor(previous, next))
		{
			corridor = false;
		}
		if (VehAIWorld_RiskAt(driver, previous, next, (step - 1) * ticks, ticks).cost >= 80)
		{
			return false;
		}
		previous = next;
	}
	if (!airborne && !corridor && !VehAIWorld_RisingLip(start, previous) && (!VehAI_ExpertSlide(driver) || height >= -80))
	{
		return false;
	}
	if ((airborne || !corridor) && (driver->kartState != KS_DRIFTING || abs(height) >= (VehAI_ExpertSlide(driver) ? 460 : VEH_AI_SLIDE_MAX_HEIGHT) || !VehAIWorld_ClearJump(start, previous)))
	{
		return false;
	}
	return VehAIWorld_Risk(driver, start, previous, previewTicks).cost < 80;
}

static bool VehAI_SlideSpaceForSteer(const struct Driver *driver, int error, int height, int steer)
{
	return VehAI_SlideSpaceForTicks(driver, error, height, steer, VehAI_ExpertSlide(driver) ? 15 : VEH_AI_SLIDE_PREVIEW_TICKS);
}

static bool VehAI_SlideSpace(const struct Driver *driver, int error, int height)
{
	return VehAI_SlideSpaceForSteer(driver, error, height, VehAI_DriftSteer(driver, error));
}

static int VehAI_ClearDriftSteer(const struct Driver *driver, int error, int height)
{
	const int preferred = VehAI_DriftSteer(driver, error);
	if (VehAI_SlideSpaceForSteer(driver, error, height, preferred))
	{
		return preferred;
	}
	// A wall near one predicted arc does not make every slide impossible.
	// Try countersteering and tightening before abandoning earned reserves.
	const int candidates[] = {driver->multDrift > 0 ? 255 : 1, VEH_AI_STICK_CENTER, driver->multDrift > 0 ? 1 : 255};
	int best = -1;
	float score = 1e20f;
	for (int i = 0; i < len(candidates); i++)
	{
		const float correction = fabsf(VehAI_DriftRequestedYaw(driver, error) - VehAI_DriftHeading(driver, candidates[i], VEH_AI_SLIDE_STEER_TICKS));
		if (candidates[i] != preferred && correction < score && VehAI_SlideSpaceForSteer(driver, error, height, candidates[i]))
		{
			best = candidates[i];
			score = correction;
		}
	}
	return best;
}

static int VehAI_BoostReady(const struct Driver *driver, const VehAISkill *skill, int error, int corner, int height, bool charge)
{
	const int window = (u8)driver->const_turboLowRoomWarning * 32;
	int percent = driver->drivingAI.slideWindowPercent;
	if (skill->adaptiveSlides)
	{
		const int signedError = error * (driver->multDrift < 0 ? -1 : 1);
		// Bank the available boost before changing direction or entering a tight
		// bend. On a sustained open curve, allow more charge to build reserves.
		if (VehAI_ExpertSlide(driver))
		{
			percent = signedError < -160 ? 58 : 8;
			if (charge && driver->reserves > 1250 && driver->fireSpeedCap < driver->const_SacredFireSpeed &&
			    driver->KartStates.Drifting.numBoostsSuccess >= 1)
			{
				// The first boost already banked time. Raise the fire tier sooner.
				percent = 40;
			}
		}
		else if (signedError < -150 || corner > 360 || abs(height) > 160)
		{
			percent = 82;
		}
		else if (driver->reserves < VEH_AI_RESERVE_BUFFER && skill->straightSlides)
		{
			percent = 10;
		}
	}
	int ready = window * VehAIStyle_BoostWindow(driver, percent) / 100;
	// Preserve existing fire if it would expire before the preferred charge.
	// Once empty, charge a useful reserve instead of repeatedly earning crumbs.
	if (driver->reserves > 0 && driver->turbo_MeterRoomLeft - ready + 64 >= driver->reserves)
	{
		const int latest = driver->turbo_MeterRoomLeft - driver->reserves + 64;
		if (!VehAI_ExpertSlide(driver) || latest <= window * 2 / 3 || driver->fireSpeedCap >= driver->const_SacredFireSpeed)
		{
			ready = latest;
		}
	}
	if (ready < 32)
	{
		ready = 32;
	}
	// Equal to the warning threshold is still an invalid boost in the player
	// state machine. Always leave a physics tick of room at both ends.
	if (ready >= window)
	{
		ready = window - 32;
	}
	return ready;
}

static bool VehAI_RemoveTnt(struct Driver *driver)
{
	if (!driver->instTntRecv)
	{
		driver->drivingAI.tntReactionTicks = 0;
		driver->drivingAI.tntTapCooldown = 0;
		return false;
	}
	const VehAISkill *skill = VehAI_SkillFor(driver);
	driver->drivingAI.slideHopTicks = 0;
	driver->drivingAI.held &= ~(BTN_L1 | BTN_R1);
	if (driver->drivingAI.tntReactionTicks < 200)
	{
		driver->drivingAI.tntReactionTicks++;
	}
	// Jump technique sets the normal hop rhythm. A carried TNT tests a
	// separate skill: noticing it and keeping that rhythm under pressure.
	// Leave Arcade's existing difficulty curve intact.
	const VehAIStyle *style = &driver->drivingAI.style;
	const int stress = style->enabled ? 100 - VehAIItem_Guard(VehAIItem_Skills(driver->drivingAI.abilities, style)) : 0;
	const int react = skill->tntReaction + driver->drivingAI.personaSeed % 7 - driver->drivingAI.skillBias / 2 + stress / 12;
	if (driver->drivingAI.tntReactionTicks < react)
	{
		return true;
	}
	if (driver->drivingAI.tntTapCooldown)
	{
		driver->drivingAI.tntTapCooldown--;
		return true;
	}
	if (driver->kartState != KS_NORMAL || driver->drivingAI.reverseTicks || (driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)) ||
	    driver->jump_CooldownMS > 32 || (!(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) && driver->jump_CoyoteTimerMS <= 0))
	{
		return true;
	}
	driver->drivingAI.tntTapCooldown = skill->tntTapInterval + stress / 45 + VehAI_Random(driver) % 3;
	if ((int)(VehAI_Random(driver) % 100) >= skill->tntMissChance - driver->drivingAI.skillBias + stress / 6)
	{
		driver->drivingAI.held |= BTN_L1;
	}
	return true;
}

// Never change a committed line, a required hop, or a recovery input.
// This is evaluated against the current plan, including any obstacle response.
// The meter counts DOWN. A larger threshold requests an earlier tap, which
// raises the fire tier sooner but buys fewer ticks before the next jump.
enum
{
	BOOST_TICK = 32,
	BOOST_TAP_MARGIN = 2 * BOOST_TICK,
	BOOST_RESTART_LIMIT = 8 * BOOST_TICK,
	BOOST_LONG_STRETCH = 50 * BOOST_TICK,
	BOOST_BRIDGE_MINIMUM = 1000,
	BOOST_RESTART_PERCENT = 55,
	BOOST_BANK_PERCENT = 61,
	BOOST_CHAIN_PERCENT = 73,
	BOOST_BRIDGE_PERCENT = 65,
};

static int VehAI_ReserveTap(const struct Driver *driver, const VehAIRoadPlan *plan, int normal)
{
	if (!plan || !plan->reserveTarget || plan->boostTiming == BOOST_TIMING_STANDARD)
	{
		return normal;
	}
	const int window = (u8)driver->const_turboLowRoomWarning * BOOST_TICK;
	const int bank = driver->reserves;
	const int meter = driver->turbo_MeterRoomLeft;
	const int paid = driver->KartStates.Drifting.numBoostsSuccess;
	const bool sacred = bank > 0 && driver->fireSpeedCap >= driver->const_SacredFireSpeed;
	if (window <= BOOST_TICK || meter <= 0)
	{
		return normal;
	}

	int request = 0;
	switch (plan->boostTiming)
	{
	case BOOST_TIMING_RESTART:
		if (!sacred && !paid && bank < BOOST_RESTART_LIMIT)
		{
			request = window * BOOST_RESTART_PERCENT / 100;
		}
		break;
	case BOOST_TIMING_CHAIN:
		if (!sacred && paid > 0)
		{
			request = window * BOOST_CHAIN_PERCENT / 100;
		}
		break;
	case BOOST_TIMING_BANK:
		if (plan->reserveTarget >= BOOST_LONG_STRETCH)
		{
			request = bank > plan->reserveTarget && !sacred ? window * BOOST_BANK_PERCENT / 100 : BOOST_TICK;
		}
		break;
	case BOOST_TIMING_BRIDGE:
	{
		const int gain = (u8)driver->const_turboFullBarReserveGain * BOOST_TICK;
		const int cycle = (u8)driver->const_turboMaxRoom * BOOST_TICK;
		if (sacred || gain <= window || !cycle || plan->reserveTarget < BOOST_BRIDGE_MINIMUM)
		{
			break;
		}
		// At meter m the player earns gain*(window-m)/window. Subtract
		// the wait to reach m, then solve for the earliest affordable tap.
		// Allow a further drift cycle before committing the third boost.
		const int need = paid >= 2 ? plan->reserveTarget : 2 * cycle;
		const int left = bank > 0 ? bank - meter - BOOST_TICK : 0;
		const int affordable = (left + gain - need) * window / (gain - window);
		const int earliest = window * BOOST_BRIDGE_PERCENT / 100;
		request = affordable > earliest ? earliest : affordable < BOOST_TICK ? BOOST_TICK : affordable;
		break;
	}
	default:
		break;
	}
	if (!request)
	{
		return normal;
	}
	// Profiled drivers keep their timing skill and patience even on a
	// practised stretch. Leave exact thresholds alone in ordinary trials.
	if (driver->drivingAI.style.enabled)
	{
		const int percent = (request * 100 + window / 2) / window;
		request = window * VehAIStyle_BoostWindow(driver, percent) / 100;
	}
	// Never ask for a boost before the legal window. Take a smaller
	// payout if waiting longer would throw away the existing fire tier.
	const int urgent = meter - bank + BOOST_TAP_MARGIN;
	if (bank > 0 && urgent > request)
	{
		request = urgent;
	}
	return request < window ? request : window - 1;
}

bool VehAI_ExitClear(const struct Driver *driver, const VehAIRoadPlan *plan)
{
	return plan && plan->active && !plan->brake && !plan->committed && !plan->preparing && !plan->preserveSpeed &&
	       !plan->wait && !plan->breakable && !plan->saveHop && !driver->instTntRecv && !driver->clockReceive &&
	       !driver->drivingAI.yieldAction && !driver->drivingAI.reverseTicks && !driver->drivingAI.stuckTicks &&
	       !VehAI_TrafficWithin(driver, 1800);
}

// Only protect a live pad boost. Normal traffic, recovery and committed
// jumps keep their own inputs, even inside a learned approach.
static bool VehAI_CarryStairs(const struct Driver *driver, const VehAIRoadPlan *plan)
{
	return plan && plan->stair != STAIR_NONE && driver->reserves > 0 &&
	       driver->fireSpeedCap >= driver->const_SacredFireSpeed && VehAI_ExitClear(driver, plan);
}

static bool VehAI_ChargeBeforeSteps(const struct Driver *driver, const VehAIRoadPlan *plan)
{
	return plan && (plan->stair == STAIR_LEFT || plan->stair == STAIR_RIGHT) &&
	       VehAI_CarryStairs(driver, plan);
}

// Across a string of short ramps the last safe drift can end well before
// the last takeoff. Hold the countersteer until about half the tap window,
// then use the ordinary exit tap. Never gamble a fire that is about to expire.
static bool VehAI_CanTopUp(const struct Driver *driver, const VehAIRoadPlan *plan)
{
	if (!plan || !plan->topUp || driver->fireSpeedCap < driver->const_SacredFireSpeed ||
	    driver->KartStates.Drifting.numBoostsAttempted >= driver->drivingAI.slideGoal)
	{
		return false;
	}
	const int bank = driver->reserves / BOOST_TICK;
	const int remaining = driver->turbo_MeterRoomLeft / BOOST_TICK;
	const int window = (u8)driver->const_turboLowRoomWarning;
	const int half = (window + 1) / 2;
	const int enough = (u8)driver->const_turboFullBarReserveGain + (u8)driver->const_turboMaxRoom + half;
	return remaining > half && remaining <= window && bank > remaining + 1 && bank <= enough &&
	       VehAI_ExitClear(driver, plan);
}

// A boost preference is in ticks left on the visible meter. Preserve an
// imminent fire deadline and never ask for a tap outside the legal window.
static int VehAI_SectorTap(const struct Driver *driver, const VehAISectorCue *cue, int normal)
{
	if (!cue || !cue->tapTicks) { return normal; }
	const int window = (u8)driver->const_turboLowRoomWarning * BOOST_TICK;
	if (window <= BOOST_TICK) { return normal; }
	int ready = cue->tapTicks * BOOST_TICK;
	if (driver->reserves > 0 && driver->turbo_MeterRoomLeft - ready + 2 * BOOST_TICK >= driver->reserves)
	{
		const int protect = driver->turbo_MeterRoomLeft - driver->reserves + 2 * BOOST_TICK;
		if (protect > ready) { ready = protect; }
	}
	return ready < window ? ready : window - BOOST_TICK;
}

static void VehAI_PowerSlide(struct Driver *driver, int error, int bend, int height, const VehAIRoadPlan *plan)
{
	const int corner = abs(bend);
	const char **decision = &s_vehAISlideDecision[driver->driverID];
	const int technique = plan ? plan->technique : ROAD_STANDARD;
	const int sequence = plan ? plan->sequence : SEQ_DEFAULT;
	const bool ahead = plan && (plan->reserveMode == RESERVE_BANK || plan->reserveMode == RESERVE_LINK) &&
	                   plan->reserveTarget >= 1600 && !plan->committed && !plan->preparing && !plan->saveHop && !plan->brake;
	// Finish a productive drift before a stretch with few chances to recharge.
	// The safety checks below still veto a tap that would leave the road.
	const bool protect = plan && plan->reserveMode == RESERVE_GUARD && plan->reserveTarget >= 3000 &&
	                     !plan->committed && !plan->preparing && !plan->saveHop && !plan->brake;
	const bool stairs = VehAI_ChargeBeforeSteps(driver, plan);
	const bool banking = stairs || ((ahead || protect) && driver->reserves < plan->reserveTarget);
	const bool store = sequence == SEQ_BANK || sequence == SEQ_LINK || sequence == SEQ_CARRY;
	const bool charge = sequence == SEQ_DEFAULT ? technique == ROAD_CHARGE : sequence == SEQ_RUNOUT;
	*decision = "WAIT";
	const VehAISkill *skill = VehAI_SkillFor(driver);
	if (!skill->slideChance)
	{
		driver->drivingAI.slideHopTicks = 0;
		if (driver->kartState == KS_DRIFTING)
		{
			driver->drivingAI.held &= ~(BTN_L1 | BTN_R1);
		}
		return;
	}
	if (driver->drivingAI.slideCooldown > 0 && (!VehAI_ExpertSlide(driver) || driver->kartState == KS_NORMAL))
	{
		driver->drivingAI.slideCooldown--;
	}
	if (VehAI_KeepSuperFire(driver))
	{
		*decision = "SUPER_FIRE";
		driver->drivingAI.slideHopTicks = 0;
		return;
	}
	const bool unsafe = driver->drivingAI.reverseTicks || driver->drivingAI.stuckTicks || abs(error) > VEH_AI_SLIDE_ABORT_ERROR ||
	                    (!skill->adaptiveSlides && corner > VEH_AI_SLIDE_MAX_CORNER) || driver->drivingAI.yieldAction ||
	                    (!skill->adaptiveSlides && driver->drivingAI.laneTarget && driver->drivingAI.tactic != VEH_AI_FOLLOW) ||
	                    (driver->actionsFlagSet & ACTION_DRIVING_AGAINST_WALL) || (driver->drivingAI.held & BTN_SQUARE);
	const bool sustain = plan && plan->firePlan == FIRE_SUSTAIN && plan->guided && !plan->committed && !plan->preparing;
	if (driver->kartState == KS_DRIFTING)
	{
		*decision = "SLIDE";
		// Cash a live meter before the next tick loses a valuable fire
		// tier. An earlier weak tap on every slide would drain the bank.
		const bool finishCharge = plan && (plan->landing != LANDING_NORMAL || protect) && VehAI_ExpertSlide(driver) &&
		                          driver->fireSpeedCap >= driver->const_SacredFireSpeed &&
		                          driver->reserves > 0 && driver->reserves <= (plan->landing == LANDING_SETTLE ? 128 : 224) &&
		                          !driver->instTntRecv && !driver->clockReceive;
		if (((sustain && driver->reserves > 0 && driver->reserves <= 64) || finishCharge) && !unsafe &&
		    driver->fireSpeedCap > driver->const_SingleTurboSpeed && driver->turbo_MeterRoomLeft > 0 &&
		    driver->turbo_MeterRoomLeft <= (u8)driver->const_turboLowRoomWarning * 26 &&
		    driver->KartStates.Drifting.numBoostsAttempted < driver->drivingAI.slideGoal)
		{
			const u32 hold = driver->buttonUsedToStartDrift & (BTN_L1 | BTN_R1);
			const u32 tap = hold == BTN_L1 ? BTN_R1 : BTN_L1;
			if (hold && !(driver->drivingAI.previousHeld & tap) &&
			    VehAI_SlideSpaceForTicks(driver,error,height/3,driver->drivingAI.steer,6))
			{
				driver->drivingAI.slideHopTicks = 0;
				driver->drivingAI.held |= hold | tap;
				*decision = "SAVE_FIRE";
				return;
			}
		}
		driver->drivingAI.slideHopTicks = 0;
		driver->drivingAI.slideCooldown = VehAI_SlideCooldown(driver, skill);
		const int exitError = VehAI_ExpertSlide(driver) ? 130 : VEH_AI_SLIDE_EXIT_ERROR;
		const int relative = (error - VehAI_SlipAngle(driver)) * (driver->multDrift > 0 ? 1 : -1);
		bool leavingTurn = relative < -exitError;
		if (VehAI_ExpertSlide(driver) && plan && plan->guided && VehAI_HasExit(plan->target, plan->further) && abs(error) < 420)
		{
			const int exitAngle = ratan2(plan->further.x - plan->target.x,plan->further.z - plan->target.z);
			const int future = VehAI_AngleDelta(exitAngle,driver->angle)*(driver->multDrift>0 ? 1 : -1);
			leavingTurn = relative < -195 || (future < -115 && relative < -35) || (relative < -exitError && future < -110);
		}
		// At a split the guided line may follow the other branch. Use the
		// actual turn pair and release before the kart points past the exit.
		enum VehAIForkMode fork = AI_FORK_NORMAL;
		if (driver->drivingAI.routeChoice.active && !unsafe && VehAI_ExpertTurn(driver) &&
		    VehAI_ExpertSlide(driver) && VehAI_ExitClear(driver, plan))
		{
			fork = VehAIRoad_Fork(Character_DriverEngine(driver->driverID));
			if ((fork == AI_FORK_RELEASE || fork == AI_FORK_BOTH) && relative < 95 &&
			    bend * (driver->multDrift < 0 ? -1 : 1) < -220)
			{
				leavingTurn = true;
			}
		}
		// A small correction on the approach can be made inside the drift.
		// The normal slide goal, risk probes and boost meter still apply.
		if (stairs && !unsafe && relative > -370 && abs(error) < 340 && corner < 355)
		{
			leavingTurn = false;
		}
		// A short countersteer can turn a weak exit tap into a useful reserve.
		// A blocked exit or committed link retains the ordinary release rule.
		enum { TOP_UP_COUNTER = 255, TOP_UP_ERROR = 355, TOP_UP_BEND = 440, TOP_UP_PREVIEW = 10 };
		if (leavingTurn && !unsafe && relative > -TOP_UP_COUNTER && abs(error) < TOP_UP_ERROR &&
		    corner < TOP_UP_BEND && VehAI_CanTopUp(driver, plan))
		{
			const int counter = driver->multDrift > 0 ? 255 : 1;
			if (VehAI_SlideSpaceForTicks(driver, error, height / 2, counter, TOP_UP_PREVIEW))
			{
				driver->drivingAI.steer = counter;
				driver->drivingAI.held |= driver->buttonUsedToStartDrift & (BTN_L1 | BTN_R1);
				*decision = "TOP_UP";
				return;
			}
		}
		if (banking && leavingTurn && !unsafe && relative > -255 && corner < 440 &&
		    driver->turbo_MeterRoomLeft > 32 && driver->turbo_MeterRoomLeft < 544 &&
		    driver->KartStates.Drifting.numBoostsAttempted < driver->drivingAI.slideGoal &&
		    (driver->reserves == 0 || driver->reserves > driver->turbo_MeterRoomLeft + 64 ||
		     driver->turbo_MeterRoomLeft >= (u8)driver->const_turboLowRoomWarning * 32))
		{
			const int counter = driver->multDrift > 0 ? 255 : 1;
			if (VehAI_SlideSpaceForTicks(driver, error, height/2, counter, 9))
			{
				driver->drivingAI.steer = counter;
				driver->drivingAI.held |= driver->buttonUsedToStartDrift & (BTN_L1 | BTN_R1);
				*decision = "BANK";
				return;
			}
		}
		if ((store || technique != ROAD_STANDARD) && leavingTurn && !unsafe && relative > (store ? -275 : charge ? -200 : -185) &&
		    abs(error) < (store ? 290 : 220) && plan->guided && !plan->committed && !plan->preparing && corner < (store ? 335 : 215) &&
		    driver->turbo_MeterRoomLeft > 32 && driver->turbo_MeterRoomLeft <= (store ? 448 : charge ? 320 : 224) &&
		    driver->KartStates.Drifting.numBoostsAttempted < driver->drivingAI.slideGoal)
		{
			const int counter = driver->multDrift > 0 ? 255 : 1;
			int ticks = driver->turbo_MeterRoomLeft / 32;
			if (ticks > 9) { ticks = 9; }
			if (VehAI_SlideSpaceForTicks(driver, error, height / 2, counter, ticks + 3))
			{
				driver->drivingAI.steer = counter;
				driver->drivingAI.held |= driver->buttonUsedToStartDrift & (BTN_L1 | BTN_R1);
				*decision = "EXTEND";
				return;
			}
		}
		if (!unsafe && leavingTurn && driver->turbo_MeterRoomLeft > 0 && driver->turbo_MeterRoomLeft < (u8)driver->const_turboLowRoomWarning * 32)
		{
			const u32 hold = driver->buttonUsedToStartDrift & (BTN_L1 | BTN_R1);
			const u32 tap = hold == BTN_L1 ? BTN_R1 : BTN_L1;
			if (hold && !(driver->drivingAI.previousHeld & tap))
			{
				driver->drivingAI.held |= hold | tap;
				*decision = "EXIT_BOOST";
				return;
			}
		}
		if (unsafe || leavingTurn || driver->KartStates.Drifting.numBoostsAttempted >= driver->drivingAI.slideGoal)
		{
			*decision = unsafe ? "SAFETY" : driver->KartStates.Drifting.numBoostsAttempted >= driver->drivingAI.slideGoal ? "COMPLETE" : "DIRECTION";
			return;
		}
		const u32 hold = driver->buttonUsedToStartDrift & (BTN_L1 | BTN_R1);
		if (!hold)
		{
			return;
		}
		if (!driver->drivingAI.slideCheckTicks)
		{
			int steering = VehAI_ClearDriftSteer(driver, error, height);
			if (steering < 0 && plan && plan->sector && plan->sector->retryTicks &&
			    !plan->committed && !plan->preparing && !plan->brake && !plan->wait && !plan->breakable &&
			    abs(error) < 275 && corner < 320)
			{
				// A crest can hide the far part of the prediction. Only hold
				// the drift if the nearer path still passes the collision,
				// traffic and hazard checks. Re-evaluate on the next tick.
				const int ticks = plan->sector->retryTicks;
				const int proposed = VehAI_DriftSteer(driver, error);
				if (VehAI_SlideSpaceForTicks(driver, error, height * ticks / 15, proposed, ticks))
				{
					steering = proposed;
				}
			}
			if (stairs && steering >= 0 && corner < 305 && abs(error) < 340 && relative < 75)
			{
				const int counter = driver->multDrift > 0 ? 255 : 1;
				if (VehAI_SlideSpaceForTicks(driver, error, height / 2, counter, 12))
				{
					steering = counter;
				}
			}
			if (steering < 0)
			{
				const int exitSteer = VehAI_DriftSteer(driver, error);
				const u32 tap = hold == BTN_L1 ? BTN_R1 : BTN_L1;
				if (driver->turbo_MeterRoomLeft > 0 && driver->turbo_MeterRoomLeft < (u8)driver->const_turboLowRoomWarning * 32 &&
				    !(driver->drivingAI.previousHeld & tap) && VehAI_SlideSpaceForTicks(driver, error, height / 3, exitSteer, 6))
				{
					driver->drivingAI.steer = exitSteer;
					driver->drivingAI.held |= hold | tap;
					*decision = "CLEARANCE_BOOST";
					return;
				}
				*decision = "CORRIDOR";
				return;
			}
			driver->drivingAI.slideSteer = (u8)steering;
			driver->drivingAI.slideCheckTicks = skill->reactionTicks < VEH_AI_SLIDE_CHECK_INTERVAL ? skill->reactionTicks : VEH_AI_SLIDE_CHECK_INTERVAL;
		}
		driver->drivingAI.slideCheckTicks--;
		driver->drivingAI.steer = driver->drivingAI.slideSteer;
		driver->drivingAI.held |= hold;
		// Read the same visible meter and tap the opposite shoulder button.
		// The shared powerslide update alone decides success and adds reserves.
		int ready = VehAI_BoostReady(driver, skill, error, corner, height, charge);
		if (banking && driver->reserves > driver->turbo_MeterRoomLeft + 64 && !leavingTurn)
		{
			// A nearly full meter earns more. Respect the original deadline
			// when waiting would let the active tier expire.
			ready = 32;
		}
		else if (store && driver->reserves > 512 && !leavingTurn && abs(error) < 220)
		{
			// Use more of the charge window before a known dry stretch.
			ready = 32;
		}
		else if (sequence == SEQ_RUNOUT && driver->reserves >= 850 && driver->fireSpeedCap < driver->const_SacredFireSpeed)
		{
			// Spend a little charge time to get to the third boost sooner.
			const int early = (u8)driver->const_turboLowRoomWarning * 16;
			if (early > ready) { ready = early; }
		}
		// When accelerating from empty, take the first legal boost earlier
		// if the kart is straight enough to keep the slide going.
		if (plan && plan->exitMode == AI_EXIT_TAP && !driver->reserves && !driver->KartStates.Drifting.numBoostsSuccess &&
		    VehAI_ForwardSpeed(driver) < driver->const_Speed_ClassStat + 220 && abs(error) < 180 && corner < 300 &&
		    (plan->slideWindowTicks > 18 || corner < 130) && VehAI_ExitClear(driver, plan))
		{
			const int early = (u8)driver->const_turboLowRoomWarning * 15;
			if (early > ready) { ready = early; }
		}
		// Cash the current charge while there is still room to change sides.
		ready = VehAI_ReserveTap(driver, plan, ready);
		if (plan && !plan->committed) { ready = VehAI_SectorTap(driver, plan->sector, ready); }
		if (fork == AI_FORK_TAP || fork == AI_FORK_BOTH)
		{
			const int early = (u8)driver->const_turboLowRoomWarning * (fork == AI_FORK_BOTH ? 27 : 24);
			if (early > ready) { ready = early; }
		}
		const u32 tap = hold == BTN_L1 ? BTN_R1 : BTN_L1;
		if (driver->turbo_MeterRoomLeft > 0 && driver->turbo_MeterRoomLeft <= ready && !(driver->drivingAI.previousHeld & tap))
		{
			driver->drivingAI.held |= tap;
		}
		return;
	}
	if (unsafe || driver->kartState != KS_NORMAL)
	{
		*decision = driver->kartState != KS_NORMAL                               ? "DAMAGE"
		            : driver->drivingAI.reverseTicks                             ? "REVERSE"
		            : driver->drivingAI.yieldAction                              ? "TRAFFIC"
		            : driver->drivingAI.held & BTN_SQUARE                        ? "BRAKE"
		            : driver->actionsFlagSet & ACTION_DRIVING_AGAINST_WALL       ? "WALL"
		            : !skill->adaptiveSlides && corner > VEH_AI_SLIDE_MAX_CORNER ? "CORNER"
		                                                                         : "ANGLE";
		driver->drivingAI.slideHopTicks = 0;
		return;
	}
	if (driver->drivingAI.slideHopTicks != 0)
	{
		*decision = "ENTRY";
		const int sign = driver->drivingAI.slideHopTicks > 0 ? 1 : -1;
		driver->drivingAI.slideHopTicks -= sign;
		// Keep a firm turn through the hop so the normal landing rule can
		// actually enter a slide. Once sliding, ordinary feedback countersteers.
		if (skill->adaptiveSlides)
		{
			// Correct the entry hop as the approach angle closes instead of
			// holding full lock throughout the entire airborne interval.
			const bool expertEntry = VehAI_ExpertSlide(driver);
			if (error * sign < (expertEntry ? -130 : -120))
			{
				*decision = "ENTRY_ANGLE";
				driver->drivingAI.slideHopTicks = 0;
				return;
			}
			int strength = abs(error) / 2;
			if (strength < 120)
			{
				strength = 120;
			}
			if (strength > 127)
			{
				strength = 127;
			}
			if (expertEntry && driver->velocity.y >= 0 && !(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) && error * sign < 85)
			{
				driver->drivingAI.steer = VehAIManoeuvre_Steer(driver, VehAI_Position(driver), s_vehAIObservation[driver->driverID].target);
			}
			else
			{
				driver->drivingAI.steer = VEH_AI_STICK_CENTER - sign * (expertEntry && error * sign > 115 ? 127 : strength);
			}
		}
		else
		{
			driver->drivingAI.steer = sign > 0 ? 1 : 255;
		}
		driver->drivingAI.held |= BTN_L1;
		return;
	}
	// Preserve steering authority through the next bend. Never interrupt
	// a slide already in progress or spend the last of the bank this way.
	if (plan && driver->reserves >= 1280 && driver->fireSpeedCap >= driver->const_SacredFireSpeed &&
	    !stairs && plan->exitMode == AI_EXIT_HOLD && (corner > 100 || abs(error) > 70 || abs(plan->previewBend) > 150) &&
	    VehAI_ExitClear(driver, plan))
	{
		*decision = "HOLD_LINE";
		return;
	}
	// With a funded exit, avoid committing to a new hop when the
	// direction must change before a fresh drift can even pay out.
	if ((sustain || ahead || protect) && !banking && driver->reserves >= 1580 && driver->fireSpeedCap >= driver->const_SacredFireSpeed &&
	    (corner > 185 || abs(error) > 105 || (abs(plan->previewBend) > 190 && plan->slideWindowTicks < 32)))
	{
		*decision = "CARRY_FIRE";
		return;
	}
	const bool straight = skill->straightSlides && corner < 160 && abs(error) < 60;
	const bool curve = corner >= skill->slideMinCorner && abs(error) >= skill->slideMinError - driver->drivingAI.skillBias * 2;
	// Let acceleration work before committing to a hop that will interrupt it.
	if (charge && driver->reserves > 320 && VehAI_ForwardSpeed(driver) < driver->const_Speed_ClassStat && abs(error) < 210)
	{
		return;
	}
	if (!driver->drivingAI.slideCooldown && (driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) && driver->jump_CooldownMS == 0 &&
	    VehAI_ForwardSpeed(driver) > driver->const_Speed_ClassStat * (VehAI_ExpertSlide(driver) ? 60 : 75) / 100 && abs(height) < (VehAI_ExpertSlide(driver) ? 300 : VEH_AI_SLIDE_MAX_HEIGHT * (skill->turnHops ? 2 : 1)) &&
	    (straight || curve || (banking && !protect && corner < 280 && abs(error) < 150)) && abs(error) <= VEH_AI_SLIDE_MAX_ERROR && !(driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)) &&
	    VehAI_ChooseSlide(driver, skill))
	{
		if (!VehAI_SlideSpace(driver, error, height))
		{
			*decision = "ENTRY_SPACE";
			driver->drivingAI.slideCooldown = VehAI_ExpertSlide(driver) ? 4 : VEH_AI_SLIDE_RETRY_TICKS;
			return;
		}
		driver->drivingAI.slideCheckTicks = 0;
		// Finish the present turn before setting up the next one in an S bend.
		// A distant opposite bend must not make the entry hop steer off course.
		const int entryTurn = abs(error) > 60 || abs(bend) <= 60 ? error : bend;
		int sign = entryTurn > 0 ? 1 : -1;
		if (straight && abs(error) < 20)
		{
			// Alternate on open straights instead of waiting for a bend. The
			// next hop and every continuation still require physical clearance.
			sign = driver->previousFrameMultDrift ? (driver->previousFrameMultDrift > 0 ? -1 : 1) : driver->drivingAI.preferredSide;
			if (!sign)
			{
				sign = 1;
			}
		}
		if (VehAI_ExpertSlide(driver) && plan && plan->guided && !plan->preparing && VehAI_HasExit(plan->target, plan->further) && abs(error) < 250)
		{
			const int exitAngle = ratan2(plan->further.x - plan->target.x, plan->further.z - plan->target.z);
			const int exit = VehAI_AngleDelta(exitAngle, driver->angle);
			const int horizon = (int)(VehAI_ForwardSpeed(driver) * (32 / 256.0f));
			const int turn = plan->previewDistance > 0 && plan->previewDistance < horizon ?
			                     plan->previewBend : 0;
			const int wish = 2 * error + 3 * exit / 2 + turn;
			if (abs(wish) > 65 && abs(exit) < 1340)
			{
				sign = wish > 0 ? 1 : -1;
			}
		}
		if ((store || sequence == SEQ_SETUP || technique == ROAD_SEQUENCE || technique == ROAD_SWEEP) &&
		    abs(error) < (store ? 110 : 65) && abs(bend) < (store ? 160 : 90))
		{
			const int arc = VehAIRoad_SlideArc(driver, plan, VehAI_Position(driver));
			if (abs(arc) > 110 && arc * error >= (store ? -12500 : -3000)) { sign = arc > 0 ? 1 : -1; }
		}
		if (!store && !banking && plan && plan->guided && plan->previewBend * sign < -160)
		{
			const float ticksToChange = plan->previewDistance / fmaxf(1, VehAI_ForwardSpeed(driver) / 256.0f);
			const int available = ticksToChange < 18 ? 1 : ticksToChange < 30 ? 2 : 3;
			if (driver->drivingAI.slideGoal > available)
			{
				driver->drivingAI.slideGoal = available;
			}
		}
		if (!store && !banking && plan && plan->manoeuvres && plan->slideWindowTicks > 0 && plan->previewBend * sign < -120)
		{
			// Budget the complete entry/boost/exit before an opposite corner.
			// Difficulty still sets the desired chain; this only caps an unsafe
			// commitment and never awards the predicted boosts.
			const int available = plan->slideWindowTicks < 24 ? 1 : plan->slideWindowTicks < 42 ? 2 : 3;
			if (driver->drivingAI.slideGoal > available)
			{
				driver->drivingAI.slideGoal = available;
			}
		}
		if (stairs && corner < 300 && abs(error) < 235)
		{
			sign = plan->stair == STAIR_LEFT ? 1 : -1;
		}
		driver->drivingAI.slideHopTicks = sign * VEH_AI_SLIDE_HOP_TICKS;
		driver->drivingAI.slideCooldown = VehAI_SlideCooldown(driver, skill);
		driver->drivingAI.held |= BTN_L1;
	}
}

static bool VehAI_TerrainHop(struct Driver *driver, Vec3 target, int error)
{
	if (driver->kartState != KS_NORMAL || !(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) || driver->jump_CooldownMS > 0 ||
	    (driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)) || driver->drivingAI.yieldAction || abs(error) > 250 || !VehAIWorld_CanCarryOffroad(driver, 600))
	{
		return false;
	}
	const Vec3 position = {driver->posCurr.x / 256, driver->posCurr.y / 256, driver->posCurr.z / 256};
	const float distance = hypotf(target.x - position.x, target.z - position.z);
	if (distance < 1)
	{
		return false;
	}
	const float lead = fminf(distance, VehAI_ForwardSpeed(driver) / 256.0f * (VehAI_SkillFor(driver)->rampLeadTicks + 1));
	const Vec3 ahead = {position.x + (int)((target.x - position.x) * lead / distance), position.y,
	                    position.z + (int)((target.z - position.z) * lead / distance)};
	if (VehAIWorld_TerrainScale(position) >= 256 && VehAIWorld_TerrainScale(ahead) >= 256)
	{
		return false;
	}
	const VehAIRisk risk = VehAIWorld_Risk(driver, position, target, 12);
	if (risk.imminent || risk.cost > 120 || !VehAIWorld_ClearJump(position, target))
	{
		return false;
	}
	driver->drivingAI.slideHopTicks = 0;
	driver->drivingAI.held |= BTN_L1;
	s_vehAISlideDecision[driver->driverID] = "TERRAIN_HOP";
	return true;
}

static bool VehAI_RampHop(struct Driver *driver, bool markedRamp, Vec3 road, int error, int segment, int height)
{
	// A marked jump still takes priority over preserving a faster fire tier.
	if (!markedRamp && VehAI_KeepSuperFire(driver))
	{
		return false;
	}
	if (VehAI_ForwardSpeed(driver) < driver->const_Speed_ClassStat / 2 || abs(error) > VEH_AI_RAMP_ALIGNMENT || driver->drivingAI.reverseTicks ||
	    driver->drivingAI.stuckTicks || driver->drivingAI.yieldAction || (driver->actionsFlagSet & ACTION_DRIVING_AGAINST_WALL) ||
	    (driver->kartState != KS_NORMAL && driver->kartState != KS_DRIFTING))
	{
		return false;
	}
	const Vec3 position = {driver->posCurr.x / 256, driver->posCurr.y / 256, driver->posCurr.z / 256};
	const float dx = position.x - road.x, dz = position.z - road.z;
	if (dx * dx + dz * dz > VEH_AI_RAMP_LINE_DISTANCE * VEH_AI_RAMP_LINE_DISTANCE)
	{
		return false;
	}
	const bool grounded = (driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) != 0;
	// Rolling off the lip still permits a real coyote hop. A hop already in
	// progress, damage or falling off the route must not become an air jump.
	bool lip =
	    !grounded && driver->jump_CoyoteTimerMS > 0 && driver->jump_CooldownMS <= 32 && !driver->jump_ForcedMS && !(driver->actionsFlagSet & ACTION_AIRBORNE);
	const VehAISkill *skill = VehAI_SkillFor(driver);
	if (grounded && driver->jump_CooldownMS <= 32)
	{
		const float heading = driver->angle * (6.28318530718f / ANG_TWO_PI);
		const float forwardX = sinf(heading), forwardZ = cosf(heading);
		const SVec3 normal = driver->normalVecUP;
		const float rise = -(normal.x * forwardX + normal.z * forwardZ);
		// Two local floor probes only on plausible ramps; no world scan or
		// expensive trajectory search for every racer on every straight.
		if (markedRamp || (normal.y > 1024 && rise > normal.y * .06f))
		{
			const float ticks = skill->rampLeadTicks + (4 - driver->drivingAI.skillBias) * .06f;
			const float distance = VehAI_ForwardSpeed(driver) / 256.0f * ticks;
			const Vec3 ahead = {position.x + forwardX * distance, position.y, position.z + forwardZ * distance};
			lip = VehAIWorld_RampLip(position, ahead);
		}
	}
	if (!lip)
	{
		return false;
	}
	if (driver->kartState == KS_DRIFTING && driver->KartStates.Drifting.numBoostsAttempted < driver->drivingAI.slideGoal &&
	    error * (driver->multDrift < 0 ? -1 : 1) > (VehAI_ExpertSlide(driver) ? -220 : -150) && abs(height) < (VehAI_ExpertSlide(driver) && !markedRamp ? 460 : VEH_AI_SLIDE_MAX_HEIGHT) && driver->normalVecUP.y > 3500 &&
	    VehAI_SlideSpace(driver, error, height))
	{
		// Carry a productive slide over a small crest when the landing is
		// clear. A tall ramp or unsafe landing still wins over chasing boosts.
		return false;
	}
	driver->drivingAI.slideHopTicks = 0;
	driver->drivingAI.held &= ~(BTN_L1 | BTN_R1);
	// A stable per-racer/approach judgement avoids rerolling a missed takeoff
	// every tick until it succeeds. All tiers keep a small human error margin.
	const u32 judgement = driver->drivingAI.personaSeed ^ ((u32)(driver->lapIndex + 1) * 0x9e3779b9u) ^ ((u32)segment * 0x85ebca6bu);
	int missChance = skill->rampMissChance - driver->drivingAI.skillBias;
	if (!markedRamp && driver->drivingAI.abilitiesReady)
	{
		// Lower tiers need not exploit every incidental crest. Required graph
		// jumps and marked NAV ramps retain their existing traversal handling.
		const int optionalMiss = 20 - driver->drivingAI.abilities.jumps * 20 / 65;
		missChance += optionalMiss > 0 ? optionalMiss : 0;
		if (driver->drivingAI.style.enabled)
		{
			// Flair influences how often the racer looks for incidental
			// boosts. Leave marked ramps and committed launches alone.
			missChance += (95 - driver->drivingAI.style.flair) / 6;
			missChance += (100 - driver->drivingAI.abilities.jumps) / 2;
		}
	}
	if (driver->drivingAI.abilities.jumps == 100 && !driver->drivingAI.style.enabled) { missChance = 0; }
	else if (missChance < 1)
	{
		missChance = 1;
	}
	if (driver->kartState == KS_NORMAL && !(driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)) && (int)(judgement % 100) >= missChance)
	{
		driver->drivingAI.held |= BTN_L1;
	}
	return true;
}

// Resolve one decision per opportunity. Repeated frames of a countdown
// or descent cannot turn a missed attempt into a guaranteed launch.
static int VehAI_RevChance(enum DifficultyLevel level, int timing, bool recovery)
{
	static const VehAIProfileRange start[DIFFICULTY_COUNT] = {
	    [DIFFICULTY_EASY] = {0, 0}, [DIFFICULTY_NORMAL] = {15, 35}, [DIFFICULTY_HARD] = {40, 65},
	    [DIFFICULTY_SUPER_HARD] = {70, 88}, [DIFFICULTY_ULTRA_HARD] = {90, 100}};
	static const VehAIProfileRange restart[DIFFICULTY_COUNT] = {
	    [DIFFICULTY_EASY] = {0, 0}, [DIFFICULTY_NORMAL] = {5, 20}, [DIFFICULTY_HARD] = {25, 50},
	    [DIFFICULTY_SUPER_HARD] = {55, 80}, [DIFFICULTY_ULTRA_HARD] = {83, 100}};
	const VehAIProfileTier *tier = &s_vehAIProfileTiers[level];
	const VehAIProfileRange range = VehAIProfile_Limits(tier);
	return VehAIProfile_Map(tier, recovery ? restart[level] : start[level], VehAIProfile_Clamp(timing, range.low, range.high));
}

static int VehAI_RevIntent(const struct Driver *driver, bool recovery)
{
	const enum DifficultyLevel level = VehAI_CurrentDifficulty();
	if (level == DIFFICULTY_EASY) { return 0; }
	const VehAIRaceProfile *profile = VehAI_RaceProfile(driver);
	const VehAIRaceSkills *skills = profile ? &profile->skills : NULL;
	const int timing = skills ? (skills->talent.boostTiming + (recovery ? skills->recovery : skills->composure) + 1) / 2 :
	                   driver->drivingAI.abilities.boostTiming;
	const int chance = VehAI_RevChance(level, timing, recovery);
	// The normal decision stream is stationary while inputs are locked.
	// Reading it here leaves subsequent driving and weapon rolls intact.
	const u32 event = recovery ? driver->drivingAI.decisionRng ^ driver->numTimesMaskGrab : 0;
	const u32 roll = VehAIItem_Opportunity(driver->drivingAI.personaSeed, event, recovery ? 34 : 33);
	return (int)(roll % 100) < chance ? timing : 0;
}

// Time the final press from the mask's visible descent. A skilled
// driver can release above the line and recharge before touchdown.
static u32 VehAI_RestartInput(const struct Driver *driver)
{
	enum { FINAL_TICKS = 8, RECHARGE_TICKS = 18 };
	const int timing = VehAI_RevIntent(driver, true);
	if (!timing) { return 0; }
	const int height = driver->posCurr.y - driver->quadBlockHeight - VEH_STUCK_REV_MASK_RELEASE_HEIGHT;
	const int charge = FINAL_TICKS - (100 - timing) / 25;
	if (charge <= 0 || driver->KartStates.RevEngine.lockoutFlags || driver->KartStates.RevEngine.releaseCooldownTimerMS)
	{
		return 0;
	}
	if (height <= charge * VEH_STUCK_REV_MASK_DESCENT_STEP)
	{
		return BTN_CROSS;
	}
	if (timing >= 75 && height >= RECHARGE_TICKS * VEH_STUCK_REV_MASK_DESCENT_STEP &&
	    driver->KartStates.RevEngine.chargeState != REV_ENGINE_CHARGE_RELEASED_ABOVE_ACCEL &&
	    driver->KartStates.RevEngine.fireLevel <= driver->const_AccelSpeed_ClassStat + VEH_AI_REV_MARGIN)
	{
		return BTN_CROSS;
	}
	return 0;
}

static u32 VehAI_CountdownInput(const struct Driver *driver)
{
	if (driver->kartState != KS_ENGINE_REVVING)
	{
		return 0;
	}
	const int timing = VehAI_RevIntent(driver, false);
	if (!timing || GAME_TRACKER->trafficLightsTimer > (timing - 9) * 128) { return 0; }
	// Read the same rev meter as a player. Releasing above the acceleration
	// mark grows the next charge; the vehicle state machine awards the boost.
	if (driver->KartStates.RevEngine.lockoutFlags || driver->KartStates.RevEngine.releaseCooldownTimerMS ||
	    driver->KartStates.RevEngine.chargeState == REV_ENGINE_CHARGE_RELEASED_ABOVE_ACCEL)
	{
		return 0;
	}
	const int level = driver->KartStates.RevEngine.fireLevel;
	const bool finalCharge = GAME_TRACKER->trafficLightsTimer <= VEH_AI_REV_FINAL_CHARGE;
	const bool fullMeter = driver->KartStates.RevEngine.boostMeter >= driver->const_AccelSpeed_ClassStat + driver->const_SacredFireSpeed;
	if ((fullMeter || finalCharge) && driver->KartStates.RevEngine.overRevTimerMS < 96)
	{
		return BTN_CROSS;
	}
	return level <= driver->const_AccelSpeed_ClassStat + VEH_AI_REV_MARGIN ? BTN_CROSS : 0;
}

// A narrow gap can cut across the kart's current momentum even though
// the road connects around it. Check for a real edge two ticks ahead,
// then require room for both tyres on the far side of an ordinary hop.
static bool VehAI_GapHop(const struct Driver *driver, Vec3 position, Vec3 target)
{
	if (!driver->underDriver || driver->underDriver->quadFlags & QUADBLOCK_FLAG_LOW_GRAVITY ||
	    abs(driver->velocity.y) > 1200 || abs(target.y - position.y) > 90)
	{
		return false;
	}
	const int vx = driver->velocity.x / 256, vz = driver->velocity.z / 256;
	const Vec3 lip = {position.x + vx * 2, position.y, position.z + vz * 2};
	if (!VehAIWorld_RampLip(position, lip))
	{
		return false;
	}
	const Vec3 landing = {position.x + vx * 9, position.y, position.z + vz * 9};
	const Vec3 runout = {position.x + vx * 12, position.y, position.z + vz * 12};
	return VehAIWorld_ClearJump(position, landing) && VehAIWorld_ClearSlideCorridor(landing, runout) &&
	       VehAIWorld_Risk(driver, position, runout, 12).cost < 80;
}

static bool VehAI_CornerHopSpace(const struct Driver *driver, Vec3 position, Vec3 target, int error)
{
	const float speed = VehAI_ForwardSpeed(driver) / 256.0f;
	const float turn = copysignf(driver->const_TurnRate, error);
	Vec3 previous = position;
	for (int step = 1; step <= 2; step++)
	{
		const int ticks = VEH_AI_HOP_PREVIEW_TICKS / 2;
		const float heading = (driver->angle + turn * ticks * (step - .5f)) * (6.28318530718f / ANG_TWO_PI);
		Vec3 next = {previous.x + sinf(heading) * speed * ticks, position.y + (target.y - position.y) * step / 2, previous.z + cosf(heading) * speed * ticks};
		if (!VehAIWorld_ClearCorridor(previous, next) || VehAIWorld_RiskAt(driver, previous, next, (step - 1) * ticks, ticks).cost >= 80)
		{
			return false;
		}
		previous = next;
	}
	return true;
}

// A brake press costs the whole reserve. Check where the kart can
// actually travel for the next few ticks before choosing a gentler input.
static bool VehAI_CoastSpace(const struct Driver *driver, Vec3 position, Vec3 target, int error)
{
	const float step = VehAI_ForwardSpeed(driver) / 256.0f;
	const int slip = VehAI_SlipAngle(driver);
	Vec3 previous = position;
	for (int i = 0; i < 2; i++)
	{
		const float yaw = copysignf(driver->const_TurnRate * (1 + i * 3), error);
		const float angle = (driver->angle + slip + yaw) * (6.28318530718f / ANG_TWO_PI);
		const Vec3 point = {previous.x + (int)(sinf(angle) * step * 4), position.y + (target.y-position.y) * (i+1) / 4,
		                    previous.z + (int)(cosf(angle) * step * 4)};
		if (!VehAIWorld_ClearSlideCorridor(previous,point) || VehAIWorld_RiskAt(driver, previous, point, 4 * i, 4).cost >= 80)
		{
			return false;
		}
		previous = point;
	}
	return true;
}

// Keep the next landing, branch and traffic decisions in control. On a
// clear supported bend a brief lift preserves a paid boost. Once slow,
// resume driving as the exit comes into line instead of holding a pivot.
static bool VehAI_RollBend(const struct Driver *driver, const VehAIRoadPlan *plan, Vec3 position,
                           Vec3 target, Vec3 further, int error, int corner, int speed)
{
	enum { ROLL_MIN_BANK = 96, ROLL_MAX_ERROR = 560, ROLL_MAX_BEND = 790,
	       EXIT_MAX_ERROR = 395, EXIT_MAX_BEND = 640, EXIT_MAX_HEADING = 525 };
	const bool bank = driver->reserves >= ROLL_MIN_BANK;
	if ((plan->momentum != MOMENTUM_ROLL && plan->momentum != MOMENTUM_EXIT) ||
	    (plan->momentum == MOMENTUM_ROLL && !bank) || !plan->guided || plan->landingTurn ||
	    driver->kartState != KS_NORMAL || driver->drivingAI.slideHopTicks || driver->drivingAI.impactTicks ||
	    driver->currentTerrain == TERRAIN_ICE || driver->drivingAI.rescueTicks ||
	    (driver->actionsFlagSet & ACTION_DRIVING_AGAINST_WALL) || speed <= 0 ||
	    abs(error) > (bank ? ROLL_MAX_ERROR : EXIT_MAX_ERROR) || corner > (bank ? ROLL_MAX_BEND : EXIT_MAX_BEND) ||
	    !VehAI_HasExit(target, further))
	{
		return false;
	}
	if (!bank)
	{
		const int out = VehAI_AngleDelta(ratan2(further.x - target.x, further.z - target.z), driver->angle);
		if (speed > driver->const_Speed_ClassStat || abs(out) > EXIT_MAX_HEADING)
		{
			return false;
		}
	}
	return VehAI_ExitClear(driver, plan) && VehAI_CoastSpace(driver, position, target, error);
}

// During a connected turn the pursuit point still describes the current
// corner. Blend in its exit tangent before committing to another hop.
// Dedicated approach, avoidance, brake and item decisions retain priority.
static void VehAI_LinkTurns(struct Driver *driver, const VehAIRoadPlan *plan, Vec3 position, Vec3 target,
                            Vec3 further, int error, int bend, int speed)
{
	const bool carry = plan->momentum == MOMENTUM_CARRY;
	if (!plan->momentum || !plan->active || plan->brake || plan->saveHop || plan->wait || plan->breakable ||
	    plan->committed || plan->preparing || plan->preserveSpeed || plan->landingTurn ||
	    driver->drivingAI.stuckTicks || driver->drivingAI.reverseTicks || driver->drivingAI.yieldAction ||
	    driver->instTntRecv || driver->clockReceive || !VehAI_ExpertTurn(driver) ||
	    driver->reserves < (carry ? 480 : 130) || speed < (carry ? 12000 : 11300) ||
	    (carry && driver->fireSpeedCap < driver->const_SacredFireSpeed) ||
	    abs(error) > 640 || abs(bend) < (carry ? 200 : 210) || abs(bend) > 1100 ||
	    (driver->kartState != KS_NORMAL && driver->kartState != KS_DRIFTING) ||
	    !VehAI_HasExit(target, further) || VehAI_TrafficWithin(driver, plan->trafficRange ? plan->trafficRange : 1000))
	{
		return;
	}
	const int out = VehAI_AngleDelta(ratan2(further.x - target.x, further.z - target.z), driver->angle);
	const int aim = VehAI_AngleDelta(ratan2(further.x - position.x, further.z - position.z), driver->angle);
	if (abs(out) > 1270 || abs(aim) > 800)
	{
		return;
	}
	const int sign = out > 0 ? 1 : -1;
	if (driver->kartState == KS_DRIFTING)
	{
		// With a funded exit, release the old shoulder before the kart
		// needs to reverse direction. A productive aligned drift stays live.
		if (carry && driver->multDrift * sign < 0 && error * sign > -200 && abs(out) > 330)
		{
			driver->drivingAI.held &= ~(BTN_L1 | BTN_R1);
			driver->drivingAI.steer = sign > 0 ? 1 : 255;
			s_vehAISlideDecision[driver->driverID] = "UNWIND";
		}
		return;
	}
	const int turn = error + (int)((carry ? .48f : .34f) * (out - error));
	if (abs(turn) > 125 && turn * out > 0 && error * sign > -265 && abs(out) > 215)
	{
		driver->drivingAI.steer = turn > 0 ? 1 : 255;
		if (driver->drivingAI.slideHopTicks * sign < 0 && abs(out) > 420)
		{
			driver->drivingAI.slideHopTicks = 0;
			driver->drivingAI.held &= ~(BTN_L1 | BTN_R1);
		}
		s_vehAISlideDecision[driver->driverID] = "FLOW";
	}
}

// Aim up a rising approach before rotating over the crest. Turning
// against the slope too early clips the inside wall and drains the bank.
static void VehAI_StairCrest(struct Driver *driver, Vec3 position, Vec3 target, int error, int bend)
{
	enum { CREST_RESERVE = 3900, CREST_BIAS = 88, CREST_DEADBAND = 32 };
	const SVec3 normal = driver->normalVecUP;
	if (driver->reserves <= CREST_RESERVE || abs(error) >= 670 || abs(bend) >= 1100 ||
	    normal.y >= 3930 || normal.y <= 3000)
	{
		return;
	}
	const int uphill = VehAI_AngleDelta(ratan2(-normal.x, -normal.z), driver->angle);
	if (abs(uphill) >= 525 || VehAIWorld_Risk(driver, position, target, 8).cost >= 80)
	{
		return;
	}
	const int aim = uphill + (bend > 0 ? CREST_BIAS : -CREST_BIAS);
	driver->drivingAI.steer = abs(aim) < CREST_DEADBAND ? VEH_AI_STICK_CENTER : (aim > 0 ? 1 : 255);
	if (driver->drivingAI.held & BTN_SQUARE)
	{
		driver->drivingAI.held = 0;
	}
}

// Turn while the tyres are light, before the bend behind the crest
// disappears from the short pursuit curve. A live landing or gate owns
// its inputs. Brake replacement requires an independently supported exit.
static void VehAI_CornerEntry(struct Driver *driver, const VehAIRoadPlan *plan, Vec3 position, Vec3 target,
                              Vec3 further, int error, int bend, int speed, bool grounded)
{
	if (!plan->entryMode || !plan->active || plan->committed || plan->preparing || plan->brake ||
	    plan->wait || plan->saveHop || plan->breakable || driver->drivingAI.stuckTicks ||
	    driver->drivingAI.reverseTicks || driver->drivingAI.yieldAction || driver->instTntRecv ||
	    driver->clockReceive || !VehAI_ExpertTurn(driver) || driver->reserves < 256 ||
	    driver->fireSpeedCap < driver->const_SacredFireSpeed || speed <= 11200)
	{
		return;
	}

	// A short hop over level road is not a crest. Keep the existing
	// steering until we can see a rise or have meaningful airtime.
	if (speed > 13000 && abs(error) < 650 && abs(bend) >= 345 && abs(bend) < 840 &&
	    (further.y - position.y > 70 || (driver->jump_LandingBoost > 64 &&
	        (driver->jumpMeter >= 320 || further.y >= position.y))) &&
	    (driver->kartState == KS_NORMAL || driver->kartState == KS_DRIFTING))
	{
		const int sign = bend > 0 ? 1 : -1;
		// Unwind a drift in the previous direction only once the current
		// heading permits it. Keep active drift input otherwise.
		if (error * sign > -185)
		{
			driver->drivingAI.steer = sign > 0 ? 1 : 255;
			if (driver->kartState == KS_DRIFTING && driver->multDrift * sign < 0)
			{
				driver->drivingAI.held &= ~(BTN_L1 | BTN_R1);
			}
			s_vehAISlideDecision[driver->driverID] = "ROLL_IN";
		}
	}
	if (driver->jumpMeter >= 320 && driver->kartState == KS_NORMAL && abs(error) < 840 &&
	    (driver->drivingAI.held & BTN_SQUARE) && !VehAI_CrowdedLanding(driver) &&
	    VehAI_CoastSpace(driver, position, target, error))
	{
		driver->drivingAI.held = 0;
		driver->drivingAI.steer = error > 0 ? 1 : 255;
		if (abs(error) > 340 && grounded && !driver->jump_CooldownMS && !driver->drivingAI.turnHopCooldown &&
		    !(driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)) && VehAI_CornerHopSpace(driver, position, target, error))
		{
			driver->drivingAI.held |= BTN_L1;
			driver->drivingAI.turnHopCooldown = VEH_AI_TURN_HOP_COOLDOWN;
		}
		s_vehAISlideDecision[driver->driverID] = "ROUND";
	}
}

// On unguarded road, reacting to heading error alone is too late: the
// kart can be aimed correctly while already going too fast for the bend.
// Compare the upcoming change of heading over a rolling span to this
// engine's yaw per tick. Use the result only for steering and button input.
static int VehAI_DeckApproach(const struct Driver *driver, const struct NavFrame *route, int count, int closest, float along)
{
	const struct TrackStages *course = VehStages_Get(GAME_TRACKER);
	// A continuous room route can have just as little runoff as a stage.
	// A marked open deck still needs the runoff check on mapped roads.
	const bool ordinary = !course && !VehAIRoad_HasNetwork();
	if ((!ordinary && (!course || !(course->options & TRACK_OPEN_DECK_CORNERS))) || driver->const_TurnRate <= 0)
	{
		return 0;
	}
	int end = ordinary ? count : closest;
	for (int i = 0; course && i < course->count; ++i)
	{
		if (closest >= course->gates[i].first && closest <= course->gates[i].last)
		{
			end = course->gates[i].last;
			break;
		}
	}
	// Keep the window inside this stage. Never measure curvature across a portal.
	enum { SPAN = 8, HORIZON = 42 };
	int tightest = 0;
	float distances[HORIZON + 1];
	distances[0] = -along;
	float limit = 26000;
	for (int i = 1; i <= HORIZON && closest + i < end && closest + i < count; ++i)
	{
		distances[i] = distances[i - 1] + route[closest + i - 1].distToNextNavXZ;
		if (i < SPAN || (i & 1)) { continue; }
		const int delta = abs(VehAI_AngleDelta(route[closest + i].rot[1] * 16, route[closest + i - SPAN].rot[1] * 16));
		if (delta < (ordinary ? 190 : 112)) { continue; }
		const float arc = distances[i] - distances[i - SPAN];
		const float corner = fmaxf(5700, (arc * 256.0f * driver->const_TurnRate * .88f) / delta);
		const float lead = fmaxf(0, distances[i - SPAN] - 110);
		// Stopping distance in the native 8-bit fractional velocity units.
		const float entry = sqrtf(corner * corner + 2.0f * 256 * 295 * lead);
		if (entry < limit)
		{
			limit = entry;
			tightest = i;
		}
	}
	if (ordinary)
	{
		if (!tightest || limit > 15600) { return 0; }
		// Check the runoff straight ahead of the bend. Leave open turns to
		// the normal slide controller. Probe once for the limiting curve.
		const struct NavFrame *start = route + closest + tightest - SPAN;
		const struct NavFrame *finish = start + SPAN;
		const float heading = start->rot[1] * (6.28318530718f / 256);
		const float distance = distances[tightest] - distances[tightest - SPAN] + 380;
		const Vec3 runoff = {start->pos.x + (int)(sinf(heading) * distance), finish->pos.y,
		                     start->pos.z + (int)(cosf(heading) * distance)};
		if (VehAIWorld_Supports(runoff)) { return 0; }
	}
	return (int)limit;
}

// A kart can be relaunched into a wall on the first drivable tick
// after a crash on a pad. Reversing is ineffective while the pad keeps
// firing. Hop clear at the first opportunity with the existing steering.
static bool VehAI_ClearPad(struct Driver *driver, const VehAIRoadPlan *plan, int moved)
{
	enum { PAD_PIN_TICKS = 3, PAD_LAUNCH_TICKS = 10, PAD_PIN_DISTANCE = 14, PAD_PIN_SPEED = 9300 };
	// A mask can release a stationary kart directly onto a takeoff pad.
	// Give it a short run-up before treating the pad as a wall pin.
	const bool launch = driver->drivingAI.roadPhase && plan->committed;
	const int delay = launch ? PAD_LAUNCH_TICKS : PAD_PIN_TICKS;
	if (!(driver->stepFlagSet & COLL_STEP_TRIGGER_TURBO_PAD_MASK) ||
	    !(driver->actionsFlagSet & ACTION_NEW_BOOST) || driver->kartState != KS_NORMAL ||
	    !(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) || driver->instTntRecv || driver->clockReceive ||
	    plan->wait || plan->saveHop || plan->hop || driver->drivingAI.noProgressTicks < delay ||
	    moved >= PAD_PIN_DISTANCE || VehAI_ForwardSpeed(driver) >= PAD_PIN_SPEED)
	{
		return false;
	}
	driver->drivingAI.held = BTN_CROSS;
	if (!driver->jump_CooldownMS && !(driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)))
	{
		driver->drivingAI.held |= BTN_L1;
	}
	return true;
}

static void VehAI_RecoverySteering(struct Driver *driver, int error, bool onRoad)
{
	// Backing towards the same wall again can leave the driver pinned
	// between it and a hazard. After two unsuccessful attempts in one
	// sector, alternate steering lock on subsequent three-point turns.
	const bool retry = onRoad && driver->drivingAI.recoveryAttempts >= 2;
	driver->drivingAI.recoverySteer = retry ? 256 - driver->drivingAI.recoverySteer : (error > 0 ? 255 : 1);
	if (onRoad && !retry)
	{
		driver->drivingAI.recoverySector = (u8)driver->checkpoint.currentIndex;
		driver->drivingAI.recoveryAttempts++;
	}
}

// A charge section is a stretch of road, not a sequence of button presses.
// Compare requested yaw with this kart's turn authority. Save a full boost
// for the next bend when there is room, or cash it in before lifting.
typedef struct
{
	int lead, hop, pivot, protect, release, earlyTap, rebuild;
} VehAIChargeProfile;

static const VehAIChargeProfile *VehAI_ChargeProfile(unsigned engine)
{
	// Percentages of the upcoming bend, available steering rate (four
	// columns) and usable boost window. A zero release lets the normal
	// pivot threshold decide when to end a drift. Rebuild is a percentage
	// of normal engine speed below which an optional hop costs acceleration.
	static const VehAIChargeProfile profiles[] = {
	    [BALANCED] = {14, 101, 158, 196, 145, 55, 82},
	    [ACCEL] = {11, 62, 144, 176, 0, 52},
	    [SPEED] = {14, 70, 158, 196, 180, 55},
	    [TURN] = {11, 62, 144, 176, 148, 52},
	};
	return engine < len(profiles) ? &profiles[engine] : NULL;
}

enum
{
	CHARGE_MIN_DISTANCE = 240,
	CHARGE_MIN_TICKS = 23,
	CHARGE_STEER_SCALE = 110,
	CHARGE_STRAIGHT = 8,
	CHARGE_TURN_IN = 22,
	CHARGE_PIVOT_ANGLE = 98,
	CHARGE_COUNTER_ANGLE = 45,
	CHARGE_RELEASE_ANGLE = 105,
	CHARGE_DRIFT_LIMIT = 141,
	CHARGE_BANK_TAP = 17,
	CHARGE_PROTECT_TAP = 73,
	CHARGE_HOP_STEER_SCALE = 105,
	CHARGE_HOP_LEAD = 10,
	CHARGE_HOP_PRESSURE = 70,
	CHARGE_HOP_PIVOT = 145,
	CHARGE_HOP_WIDE_PIVOT = 162,
	CHARGE_TAP_MARGIN = 64,
};

static int VehAI_ChargeTap(const struct Driver *driver, const VehAIChargeProfile *profile, bool burning)
{
	const int meter = driver->turbo_MeterRoomLeft;
	int percent = burning ? CHARGE_BANK_TAP : profile->earlyTap;
	if (burning && driver->reserves <= meter + CHARGE_TAP_MARGIN && driver->fireSpeedCap > driver->const_SingleTurboSpeed)
	{
		percent = CHARGE_PROTECT_TAP;
	}
	return (u8)driver->const_turboLowRoomWarning * BOOST_TICK * VehAIStyle_BoostWindow(driver, percent) / 100;
}

static void VehAI_ChargeSlide(struct Driver *driver, const VehAIChargeProfile *profile, bool burning, bool release, int turn,
                              const VehAISectorCue *sector)
{
	if (driver->KartStates.Drifting.numBoostsAttempted >= 3 || VehAI_KeepSuperFire(driver))
	{
		return;
	}
	const u32 hold = driver->buttonUsedToStartDrift & (BTN_L1 | BTN_R1);
	const u32 tap = hold == BTN_L1 ? BTN_R1 : BTN_L1;
	const int meter = driver->turbo_MeterRoomLeft;
	const bool ready = meter > 0 && meter < (u8)driver->const_turboLowRoomWarning * 32 &&
	                   !(driver->drivingAI.previousHeld & tap);
	const bool take = ready && (release || meter <= VehAI_SectorTap(driver, sector, VehAI_ChargeTap(driver, profile, burning)));
	if (!hold || (release && !take))
	{
		return;
	}
	// The meter is also zero on the reset tick between two boosts.
	driver->drivingAI.held |= hold;
	driver->drivingAI.steer = VehAI_DriftSteer(driver, turn);
	s_vehAISlideDecision[driver->driverID] = "CHARGE_SLIDE";
	if (take)
	{
		driver->drivingAI.held |= tap;
		s_vehAISlideDecision[driver->driverID] = "CHARGE_BOOST";
	}
}

// The normal pivot uses Square, which clears reserves even in flight.
// Only practised turns may trade that extra yaw for a powered landing.
// Keep the selected stick angle and all of the usual hazard overrides.
static bool VehAI_CarryTurn(const struct Driver *driver, const VehAIRoadPlan *plan, int speed, int turn)
{
	return plan->airCarryThreshold && driver->reserves >= plan->airCarryThreshold &&
	       (!plan->carryAngle || abs(turn) <= plan->carryAngle) &&
	       speed > 7200 && driver->kartState == KS_NORMAL &&
	       !plan->wait && !plan->brake && !driver->drivingAI.yieldAction &&
	       !driver->drivingAI.reverseTicks && !driver->drivingAI.stuckTicks &&
	       !driver->instTntRecv && !driver->clockReceive &&
	       !(driver->stepFlagSet & COLL_STEP_TRIGGER_TURBO_PAD_MASK);
}

// Approximate the inverse of VehPhysJoystick_GetStrength for a short
// correction before a second hop. The first fifth of the requested turn
// uses half of the 94-unit response curve. Full lock starts at 127, so
// there is a jump in actual yaw between the last two stick positions.
static int VehAI_HopSteer(int strength)
{
	enum { HALF_CURVE = 47, KNEE = 20, LAST_PARTIAL = 70, FULL_LOCK = 78 };
	if (strength >= FULL_LOCK)
	{
		return 127;
	}
	if (strength >= LAST_PARTIAL)
	{
		return 126;
	}
	if (strength > KNEE)
	{
		// 47 / 80 rounded to hundredths.
		return VEH_AI_STEER_DEADZONE + HALF_CURVE + 59 * (strength - KNEE) / 100;
	}
	return VEH_AI_STEER_DEADZONE + HALF_CURVE * strength / KNEE;
}

static bool VehAI_ChargeDrive(struct Driver *driver, const VehAIRoadPlan *plan, Vec3 position, Vec3 target,
                              int speed, int error, int bend, bool grounded)
{
	const bool linked = plan->linkedHop;
	// Saving the next takeoff forbids a drift on the ground, while a
	// linked turn can still steer during the flight leading up to it.
	if ((!plan->chargeTarget && !linked) || (plan->saveHop && (!linked || grounded)) ||
	    plan->hop || plan->brake || plan->wait || plan->breakable ||
	    driver->drivingAI.stuckTicks || driver->drivingAI.reverseTicks || driver->drivingAI.yieldAction ||
	    driver->instTntRecv || driver->clockReceive || speed <= 0 || !driver->const_TurnRate ||
	    (driver->kartState != KS_NORMAL && driver->kartState != KS_DRIFTING))
	{
		return false;
	}
	const unsigned engine = Character_DriverEngine(driver->driverID);
	const VehAIChargeProfile *profile = VehAI_ChargeProfile(engine);
	if (!profile)
	{
		return false;
	}
	const int turn = error + (linked ? CHARGE_HOP_LEAD : profile->lead) * bend / 100;
	const int sign = turn > 0 ? 1 : -1;
	const float distance = fmaxf(CHARGE_MIN_DISTANCE, hypotf(target.x - position.x, target.z - position.z));
	const float radians = 6.28318530718f / ANG_TWO_PI;
	const float yaw = 2 * sinf(fminf(abs(turn), 1000) * radians) * speed / (256 * distance * radians);
	const int pressure = (int)(100 * yaw / driver->const_TurnRate);
	const int strength = pressure * (linked ? CHARGE_HOP_STEER_SCALE : CHARGE_STEER_SCALE) / 100;
	const int stick = linked ? VehAI_HopSteer(strength) :
	                  VEH_AI_STEER_DEADZONE + VEH_AI_STEER_RANGE * (strength < 100 ? strength : 100) / 100;
	// A brake tap costs the entire bank, even in mid-air, except on a pad.
	const bool burning = driver->reserves > 0 && !(driver->stepFlagSet & COLL_STEP_TRIGGER_TURBO_PAD_MASK);
	const int threshold = linked ? (engine == SPEED ? CHARGE_HOP_WIDE_PIVOT : CHARGE_HOP_PIVOT) :
	                      (burning ? profile->protect : profile->pivot);
	const bool pivot = pressure > threshold &&
	                   abs(turn) > CHARGE_PIVOT_ANGLE && sign * error > -CHARGE_COUNTER_ANGLE;
	driver->drivingAI.steer = abs(turn) < CHARGE_STRAIGHT ? VEH_AI_STICK_CENTER : VEH_AI_STICK_CENTER - sign * stick;
	driver->drivingAI.held = BTN_CROSS;
	s_vehAISlideDecision[driver->driverID] = "CHARGE_CARRY";
	if (driver->kartState == KS_DRIFTING)
	{
		const int relative = driver->multDrift < 0 ? -turn : turn;
		const bool release = pivot || relative < -CHARGE_RELEASE_ANGLE ||
		                     (plan->chargeDirection && profile->release && pressure > profile->release);
		VehAI_ChargeSlide(driver, profile, burning, release, turn, plan->sector);
		return true;
	}
	if (pivot && !grounded)
	{
		if (VehAI_CarryTurn(driver, plan, speed, turn))
		{
			return true;
		}
		driver->drivingAI.held = BTN_SQUARE | BTN_DOWN;
		driver->drivingAI.arc.airBrake = true;
		s_vehAISlideDecision[driver->driverID] = "CHARGE_TURN";
		return true;
	}

	// After a scrape the kart needs traction. Keep the throttle down until
	// there is useful speed for a slide, unless the turn needs a hop now.
	if (!linked && !burning && grounded && pressure < 100 &&
	    speed * 100 < driver->const_Speed_ClassStat * profile->rebuild)
	{
		driver->drivingAI.steer = abs(turn) < CHARGE_STRAIGHT ? VEH_AI_STICK_CENTER :
		                          VEH_AI_STICK_CENTER - sign * VehAI_HopSteer(strength);
		s_vehAISlideDecision[driver->driverID] = "CHARGE_RECOVER";
		return true;
	}
	const bool room = pressure < CHARGE_DRIFT_LIMIT &&
	                  (plan->chargeDirection || abs(turn) > CHARGE_TURN_IN);
	const bool charge = !linked && !pivot && room && !VehAI_KeepSuperFire(driver) && driver->reserves < plan->chargeTarget &&
	                    plan->chargeDistance > speed / 256.0f * CHARGE_MIN_TICKS;
	const bool held = (driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)) != 0;
	const int hopPressure = linked ? CHARGE_HOP_PRESSURE : profile->hop;
	const bool hop = grounded && !held && !driver->jump_CooldownMS && (pressure > hopPressure || pivot || charge);
	if (hop || (!grounded && charge && (driver->drivingAI.previousHeld & BTN_L1)))
	{
		driver->drivingAI.held |= BTN_L1;
		s_vehAISlideDecision[driver->driverID] = "CHARGE_HOP";
	}
	return true;
}

// A push, pad or late launch can leave the kart flying across the
// exit. Check the projected runout at road height only for a severe
// error on descent. A marked jump or an unsupported target never
// authorises an extra turn.
static bool VehAI_ExposedLanding(const struct Driver *driver, const VehAIRoadPlan *plan, Vec3 position, Vec3 target, int error)
{
	enum { MIN_ERROR = 360, LOOK_TICKS = 14, MIN_FALL = 12 * 256 };
	if (!plan->active || (!plan->guided && !plan->committed) || plan->hop || driver->kartState != KS_NORMAL ||
	    driver->velocity.y >= -MIN_FALL || driver->jump_CoyoteTimerMS || abs(error) < MIN_ERROR ||
	    position.y < target.y - 100 || position.y > target.y + 850)
	{
		return false;
	}
	const Vec3 coast = {position.x + driver->velocity.x * LOOK_TICKS / 256, target.y,
	                    position.z + driver->velocity.z * LOOK_TICKS / 256};
	return !VehAIWorld_Supports(coast) && VehAIWorld_Supports(target);
}

// Tight consecutive bends can ask for more yaw than this engine can
// supply on the ground. A player can hop, then steer with down + brake
// during the airborne part. Re-evaluate every tick so brake is released
// as soon as the heading is good or the tyres touch down.
// On a committed drop, a kart alongside cannot make the ledge any wider.
// Keep the emergency turn when the heading still points past the landing.
static void VehAI_AirTurn(struct Driver *driver, const VehAIRoadPlan *plan, Vec3 position, Vec3 target,
                          int speed, int error, int bend, bool grounded)
{
	if ((plan->airTurn == AI_AIR_NONE && grounded) || plan->brake || plan->wait || plan->saveHop || plan->breakable ||
	    driver->drivingAI.stuckTicks || driver->drivingAI.reverseTicks || driver->drivingAI.yieldAction ||
	    driver->instTntRecv || driver->clockReceive || !VehAI_ExpertTurn(driver) ||
	    (driver->kartState != KS_NORMAL && driver->kartState != KS_DRIFTING) || abs(error) >= 1100 || speed <= 9500)
	{
		return;
	}

	const bool exposed = plan->airTurn == AI_AIR_NONE;
	if (exposed ? !VehAI_ExposedLanding(driver, plan, position, target, error) :
	    VehAI_CrowdedLanding(driver) && (!driver->drivingAI.roadPhase || abs(error) < 160))
	{
		return;
	}
	const bool early = exposed || plan->airTurn == AI_AIR_EARLY;
	const bool switchback = plan->airTurn == AI_AIR_SWITCHBACK;
	const int angle = error + (int)((early ? 8 : 38) * .01f * bend);
	const int sign = angle > 0 ? 1 : -1;
	if (abs(angle) <= 120 || sign * error <= -35)
	{
		return;
	}
	// Pure pursuit curvature times the kart's current speed, in the same
	// angular units per tick as const_TurnRate. Limit the near-field estimate.
	const float distance = fmaxf(425, hypotf(target.x - position.x, target.z - position.z));
	const float radians = 6.28318530718f / ANG_TWO_PI;
	const float yaw = 2 * sinf(fminf(abs(angle), 980) * radians) *
	                  speed / (256.0f * distance) * (ANG_TWO_PI / 6.28318530718f);
	if (yaw <= driver->const_TurnRate * (early ? 1.62f : 2.20f))
	{
		return;
	}
	driver->drivingAI.steer = sign > 0 ? 1 : 255;
	if (driver->kartState == KS_DRIFTING)
	{
		if (switchback)
		{
			driver->drivingAI.slideHopTicks = 0;
			driver->drivingAI.held = BTN_CROSS;
		}
		return;
	}
	driver->drivingAI.slideHopTicks = 0;
	if (!grounded)
	{
		if (!exposed && VehAI_CarryTurn(driver, plan, speed, error))
		{
			driver->drivingAI.held = BTN_CROSS;
			s_vehAISlideDecision[driver->driverID] = "AIR_CARRY";
			return;
		}
		driver->drivingAI.held = BTN_SQUARE | BTN_DOWN;
		driver->drivingAI.arc.airBrake = true;
		s_vehAISlideDecision[driver->driverID] = "AIR_TURN";
	}
	else if (!(driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)) && !driver->jump_CooldownMS)
	{
		driver->drivingAI.held = BTN_L1 | BTN_CROSS;
		s_vehAISlideDecision[driver->driverID] = "TURN_HOP";
	}
	else if (switchback)
	{
		driver->drivingAI.held = BTN_CROSS;
	}
}

static void VehAI_ResetIntent(struct Driver *driver)
{
	driver->drivingAI.stuckTicks = driver->drivingAI.noProgressTicks = driver->drivingAI.reverseTicks = 0;
	driver->drivingAI.recoveryAttempts = driver->drivingAI.escapeTicks = 0;
	driver->drivingAI.tacticTicks = driver->drivingAI.commitTicks = 0;
	driver->drivingAI.tactic = VEH_AI_FOLLOW;
	driver->drivingAI.yieldAction = VEH_AI_KEEP_THROTTLE;
	driver->drivingAI.laneOffset = driver->drivingAI.laneTarget = 0;
	driver->drivingAI.manoeuvre.count = driver->drivingAI.manoeuvre.ticks = 0;
	driver->drivingAI.slideHopTicks = 0;
	driver->drivingAI.turnHopCooldown = 0;
	driver->drivingAI.warningTicks = 0;
}

// Losing control invalidates a planned pass and the old reverse direction.
// Keep the local route search and flight state so a hit on a bridge cannot
// make us attach to the floor below it or count a second shortcut attempt.
static bool VehAI_AfterImpact(struct Driver *driver)
{
	if (driver->kartState == KS_BLASTED || driver->kartState == KS_SPINNING)
	{
		driver->drivingAI.impactTicks = VEH_AI_IMPACT_LOCK;
		driver->drivingAI.reverseTicks = 0;
		driver->drivingAI.noProgressTicks = 0;
		return false;
	}
	if (!driver->drivingAI.impactTicks)
	{
		return false;
	}
	if (driver->kartState == KS_MASK_GRABBED)
	{
		driver->drivingAI.impactTicks = 0;
		return false;
	}
	if (driver->kartState != KS_NORMAL && driver->kartState != KS_DRIFTING)
	{
		return false;
	}
	if (driver->drivingAI.impactTicks != VEH_AI_IMPACT_LOCK)
	{
		driver->drivingAI.impactTicks--;
		return false;
	}
	driver->drivingAI.impactTicks = VEH_AI_RESTART_TICKS;
	VehAI_ResetIntent(driver);
	return true;
}

// An impact can leave the kart moving across the track with its nose
// pointing off the road. Counter that momentum with a short down-brake
// turn only where there is no room to coast. A planned jump owns its lip.
static bool VehAI_CatchEdge(struct Driver *driver, const VehAIRoadPlan *road, Vec3 position, int error)
{
	enum { MIN_ANGLE = 410, PROBE_TICKS = 10, NOSE = 155, REAR = 175, BACK_LIMIT = 3400 };
	if (!driver->drivingAI.impactTicks || driver->kartState != KS_NORMAL || driver->drivingAI.reverseTicks ||
	    driver->instTntRecv || abs(error) < MIN_ANGLE || road->hop || road->wait || road->committed || road->saveHop ||
	    (driver->stepFlagSet & COLL_STEP_TRIGGER_TURBO_PAD_MASK))
	{
		return false;
	}
	const int forward = VehAI_ForwardSpeed(driver);
	if (forward < -BACK_LIMIT)
	{
		return false;
	}
	const int fx = rsin(driver->angle), fz = rcos(driver->angle);
	const Vec3 coast = {position.x + driver->velocity.x * PROBE_TICKS / 256 + fx * NOSE / 4096, position.y,
	                    position.z + driver->velocity.z * PROBE_TICKS / 256 + fz * NOSE / 4096};
	if (VehAIWorld_Supports(coast) || (!(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) && !VehAIWorld_Supports(position)))
	{
		return false;
	}
	if (forward < BACK_LIMIT)
	{
		const Vec3 back = {position.x - fx * REAR / 4096, position.y, position.z - fz * REAR / 4096};
		if (!VehAIWorld_ClearCorridor(position, back))
		{
			return false;
		}
	}
	driver->drivingAI.slideHopTicks = 0;
	// Down-brake engages reverse from rest. The normal steering code
	// then reverses the stick, including during a slow rebound.
	const int turn = forward <= 0 ? -error : error;
	driver->drivingAI.steer = turn > 0 ? 1 : 255;
	driver->drivingAI.held = BTN_SQUARE | BTN_DOWN;
	driver->drivingAI.arc.airBrake = true;
	return true;
}

// After a hit, low scenery can trap a wheel well before a reverse is due.
// A short hop is useful only where we already face a supported runout.
static bool VehAI_Unpin(struct Driver *driver, const VehAIRoadPlan *road, Vec3 position, int error)
{
	if (!driver->drivingAI.impactTicks || driver->kartState != KS_NORMAL || driver->drivingAI.reverseTicks ||
	    driver->drivingAI.stuckTicks < VEH_AI_STALL_HOP_WINDOW || !(driver->collisionFlags & DRIVER_COLL_FLAG_SURFACE_PUSHBACK) ||
	    !(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) || driver->jump_CooldownMS || driver->instTntRecv ||
	    (driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)) || abs(error) > VEH_AI_HOP_ALIGNMENT ||
	    road->brake || road->wait || road->committed || road->saveHop)
	{
		return false;
	}
	const Vec3 landing = {position.x + rsin(driver->angle) * VEH_AI_STALL_HOP_DISTANCE / 4096, position.y,
	                      position.z + rcos(driver->angle) * VEH_AI_STALL_HOP_DISTANCE / 4096};
	if (!VehAIWorld_ClearJump(position, landing) || VehAIWorld_Risk(driver, position, landing, 10).imminent)
	{
		return false;
	}
	driver->drivingAI.held = BTN_CROSS | BTN_L1;
	driver->drivingAI.slideHopTicks = 0;
	return true;
}

// Some starting grids are on a separate chute above the lap. The nearest
// loop point can be across a railing. Run down the grid heading first,
// easing towards the middle only if the road ahead is still visible.
static bool VehAI_StartChute(struct Driver *driver, Vec3 position, Vec3 road)
{
	enum { MAX_TIME = 4800, HEIGHT = 300, GAP = 1700, PREVIEW = 650 };
	if (!GAME_TRACKER->level1 || driver->lapIndex || driver->checkpoint.currentIndex || driver->kartState != KS_NORMAL ||
	    GAME_TRACKER->elapsedEventTime >= MAX_TIME || driver->instTntRecv || driver->drivingAI.reverseTicks ||
	    driver->drivingAI.impactTicks || driver->drivingAI.stuckTicks > 5)
	{
		return false;
	}
	const struct Level *level = GAME_TRACKER->level1;
	const SVec3 spawn = level->DriverSpawn[0].pos;
	const int yaw = level->DriverSpawn[0].rot.y + ANG_HALF_PI;
	const float fx = rsin(yaw) / 4096.f, fz = rcos(yaw) / 4096.f;
	if (spawn.y - road.y < HEIGHT || (road.x - position.x) * fx + (road.z - position.z) * fz < GAP)
	{
		return false;
	}
	float across = 0;
	for (int i = 0; i < len(level->DriverSpawn); ++i)
	{
		const SVec3 p = level->DriverSpawn[i].pos;
		across += (p.x - position.x) * fz - (p.z - position.z) * fx;
	}
	across /= len(level->DriverSpawn);
	const int shift = (int)fmaxf(-125, fminf(across * .32f, 125));
	const Vec3 exit = {position.x + fx * PREVIEW + fz * shift, position.y, position.z + fz * PREVIEW - fx * shift};
	if (!VehAIWorld_ClearShot(position, exit))
	{
		return false;
	}
	const int delta = VehAI_AngleDelta(ratan2(exit.x - position.x, exit.z - position.z), driver->angle);
	driver->drivingAI.held = BTN_CROSS;
	driver->drivingAI.steer = VEH_AI_STICK_CENTER - (int)fmaxf(-127, fminf(delta * .8f, 127));
	driver->drivingAI.slideHopTicks = 0;
	return true;
}

// A nose pointed directly at a rail can stay on the wrong side after
// backing up. Sample once at the end of a three-point turn. A short,
// supported way around the end of the rail beats steering straight at
// the nearest road point on the other side.
static void VehAI_SelectExit(struct Driver *driver, Vec3 position, Vec3 goal)
{
	enum { STEP = ANG_TWO_PI / 16, RUN = 410, KEEP = 50 };
	int best = INT_MAX, heading = 0;
	for (int angle = 0; angle < ANG_TWO_PI; angle += STEP)
	{
		const Vec3 exit = {position.x + rsin(angle) * RUN / 4096, position.y,
		                   position.z + rcos(angle) * RUN / 4096};
		if (!VehAIWorld_ClearCorridor(position, exit) || !VehAIWorld_ClearShot(exit, position))
		{
			continue;
		}
		const int turn = abs(VehAI_AngleDelta(angle, driver->angle));
		const int distance = (int)hypotf(exit.x - goal.x, exit.z - goal.z);
		const bool reaches = distance < 1300 && VehAIWorld_ClearCorridor(exit, goal) && VehAIWorld_ClearShot(goal, exit);
		const int cost = distance + turn / 7 + (reaches ? 0 : 650);
		if (cost < best && !VehAIWorld_Risk(driver, position, exit, 22).imminent)
		{
			best = cost;
			heading = angle;
		}
	}
	if (best != INT_MAX)
	{
		driver->drivingAI.escapeAngle = (s16)heading;
		driver->drivingAI.escapeTicks = KEEP;
	}
}

// A wheel pressed into a post may rebound every tick. Wheel movement
// resets the stationary timer without making any progress. Check the
// nose for an obstruction before trying the existing supported side exit.
static bool VehAI_Pinned(const struct Driver *driver, const VehAIRoadPlan *road, Vec3 position)
{
	enum { WALL_DELAY = 22, AFTER_HIT = 4, MAX_SPEED = 3600, PROBE_TICKS = 6, NOSE = 225 };
	const int delay = driver->drivingAI.impactTicks ? AFTER_HIT : WALL_DELAY;
	const int stopped = driver->drivingAI.noProgressTicks;
	if (stopped < delay || (stopped - delay) % PROBE_TICKS >= 2 || driver->drivingAI.escapeTicks ||
	    driver->drivingAI.reverseTicks || driver->kartState != KS_NORMAL || abs(VehAI_ForwardSpeed(driver)) >= MAX_SPEED ||
	    !(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) || !(driver->collisionFlags & DRIVER_COLL_FLAG_SURFACE_PUSHBACK) ||
	    !(driver->actionsFlagSet & ACTION_DRIVING_AGAINST_WALL) || (driver->stepFlagSet & COLL_STEP_TRIGGER_TURBO_PAD_MASK) ||
	    road->preparing || road->breakable || road->hop || road->committed || road->wait || road->saveHop || driver->instTntRecv)
	{
		return false;
	}
	const Vec3 nose = {position.x + rsin(driver->angle) * NOSE / 4096, position.y, position.z + rcos(driver->angle) * NOSE / 4096};
	return !VehAIWorld_ClearShot(position, nose);
}

static bool VehAI_HoldExit(struct Driver *driver, const VehAIRoadPlan *road, Vec3 position, bool choose, Vec3 goal)
{
	if (driver->drivingAI.reverseTicks || driver->kartState != KS_NORMAL || road->wait || road->saveHop ||
	    road->committed || road->hop || driver->instTntRecv || VehAI_ForwardSpeed(driver) > 9000)
	{
		driver->drivingAI.escapeTicks = 0;
		return false;
	}
	if (choose && (driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED))
	{
		VehAI_SelectExit(driver, position, goal);
	}
	if (!driver->drivingAI.escapeTicks)
	{
		return false;
	}
	driver->drivingAI.escapeTicks--;
	const int turn = VehAI_AngleDelta(driver->drivingAI.escapeAngle, driver->angle);
	driver->drivingAI.slideHopTicks = 0;
	driver->drivingAI.steer = abs(turn) < 70 ? VEH_AI_STICK_CENTER : turn > 0 ? 1 : 255;
	driver->drivingAI.held = BTN_CROSS;
	if (abs(turn) > 410)
	{
		if (!(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED))
		{
			driver->drivingAI.held = BTN_SQUARE | BTN_DOWN;
			driver->drivingAI.arc.airBrake = true;
		}
		else if (!driver->jump_CooldownMS && !(driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)))
		{
			driver->drivingAI.held = BTN_CROSS | BTN_L1;
		}
		else if (VehAI_ForwardSpeed(driver) > 2800)
		{
			driver->drivingAI.held = 0;
		}
	}
	const int forward = VehAI_ForwardSpeed(driver);
	const bool braking = (driver->drivingAI.held & BTN_SQUARE) != 0;
	if (braking ? forward <= 0 : driver->forwardDir < 0 && forward < 0)
	{
		driver->drivingAI.steer = 256 - driver->drivingAI.steer;
	}
	return true;
}

// Repeated reverses can put the same wheel against a low kerb. Take
// a normal hop on a supported exit rather than repeating that cycle.
static bool VehAI_LowExit(struct Driver *driver, const VehAIRoadPlan *road, Vec3 position, int error)
{
	if (driver->drivingAI.recoveryAttempts < 2 || driver->drivingAI.reverseTicks || driver->kartState != KS_NORMAL ||
	    !(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) || driver->jump_CooldownMS || driver->instTntRecv ||
	    (driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)) || abs(error) > VEH_AI_HOP_ALIGNMENT ||
	    road->wait || road->committed || road->saveHop || road->hop ||
	    (driver->drivingAI.stuckTicks < 4 && driver->drivingAI.noProgressTicks < 12) ||
	    abs(VehAI_ForwardSpeed(driver)) > 7500)
	{
		return false;
	}
	const Vec3 end = {position.x + rsin(driver->angle) * VEH_AI_STALL_HOP_DISTANCE / 4096, position.y,
	                  position.z + rcos(driver->angle) * VEH_AI_STALL_HOP_DISTANCE / 4096};
	if (!VehAIWorld_ClearJump(position, end) || VehAIWorld_Risk(driver, position, end, 10).imminent)
	{
		return false;
	}
	driver->drivingAI.held = BTN_CROSS | BTN_L1;
	driver->drivingAI.slideHopTicks = 0;
	driver->drivingAI.steer = abs(error) < 100 ? 128 : error > 0 ? 1 : 255;
	return true;
}

static bool VehAI_Restart(struct Driver *driver, const VehAIRoadPlan *road, Vec3 position, int error)
{
	if (!driver->drivingAI.impactTicks || driver->kartState != KS_NORMAL || driver->drivingAI.reverseTicks ||
	    driver->drivingAI.stuckTicks >= VEH_AI_HOP_STUCK_TICKS || !(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) ||
	    road->brake || road->wait || road->saveHop || road->committed || driver->instTntRecv ||
	    (driver->drivingAI.held & (BTN_L1 | BTN_R1)) || abs(error) > VEH_AI_RESTART_ALIGN ||
	    VehAI_ForwardSpeed(driver) >= driver->const_Speed_ClassStat * 3 / 4)
	{
		return false;
	}
	// Only release an unnecessary lift/brake. Keep a planned jump and
	// check both actual road support and any obstacle in the runout.
	if (driver->drivingAI.held == BTN_CROSS)
	{
		return false;
	}
	const Vec3 nose = {position.x + rsin(driver->angle) * VEH_AI_RESTART_NOSE / 4096, position.y,
	                   position.z + rcos(driver->angle) * VEH_AI_RESTART_NOSE / 4096};
	if (!VehAIWorld_ClearCorridor(position, nose) || VehAIWorld_Risk(driver, position, nose, 8).imminent)
	{
		return false;
	}
	driver->drivingAI.held = BTN_CROSS;
	return true;
}

static int VehAI_SteerInput(int error, int strength)
{
	if (abs(error) < VEH_AI_STRAIGHT_TOLERANCE)
	{
		return VEH_AI_STICK_CENTER;
	}
	const int deflection = VEH_AI_STEER_DEADZONE + (strength > VEH_AI_STEER_RANGE ? VEH_AI_STEER_RANGE : strength);
	return VEH_AI_STICK_CENTER + (error > 0 ? -deflection : deflection);
}

// Above a downhill bend the nose and the direction of travel can be far
// apart. Experienced drivers steer for the landing, with some weight on
// the nose so they do not unwind the turn too early.
static void VehAI_IceDescent(struct Driver *driver, int desired, int drop, int speed)
{
	enum { MIN_DROP = 140, MIN_SPEED = 4200, MIN_TURNING = 50, MIN_SLIP = 55, MAX_SLIP = 920, STEER_TICKS = 5 };
	if (drop <= MIN_DROP || speed <= MIN_SPEED || driver->kartState != KS_NORMAL || driver->drivingAI.slideHopTicks ||
	    !driver->drivingAI.abilitiesReady || driver->drivingAI.abilities.turning < MIN_TURNING)
	{
		return;
	}
	const int direction = ratan2(driver->velocity.x, driver->velocity.z);
	const int slip = VehAI_AngleDelta(direction, driver->angle);
	if (abs(slip) < MIN_SLIP || abs(slip) >= MAX_SLIP)
	{
		return;
	}
	const float noseWeight = .38f;
	const int error = VehAI_AngleDelta(desired, direction - (int)(slip * noseWeight));
	const int rate = driver->const_TurnRate > 0 ? driver->const_TurnRate : 1;
	driver->drivingAI.steer = VehAI_SteerInput(error, abs(error) * VEH_AI_STEER_RANGE / (rate * STEER_TICKS));
}

// The ground planner can mistake the steep change of grade for an
// urgent turn. Carry momentum if aligned. Explicit braking for a link,
// traffic or a hazard still takes precedence.
static bool VehAI_CarryIce(const struct Driver *driver, int rise, int speed, int error, int corner)
{
	enum { MAX_ERROR = 500, UPHILL = 32, DOWNHILL = 90, MAX_DOWNHILL_BEND = 470 };
	return driver->kartState == KS_NORMAL && driver->currentTerrain == TERRAIN_ICE && !driver->drivingAI.yieldAction &&
	       abs(error) < MAX_ERROR && (speed <= driver->const_Speed_ClassStat || rise > UPHILL ||
	                                  (rise < -DOWNHILL && corner < MAX_DOWNHILL_BEND));
}

// A novice alternates acceleration and coasting even on a gentle bend.
// Use two thresholds so the driver holds each input for a stretch. The
// launch plan, real boosts, obstacles and recovery always take priority.
static bool VehAI_NoviceLift(const struct Driver *driver, const VehAIRoadPlan *plan, int speed, int corner, int rise)
{
	if (VehAI_CurrentDifficulty() != DIFFICULTY_EASY || driver->drivingAI.held != BTN_CROSS ||
	    driver->kartState != KS_NORMAL || driver->currentTerrain == TERRAIN_ICE || driver->reserves ||
	    driver->clockReceive || driver->instTntRecv || driver->drivingAI.impactTicks ||
	    driver->drivingAI.rescueTicks || driver->drivingAI.reverseTicks || driver->drivingAI.yieldAction ||
	    driver->drivingAI.noProgressTicks || plan->hop || plan->saveHop ||
	    plan->preparing || plan->committed || plan->runUp || plan->preserveSpeed || plan->brake || plan->breakable || plan->wait ||
	    (plan->sector && plan->sector->crest) || rise > 64 || driver->const_Speed_ClassStat <= 0)
	{
		return false;
	}
	const VehAIRaceProfile *profile = VehAI_RaceProfile(driver);
	if (!profile)
	{
		return false;
	}
	const int confidence = (profile->skills.line + profile->skills.talent.consistency + profile->skills.composure) / 3;
	// Percent of this engine's normal unboosted speed. Do not tie throttle
	// decisions to rank or distance from a human player.
	// The quickest novice should still leave room for a driver who
	// takes ordinary turns without earning drift boosts.
	const int lift = 68 + confidence / 2;
	const int caution = corner < 288 ? corner / 24 : 12;
	const int band = driver->drivingAI.previousHeld & BTN_CROSS ? 0 : 11;
	return speed * 100 > driver->const_Speed_ClassStat * (lift - caution - band);
}

static void VehAI_Update(struct Driver *driver)
{
	s_vehAISlideDecision[driver->driverID] = "RAMP_TNT";
	s_vehAIObservation[driver->driverID].waitingForFruit = false;
	driver->drivingAI.arc.airBrake = false;
	VehAI_InitPersonality(driver);
	if (driver->drivingAI.revengeTicks) { driver->drivingAI.revengeTicks--; }
	driver->drivingAI.previousHeld = driver->drivingAI.held;
	driver->drivingAI.held = 0;
	const bool controlReturned = VehAI_AfterImpact(driver);
	int path = driver->botData.botPath;
	if (path < 0 || path >= len(sdata->NavPath_ptrHeader))
	{
		return;
	}
	const struct NavHeader *header = sdata->NavPath_ptrHeader[path];
	struct NavFrame *route = sdata->NavPath_ptrNavFrameArray[path];
	if (!header || !route || header->numPoints < 2)
	{
		return;
	}
	int count = header->numPoints;
	const Vec3 position = {driver->posCurr.x / 256, driver->posCurr.y / 256, driver->posCurr.z / 256};
	if (driver->kartState == KS_ENGINE_REVVING && driver->KartStates.RevEngine.boolMaskGrab)
	{
		driver->drivingAI.held = VehAI_RestartInput(driver);
		return;
	}
	if (GAME_TRACKER->trafficLightsTimer > 0 || driver->kartState == KS_MASK_GRABBED)
	{
		VehAIRoad_Cancel(driver);
		if (GAME_TRACKER->trafficLightsTimer > 0)
		{
			driver->drivingAI.held = VehAI_CountdownInput(driver);
		}
		if (driver->kartState == KS_MASK_GRABBED)
		{
			VehAI_ResetIntent(driver);
			// Retry a failed approach on another authored line after ordinary rescue.
			// Never move the kart or alter the checkpoint selected by the mask.
			if (driver->drivingAI.located)
			{
				// All difficulties must retry a failed line. An identical restart
				// on ice can otherwise repeat the same miss for an entire race.
				driver->drivingAI.roadCooldown = 0;
				// A second rescue before clearing the same approach calls
				// for a different line. The mask still owns the restart.
				driver->drivingAI.rescuePlan = 1 + driver->drivingAI.rescuePlan % 4;
				driver->drivingAI.rescueTicks = 150;
				// Recovery skill affects when the racer is willing to begin
				// a new drift. The normal rejoin and clearance checks still run.
				const int settle = driver->drivingAI.style.enabled ? 60 + (65 - driver->drivingAI.style.recovery) / 2 : 60;
				driver->drivingAI.slideCooldown = driver->drivingAI.rescuePlan == 3 ? 0 : settle;
				const int alternate = (path + 1) % len(sdata->NavPath_ptrHeader);
				if (sdata->NavPath_ptrHeader[alternate] && sdata->NavPath_ptrNavFrameArray[alternate])
				{
					driver->botData.botPath = alternate;
					driver->botData.botNavFrame = sdata->NavPath_ptrNavFrameArray[alternate];
				}
			}
			driver->drivingAI.located = false;
		}
		return;
	}
	int current = driver->drivingAI.located && driver->botData.botNavFrame ? (int)(driver->botData.botNavFrame - route) : 0;
	int first = driver->drivingAI.located ? current - VEH_AI_ROUTE_SEARCH_BACK : 0;
	int last = driver->drivingAI.located ? current + VEH_AI_ROUTE_SEARCH_AHEAD : count - 1;
	float along = 0, routeHeight = 0;
	int closest = VehAI_FindSegment(route, count, first, last, position, 1, false, -1, &along, &routeHeight);
	const struct TrackStages *banks = VehStages_Get(GAME_TRACKER);
	if (closest >= 0 && banks && (banks->options & TRACK_OPEN_DECK_CORNERS) && (driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED))
	{
		const VehAIRouteChoice bank = VehAI_NearestBank((VehAIRouteChoice){route, path, count, closest, along, routeHeight}, position);
		path = bank.path;
		route = bank.route;
		closest = bank.index;
		along = bank.along;
		routeHeight = bank.height;
	}
	// A spin can knock a kart off a raised room onto a valid lower floor. A
	// nearest point on the ledge overhead is not a usable rejoin target. Prefer
	// the nearby route at this elevation; movement and checkpoint checks still
	// come exclusively from ordinary driving/collision.
	if ((driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) && routeHeight - position.y > VEH_AI_REJOIN_HEIGHT)
	{
		closest = VehAI_FindSegment(route, count, first, last, position, VEH_AI_REJOIN_HEIGHT_WEIGHT, false, -1, &along, &routeHeight);
	}
	// Retail recordings also contain crash/rescue excursions. Choose another
	// authored line before following one over a wall. Normal jump/ramp markers
	// remain driveable; a blocked kart uses this same bounded rejoin search.
	if ((driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) &&
	    (driver->drivingAI.noProgressTicks > VEH_AI_RECOVERY_HOP_INTERVAL || VehAI_RecoveryAhead(route, count, closest, along)))
	{
		float best = VEH_AI_REJOIN_LINE_RADIUS * VEH_AI_REJOIN_LINE_RADIUS;
		for (int alternate = 0; alternate < len(sdata->NavPath_ptrHeader); alternate++)
		{
			if (alternate == path)
			{
				continue;
			}
			const struct NavHeader *otherHeader = sdata->NavPath_ptrHeader[alternate];
			struct NavFrame *other = sdata->NavPath_ptrNavFrameArray[alternate];
			if (!otherHeader || !other || otherHeader->numPoints < 2)
			{
				continue;
			}
			float otherAlong = 0, otherHeight = 0;
			int index = VehAI_FindSegment(other, otherHeader->numPoints, 0, otherHeader->numPoints - 1, position, VEH_AI_REJOIN_HEIGHT_WEIGHT, true,
			                              driver->checkpoint.currentIndex, &otherAlong, &otherHeight);
			if (index < 0 || fabsf(otherHeight - position.y) > VEH_AI_REJOIN_HEIGHT || VehAI_RecoveryAhead(other, otherHeader->numPoints, index, otherAlong))
			{
				continue;
			}
			Vec3 point = VehAI_LookAhead(other, otherHeader->numPoints, index, otherAlong);
			float dx = point.x - position.x, dz = point.z - position.z;
			float distance = dx * dx + dz * dz;
			if (distance < best)
			{
				best = distance;
				path = alternate;
				route = other;
				count = otherHeader->numPoints;
				closest = index;
				along = otherAlong;
				routeHeight = otherHeight;
			}
		}
		driver->botData.botPath = path;
	}
	const VehAILaneFork *laneFork = VehAI_LaneAt(closest, count);
	const VehAIRouteChoice currentLane = {route, path, count, closest, along, routeHeight};
	const VehAIRouteChoice choice = laneFork ? VehAI_ChooseBank(driver, currentLane, position, laneFork) :
	                                         VehAI_ChooseRoute(driver, currentLane, position);
	route = choice.route;
	path = choice.path;
	count = choice.count;
	closest = choice.index;
	along = choice.along;
	routeHeight = choice.height;
	driver->botData.botPath = path;
	int advanceNodes = VehAI_Wrap(closest - driver->drivingAI.progressNode + count / 2, count) - count / 2;
	// Two paths beside a rail can alternate as the kart bounces. Keep the
	// original anchor until the kart actually advances, or has enough
	// forward motion to establish a new path. Segment IDs are path-local.
	const bool switched = path != driver->drivingAI.progressPath;
	const bool moving = VehAI_ForwardSpeed(driver) > driver->const_Speed_ClassStat / 2;
	const bool advanced = advanceNodes > 0 || (advanceNodes == 0 && along > driver->drivingAI.progressAlong + VEH_AI_PROGRESS_DISTANCE);
	if (controlReturned || !driver->drivingAI.located || (switched ? moving : advanced))
	{
		driver->drivingAI.progressNode = closest;
		driver->drivingAI.progressPath = path;
		driver->drivingAI.progressAlong = along;
		driver->drivingAI.noProgressTicks = 0;
	}
	else if (!driver->drivingAI.reverseTicks && driver->kartState == KS_NORMAL)
	{
		driver->drivingAI.noProgressTicks++;
	}
	driver->drivingAI.located = true;
	driver->botData.botNavFrame = &route[closest];
	int speed = abs(VehAI_ForwardSpeed(driver));
	const VehAISkill *skill = VehAI_SkillFor(driver);
	VehAI_Judgement(driver, skill);
	const VehAISectorCue *sector = VehAIRoad_SectorCue(driver);
	float lookahead = skill->lookahead + driver->drivingAI.skillBias * 5 + speed * .035f;
	// Offline practice adjusts where to aim, never grip, speed or reserves.
	if (VehAI_ExpertTurn(driver))
	{
		const unsigned engine = Character_DriverEngine(driver->driverID);
		const int fallback = s_laneCourse && count == s_laneCourse->stations && engine < NUM_CLASSES ? s_laneCourse->sight[engine] : 0;
		lookahead *= VehAIRoad_SightFactor(engine, fallback);
		if (sector && sector->sightPercent) { lookahead *= (100 + sector->sightPercent) * .01f; }
	}
	if (lookahead > VEH_AI_LOOKAHEAD_MAX)
	{
		lookahead = VEH_AI_LOOKAHEAD_MAX;
	}
	if (driver->drivingAI.rescueTicks && driver->kartState == KS_NORMAL)
	{
		if (!--driver->drivingAI.rescueTicks)
		{
			driver->drivingAI.rescuePlan = 0;
		}
	}
	const int reset = driver->drivingAI.rescuePlan;
	if (reset == 2) lookahead *= .72f;
	if (reset == 3) lookahead *= 1.22f;
	Vec3 target = VehAI_LookAhead(route, count, closest, along + lookahead);
	Vec3 road = VehAI_LookAhead(route, count, closest, along);
	Vec3 further = VehAI_LookAhead(route, count, closest, along + lookahead + VEH_AI_LOOKAHEAD_MAX);
	VehAIRoadPlan roadPlan =
	    VehAIRoad_Plan(driver, position, lookahead, (int)(VehAI_Skill() - s_vehAISkills), VehAIRoad_HasInteraction() && VehAI_CanBreakGate(driver));
	if (roadPlan.active && (!roadPlan.committed || roadPlan.chargeTarget) && !roadPlan.wait && !roadPlan.breakable)
	{
		roadPlan.sector = sector;
	}
	// On a three-way split the ordinary shortest road can itself be
	// an alternate. Honour a choice to stay on the main street as well.
	if (laneFork && (path == laneFork->alternate || laneFork->secondAlternate) &&
	    !roadPlan.committed && !driver->drivingAI.reverseTicks &&
	    closest <= laneFork->end && !reset)
	{
		VehAI_BankCorridor(&roadPlan, choice, position, target, further);
	}
	if (reset >= 2)
	{
		// Return to a connected floor corridor until the problem clears.
		// Required ramp, drop and landing instructions keep priority.
		roadPlan.referenceAllowed = false;
		if (reset == 4 && roadPlan.active && !roadPlan.committed && !roadPlan.breakable && !roadPlan.preserveSpeed &&
		    VehAIWorld_ClearCorridor(position, target))
		{
			roadPlan.road = road;
			roadPlan.target = target;
			roadPlan.further = further;
			roadPlan.manoeuvres = false;
		}
	}
	if (roadPlan.entryMode && driver->reserves >= 256 && driver->fireSpeedCap >= driver->const_SacredFireSpeed &&
	    VehAI_CrowdedLanding(driver))
	{
		roadPlan.entryMode = ENTRY_NORMAL;
	}
	const VehAIManoeuvrePlan manoeuvre = VehAIManoeuvre_Update(driver, position, lookahead, &roadPlan);
	if (roadPlan.active)
	{
		road = roadPlan.road;
		target = roadPlan.target;
		further = roadPlan.further;
		const float distance = hypotf(target.x - position.x, target.z - position.z);
		const float progress =
		    (position.x - driver->drivingAI.lastX) * (float)(target.x - position.x) + (position.z - driver->drivingAI.lastZ) * (float)(target.z - position.z);
		// Only count sustained forward driving for the alternate progress
		// check. A slow bounce against a rail can repeatedly clear the timer
		// without advancing along the route at all.
		if (moving && distance > 1 && progress > VEH_AI_MIN_PROGRESS * distance &&
		    !driver->drivingAI.reverseTicks)
		{
			// A shortcut need not advance along the old recorded lane. Measure
			// actual movement toward the connected road before declaring a stall.
			driver->drivingAI.noProgressTicks = 0;
		}
	}
	// Measure road curvature independently of a kart's lateral rejoin error.
	const int bend = VehAI_ExpertTurn(driver) && !VehAI_HasExit(target, further) ? 0 :
	                 VehAI_AngleDelta(ratan2(further.x - target.x, further.z - target.z), ratan2(target.x - road.x, target.z - road.z));
	int corner = abs(bend);
	const bool grounded = (driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) != 0;
	const bool ramp =
	    roadPlan.preserveSpeed || (!roadPlan.active && ((route[closest].specialBits | route[(closest + 1) % count].specialBits) & VEH_AI_NAV_RAMP) != 0);
	// Keep passing on open approaches. Recenter before a narrow re-entry
	// when the kart has already left its intended corridor.
	const bool roomRoute = GAME_TRACKER->levelID >= NATIVE_TRACK_CUSTOM_ID_BASE && !roadPlan.active && !manoeuvre.active && !ramp;
	// A shortest path across floor tiles can clip the inside of an exposed
	// bend. Preserve the authored approach on marked decks even after a
	// network has been compiled. Only surveyed routes opt in. A committed
	// jump or fork has priority.
	const bool deckGuard = s_laneCourse && s_laneCourse->guardOpenDeck && count == s_laneCourse->stations &&
	                       banks && (banks->options & TRACK_OPEN_DECK_CORNERS) &&
	                       !laneFork && !roadPlan.committed && !roadPlan.preparing && !ramp;
	int deckSpeed = (roomRoute || deckGuard) ? VehAI_DeckApproach(driver, route, count, closest, along) : 0;
	// Keep turning after the apex if the kart still points at the edge.
	// A straight exit on the map is not yet a straight exit for this kart.
	if (deckSpeed > 0)
	{
		const int heading = abs(VehAI_AngleDelta(route[closest].rot[1] * 16, driver->angle));
		if (heading > 300)
		{
			const int recovery = heading > 480 ? 6200 : 9000;
			if (deckSpeed > recovery) { deckSpeed = recovery; }
		}
	}
	const bool deckTurn = deckSpeed > 0 && (deckSpeed < 14600 || speed > deckSpeed - 1000);
	if (deckTurn)
	{
		const float aim = fminf(655, 215 + speed * .029f);
		target = VehAI_LookAhead(route, count, closest, along + aim);
	}
	const float deviation = roomRoute ? hypotf(position.x-road.x,position.z-road.z) : 0;
	const bool slowRejoin = driver->drivingAI.noProgressTicks > 9 || driver->drivingAI.stuckTicks > 5;
	const bool rejoin = roomRoute && grounded && (deviation > 235 || (deviation > 105 && slowRejoin) ||
	    ((corner > 150 || deviation > 110) && !VehAIWorld_ClearShot(position,target)));
	if (rejoin)
	{
		const float preview = speed > 8000 && !slowRejoin ? 310 : 95;
		if (!VehAI_OpenDrop(position, road, target))
		{
			further=target;
			target=VehAI_RejoinRoom(route,count,closest,along,position,preview,road);
		}
	}
	const bool tactics = !deckTurn && !rejoin && grounded && !ramp && !roadPlan.committed && (driver->kartState == KS_NORMAL || driver->kartState == KS_DRIFTING) &&
	                     !driver->drivingAI.reverseTicks && !driver->drivingAI.slideHopTicks &&
	                     (roadPlan.active || driver->drivingAI.noProgressTicks < VEH_AI_RECOVERY_HOP_INTERVAL || driver->drivingAI.tactic == VEH_AI_YIELD) &&
	                     abs(target.y - position.y) < VEH_AI_REJOIN_HEIGHT;
	if (!manoeuvre.active)
	{
		target = VehAI_PlanTraffic(driver, position, target, road, further, tactics, skill);
	}
	const bool slopedIce = VehAIRoad_IceLine(driver, &roadPlan, position, manoeuvre.active, &target);
	int desired = ratan2(target.x - position.x, target.z - position.z) & (ANG_TWO_PI - 1);
	int error = VehAI_AngleDelta(desired, driver->angle);
	s_vehAIObservation[driver->driverID] =
	    (VehAIObservation){target, further, error, bend, roadPlan.guided, roadPlan.previewBend, (int)roadPlan.previewDistance};
	s_vehAIObservation[driver->driverID].manoeuvre = manoeuvre.active;
	s_vehAIObservation[driver->driverID].plannedSpeed = deckTurn ? deckSpeed : manoeuvre.speedLimit;
	int strength = abs(error) * VEH_AI_STEER_RANGE / skill->fullSteerError;
	if (driver->const_TurnRate && speed > driver->const_Speed_ClassStat / 2)
	{
		const float distance = fmaxf(160, hypotf(target.x - position.x, target.z - position.z));
		const float requestedYaw = 2 * sinf(fminf(abs(error), ANG_PI / 2) * (6.28318530718f / ANG_TWO_PI)) * speed / (256.0f * distance);
		const float availableYaw = driver->const_TurnRate * (6.28318530718f / ANG_TWO_PI);
		strength = (int)(requestedYaw / availableYaw * VEH_AI_STEER_RANGE);
	}
	driver->drivingAI.steer = VehAI_SteerInput(error, strength);
	VehAIRoad_Budget(driver, &roadPlan);
	Vec3 steerTarget = target;
	if (VehAI_ExpertTurn(driver) && manoeuvre.active && !roadPlan.preparing && !roadPlan.committed && VehAI_HasExit(target, further) &&
	    driver->kartState == KS_NORMAL && !driver->drivingAI.slideHopTicks)
	{
		const int tangent = ratan2(further.x - target.x, further.z - target.z);
		const int turn = VehAI_AngleDelta(tangent, desired);
		if (abs(turn) < 1100 && abs(error) < 460 && abs(turn) > 90)
		{
			const bool anticipate = roadPlan.reserveMode == RESERVE_LINK && roadPlan.reserveTarget >= 2200 &&
			                        driver->reserves > 640 && abs(error) < 300 && turn * error >= -16000;
			const int lead = anticipate ? (int)fminf(.30f * abs(turn), 150) : (int)fminf(.125f * abs(turn), 70);
			const int heading = desired + (turn > 0 ? lead : -lead);
			const float dist = hypotf(target.x-position.x, target.z-position.z);
			Vec3 anticipated = {position.x+(int)(sinf(heading*(6.28318530718f / ANG_TWO_PI)) * dist),target.y,
			                    position.z+(int)(cosf(heading*(6.28318530718f / ANG_TWO_PI)) * dist)};
			if (abs(turn) < 210 || VehAIWorld_ClearSlideCorridor(position,anticipated))
			{
				steerTarget = anticipated;
			}
		}
	}
	if ((manoeuvre.active || (roadPlan.manoeuvres && roadPlan.committed)) && driver->kartState == KS_NORMAL && !driver->drivingAI.slideHopTicks)
	{
		driver->drivingAI.steer = VehAIManoeuvre_Steer(driver, position, steerTarget);
	}
	if (slopedIce && !grounded)
	{
		VehAI_IceDescent(driver, desired, position.y - target.y, speed);
	}
	driver->drivingAI.held = BTN_CROSS;
	bool cornerBrake = manoeuvre.active ? manoeuvre.brake : VehAI_NeedsBrake(driver, error, corner) || VehAI_CornerTooFast(driver, position, target, further, error);
	if (cornerBrake && slopedIce && grounded && manoeuvre.active && !roadPlan.brake &&
	    VehAI_CarryIce(driver, target.y - position.y, speed, error, corner))
	{
		cornerBrake = false;
	}
	// A short last segment on the run-up can put an artificial corner
	// directly in front of an aligned kart. Protect earned fire when the
	// launch is clear. A missed or sideways approach still uses its brake.
	if (cornerBrake && roadPlan.firePlan == FIRE_LAUNCH && roadPlan.preparing && !roadPlan.brake &&
	    !driver->drivingAI.yieldAction && grounded && driver->reserves > 160 && abs(error) < 385 &&
	    (roadPlan.launchDirection.x || roadPlan.launchDirection.z))
	{
		const int heading = ratan2(roadPlan.launchDirection.x,roadPlan.launchDirection.z);
		const int turn = abs(VehAI_AngleDelta(heading,driver->angle));
		if (turn < 375 && VehAI_CoastSpace(driver, position, target, error) &&
		    VehAIWorld_Risk(driver, position, target, 10).cost < 80)
		{
			cornerBrake = false;
		}
	}
	// After braking below normal class speed, release the brake as soon
	// as the forward projection clears both road edges. Emergency checks
	// below can still demand a stop.
	if (cornerBrake && roadPlan.exitMode == AI_EXIT_GAS && !reset && !ramp && grounded &&
	    driver->kartState == KS_NORMAL && !driver->reserves && speed > 1000 && speed < driver->const_Speed_ClassStat &&
	    abs(error) < 420 && corner < 860 && (driver->drivingAI.previousHeld & BTN_SQUARE) &&
	    VehAI_ExitClear(driver, &roadPlan) && VehAI_CoastSpace(driver, position, target, error))
	{
		cornerBrake = false;
	}
	// A short profile kink is not an emergency if the kart can carry
	// the next arc and the observed runout is clear. Drivers who haven't
	// learnt to hop-turn keep the planner's cautious brake input.
	if (cornerBrake && manoeuvre.active && skill->turnHops && VehAI_ExpertTurn(driver) && !roadPlan.committed && !roadPlan.preparing &&
	    !driver->drivingAI.yieldAction && driver->kartState == KS_NORMAL && grounded && !ramp &&
	    abs(error) < 400 && corner < 805 && (VehAI_CornerHopSpace(driver, position, target, error) ||
	     (abs(error) < 150 && corner < 468 && VehAIWorld_Risk(driver,position,target,12).cost<80)))
	{
		cornerBrake = false;
	}
	// Landing speed can exceed the ground bend estimate. Check supported
	// space and the exit before sacrificing the entire bank to a brake tap.
	// Trained landings assume the kart has room to choose its own yaw.
	// Keep the normal launch and passing decisions in a contested lane.
	if (roadPlan.landing != LANDING_NORMAL &&
	    (roadPlan.landingTurn || (driver->fireSpeedCap >= driver->const_SacredFireSpeed &&
	     (cornerBrake || (!grounded && driver->jump_LandingBoost >= 320) ||
	      (driver->kartState == KS_DRIFTING && driver->reserves <= 224)))) &&
	    VehAI_CrowdedLanding(driver))
	{
		roadPlan.landing = LANDING_NORMAL;
		roadPlan.landingTurn = 0;
	}
	const bool settle = roadPlan.landing == LANDING_SETTLE;
	const bool hot = roadPlan.landing != LANDING_NORMAL && roadPlan.active &&
	                 driver->fireSpeedCap >= driver->const_SacredFireSpeed && driver->reserves >= 256 &&
	                 !roadPlan.committed && !roadPlan.preparing && !roadPlan.saveHop && !roadPlan.wait &&
	                 !roadPlan.breakable && !roadPlan.brake && !driver->drivingAI.reverseTicks &&
	                 !driver->drivingAI.yieldAction && !driver->instTntRecv && !driver->clockReceive &&
	                 speed > 8500 && driver->kartState == KS_NORMAL && !ramp;
	const bool roll = hot && cornerBrake && grounded && (!settle || driver->jumpMeter >= 160) &&
	                  abs(error) < (settle ? 520 : 620) && corner < 960 &&
	                  VehAI_CoastSpace(driver, position, target, error);
	const bool rebound = roll && abs(error) > 200 && !driver->jump_CooldownMS && !driver->drivingAI.turnHopCooldown &&
	                     !(driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)) &&
	                     VehAI_CornerHopSpace(driver, position, target, error);
	if (roll)
	{
		cornerBrake = false;
		driver->drivingAI.held = settle ? 0 : BTN_CROSS;
	}
	const bool gapHop = roadPlan.active && skill->turnHops && grounded && !ramp && !roadPlan.committed && !roadPlan.preparing &&
	                    !roadPlan.saveHop && !driver->drivingAI.slideHopTicks && !driver->drivingAI.reverseTicks &&
	                    driver->kartState == KS_NORMAL && !driver->jump_CooldownMS && !(driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)) &&
	                    speed > 7600 && abs(error) < VEH_AI_HOP_ALIGNMENT && (cornerBrake || driver->drivingAI.yieldAction) &&
	                    VehAI_GapHop(driver, position, target);
	const bool protect = (roadPlan.firePlan == FIRE_LIFT || roadPlan.firePlan == FIRE_HOP) &&
	                     cornerBrake && driver->reserves > 192 && driver->kartState == KS_NORMAL &&
	                     grounded && !roadPlan.committed && !roadPlan.preparing && !roadPlan.saveHop && !roadPlan.wait &&
	                     !roadPlan.breakable && !roadPlan.brake && !driver->drivingAI.slideHopTicks && !ramp &&
	                     !driver->drivingAI.yieldAction && !driver->drivingAI.reverseTicks &&
	                     abs(error) < 625 && corner < 840 && speed > 7200 &&
	                     VehAI_CoastSpace(driver, position, target, error);
	const bool carryHop = protect && roadPlan.firePlan == FIRE_HOP && abs(error) > 180 && abs(error) < VEH_AI_HOP_ALIGNMENT &&
	                      !driver->drivingAI.turnHopCooldown && !driver->jump_CooldownMS &&
	                      !(driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)) &&
	                      VehAI_CornerHopSpace(driver, position, target, error);
	const bool cornerHop = !deckTurn && !roadPlan.saveHop && skill->turnHops && grounded && !ramp && (!roadPlan.committed || roadPlan.preparing) && !driver->drivingAI.turnHopCooldown &&
	                       !driver->drivingAI.yieldAction && !driver->drivingAI.slideHopTicks && driver->kartState == KS_NORMAL &&
	                       driver->jump_CooldownMS == 0 && !(driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)) && cornerBrake && driver->reserves > 0 &&
	                       (manoeuvre.hopTurn || speed < driver->const_Speed_ClassStat) && abs(error) > 150 && abs(error) < (manoeuvre.hopTurn ? 420 : 300) &&
	                       corner > 220 && corner < (manoeuvre.hopTurn ? 800 : 600) &&
	                       speed > driver->const_Speed_ClassStat / 2 && VehAI_CornerHopSpace(driver, position, target, error);
	if (grounded && !ramp && driver->kartState != KS_DRIFTING && !driver->drivingAI.slideHopTicks && cornerBrake && !cornerHop)
	{
		// Releasing the accelerator slows a kart without throwing away its
		// charge. Reserve the brake for a hard turn or a blocked trajectory.
		const bool lift = manoeuvre.active && skill->turnHops && driver->reserves > 128 && !roadPlan.committed &&
		                  !roadPlan.preparing && abs(error) < 260 && corner < 360 && driver->kartState == KS_NORMAL &&
		                  VehAI_CornerHopSpace(driver, position, target, error);
		const bool rollBend = !lift && !protect && !reset && !deckTurn && !gapHop &&
		                      VehAI_RollBend(driver, &roadPlan, position, target, further, error, corner, speed);
		const bool pivot = VehAI_ExpertTurn(driver) && manoeuvre.active && !roadPlan.committed && !roadPlan.preparing &&
		                   speed > 6400 && abs(error) > 220;
		if (rollBend)
		{
			driver->drivingAI.held = driver->reserves ? 0 : BTN_CROSS;
		}
		else
		{
			driver->drivingAI.held = lift || protect ? 0 : pivot ? BTN_SQUARE : BTN_CROSS | BTN_SQUARE;
		}
	}
	else if (!skill->turnHops && !cornerBrake && grounded && !ramp && !reset && !roadPlan.committed &&
	         !roadPlan.preparing && !roadPlan.saveHop && !roadPlan.wait && !roadPlan.brake && !roadPlan.breakable &&
	         driver->kartState == KS_NORMAL && !driver->drivingAI.slideHopTicks && !driver->reserves &&
	         speed > driver->const_Speed_ClassStat * skill->brakeSpeedPercent / 100)
	{
		// Newer drivers ease off on the approach to a bend while they
		// line up with its exit. Keep the throttle on for launches.
		const VehAIRaceProfile *profile = VehAI_RaceProfile(driver);
		if (profile && corner > 155 + 6 * profile->precision && abs(error) > 70 + 2 * profile->precision)
		{
			driver->drivingAI.held = 0;
		}
	}
	if (grounded && !ramp && abs(error) > VEH_AI_COAST_ERROR && speed > VEH_AI_COAST_SPEED)
	{
		driver->drivingAI.held = BTN_SQUARE;
	}
	if (tactics && driver->drivingAI.yieldAction)
	{
		driver->drivingAI.held = VehAI_YieldInput(driver, position, target, speed, error);
		// Facing away from the route with the rear pinned, holding
		// brake cannot create any steering travel. Try a short forward
		// arc on supported ground, then re-evaluate traffic normally.
		if (driver->drivingAI.stuckTicks >= 10 && abs(error) > ANG_PI / 2 && speed < VEH_AI_COAST_SPEED &&
		    driver->kartState == KS_NORMAL && roadPlan.active)
		{
			const Vec3 nose = {position.x + rsin(driver->angle) / 32, position.y, position.z + rcos(driver->angle) / 32};
			if (VehAIWorld_ClearCorridor(position, nose) && !VehAIWorld_Risk(driver, position, nose, 6).imminent)
			{
				driver->drivingAI.held = BTN_CROSS;
			}
		}
	}
	if (rebound && !(driver->drivingAI.held & BTN_SQUARE))
	{
		driver->drivingAI.held |= BTN_L1;
		driver->drivingAI.slideHopTicks = 0;
		driver->drivingAI.turnHopCooldown = VEH_AI_TURN_HOP_COOLDOWN;
	}
	if (roadPlan.brake)
	{
		driver->drivingAI.held = BTN_SQUARE;
	}
	// Only exchange the brake for a lift if the next two projected
	// steps are supported and free of traffic and hazards.
	if ((roadPlan.reserveMode == RESERVE_COAST || roadPlan.reserveMode == RESERVE_LINK ||
	     (roadPlan.reserveMode == RESERVE_TOUCH && driver->jumpMeter >= 640) ||
	     (roadPlan.reserveMode == RESERVE_GUARD && roadPlan.reserveTarget >= 2400)) && (driver->drivingAI.held & BTN_SQUARE) &&
	    driver->reserves >= 256 && (driver->fireSpeedCap >= driver->const_SacredFireSpeed ||
	    (roadPlan.reserveMode == RESERVE_GUARD && driver->reserves > 640)) && speed >= 8800 &&
	    driver->kartState == KS_NORMAL && !driver->drivingAI.stuckTicks && abs(error) < 625 &&
	    (!roadPlan.committed || (roadPlan.preparing && abs(error) < 440)) &&
	    !VehAI_CrowdedLanding(driver) && VehAI_CoastSpace(driver, position, target, error))
	{
		driver->drivingAI.held = 0;
		driver->drivingAI.steer = error > 0 ? 1 : 255;
	}
	// A single brake tap clears the whole bank. On a supported exit
	// use a short turning hop instead, leaving the next jump in control.
	if (roadPlan.stair == STAIR_EXIT && (driver->drivingAI.held & BTN_SQUARE) &&
	    driver->reserves >= 128 && grounded && !reset && !ramp && speed > 9000 &&
	    driver->kartState == KS_NORMAL && abs(error) < 950 && corner < 1120 &&
	    VehAI_CarryStairs(driver, &roadPlan) &&
	    (VehAI_CoastSpace(driver, position, target, error) || VehAI_CornerHopSpace(driver, position, target, error)))
	{
		driver->drivingAI.held = 0;
		driver->drivingAI.steer = error > 0 ? 1 : 255;
		if (!driver->jump_CooldownMS && !driver->drivingAI.turnHopCooldown &&
		    !(driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)))
		{
			driver->drivingAI.held = BTN_L1;
			driver->drivingAI.turnHopCooldown = VEH_AI_TURN_HOP_COOLDOWN;
		}
	}
	if (roadPlan.wait)
	{
		driver->drivingAI.held = 0;
	}
	int moved = abs(position.x - driver->drivingAI.lastX) + abs(position.z - driver->drivingAI.lastZ);
	driver->drivingAI.lastX = (s16)position.x;
	driver->drivingAI.lastZ = (s16)position.z;
	if (moved < VEH_AI_MIN_PROGRESS && driver->kartState == KS_NORMAL)
	{
		driver->drivingAI.stuckTicks++;
	}
	else
	{
		driver->drivingAI.stuckTicks = 0;
	}
	if (roadPlan.wait)
	{
		// Waiting for an observed door animation has its own bounded timeout.
		driver->drivingAI.stuckTicks = driver->drivingAI.noProgressTicks = 0;
	}
	// A normal hop clears small stair lips before attempting a three-point turn.
	const bool recoveryHop = driver->drivingAI.stuckTicks == VEH_AI_HOP_STUCK_TICKS ||
	                         (driver->drivingAI.noProgressTicks > 0 && driver->drivingAI.noProgressTicks % VEH_AI_RECOVERY_HOP_INTERVAL == 0);
	if (driver->drivingAI.turnHopCooldown > 0)
	{
		driver->drivingAI.turnHopCooldown--;
	}
	if (gapHop)
	{
		driver->drivingAI.held = BTN_CROSS | BTN_L1;
		driver->drivingAI.turnHopCooldown = VEH_AI_TURN_HOP_COOLDOWN;
	}
	if ((recoveryHop || cornerHop || carryHop) && !(driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)) && !driver->drivingAI.reverseTicks &&
	    driver->kartState == KS_NORMAL && (grounded || driver->jump_CoyoteTimerMS > 0) && abs(error) < VEH_AI_HOP_ALIGNMENT)
	{
		driver->drivingAI.held |= BTN_L1;
		if (cornerHop || carryHop)
		{
			driver->drivingAI.turnHopCooldown = VEH_AI_TURN_HOP_COOLDOWN;
		}
	}
	const bool roomBlocked=roomRoute && grounded && driver->kartState==KS_NORMAL && !driver->drivingAI.reverseTicks && speed<4000 &&
	    (driver->drivingAI.stuckTicks>20 || driver->drivingAI.noProgressTicks>40);
	// A kart turning in place can straddle a checkpoint boundary.
	// Clear retries once it actually drives away or changes sectors.
	if (driver->drivingAI.recoveryAttempts &&
	    (abs((int)driver->checkpoint.currentIndex - driver->drivingAI.recoverySector) > 1 ||
	     (driver->checkpoint.currentIndex != driver->drivingAI.recoverySector &&
	      VehAI_ForwardSpeed(driver) > driver->const_Speed_ClassStat / 2)))
	{
		driver->drivingAI.recoveryAttempts = 0;
	}
	const int delay = driver->drivingAI.style.enabled ? (50 - driver->drivingAI.style.recovery) / 5 : 0;
	if (!driver->drivingAI.reverseTicks && (roomBlocked || driver->drivingAI.stuckTicks > VEH_AI_STUCK_TICKS + delay ||
	    driver->drivingAI.noProgressTicks > VEH_AI_NO_PROGRESS_TICKS + delay))
	{
		driver->drivingAI.reverseTicks = roomBlocked ? 36 : VEH_AI_REVERSE_TICKS;
		// Imported rooms can pin a kart between a prop and a bank. Keep
		// retry state for this sector so repeated reverses alternate lock.
		VehAI_RecoverySteering(driver, error, roadPlan.active || roomRoute);
		driver->drivingAI.stuckTicks = 0;
		driver->drivingAI.noProgressTicks = 0;
		driver->drivingAI.progressNode = closest;
		driver->drivingAI.progressAlong = along;
	}
	const bool backed = driver->drivingAI.reverseTicks && driver->drivingAI.recoveryAttempts >= 2;
	if (driver->drivingAI.reverseTicks)
	{
		// A rail immediately behind the kart can also block the reverse.
		// Give it a fresh forward attempt before another recovery is allowed.
		if (!roomRoute && driver->drivingAI.reverseTicks <= VEH_AI_REVERSE_TICKS - 16 && driver->drivingAI.stuckTicks >= 12)
		{
			// Against a second rail, finish the manoeuvre and try forward
			// on the next tick. A blocked reverse is not a new forward stall.
			driver->drivingAI.reverseTicks = 1;
		}
		if (roomRoute || driver->drivingAI.reverseTicks == 1)
		{
			driver->drivingAI.stuckTicks = driver->drivingAI.noProgressTicks = 0;
		}
		driver->drivingAI.reverseTicks--;
		driver->drivingAI.held = BTN_SQUARE;
		// Back clear of the contact before turning. Steering at full lock
		// immediately can keep the front of a kart pinned in a corner.
		driver->drivingAI.steer =
		    driver->drivingAI.reverseTicks >= VEH_AI_REVERSE_TICKS - VEH_AI_REVERSE_STRAIGHT_TICKS ? VEH_AI_STICK_CENTER : driver->drivingAI.recoverySteer;
		if (roomRoute && driver->drivingAI.reverseTicks<19 && abs(error)<130 && speed>1200 && VehAIWorld_ClearCorridor(position,target))
		{
			driver->drivingAI.reverseTicks=0;
			driver->drivingAI.held=BTN_CROSS;
		}
	}
	// After an unsuccessful reverse, a kart bouncing against a bridge
	// well below its deck may never gain tyre contact. Steer parallel
	// to the wall until the wheels grip or the normal rescue takes over.
	if (!grounded && roomRoute && driver->kartState == KS_NORMAL && speed < 4200 &&
	    routeHeight - position.y > 2 * VEH_AI_REJOIN_HEIGHT && !driver->drivingAI.roadArea &&
	    driver->drivingAI.recoveryAttempts)
	{
		const Vec3 ahead = VehAI_LookAhead(route, count, closest, along + 600);
		const Vec3 here = VehAI_LookAhead(route, count, closest, along);
		const int heading = ratan2(ahead.x - here.x, ahead.z - here.z);
		const int angle = VehAI_AngleDelta(heading, driver->angle);
		driver->drivingAI.steer = VehAI_SteerInput(angle, abs(angle));
		driver->drivingAI.held = BTN_CROSS;
	}
	// If a reverse was itself pinned against a barrier, holding brake to
	// yield just starts another reverse. At walking speed give the front
	// wheels a chance to pull away, even when the road is beside the kart.
	if (driver->drivingAI.recoveryAttempts && !driver->drivingAI.reverseTicks &&
	    (!roomRoute || driver->drivingAI.recoveryAttempts >= 2) &&
	    driver->kartState == KS_NORMAL && grounded && !roadPlan.wait && !roadPlan.committed &&
	    speed < 4200 && !driver->instTntRecv && ((driver->drivingAI.held & BTN_SQUARE) || driver->drivingAI.recoveryAttempts >= 2))
	{
		driver->drivingAI.held = BTN_CROSS;
		// Alternate the escape side on repeat attempts, including when
		// the planned line lies directly beyond the obstruction.
		driver->drivingAI.steer = driver->drivingAI.recoveryAttempts >= 2 ? 256 - driver->drivingAI.recoverySteer : (error > 0 ? 1 : 255);
		driver->drivingAI.slideHopTicks = 0;
		if ((recoveryHop || driver->drivingAI.stuckTicks == 6) && !driver->jump_CooldownMS &&
		    !(driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)))
		{
			driver->drivingAI.held |= BTN_L1;
		}
	}
	const bool markedRamp = !roadPlan.active && (ramp || ((route[closest].flags | route[(closest + 1) % count].flags) & VEH_AI_NAV_JUMP));
	if (deckTurn && !driver->drivingAI.reverseTicks && !recoveryHop && !driver->instTntRecv)
	{
		driver->drivingAI.slideHopTicks = 0;
		s_vehAISlideDecision[driver->driverID] = "DECK_TURN";
		if (grounded && VehAI_ForwardSpeed(driver) > deckSpeed + 180)
		{
			driver->drivingAI.held = BTN_SQUARE;
		}
	}
	else if (VehAIRoad_Pivot(driver, position, &roadPlan))
	{
		s_vehAISlideDecision[driver->driverID] = "PIVOT";
	}
	else if ((roadPlan.chargeTarget || roadPlan.linkedHop) &&
	         VehAI_ChargeDrive(driver, &roadPlan, position, target, speed, error, bend, grounded))
	{
		driver->drivingAI.slideHopTicks = 0;
	}
	else if (roadPlan.committed && !roadPlan.allowSlide)
	{
		driver->drivingAI.slideHopTicks = 0;
		s_vehAISlideDecision[driver->driverID] = roadPlan.breakable ? "GATE_APPROACH" : roadPlan.hop ? "LINK_HOP" : "LINK_APPROACH";
		if (roadPlan.hop)
		{
			driver->drivingAI.held |= BTN_L1;
		}
		else if (driver->kartState == KS_DRIFTING && !VehAI_KeepSuperFire(driver) && driver->turbo_MeterRoomLeft > 0 &&
		         driver->turbo_MeterRoomLeft < (u8)driver->const_turboLowRoomWarning * 32)
		{
			const u32 hold = driver->buttonUsedToStartDrift & (BTN_L1 | BTN_R1);
			const u32 tap = hold == BTN_L1 ? BTN_R1 : BTN_L1;
			if (hold && !(driver->drivingAI.previousHeld & tap))
			{
				// Bank a valid charge before aligning, without replacing super-pad fire.
				driver->drivingAI.held |= hold | tap;
			}
		}
	}
	else if (rejoin)
	{
		driver->drivingAI.slideHopTicks=0;
		s_vehAISlideDecision[driver->driverID]="REJOIN";
	}
	else if (gapHop)
	{
		s_vehAISlideDecision[driver->driverID] = "GAP_HOP";
	}
	else if (roadPlan.saveHop && !driver->instTntRecv && driver->kartState == KS_NORMAL && !driver->drivingAI.slideHopTicks)
	{
		s_vehAISlideDecision[driver->driverID] = "RAMP_SETUP";
	}
	else if (!driver->drivingAI.held && cornerBrake && !driver->drivingAI.yieldAction && !driver->instTntRecv)
	{
		s_vehAISlideDecision[driver->driverID] = "CORNER_LIFT";
	}
	else if (rebound || cornerHop || carryHop || (driver->drivingAI.turnHopCooldown && !grounded))
	{
		// Release the shoulder after the tap so landing does not force a drift.
		// Never use brake/down here: PS1 braking erases reserves even airborne.
		s_vehAISlideDecision[driver->driverID] = "CORNER_HOP";
	}
	else if (!VehAI_RemoveTnt(driver) && !VehAI_TerrainHop(driver, target, error) &&
	         // Committed links own takeoff. A bump on their approach must
	         // not consume the hop needed at the actual lip.
	         (roadPlan.committed ||
	          (!markedRamp && roadPlan.sector && roadPlan.sector->crest &&
	           (roadPlan.sector->crest == 2 || driver->kartState == KS_DRIFTING)) ||
	          !VehAI_RampHop(driver, markedRamp, road, error, closest, target.y - position.y)))
	{
		VehAI_PowerSlide(driver, error, bend, target.y - position.y, &roadPlan);
	}
	VehAI_CornerEntry(driver, &roadPlan, position, target, further, error, bend, speed, grounded);
	if (!ramp && !reset && (roadPlan.momentum == MOMENTUM_LEAD || roadPlan.momentum == MOMENTUM_CARRY))
	{
		VehAI_LinkTurns(driver, &roadPlan, position, target, further, error, bend, speed);
	}
	if (roadPlan.stair == STAIR_APPROACH && !reset && speed > 11000 && driver->kartState == KS_NORMAL &&
	    VehAI_CarryStairs(driver, &roadPlan))
	{
		VehAI_StairCrest(driver, position, target, error, bend);
	}
	// Start rotating for a bend as soon as its exit comes into view.
	const bool chain = roadPlan.reserveMode == RESERVE_GUARD && roadPlan.reserveTarget >= 2880 &&
	                   !roadPlan.committed && !roadPlan.preparing && !roadPlan.saveHop && !roadPlan.brake &&
	                   driver->reserves >= 256 && driver->kartState == KS_NORMAL && !ramp;
	if ((hot || chain) && !grounded && driver->jump_LandingBoost >= 320 && VehAI_HasExit(target, further))
	{
		const int out = VehAI_AngleDelta(ratan2(further.x - target.x, further.z - target.z), driver->angle);
		if (abs(out) > (chain ? 170 : settle ? 385 : 275) && abs(out) < 1180 && (error * out >= 0 || abs(error) < 95))
		{
			driver->drivingAI.steer = out > 0 ? 1 : 255;
		}
	}
	// Hold through the flight, never re-tap if traffic or a hazard
	// interrupted the input. The player's drift and meter rules take over
	// on the ground. Late steering follows the immediate landing lane.
	if (roadPlan.bankDrift && !roadPlan.brake && !driver->drivingAI.reverseTicks && !driver->drivingAI.yieldAction &&
	    !(driver->drivingAI.held & BTN_SQUARE) && (roadPlan.hop || (driver->drivingAI.previousHeld & BTN_L1)) &&
	    !VehAI_KeepSuperFire(driver) && !VehAI_CrowdedLanding(driver))
	{
		const bool align = grounded || (driver->velocity.y < 0 && driver->jump_LandingBoost > 480);
		if (!align || (abs(error) < 300 && VehAIWorld_Risk(driver, position, target, 8).cost < 80))
		{
			driver->drivingAI.held |= BTN_L1;
			if (align)
			{
				// Once aligned, commit toward the next bend instead of
				// swapping drift direction over tiny heading changes.
				const int turn = abs(error) < 30 ? bend : error;
				driver->drivingAI.steer = turn > 0 ? 1 : 255;
			}
			s_vehAISlideDecision[driver->driverID] = "BANK_DRIFT";
		}
	}
	if (roadPlan.landingTurn && !driver->instTntRecv && !driver->clockReceive && !roadPlan.brake &&
	    driver->kartState == KS_NORMAL && !driver->drivingAI.reverseTicks && !driver->drivingAI.slideCooldown &&
	    ((driver->drivingAI.previousHeld & BTN_L1) || VehAI_ChooseSlide(driver, skill)))
	{
		driver->drivingAI.held |= BTN_L1;
		if (abs(roadPlan.landingTurn) == 1)
		{
			driver->drivingAI.steer = roadPlan.landingTurn > 0 ? 1 : 255;
		}
		s_vehAISlideDecision[driver->driverID] = "LAND_SLIDE";
	}
	// The driving state accepts drift input on the first grounded
	// update. Hold the same shoulder across the airborne-to-road handoff.
	if (roadPlan.reserveMode == RESERVE_TOUCH && driver->kartState == KS_NORMAL &&
	    (driver->actionsFlagSet & ACTION_STARTED_TOUCH_GROUND) && driver->jumpMeter >= 1440 &&
	    !roadPlan.saveHop && !roadPlan.brake && !driver->drivingAI.stuckTicks &&
	    !(driver->drivingAI.held & BTN_SQUARE) && abs(error) < 290 &&
	    (driver->drivingAI.previousHeld & driver->buttonUsedToStartDrift & BTN_L1) && !VehAI_CrowdedLanding(driver))
	{
		driver->drivingAI.held |= BTN_L1;
		driver->drivingAI.steer = error + bend > 0 ? 1 : 255;
		s_vehAISlideDecision[driver->driverID] = "CATCH";
	}
	VehAI_AirTurn(driver, &roadPlan, position, target, speed, error, bend, grounded);
	const bool chooseExit = (backed && !driver->drivingAI.reverseTicks) || VehAI_Pinned(driver, &roadPlan, position);
	if (VehAI_ClearPad(driver, &roadPlan, moved))
	{
		s_vehAISlideDecision[driver->driverID] = "PAD_ESCAPE";
	}
	if (VehAI_StartChute(driver, position, road))
	{
		s_vehAISlideDecision[driver->driverID] = "START_CHUTE";
	}
	else if (VehAI_CatchEdge(driver, &roadPlan, position, error))
	{
		s_vehAISlideDecision[driver->driverID] = "EDGE_TURN";
	}
	else if (VehAI_Unpin(driver, &roadPlan, position, error))
	{
		s_vehAISlideDecision[driver->driverID] = "UNPIN";
	}
	else if (VehAI_LowExit(driver, &roadPlan, position, error))
	{
		s_vehAISlideDecision[driver->driverID] = "LIP_EXIT";
	}
	else if ((chooseExit || driver->drivingAI.escapeTicks) &&
	         VehAI_HoldExit(driver, &roadPlan, position, chooseExit, VehAI_LookAhead(route, count, closest, along + 655)))
	{
		s_vehAISlideDecision[driver->driverID] = "SIDE_EXIT";
	}
	else if (VehAI_Restart(driver, &roadPlan, position, error))
	{
		s_vehAISlideDecision[driver->driverID] = "RESTART";
	}
	// A crest may be part of the terrain without an explicit jump link.
	if (grounded && !reset && !ramp && !markedRamp && !recoveryHop &&
	    VehAI_NoviceLift(driver, &roadPlan, speed, corner, (target.y > further.y ? target.y : further.y) - position.y))
	{
		driver->drivingAI.held = 0;
		s_vehAISlideDecision[driver->driverID] = "COAST";
	}
	const u32 itemInput = SpectatorRace_TrialField(GAME_TRACKER) ? 0 : VehAI_UseItem(driver, error, corner, &roadPlan);
	driver->drivingAI.held |= itemInput;
	if (itemInput && roadPlan.breakable)
	{
		s_vehAISlideDecision[driver->driverID] = "GATE_FIRE";
	}
}

void VehAI_UpdateAll(struct GameTracker *game)
{
	NativePerf_BeginScope(NATIVE_PERF_BUCKET_AI_DECISIONS);
	VehAIWorld_BeginFrame(game);
	VehAIRoad_BeginFrame(game);
	s_laneCourse = VehAI_LaneCourse(game->levelID);
	VehAIWorld_CacheFloor(true);
	for (int i = 0; i < RACE_FIELD_CONFIG_MAX_RACERS; i++)
	{
		struct Driver *driver = game->drivers[i];
		if (!driver || !driver->drivingAI.enabled || Chaos_ShouldFreezeThread(driver->instSelf->thread))
		{
			continue;
		}
		if ((driver->actionsFlagSet & ACTION_RACE_FINISHED) && VehStages_Get(game))
		{
			continue;
		}
		VehPickupItem_ShootOnCirclePress(driver);
		VehAI_Update(driver);
	}
	VehAIWorld_CacheFloor(false);
	NativePerf_EndScope(NATIVE_PERF_BUCKET_AI_DECISIONS);
}

void VehAI_RunStage(struct GameTracker *game, int stage)
{
	for (int i = 0; i < RACE_FIELD_CONFIG_MAX_RACERS; i++)
	{
		struct Driver *driver = game->drivers[i];
		if (!driver || !driver->drivingAI.enabled)
		{
			continue;
		}
		struct Thread *thread = driver->instSelf->thread;
		if (thread->funcThTick || Chaos_ShouldFreezeThread(thread))
		{
			continue;
		}
		DriverFunc function = driver->funcPtrs[stage];
		if (function)
		{
			const enum ChaosAudioOwner previous = Chaos_SetThreadAudio(thread);
			function(thread, driver);
			Chaos_SetAudioOwner(previous);
		}
		// A rider still sees the live driver's race HUD. It advances the
		// pickup and landing timers once, just as with a human driver.
		if (stage == DRIVER_FUNC_COUNT - 1 && !(g_twin.racing && i==0 && !SpectatorRace_Active(game)))
		{
			UI_UpdateHiddenDriver(driver);
		}
	}
}
