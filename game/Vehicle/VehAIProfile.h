#ifndef VEH_AI_PROFILE_H
#define VEH_AI_PROFILE_H
#include <difficulty.h>
#include <vehicle_ai_types.h>

// Pure race preparation shared by live opponents and background League
// heats. Opportunity rates are conditional on a safe, useful manoeuvre.
typedef struct
{
	int low, high;
} VehAIProfileRange;

typedef struct
{
	VehAIProfileRange overall, entry, two, three, shortcut;
	VehAIProfileRange turning, precision, slide, timing, jump, clearance;
	VehAIProfileRange recovery;
} VehAIProfileTier;

// Score bounds and decision percentages are independent of the controller's
// legacy technique thresholds. An experienced navigator can still miss an
// apex or wait for a better line before starting the next slide.
static const VehAIProfileTier s_vehAIProfileTiers[DIFFICULTY_COUNT] = {
	//                         Overall   Entry    Double   Triple   Cut
	//                         Planner   Aim       Slide     Timing    Jump       Clear      Recovery ticks
	[DIFFICULTY_EASY]       = {{ 1,20}, { 0, 0}, { 0, 0}, { 0, 0}, { 0, 0},
	                           {94,94}, { 5, 65}, { 0,  0}, { 1, 25}, { 0, 45}, { 0,  0}, { 0, 0}},
	[DIFFICULTY_NORMAL]     = {{21,40}, {10,25}, {14,35}, { 0, 5}, { 5,20},
	                           {94,95}, {42, 71}, {47, 68}, {50, 69}, {42, 69}, {47, 68}, { 0, 0}},
	[DIFFICULTY_HARD]       = {{41,60}, {35,55}, {52,75}, {10,25}, {30,50},
	                           {94,96}, {65, 93}, {94, 96}, {68, 85}, {63, 84}, {75, 93}, {65,31}},
	[DIFFICULTY_SUPER_HARD] = {{61,80}, {60,80}, {78,94}, {40,65}, {55,80},
	                           {94,97}, {94, 97}, {94, 97}, {74, 90}, {75, 95}, {94, 97}, {23, 9}},
	[DIFFICULTY_ULTRA_HARD] = {{81,95}, {80,98}, {95,100},{70,98}, {80,98},
	                           {94,100},{94,100}, {94,100}, {92,100}, {96,100}, {94,100}, {10, 1}},
};

enum
{
	VEH_AI_SPECIALTY_MARGIN = 5,
	VEH_AI_SKILL_OFFSET = 10,
	VEH_AI_MAX_STAT = 100,
	VEH_AI_SKILL_COUNT = 13,
};
_Static_assert(sizeof(VehAIRaceSkills) == VEH_AI_SKILL_COUNT, "All thirteen driving skills are bytes");

static inline int VehAIProfile_Clamp(int x, int low, int high)
{
	return x < low ? low : x > high ? high : x;
}

static inline VehAIProfileRange VehAIProfile_Limits(const VehAIProfileTier *tier)
{
	int lo = tier->overall.low - VEH_AI_SPECIALTY_MARGIN;
	int hi = tier->overall.high + VEH_AI_SPECIALTY_MARGIN;
	return (VehAIProfileRange){lo < 1 ? 1 : lo, hi > VEH_AI_MAX_STAT ? VEH_AI_MAX_STAT : hi};
}

static inline int VehAIProfile_Map(const VehAIProfileTier *tier, VehAIProfileRange range, int score)
{
	const VehAIProfileRange limits = VehAIProfile_Limits(tier);
	const int width = limits.high - limits.low;
	const int step = (score - limits.low) * (range.high - range.low);
	return range.low + (step + (step < 0 ? -width : width) / 2) / width;
}

// A good line helps the driver recognise an opening. Timing and composure
// then decide how quickly they can set up the next manoeuvre. Combine the
// actual skills, never a bonus based on position or the overall roll.
static inline int VehAIProfile_Readiness(const VehAIProfileTier *tier, int primary, int support)
{
	const VehAIProfileRange limits = VehAIProfile_Limits(tier);
	const int centre = (tier->overall.low + tier->overall.high + 1) / 2;
	// Normal already straddles the hop-turn and chain thresholds. Keep
	// support modest here so one skill cannot unlock all of them at once.
	const int adjustment = (support - centre) / (tier == &s_vehAIProfileTiers[DIFFICULTY_NORMAL] ? 2 : 1);
	return VehAIProfile_Clamp(primary + adjustment, limits.low, limits.high);
}

static inline VehAIAbilities VehAIProfile_Resolve(const VehAIProfileTier *tier, VehAIRaceProfile *racer, VehAIStyle *style)
{
	const VehAIRaceSkills *s = &racer->skills;
	const VehAIAbilities raw = s->talent;
	// Ability 94 unlocks the expert planner. Keep its full route knowledge
	// while using the original, wider scores to choose and execute moves.
	VehAIAbilities abilities = raw;
	abilities.turning = VehAIProfile_Map(tier, tier->turning, raw.turning);
	abilities.powerslide = VehAIProfile_Map(tier, tier->slide, raw.powerslide);
	abilities.shortcuts = VehAIProfile_Map(tier, tier->clearance, raw.shortcuts);
	const int focus = (raw.consistency + s->composure + 1) / 2;
	abilities.boostTiming = VehAIProfile_Map(tier, tier->timing, VehAIProfile_Readiness(tier, raw.boostTiming, focus));
	abilities.jumps = VehAIProfile_Map(tier, tier->jump, VehAIProfile_Readiness(tier, raw.jumps, s->line));
	const int chain = VehAIProfile_Readiness(tier, (2 * raw.powerslide + raw.boostTiming + s->composure + 2) / 4, raw.consistency);
	const int cut = (3 * raw.shortcuts + raw.jumps + 2) / 4 + (racer->risk - 50) / 12;
	const VehAIProfileRange bounds = VehAIProfile_Limits(tier);
	racer->entryChance = VehAIProfile_Map(tier, tier->entry, VehAIProfile_Readiness(tier, raw.powerslide, s->line));
	racer->doubleChance = VehAIProfile_Map(tier, tier->two, chain);
	racer->tripleChance = VehAIProfile_Map(tier, tier->three, chain);
	racer->precision = VehAIProfile_Map(tier, tier->precision, VehAIProfile_Readiness(tier, (s->line + raw.turning + 1) / 2, focus));
	const int setup = VehAIProfile_Readiness(tier, raw.powerslide, (s->recovery + raw.boostTiming + 1) / 2);
	const int practiced = tier == &s_vehAIProfileTiers[DIFFICULTY_ULTRA_HARD] ? 5 : 0;
	racer->chainRecovery = VehAIProfile_Map(tier, tier->recovery, VehAIProfile_Clamp(setup + practiced, bounds.low, bounds.high));
	*style = (VehAIStyle){
		.enabled = true, .line = s->line, .awareness = s->awareness, .defence = s->defence,
		.recovery = s->recovery, .composure = s->composure, .aggression = racer->aggression,
		.risk = racer->risk, .patience = racer->patience, .adaptability = racer->adaptability,
		.flair = (2 * raw.jumps + racer->risk) / 3,
		.shortcutIntent = VehAIProfile_Map(tier, tier->shortcut, VehAIProfile_Readiness(tier, cut, s->line)),
	};
	return abilities;
}
#endif
