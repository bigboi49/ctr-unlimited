#ifndef VEH_AI_ITEMS_H
#define VEH_AI_ITEMS_H
#include <vehicle_ai_types.h>
#include <stdint.h>

// Shared estimate for an aimed shot and an incoming bomb. The weapon
// system remains responsible for the actual explosion and collision.
static inline float VehAIItem_BombRadius(int charged, int percent)
{
	enum { NORMAL = 0x140, JUICED = 0x200 };
	return (charged ? JUICED : NORMAL) * percent * .01f;
}

// Independent 0..100 skills. Map the saved League talents and the shorter
// Arcade profile here so the controller never needs to read a career or rank.
typedef struct
{
	int aim, defence, awareness, composure;
} VehAIItemSkills;

static inline VehAIItemSkills VehAIItem_Skills(VehAIAbilities abilities, const VehAIStyle *style)
{
	return (VehAIItemSkills){
		.aim = abilities.items,
		.defence = style->enabled ? style->defence : (2 * abilities.traffic + abilities.items) / 3,
		.awareness = style->enabled ? style->awareness : abilities.traffic,
		.composure = style->enabled ? style->composure : abilities.consistency,
	};
}

// Both simulated heats and live inputs use the same weighting for defence.
// Reading the pack helps. A precise shot alone does not make a fast defender.
static inline int VehAIItem_Guard(VehAIItemSkills skills)
{
	return (3 * skills.defence + skills.awareness + skills.composure) / 5;
}

// All time values count driving updates. Skill affects the first reaction
// and the chance of timing a counter, never the effect of the item itself.
static inline int VehAIItem_Reaction(VehAIItemSkills skills)
{
	return 3 + (100 - VehAIItem_Guard(skills)) * 11 / 100;
}

static inline int VehAIItem_CounterChance(VehAIItemSkills skills)
{
	return 40 + VehAIItem_Guard(skills) * 59 / 100;
}

static inline int VehAIItem_Warning(VehAIItemSkills skills)
{
	return 800 + 6 * skills.awareness + 4 * skills.defence;
}

// Vary judgement per pickup, not per tick. Rechecking the same shot
// cannot turn a miss into a guaranteed read by rerolling the decision.
// Skills between 20 and 85 increasingly enable anticipation. The extremes
// still have a predictable identity for beginners and the top difficulty.
static inline uint32_t VehAIItem_Opportunity(uint32_t persona, unsigned box, unsigned channel)
{
	uint32_t choice = persona ^ (box + 1) * 0x9e3779b9u ^ (channel + 1) * 0x85ebca6bu;
	choice ^= choice >> 16;
	choice *= 0x7feb352du;
	return choice ^ (choice >> 15);
}

static inline bool VehAIItem_Anticipate(int skill, uint32_t choice)
{
	return skill > 20 + (int)(choice % 65);
}

// Players can plan a second press before launch. Even on a close shot let
// the bomb leave the kart. Less precise drivers take longer to line up a tap.
static inline int VehAIItem_Fuse(int aim, uint32_t choice)
{
	return 3 + (100 - aim) / 14 + (int)(choice % 2);
}

// Offensive judgement and effective delays shared with the off-screen heats.
typedef struct
{
	int interval, chance, lead;
} VehAIItemPolicy;

static inline VehAIItemPolicy VehAIItem_Policy(int skill, int bias)
{
	const int chance = 58 + skill * 41 / 100 + bias;
	const int interval = 36 - skill / 4;
	return (VehAIItemPolicy){
		.interval = interval, .chance = chance > 100 ? 100 : chance,
		.lead = 1 + skill / 26,
	};
}
#endif
