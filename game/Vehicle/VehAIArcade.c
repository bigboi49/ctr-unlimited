#include <common.h>
#include "VehAI.h"
#include <game/custom-characters/character_records.h>
#include <spectator_race.h>
#include <platform/native_launch.h>
#include "VehAIProfile.h"
#include <math.h>

enum { ARCADE_STYLE_MIN = 10, ARCADE_STYLE_MAX = 90 };

// One draw per equal-probability slice, shuffled independently of the grid.
// Ultra keeps 96..100 for specialities while still averaging about 90.5.
static void ArcadeAI_Draw(const VehAIProfileTier *tier, u32 *rng, int count, u8 *ratings)
{
	const VehAIProfileRange band = tier->overall;
	for (int i = 0; i < count; ++i)
	{
		const double sample = (i + VehAI_NextRandom(rng) / 4294967296.0) / count;
		const double q = count == 1 ? .25 + sample * .5 : sample;
		const double percentile = tier == &s_vehAIProfileTiers[DIFFICULTY_ULTRA_HARD] ? sqrt(q)
		                          : q < .5 ? sqrt(q * .5) : 1 - sqrt((1 - q) * .5);
		const int draw = band.low + (int)(percentile * (band.high - band.low + 1));
		const int slot = (int)(VehAI_NextRandom(rng) % (i + 1));
		if (slot != i)
		{
			ratings[i] = ratings[slot];
		}
		ratings[slot] = draw;
	}
}

static u8 ArcadeAI_Personality(u32 *rng)
{
	return ARCADE_STYLE_MIN + VehAI_NextRandom(rng) % (ARCADE_STYLE_MAX - ARCADE_STYLE_MIN + 1);
}

static void ArcadeAI_Specialise(const VehAIProfileTier *tier, VehAIRaceProfile *racer)
{
	VehAIRaceSkills *s = &racer->skills;
	VehAIAbilities *t = &s->talent;
	u8 *groups[][3] = {
		{&s->line, &t->turning}, {&t->powerslide, &t->boostTiming}, {&t->shortcuts, &t->jumps},
		{&s->awareness, &t->traffic}, {&t->items, &s->defence}, {&t->consistency, &s->recovery, &s->composure},
	};
	// Keep the stat draw separate from the initial race decision stream.
	u32 rng = racer->seed ^ 0x6a09e667u;
	const int best = VehAI_NextRandom(&rng) % len(groups);
	const int weak = (best + 1 + VehAI_NextRandom(&rng) % (len(groups) - 1)) % len(groups);
	racer->aggression = ArcadeAI_Personality(&rng);
	racer->risk = ArcadeAI_Personality(&rng);
	racer->patience = ArcadeAI_Personality(&rng);
	racer->adaptability = ArcadeAI_Personality(&rng);

	const int base = racer->overall;
	const VehAIProfileRange bounds = VehAIProfile_Limits(tier);
	const int low = VehAIProfile_Clamp(base - VEH_AI_SKILL_OFFSET, bounds.low, base);
	const int high = VehAIProfile_Clamp(base + VEH_AI_SKILL_OFFSET, base, bounds.high);
	int remainder = 0;
	for (int i = 0; i < (int)len(groups); ++i)
	{
		for (int j = 0; j < (int)len(groups[i]) && groups[i][j]; ++j)
		{
			const u32 roll = VehAI_NextRandom(&rng);
			const int delta = i == best ? 7 + (int)(roll % 4) : i == weak ? -7 - (int)(roll % 4) : (int)(roll % 7) - 3;
			const int value = VehAIProfile_Clamp(base + delta, low, high);
			*groups[i][j] = value;
			remainder += base - value;
		}
	}

	// Preserve the exact budget even against the 1 and 100 limits. Redistribute
	// across neutral skills first, then soften a speciality only if necessary.
	while (remainder)
	{
		u8 *choices[VEH_AI_SKILL_COUNT];
		int count = 0;
		const int step = remainder > 0 ? 1 : -1;
		for (int pass = 0; pass < 2 && !count; ++pass)
		{
			for (int i = 0; i < (int)len(groups); ++i)
			{
				if ((i == best || i == weak) != (pass == 1))
				{
					continue;
				}
				for (int j = 0; j < (int)len(groups[i]) && groups[i][j]; ++j)
				{
					u8 *stat = groups[i][j];
					if (*stat + step >= low && *stat + step <= high)
					{
						choices[count++] = stat;
					}
				}
			}
		}
		*choices[VehAI_NextRandom(&rng) % count] += step;
		remainder -= step;
	}
}

// Each seat gets a draw from the same five bands. The caller owns the
// stream so filling the rear seats cannot change drivers or item rolls.
void VehAI_DrawArcadeProfiles(VehAIRaceProfile *const *fresh, int count, u32 *rng, enum DifficultyLevel difficulty)
{
	const VehAIProfileTier *tier = &s_vehAIProfileTiers[difficulty];
	u8 ratings[RACE_FIELD_CONFIG_MAX_RACERS];
	ArcadeAI_Draw(tier, rng, count, ratings);
	for (int i = 0; i < count; ++i)
	{
		VehAIRaceProfile *racer = fresh[i];
		// Scramble adjacent seeds to avoid replaying traits one slot apart.
		racer->seed = VehAI_NextRandom(rng) * 0x9e3779b9u;
		racer->overall = ratings[i];
		ArcadeAI_Specialise(tier, racer);
	}
}

