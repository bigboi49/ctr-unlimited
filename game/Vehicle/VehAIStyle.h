#ifndef VEH_AI_STYLE_H
#define VEH_AI_STYLE_H

#include <common.h>

// Optional decision modifiers. A zeroed snapshot always takes the normal
// controller path. This layer has no dependency on career storage or rating.
static inline float VehAIStyle_ContactWeight(const struct Driver *d)
{
	const VehAIStyle *s = &d->drivingAI.style;
	return s->enabled ? 2.0f + (50 - s->aggression) * .022f : 2.0f;
}

static inline int VehAIStyle_CommitCost(const struct Driver *d, int normal)
{
	const VehAIStyle *s = &d->drivingAI.style;
	return s->enabled ? normal * (150 - s->adaptability) / 100 : normal;
}

static inline int VehAIStyle_Attention(const struct Driver *d)
{
	const VehAIStyle *s = &d->drivingAI.style;
	return s->enabled ? (135 - s->awareness - s->adaptability) / 55 : 0;
}

static inline int VehAIStyle_ShortcutChance(const struct Driver *d, int chance)
{
	const VehAIStyle *s = &d->drivingAI.style;
	if (!s->enabled || !chance) { return chance; }
	// Only drives the decision to consider a shortcut. Its speed, landing
	// and available floor requirements still have to pass independently.
	if (s->shortcutIntent) { return s->shortcutIntent; }
	const int adjusted = chance + (s->risk - 60) / 3;
	return adjusted < 0 ? 0 : adjusted > 100 ? 100 : adjusted;
}

static inline int VehAIStyle_BoostWindow(const struct Driver *d, int normal)
{
	if (!d->drivingAI.style.enabled) { return normal; }
	const int offset = (100 - d->drivingAI.abilities.boostTiming) / 2 + (50 - d->drivingAI.style.patience) / 10;
	const int percent = normal + offset + d->drivingAI.style.slideGap / 3;
	return percent < 5 ? 5 : percent > 90 ? 90 : percent;
}

static inline float VehAIStyle_TargetScore(const struct Driver *d, int slot, float distanceScore)
{
	const VehAIStyle *s = &d->drivingAI.style;
	if (!s->enabled) { return distanceScore; }
	if (s->rivalSlot == slot + 1) { distanceScore *= 1.0f - .004f * s->rivalry; }
	if (d->drivingAI.revengeTicks && d->drivingAI.lastAttacker == slot + 1) { distanceScore *= 1.0f - .006f * s->revenge; }
	return distanceScore;
}

static inline int VehAIStyle_ItemRange(const struct Driver *d, int normal)
{
	const VehAIStyle *s = &d->drivingAI.style;
	// An impatient attacker fires earlier. Nobody gets a longer lock range.
	if (!s->enabled) { return normal; }
	const int hold = (s->patience + 100 - s->aggression) / 5;
	return normal * (100 - hold) / 100;
}

static inline int VehAIStyle_ShieldRange(const struct Driver *d)
{
	const VehAIStyle *s = &d->drivingAI.style;
	if (!s->enabled) { return 1200; }
	return 1200 - (s->defence + s->patience + 100 - s->aggression) * 3;
}
#endif