static void ArcadeAI_Apply(struct Driver *driver, VehAIRaceProfile *racer, const VehAIProfileTier *tier, int round)
{
	VehAIStyle style;
	const VehAIAbilities abilities = VehAIProfile_Resolve(tier, racer, &style);
	racer->raceSeed = racer->seed ^ ((u32)round * 0x85ebca6bu);
	VehAI_NextRandom(&racer->raceSeed);
	VehAI_BindProfile(driver, racer, abilities, style);
}

const VehAIRaceProfile *VehAI_RaceProfile(const struct Driver *driver)
{
	if (!driver->drivingAI.style.enabled || driver->driverID >= RACE_FIELD_CONFIG_MAX_RACERS)
	{
		return NULL;
	}
	const VehAIRaceProfile *racer = &sdata->raceOpponents.slots[driver->driverID];
	return racer->raceSeed && racer->raceSeed == driver->drivingAI.personaSeed ? racer : NULL;
}

static int ArcadeAI_Returning(const VehAIEventField *previous, int slot, int character, uint64_t custom)
{
	for (int i = 0; i < (int)len(previous->slots); ++i)
	{
		// Try the same slot first, consume each identity at most once.
		int index = (slot + i) % len(previous->slots);
		const VehAIRaceProfile *old = &previous->slots[index];
		if (old->seed && old->custom == custom && (custom || old->character == character))
		{
			return index;
		}
	}
	return -1;
}

// Paired validation only. Mirror strongest to weakest without touching the
// engine, starting slot, personality, decision stream or field distribution.
static void ArcadeAI_SwapSkills(VehAIEventField *field, const int *slots, int count)
{
	VehAIRaceProfile *order[RACE_FIELD_CONFIG_MAX_RACERS];
	for (int i = 0; i < count; ++i)
	{
		VehAIRaceProfile *current = &field->slots[slots[i]];
		int j = i;
		while (j > 0 && order[j - 1]->overall > current->overall)
		{
			order[j] = order[j - 1];
			--j;
		}
		order[j] = current;
	}
	for (int i = 0; i < count / 2; ++i)
	{
		VehAIRaceProfile *low = order[i], *high = order[count - 1 - i];
		const VehAIRaceSkills skills = low->skills;
		const u8 rating = low->overall;
		low->skills = high->skills;
		low->overall = high->overall;
		high->skills = skills;
		high->overall = rating;
	}
}

void VehAI_ArcadeGrid(struct GameTracker *game)
{
	if (game->leagueRace || (game->trialFieldSeed && !NativeLaunch_Get()->trialProfiles) || game->boolDemoMode ||
	    (game->gameMode1 & (MAIN_MENU | GAME_CUTSCENE | ADVENTURE_ARENA)) ||
	    !SpectatorRace_Supported(game->gameMode1, game->gameMode2))
	{
		return;
	}

	const int humans = (SpectatorRace_Active(game) || g_twin.crew==TWIN_RIDE) ? 0 : game->numPlyrCurrGame;
	const int round = game->gameMode2 & CUP_ANY_KIND ? game->cup.trackIndex : 0;
	const enum DifficultyLevel difficulty = VehAI_CurrentDifficulty();
	const VehAIProfileTier *tier = &s_vehAIProfileTiers[difficulty];
	VehAIEventField *field = &sdata->raceOpponents;
	VehAIEventField previous = field->seed ? *field : (VehAIEventField){0};
	// The optional comparison field uses the same profile sampler but the
	// fixed trial roster. A normal trial and perfect practice bypass it.
	if (game->trialFieldSeed && !field->seed)
	{
		field->seed = (u32)game->trialFieldSeed * 0x85ebca6bu;
	}
	memset(field->slots, 0, sizeof(field->slots));

	int count = 0;
	int slots[RACE_FIELD_CONFIG_MAX_RACERS];
	for (int i = humans; i < (int)len(game->drivers); ++i)
	{
		if (game->drivers[i] && game->drivers[i]->drivingAI.enabled)
		{
			slots[count++] = i;
			// Same one personality draw per AI as the ordinary controller.
			// Further stat rolls never advance the roster or item streams.
			const u32 draw = (u32)RngDeadCoed(&sdata->advRng);
			if (!field->seed)
			{
				field->seed = draw ? draw : 1;
			}
		}
	}

	// Match the whole roster before drawing replacements. The stream is
	// advanced only for newcomers, so a replacement cannot inherit a seed
	// still in use by a returning driver who moved to another slot.
	VehAIRaceProfile *fresh[RACE_FIELD_CONFIG_MAX_RACERS];
	int newcomers = 0;
	for (int i = 0; i < count; ++i)
	{
		const int slot = slots[i];
		const int character = GAME_CHARACTER_IDS[slot];
		const uint64_t custom = CustomCharacter_DriverRecordIdentity(slot);
		VehAIRaceProfile *racer = &field->slots[slot];
		const int old = ArcadeAI_Returning(&previous, slot, character, custom);
		if (old >= 0)
		{
			*racer = previous.slots[old];
			previous.slots[old].seed = 0;
		}
		else
		{
			racer->character = character;
			racer->custom = custom;
			fresh[newcomers++] = racer;
		}
	}

	VehAI_DrawArcadeProfiles(fresh, newcomers, &field->seed, difficulty);
	if (newcomers == count && NativeLaunch_Get()->swapProfileSkills)
	{
		ArcadeAI_SwapSkills(field, slots, count);
	}
	for (int i = 0; i < count; ++i)
	{
		const int slot = slots[i];
		ArcadeAI_Apply(game->drivers[slot], &field->slots[slot], tier, round);
	}
}
