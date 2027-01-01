#include "League.h"
#include <game/Vehicle/VehAIItems.h>
#include <game/Vehicle/VehAIProfile.h>
#include <math.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>

static int League_Clamp(int n, int low, int high)
{
	return n < low ? low : n > high ? high : n;
}

// Independent streams make imports order-independent and leave item RNG alone.
static uint32_t League_Next(uint32_t *seed)
{
	uint32_t n = *seed ? *seed : 0xa511e9b3u;
	n ^= n << 13;
	n ^= n >> 17;
	n ^= n << 5;
	return *seed = n;
}

int League_Find(const LeagueState *state, const char *key)
{
	for (uint32_t i = 0; i < state->data.count; i++)
	{
		if (!strcmp(state->opponents[i].key, key)) { return (int)i; }
	}
	return -1;
}

// The order of these rolls is part of the existing identity seed.
// Replay them on demand to recover career limits without migrating saves.
static int League_StartingSkills(uint32_t *seed, unsigned char skills[LEAGUE_ATTRIBUTE_COUNT])
{
	const int base = 40 + League_Next(seed) % 51;
	for (int i = 0; i < LEAGUE_ATTRIBUTE_COUNT; ++i)
	{
		skills[i] = League_Clamp(base + (int)(League_Next(seed) % 61) - 30, 10, 100);
	}
	return base;
}

static unsigned char *League_Skills(LeagueOpponent *ai)
{
	// The profile codec stores all thirteen bytes together in this order.
	_Static_assert(offsetof(LeagueOpponent, composure) - offsetof(LeagueOpponent, talent) + 1 == LEAGUE_ATTRIBUTE_COUNT,
	               "League skills must be contiguous");
	return (unsigned char *)ai + offsetof(LeagueOpponent, talent);
}

LeagueSpecialties League_Scout(const LeagueOpponent *ai)
{
	const unsigned char *skills = (const unsigned char *)ai + offsetof(LeagueOpponent, talent);
	LeagueSpecialties result = {0};
	for (int i = 1; i < LEAGUE_ATTRIBUTE_COUNT; ++i)
	{
		if (skills[i] > skills[result.best]) { result.best = i; }
		if (skills[i] < skills[result.weakest]) { result.weakest = i; }
	}
	result.rounded = skills[result.best] - skills[result.weakest] < 8;
	return result;
}

static void League_Practice(LeagueOpponent *ai, const LeagueFinish *run)
{
	// Four small changes in the same discipline make a run of good or
	// poor form visible. A new block never depends on the current rating.
	enum { BLOCK = 8, CAREER_RANGE = 12 };
	const unsigned starts = ai->stats.starts;
	if (!starts || starts % 2 != 0) { return; }
	uint32_t random = ai->seed ^ (1 + (starts - 1) / BLOCK) * 0x27d4eb2du;
	const size_t skill = League_Next(&random) % LEAGUE_ATTRIBUTE_COUNT;
	const int trend = League_Next(&random) % 100;
	unsigned char initial[LEAGUE_ATTRIBUTE_COUNT];
	uint32_t seed = ai->seed;
	League_StartingSkills(&seed, initial);
	unsigned char *value = &League_Skills(ai)[skill];
	const int diff = *value - initial[skill];
	// Recent evidence matters within a block. Hold a soft pull toward
	// the original speciality, with a hard ceiling on long-run drift.
	int improve = 56 - diff * 2;
	if (skill == offsetof(VehAIAbilities, shortcuts) && run->attempts)
	{
		improve += run->shortcuts == run->attempts ? 12 : -8;
	}
	if (skill == offsetof(VehAIAbilities, items) && run->hits) { improve += 12; }
	if (skill == offsetof(LeagueOpponent, recovery) - offsetof(LeagueOpponent, talent) && run->spinTime) { improve += 10; }
	const int low = League_Clamp(initial[skill] - CAREER_RANGE, 10, 100);
	const int high = League_Clamp(initial[skill] + CAREER_RANGE, 10, 100);
	// A veteran from an older save may already lie outside this range.
	// Never snap them to a new value or change more than one point.
	if (*value < low) { ++*value; }
	else if (*value > high) { --*value; }
	else { *value = League_Clamp(*value + (trend < improve ? 1 : -1), low, high); }
}

int League_Register(LeagueState *state, const char *key)
{
	if (!key || !key[0] || strlen(key) >= sizeof(state->opponents->key)) { return -1; }
	int existing = League_Find(state, key);
	if (existing >= 0) { return existing; }
	if (state->data.count >= LEAGUE_MAX_AI) { return -1; }
	LeagueOpponent *table = realloc(state->opponents, (state->data.count + 1) * sizeof(*table));
	if (!table) { return -1; }
	state->opponents = table;
	int index = (int)state->data.count++;
	LeagueOpponent *ai = &table[index];
	*ai = (LeagueOpponent){.rival = LEAGUE_GUEST};
	memcpy(ai->key, key, strlen(key));
	uint32_t seed = state->data.seed;
	for (const unsigned char *s = (const unsigned char *)key; *s; s++) { seed = (seed ^ *s) * 16777619u; }
	ai->seed = League_Next(&seed);
	const int base = League_StartingSkills(&seed, League_Skills(ai));
	unsigned char *traits[] = {&ai->aggression, &ai->risk, &ai->revenge, &ai->patience, &ai->adaptability, &ai->flair, &ai->rivalry};
	for (size_t i = 0; i < sizeof(traits)/sizeof(*traits); i++) { *traits[i] = 5 + League_Next(&seed) % 91; }
	ai->rating = LEAGUE_INITIAL_RATING + (base - 65) * 12 + (int)(League_Next(&seed) % 181) - 90;
	return index;
}

static bool League_MemberValid(const RacerBook *book, int id)
{
	return id >= -(int)book->count && id < (int)book->league->data.count;
}

// Split evenly so a partial last grid never becomes a one-kart race.
// An odd number of entrants in a two-kart league needs one three-way race.
static int League_TitleHeat(const LeagueState *state)
{
	return state->season ? (int)state->season->info.otherFinal : 0;
}

int League_HeatCount(const LeagueState *state)
{
	const int size = (int)state->data.lastCount;
	const int title = League_TitleHeat(state);
	const int total = (int)state->otherCount - title;
	if (size < 2 || total < 0 || title == 1 || title > SEASON_FINALISTS || total == 1) { return 0; }
	const int heats = (total + size - 1) / size;
	return (title != 0) + (heats > total / 2 ? total / 2 : heats);
}

LeagueHeat League_HeatAt(const LeagueState *state, int index)
{
	int count = League_HeatCount(state);
	if (index < 0 || index >= count) { return (LeagueHeat){0}; }
	const int title = League_TitleHeat(state);
	if (title)
	{
		if (index == 0) { return (LeagueHeat){0,title}; }
		--index;
		--count;
	}
	const int total = (int)state->otherCount - title;
	const int size = total/count, extra = total%count;
	return (LeagueHeat){title + index*size + (index < extra ? index : extra), size + (index < extra)};
}

bool League_Valid(const RacerBook *book)
{
	const LeagueState *state = book->league;
	if (!state || !state->data.seed || state->data.baseline >= DIFFICULTY_COUNT || state->data.count > LEAGUE_MAX_AI ||
	    state->data.lastCount > RACE_FIELD_CONFIG_MAX_RACERS || (state->data.count && !state->opponents)) { return false; }
	if ((state->data.rounds == 0) != (state->data.lastCount == 0)) { return false; }
	for (uint32_t i = 0; i < book->count; i++)
	{
		const LeagueStats *stats = &state->data.humans[i];
		if (stats->wins > stats->starts || stats->starts > state->data.rounds) { return false; }
	}
	if (state->otherCount > state->data.count || (state->otherCount && !League_HeatCount(state))) { return false; }
	bool seen[LEAGUE_MAX_AI] = {0};
	for (uint32_t i = 0; i < state->data.lastCount; i++)
	{
		int id = state->data.lastOrder[i];
		if (id != LEAGUE_GUEST && !League_MemberValid(book, id)) { return false; }
		if (id >= 0)
		{
			if (seen[id]) { return false; }
			seen[id] = true;
		}
	}
	for (uint32_t i = 0; i < state->otherCount; i++)
	{
		const int id = state->otherOrder[i];
		if (id >= (int)state->data.count || seen[id] || !state->opponents[id].stats.starts) { return false; }
		seen[id] = true;
	}
	for (uint32_t i = 0; i < state->data.count; i++)
	{
		const LeagueOpponent *ai = &state->opponents[i];
		if (!ai->seed || !ai->key[0] || !memchr(ai->key, 0, sizeof(ai->key)) || ai->rating < 0 || ai->rating > 100000 ||
		    ai->stats.wins > ai->stats.starts || ai->stats.starts > state->data.rounds || (ai->rival != LEAGUE_GUEST && !League_MemberValid(book, ai->rival))) { return false; }
		const unsigned char *bytes = (const unsigned char *)ai;
		for (size_t j = offsetof(LeagueOpponent, talent); j <= offsetof(LeagueOpponent, rivalry); j++)
		{
			if (bytes[j] > 100) { return false; }
		}
	}
	return LeagueHistory_Valid(book) && Season_Valid(book);
}

int League_CareerRating(const RacerBook *book, int member)
{
	if (!book->league || !League_MemberValid(book, member)) { return RACER_UNRANKED; }
	return member < 0 ? book->profiles[-member-1].stats.leagueRating : book->league->opponents[member].rating;
}

int League_Rating(const RacerBook *book, int member)
{
	const LeagueSeason *s=book->league ? book->league->season : NULL;
	if (!s) { return League_CareerRating(book,member); }
	if (!League_MemberValid(book,member) || !Season_Entered(s,member)) { return RACER_UNRANKED; }
	return Season_Rating(s,member);
}

const LeagueStats *League_Stats(const RacerBook *book, int member)
{
	if (!book->league || !League_MemberValid(book, member)) { return NULL; }
	return member < 0 ? &book->league->data.humans[-member-1] : &book->league->opponents[member].stats;
}


static LeagueDrive League_WithForm(const LeagueOpponent *ai, enum DifficultyLevel difficulty, uint32_t raceSeed, int morale)
{
	if ((unsigned)difficulty >= DIFFICULTY_COUNT) { difficulty = DIFFICULTY_ULTRA_HARD; }
	const VehAIProfileTier *tier = &s_vehAIProfileTiers[difficulty];
	uint32_t roll = ai->seed ^ raceSeed;
	LeagueDrive drive = {0};
	VehAIRaceProfile *profile = &drive.profile;
	profile->seed = ai->seed;
	profile->raceSeed = League_Next(&roll);
	profile->aggression = ai->aggression;
	profile->risk = ai->risk;
	profile->patience = ai->patience;
	profile->adaptability = ai->adaptability;

	// Form shifts this race only. Project each developed skill separately:
	// improving item aim must never improve steering in a no-item race.
	const int swing = 2 + (100 - ai->talent.consistency) / 15;
	const int form = (int)(League_Next(&roll) % (2 * swing + 1)) - swing + morale;
	_Static_assert(sizeof(VehAIRaceSkills) == LEAGUE_ATTRIBUTE_COUNT, "Career and race skills must agree");
	const unsigned char *source = (const unsigned char *)ai + offsetof(LeagueOpponent, talent);
	unsigned char *dest = (unsigned char *)&profile->skills;
	const VehAIProfileRange limits = VehAIProfile_Limits(tier);
	// The original 40..90 draw centres on 65 with +/-30 specialties.
	// Scale those to +/-10 around the Arcade means (90.5 on Ultra).
	const int centre2 = tier->overall.low + tier->overall.high + (difficulty == DIFFICULTY_ULTRA_HARD ? 5 : 0);
	int sum = 0;
	for (int i = 0; i < LEAGUE_ATTRIBUTE_COUNT; ++i)
	{
		const int value = (3 * centre2 + 2 * (source[i] + form - 65) + 3) / 6;
		dest[i] = League_Clamp(value, limits.low, limits.high);
		sum += dest[i];
	}
	// Descriptive only. Decisions consume the individual projected skills.
	const int mean = (sum + LEAGUE_ATTRIBUTE_COUNT / 2) / LEAGUE_ATTRIBUTE_COUNT;
	profile->overall = League_Clamp(mean, tier->overall.low, tier->overall.high);
	drive.abilities = VehAIProfile_Resolve(tier, profile, &drive.style);
	drive.style.revenge = ai->revenge;
	drive.style.flair = ai->flair;
	drive.style.rivalry = ai->rivalry;
	return drive;
}

LeagueDrive League_Driver(const LeagueOpponent *ai, enum DifficultyLevel difficulty, uint32_t raceSeed)
{
	return League_WithForm(ai,difficulty,raceSeed,0);
}

LeagueDrive League_RaceDriver(const LeagueState *state, int member, uint32_t raceSeed)
{
	const LeagueCareer *c = League_Career(state,member);
	LeagueDrive drive = League_WithForm(&state->opponents[member],state->data.baseline,raceSeed,c ? c->morale : 0);
	if (c && c->rivals[0].heat)
	{
		drive.style.rivalry = League_Clamp(drive.style.rivalry + c->rivals[0].heat / 4, 0, 100);
	}
	return drive;
}

static void League_Develop(LeagueOpponent *ai, const LeagueFinish *run, int rival)
{
	uint32_t random = ai->seed ^ (ai->stats.starts * 0x85ebca6bu);
	// Each classified round nudges one preference. Experience affects the
	// direction of the nudge without making every racer converge on a winner.
	unsigned char *traits[] = {&ai->aggression, &ai->risk, &ai->revenge, &ai->patience, &ai->adaptability, &ai->flair, &ai->rivalry};
	const int signals[] = {run->hits, run->shortcuts*2-run->attempts, run->spinTime, -run->hits,
	                       run->attempts-run->shortcuts, run->shortcuts, rival == ai->rival};
	int t = League_Next(&random) % LEAGUE_TRAIT_COUNT;
	int plus = signals[t] > 0 ? 68 : signals[t] < 0 ? 32 : 50;
	int change = (int)(League_Next(&random) % 100) < plus ? 1 : -1;
	if (*traits[t] <= 5) { change = 1; }
	if (*traits[t] >= 95) { change = -1; }
	*traits[t] += change;
	League_Practice(ai, run);
}

// Update both ladders from their own pre-race ratings. Only a scheduled
// race may update the season and each finisher develops just once.
static void League_Exchange(RacerBook *book, const LeagueFinish *order, int count, LeagueSeason *season, int *ratings)
{
	LeagueState *state = book->league;
	int rated = 0;
	double gains[RACE_FIELD_CONFIG_MAX_RACERS] = {0};
	for (int i = 0; i < count; ++i)
	{
		int id = order[i].member;
		if (id == LEAGUE_GUEST) { continue; }
		ratings[i] = season ? Season_Rating(season,id) : League_CareerRating(book,id);
		if (ratings[i] == RACER_UNRANKED) { ratings[i] = season ? SEASON_BASE : LEAGUE_INITIAL_RATING; }
		rated++;
	}
	// Simultaneous pairwise Elo. Each field shares one K budget per racer.
	for (int i = 0; i < count; ++i)
	{
		if (order[i].member == LEAGUE_GUEST) { continue; }
		for (int j = i+1; j < count; ++j)
		{
			if (order[j].member == LEAGUE_GUEST) { continue; }
			double point = 56.0 / (rated - 1) / (1.0 + pow(10.0, (ratings[i]-ratings[j])/400.0));
			gains[i] += point;
			gains[j] -= point;
		}
	}
	// Carry the fractional remainder so rounding cannot inflate the whole field.
	double balance = 0;
	for (int i = 0; i < count; ++i)
	{
		int member = order[i].member;
		if (member == LEAGUE_GUEST) { continue; }
		LeagueOpponent *ai = member >= 0 ? &state->opponents[member] : NULL;
		LeagueStats *stats = ai ? &ai->stats : &state->data.humans[-member-1];
		int32_t *rating = ai ? &ai->rating : &book->profiles[-member-1].stats.leagueRating;
		if (season) { rating=&season->ladder[member+RACER_MAX_PROFILES].rating; }
		balance += gains[i];
		int delta = (int)round(balance);
		balance -= delta;
		*rating = League_Clamp(ratings[i] + delta, 0, 100000);
		stats->change = *rating - ratings[i];
		if (season) { season->ladder[member+RACER_MAX_PROFILES].changes[season->info.completed]=stats->change; }
	}
}

static void League_ApplyField(RacerBook *book, const LeagueFinish *order, int count, bool simulated, LeagueSeason *season)
{
	LeagueState *state=book->league;
	int ratings[RACE_FIELD_CONFIG_MAX_RACERS]={0};
	League_Exchange(book,order,count,NULL,ratings);
	if (season) { League_Exchange(book,order,count,season,ratings); }
	for (int i=0;i<count;i++)
	{
		int member=order[i].member;
		if (member==LEAGUE_GUEST) { continue; }
		LeagueOpponent *ai=member>=0 ? &state->opponents[member] : NULL;
		LeagueStats *stats=ai ? &ai->stats : &state->data.humans[-member-1];
		stats->starts++;
		stats->wins += i == 0;
		if (ai)
		{
			int rival = LEAGUE_GUEST;
			for (int j = i-1; j >= 0 && rival == LEAGUE_GUEST; --j) { rival = order[j].member; }
			for (int j = i+1; j < count && rival == LEAGUE_GUEST; ++j) { rival = order[j].member; }
			League_Develop(ai, &order[i], rival);
		}
	}
	LeagueHistory_Field(book,order,count,ratings,simulated);
}

typedef struct
{
	LeagueFinish result;
	LeagueDrive drive;
	int pace, attacker, restart;
} LeagueRun;

static int League_Roll(uint32_t *rng, int range)
{
	return (int)(League_Next(rng) % (uint32_t)range);
}

static bool League_Chance(uint32_t *rng, int percent)
{
	return League_Roll(rng, 100) < percent;
}

// The stock course survey spans 20..44 heading load. On ordinary bends
// racers still carry most of their speed. Repeated tight turns demand
// steering and acceleration. These units exist only in the heat.
int League_EnginePace(const LeagueEntry *engine, int corners, int protectedTurns)
{
	const int technical = League_Clamp((corners - 25) * 100 / 15, 0, 100);
	// A common fire tier makes the class speed delta a smaller part
	// of total speed. Keep full steering and acceleration differences.
	const int covered = League_Clamp(protectedTurns, 0, 100);
	const int cruise = engine->speed * (200 - technical) * (200 - covered) / (7600 * 200);
	const int steering = engine->turning * technical * technical / 4000;
	const int exits = engine->acceleration * technical / 2400;
	// VehPhysGeneral_JumpAndFriction applies the class's steering loss
	// outside a drift, mask or active reserves. Estimate exposed turns
	// from actual boost opportunities without integrating kart physics.
	const int exposed = 100 - covered;
	const int loss = engine->turnLoss * League_Clamp(corners, 0, 40) * exposed / 1800000;
	return cruise + steering + exits - loss;
}

// Entry is a separate decision. Double and triple use one shared roll,
// so each adds its own probability to the expected length of a chain.
// Slow setups and late presses leave fewer usable openings per lap.
static int League_BoostRhythm(const LeagueDrive *drive)
{
	const VehAIRaceProfile *profile = &drive->profile;
	const int boosts = profile->entryChance * (100 + profile->doubleChance + profile->tripleChance);
	const int capacity = boosts / (300 + 2 * profile->chainRecovery);
	return capacity * (100 + drive->abilities.boostTiming) / 200;
}

// Relative performance points only. Every input comes from the prepared
// race profile, the actual engine or course geometry. Career ratings and
// the driver's unscaled training scores have no second effect here.
static void League_Lap(const LeagueRound *race, const LeagueEntry *engine,
                       LeagueRun *run, int count, uint32_t *rng, bool finalLap)
{
	const VehAIAbilities *ability = &run->drive.abilities;
	const VehAIStyle *style = &run->drive.style;
	const VehAIRaceProfile *profile = &run->drive.profile;
	const int turns = race->corners;
	const int cornering = (2 * profile->precision + profile->skills.talent.turning + style->line) / 4;
	const int boost = League_BoostRhythm(&run->drive);
	const int traffic = (ability->traffic + style->awareness) / 2;
	// The first few boosts cover otherwise slow sections. Once a driver
	// carries fire, another boost mostly extends the same reserve. In
	// traffic we measured about 25%, 48%, 60% and 68% of steering input
	// under protection at boost rhythms of 5, 18, 45 and 85 respectively.
	// Keep the full rhythm for judging a shortcut's run-up below.
	const int coverage = 75 * boost / (10 + boost);
	// With a clear track there are fewer contacts to break a long chain.
	// Interpolate from uninterrupted rhythm in a duel to actual boost
	// coverage in a full pack. Small fields still reward precise timing.
	const int room = RACE_FIELD_CONFIG_MAX_RACERS - count;
	const int sustained = coverage + (boost - coverage) * room / (RACE_FIELD_CONFIG_MAX_RACERS - 2);
	const int driving = (cornering * (17 + turns / 4) + sustained * (40 - turns / 3) + traffic * 15) / 100;
	run->pace += driving + League_EnginePace(engine, turns, coverage);

	// The race profile already includes morale and day-to-day form.
	// Remaining uncertainty is local to this lap and its pack.
	// Traffic and blocked lines are much less variable in a duel.
	const int spread = 31 + 2 * count + (100 - ability->consistency) / 8;
	run->pace += League_Roll(rng, spread * 2 + 1) - spread;
	const int pressure = finalLap ? (100 - style->composure) / 6 : 0;
	const int error = (100 - ability->consistency) / 3 + pressure + (style->risk + style->aggression - traffic) / 8;
	if (League_Chance(rng, error)) { run->pace -= 26 - style->recovery / 7 - run->restart; }
	if (League_Chance(rng, style->aggression / 2))
	{
		run->pace += League_Chance(rng, traffic + (style->adaptability - 50) / 5) ? 5 : -8;
	}
	for (int jump = 0; jump < race->ramps; ++jump)
	{
		if (League_Chance(rng, ability->jumps + (style->flair - 50) / 5)) { run->pace += 2; }
	}
	// A driver who wants a cut may still lack the run-up. Check the
	// approach before recording an attempt or teaching a failure.
	const int setup = (ability->boostTiming + 2 * ability->jumps + boost) / 5;
	const int attempt = style->shortcutIntent * setup / 100;
	const int clearance = 50 + (2 * ability->shortcuts + cornering + ability->jumps) / 8;
	for (int cut = 0; cut < race->shortcuts && attempt; ++cut)
	{
		if (!League_Chance(rng, attempt)) { continue; }
		run->result.attempts++;
		if (League_Chance(rng, clearance))
		{
			run->result.shortcuts++;
			run->pace += 10;
		}
		else { run->pace -= 20 - style->recovery / 10; }
	}
}

// A representative pickup contest. Weight only enabled families.
// Rank is the position in this heat before anyone fires, never career Elo.
static int League_Draw(const LeagueRound *race, int behind, uint32_t *rng)
{
	const int shot = (race->items & LEAGUE_SHOT) ? 20 + behind / 6 : 0;
	const int trap = (race->items & LEAGUE_TRAP) ? 42 - behind / 3 : 0;
	const int cover = (race->items & LEAGUE_COVER) ? 30 - behind / 6 : 0;
	const int boost = (race->items & LEAGUE_BOOST) && behind ? 15 + behind / 4 : 0;
	const int disrupt = (race->items & LEAGUE_DISRUPT) && behind >= 50 ? 2 : 0;
	const int total = shot + trap + cover + boost + disrupt;
	if (!total) { return 0; }
	int ticket = League_Roll(rng, total);
	if ((ticket -= shot) < 0) { return LEAGUE_SHOT; }
	if ((ticket -= trap) < 0) { return LEAGUE_TRAP; }
	if ((ticket -= cover) < 0) { return LEAGUE_COVER; }
	return ticket < boost ? LEAGUE_BOOST : LEAGUE_DISRUPT;
}

static void League_Contest(LeagueRun *runs, int count, const LeagueRound *race, unsigned gateItems, uint32_t *rng)
{
	if (count < 2) { return; }
	int use[RACE_FIELD_CONFIG_MAX_RACERS] = {0};
	int delta[RACE_FIELD_CONFIG_MAX_RACERS] = {0};
	for (int i = 0; i < count; i++)
	{
		const LeagueDrive *drive = &runs[i].drive;
		const VehAIStyle *style = &drive->style;
		const VehAIItemPolicy policy = VehAIItem_Policy(drive->abilities.items, 0);
		int ahead = 0;
		for (int j = 0; j < count; j++)
		{
			ahead += runs[j].pace > runs[i].pace || (runs[j].pace == runs[i].pace && j < i);
		}
		// Draw by rank, then model the opportunity to act. A defensive
		// specialist can get a shield up even with poor offensive aim.
		const int item = League_Draw(race, ahead * 100 / (count - 1), rng);
		const VehAIItemSkills skills = VehAIItem_Skills(drive->abilities, style);
		const int interval = item == LEAGUE_COVER ? VehAIItem_Reaction(skills) : policy.interval;
		// Attackers often get a second opening before the next box. A
		// counter has only one chance to react to its incoming threat.
		const int miss = 100 - policy.chance;
		const int chance = item == LEAGUE_COVER ? VehAIItem_CounterChance(skills) : 100 - miss * miss / 100;
		if (!League_Chance(rng, 98 + skills.awareness / 6 - interval / 3) || !League_Chance(rng, chance)) { continue; }
		// Only some rolls reach a gate with a usable item and a good line.
		// Spend this opportunity on the door instead of a rival. A gate
		// never counts as a jump attempt or a landing for development.
		if ((gateItems & item) && League_Chance(rng, (skills.awareness + drive->profile.precision) / 4))
		{
			delta[i] += 10;
			continue;
		}
		use[i] = item;
		if (item == LEAGUE_BOOST) { delta[i] += 5 + drive->abilities.boostTiming / 15; }
	}
	for (int i = 0; i < count; i++)
	{
		const int item = use[i];
		if (item != LEAGUE_SHOT && item != LEAGUE_TRAP && item != LEAGUE_DISRUPT) { continue; }
		LeagueRun *run = &runs[i];
		const VehAIStyle *style = &run->drive.style;
		int target = -1, best = INT_MAX;
		for (int j = 0; j < count; j++)
		{
			if (i == j) { continue; }
			const int lead = runs[j].pace - run->pace;
			if (item == LEAGUE_DISRUPT)
			{
				if (lead > 0 && (target < 0 || runs[j].pace > runs[target].pace)) { target = j; }
				continue;
			}
			int gap = abs(lead);
			if (gap > 40 || (item == LEAGUE_TRAP && lead > 0)) { continue; }
			if (item == LEAGUE_SHOT && lead < 0) { gap += 10; }
			if (style->rivalSlot == j+1) { gap -= style->rivalry / 4; }
			if (run->attacker == j) { gap -= style->revenge / 4; }
			if (gap < best) { target = j; best = gap; }
		}
		if (target < 0) { continue; }
		LeagueRun *victim = &runs[target];
		const VehAIStyle *defender = &victim->drive.style;
		const VehAIItemSkills shooter = VehAIItem_Skills(run->drive.abilities, style);
		const VehAIItemSkills guard = VehAIItem_Skills(victim->drive.abilities, defender);
		const int aim = item == LEAGUE_TRAP ? (shooter.aim + shooter.awareness) / 2 : shooter.aim;
		const int attack = 60 + aim / 3 + (style->patience + style->aggression - 100) / 12;
		const int evade = 2 * VehAIItem_Guard(guard) / 3;
		if (!League_Chance(rng, attack - evade)) { continue; }
		if (use[target] == LEAGUE_COVER)
		{
			use[target] = 0;
			continue;
		}
		run->result.hits++;
		victim->attacker = i;
		victim->result.received[i]++;
		victim->result.spinTime++;
		delta[target] -= 18 - defender->recovery / 10 - victim->restart;
	}
	for (int i = 0; i < count; i++) { runs[i].pace += delta[i]; }
}

// Run the whole heat against a read-only snapshot. Rating and training
// changes happen only after every driver has been classified.
static void League_RunHeat(const LeagueState *state, const LeagueRound *race, const LeagueEntry *grid,
                           int count, uint32_t *rng, LeagueFinish *order)
{
	LeagueRun runs[RACE_FIELD_CONFIG_MAX_RACERS] = {0};
	for (int i = 0; i < count; ++i)
	{
		const LeagueOpponent *ai = &state->opponents[grid[i].id];
		runs[i].result.member = grid[i].id;
		runs[i].result.slot = i;
		runs[i].attacker = -1;
		runs[i].restart = League_Clamp(grid[i].acceleration / 48, -2, 2);
		runs[i].drive = League_RaceDriver(state, grid[i].id, race->raceSeed);
		// Initial charge uses the same raw timing and composure as live revs.
		const VehAIRaceSkills *skills = &runs[i].drive.profile.skills;
		// Each shuffled four-kart row starts a little farther
		// back. Apply this once, irrespective of the number of laps.
		runs[i].pace = (skills->talent.boostTiming + skills->composure) / 10 - 6 * (i / 4);
		for (int j = 0; j < count; ++j)
		{
			if (grid[j].id == ai->rival) { runs[i].drive.style.rivalSlot = j + 1; }
		}
	}
	for (int lap = 0; lap < race->laps; lap++)
	{
		for (int i = 0; i < count; i++)
		{
			League_Lap(race, &grid[i], &runs[i], count, rng, lap + 1 == race->laps);
		}
		// About five presses over three laps in the full live fields.
		for (int box = 0; race->items && box < 2; ++box)
		{
			League_Contest(runs, count, race, box == 0 ? race->gateItems : 0, rng);
		}
	}
	// Stable ties retain the shuffled starting order.
	for (int i = 0; i < count; ++i)
	{
		LeagueRun run = runs[i];
		int j = i;
		while (j && runs[j-1].pace < run.pace) { runs[j] = runs[j-1]; --j; }
		runs[j] = run;
	}
	for (int i = 0; i < count; i++)
	{
		order[i] = runs[i].result;
		order[i].pace = runs[i].pace;
	}
}

static void League_SimulateHeat(RacerBook *book, const LeagueRound *race, const LeagueEntry *grid,
                                LeagueHeat heat, uint32_t *rng)
{
	LeagueState *state = book->league;
	LeagueFinish order[RACE_FIELD_CONFIG_MAX_RACERS];
	League_RunHeat(state, race, grid, heat.count, rng, order);
	for (int i = 0; i < heat.count; ++i)
	{
		state->otherOrder[heat.start+i] = (uint16_t)order[i].member;
	}
	League_ApplyField(book, order, heat.count, true, race->scheduled ? state->season : NULL);
}

// Establish one stable order before drawing heats. The loader and results
// have different input orders, including for drivers who joined mid-Cup.
static int League_PackSeason(const LeagueSeason *s, LeagueEntry *grid, int count)
{
	uint16_t order[SEASON_CAP+SEASON_FINALISTS+1] = {0};
	LeagueEntry tmp[LEAGUE_MAX_AI];
	uint16_t newcomers[LEAGUE_MAX_AI] = {0};
	int waiting = count;
	for (int i=count-1;i>=0;--i)
	{
		const SeasonRow *r = Season_Row(s,grid[i].id);
		if (r) { order[r->seed]=i+1; }
		else { newcomers[grid[i].id]=i+1; --waiting; }
	}
	int n=0, finalists=0;
	for (int i=1;i<=SEASON_CAP+SEASON_FINALISTS && n<waiting;i++)
	{
		if (!order[i]) { continue; }
		tmp[n++] = grid[order[i]-1];
		if (s->info.completed>=SEASON_CUT && i<=SEASON_FINALISTS) { ++finalists; }
	}
	for (int i=0;i<LEAGUE_MAX_AI && n<count;i++)
	{
		if (newcomers[i]) { tmp[n++]=grid[newcomers[i]-1]; }
	}
	memcpy(grid,tmp,count*sizeof(*grid));
	return finalists;
}

// Each occupied slot represents a slice of the seed list. Reservations use
// the nearest free slice so split-screen friends can enter together.
enum { DRAW_FREE = -2, DRAW_LOCAL = -1 };
typedef struct
{
	int slots[SEASON_FINALISTS], width, count;
	bool taken[LEAGUE_MAX_AI];
	uint16_t position[LEAGUE_MAX_AI]; // one-based in the eligible pool
} LeagueDraw;

static int League_Slice(const LeagueDraw *draw, int index)
{
	return ((index+1) * draw->width - 1) / draw->count;
}

static int League_Vacancy(const LeagueDraw *draw, int at, int range)
{
	for (int i=0;i<=range;i++)
	{
		if (at+i<draw->width && draw->slots[at+i]==DRAW_FREE) { return at+i; }
		if (at>=i && draw->slots[at-i]==DRAW_FREE) { return at-i; }
	}
	return -1;
}

static bool League_PairRival(const LeagueState *state, LeagueDraw *draw, int member, bool local)
{
	const LeagueCareer *career = League_Career(state,member);
	if (!career) { return false; }
	int best=-1;
	unsigned heat=0;
	for (int i=0;i<LEAGUE_RIVALS;i++)
	{
		const LeagueRival *r=&career->rivals[i];
		if (r->heat>heat && (unsigned)r->member<LEAGUE_MAX_AI && draw->position[r->member])
		{
			heat=r->heat;
			best=draw->position[r->member]-1;
		}
	}
	if (best<0) { return false; }
	if (draw->taken[best]) { return true; }
	const int slot=League_Vacancy(draw,League_Slice(draw,best),local ? draw->width : 1);
	if (slot<0) { return false; }
	draw->slots[slot]=best;
	draw->taken[best]=true;
	return true;
}

// Shared by the live loader and the off-screen simulation. Move the chosen
// AI into the prefix and keep everyone else sorted for the following heat.
// No race RNG, rating adjustments, or changes to the kart's driving stats.
static void League_Deal(const LeagueState *state, LeagueEntry *grid, int count,
                        const int *players, int humans, int wanted, int ordinal)
{
	if (count<=wanted || wanted<1) { return; }
	const LeagueSeason *s=state->season;
	LeagueDraw draw={.width=humans+wanted,.count=count};
	const bool rematch=Season_RivalRound(s);
	uint32_t rng=s->info.seed ^ (s->info.completed+1)*0x9e3779b9u ^ (ordinal+1)*0x85ebca6bu;
	for (int i=0;i<count;i++) { draw.position[grid[i].id]=i+1; }
	int slots[SEASON_FINALISTS];
	for (int i=0;i<draw.width;i++)
	{
		draw.slots[i]=DRAW_FREE;
		int j=League_Roll(&rng,i+1);
		if (i!=j) { slots[i]=slots[j]; }
		slots[j]=i;
	}
	for (int i=0;i<humans;i++)
	{
		const SeasonRow *row=Season_Row(s,players[i]);
		int at=draw.width/2;
		if (row)
		{
			int ahead=0;
			while (ahead<count)
			{
				const SeasonRow *ai=Season_Row(s,grid[ahead].id);
				if (!ai || ai->seed>row->seed) { break; }
				ahead++;
			}
			at=ahead*draw.width/(count+1);
		}
		const int slot=League_Vacancy(&draw,at,draw.width);
		if (slot>=0) { draw.slots[slot]=DRAW_LOCAL; }
	}
	if (rematch)
	{
		for (int i=0;i<humans;i++) { League_PairRival(state,&draw,players[i],true); }
	}
	// Keep the mixed seed bands and reserved rival slots. Within a band,
	// use a second random candidate to balance the AI opposition across
	// heats. Career rating only affects selection, never kart performance.
	int mean=0;
	for (int i=0;i<count;i++) { mean+=state->opponents[grid[i].id].rating; }
	mean/=count;
	int pairs=0;
	for (int i=0;i<draw.width;i++)
	{
		const int slot=slots[i];
		if (draw.slots[slot]!=DRAW_FREE) { continue; }
		const int first=slot*count/draw.width, end=(slot+1)*count/draw.width;
		int pick=first+League_Roll(&rng,end>first ? end-first : 1);
		if (end-first>1 && !draw.taken[pick])
		{
			int diff=0;
			for (int j=0;j<draw.width;j++)
			{
				int index=draw.slots[j];
				if (index>=0) { diff+=state->opponents[grid[index].id].rating-mean; }
			}
			int alt=first+League_Roll(&rng,end-first);
			if (diff && !draw.taken[alt] &&
			    abs(diff+state->opponents[grid[alt].id].rating-mean) <
			    abs(diff+state->opponents[grid[pick].id].rating-mean)) { pick=alt; }
		}
		// Small installations and adjacent rematches can leave a slice empty.
		while (draw.taken[pick]) { pick=(pick+1)%count; }
		draw.slots[slot]=pick;
		draw.taken[pick]=true;
		if (rematch && pairs<draw.width/4 && League_PairRival(state,&draw,grid[pick].id,false))
		{
			pairs++;
		}
	}
	LeagueEntry selected[SEASON_FINALISTS];
	int n=0, remaining=0;
	for (int i=0;i<count;i++)
	{
		if (draw.taken[i]) { selected[n++]=grid[i]; }
		else { grid[remaining++]=grid[i]; }
	}
	memmove(grid+n,grid,remaining*sizeof(*grid));
	memcpy(grid,selected,n*sizeof(*grid));
}

void League_QualifyingGrid(const LeagueState *state, LeagueEntry *grid, int count,
                           const int *players,int humans,int wanted)
{
	if (!state || !state->season || state->season->info.completed>=SEASON_CUT ||
	    count<=wanted || count>LEAGUE_MAX_AI || humans<0 || wanted<=0 ||
	    humans+wanted>SEASON_FINALISTS || (humans && !players)) { return; }
	League_PackSeason(state->season,grid,count);
	League_Deal(state,grid,count,players,humans,wanted,0);
}

static void League_Shuffle(LeagueEntry *grid,int count,uint32_t *random)
{
	for (int i=count-1;i>0;i--)
	{
		int j=League_Roll(random,i+1);
		LeagueEntry swap=grid[i];
		grid[i]=grid[j];
		grid[j]=swap;
	}
}

bool League_Score(RacerBook *book, const LeagueFinish *order, int count, const LeagueRound *round)
{
	LeagueState *state = book->league;
	if (!state || state->data.rounds == UINT32_MAX || !order || count < 2 || count > RACE_FIELD_CONFIG_MAX_RACERS) { return false; }
	// Validate and partition the entire field before changing a single record.
	enum { ABSENT, LIVE, ENTERED };
	unsigned char assigned[LEAGUE_MAX_AI] = {0};
	LeagueEntry grid[LEAGUE_MAX_AI];
	LeagueSeason *season = round && round->scheduled ? state->season : NULL;
	int rated = 0, other = 0;
	for (int i = 0; i < count; ++i)
	{
		const int id = order[i].member;
		if (!Season_Entered(season,id) || (unsigned)order[i].slot >= (unsigned)count || order[i].clock < 0) { return false; }
		if (id == LEAGUE_GUEST) { continue; }
		if (!League_MemberValid(book, id)) { return false; }
		for (int j = 0; j < i; j++) { if (order[j].member == id) { return false; } }
		if (id >= 0) { assigned[id] = LIVE; }
		++rated;
	}
	if (rated < 2) { return false; }
	if (round)
	{
		if ((unsigned)round->count > state->data.count || (round->count && !round->entries) ||
		    round->laps < 1 || round->laps > 255 || (unsigned)round->corners > 100 ||
		    (unsigned)round->ramps > LEAGUE_RAMP_LIMIT || (unsigned)round->shortcuts > LEAGUE_SHORTCUT_LIMIT) { return false; }
		for (int i = 0; i < round->count; ++i)
		{
			const LeagueEntry entry = round->entries[i];
			if (entry.id >= state->data.count || assigned[entry.id] == ENTERED) { return false; }
			if (assigned[entry.id] == ABSENT && !Season_Reserved(season,entry.id)) { grid[other++] = entry; }
			assigned[entry.id] = ENTERED;
		}
	}
	int title = 0;
	if (round && round->scheduled)
	{
		if (!season || season->info.completed >= SEASON_ROUNDS || !round->trackKey ||
		    strcmp(round->trackKey,season->info.schedule[season->info.completed].key)) { return false; }
		title = League_PackSeason(season,grid,other);
		if (season->info.completed >= SEASON_CUT)
		{
			bool racingFinal = Season_Finalist(season,order[0].member);
			for (int i=1;i<count;i++)
			{
				if (Season_Finalist(season,order[i].member)!=racingFinal) { return false; }
			}
			if (racingFinal && title) { return false; }
			// A single available opponent cannot score a win by default.
			if (title==1) { memmove(grid,grid+1,(--other)*sizeof(*grid)); title=0; }
			if (other-title==1) { --other; }
		}
	}
	if (season && season->info.completed==SEASON_ROUNDS-1 && !Season_ReserveTitle(state)) { return false; }
	if (!LeagueHistory_Prepare(state,round)) { return false; }
	if (state->season) { state->season->info.otherFinal=title; }
	state->data.lastCount = count;
	for (int i = 0; i < count; ++i) { state->data.lastOrder[i] = order[i].member; }
	League_ApplyField(book, order, count, false, season);
	state->otherCount = other >= 2 ? other : 0;
	if (state->otherCount)
	{
		uint32_t random = state->data.seed ^ round->raceSeed ^ 0x593e70adu;
		if (!season) { League_Shuffle(grid,other,&random); }
		const int heats = League_HeatCount(state);
		for (int i = 0; i < heats; ++i)
		{
			const LeagueHeat heat = League_HeatAt(state, i);
			if (season && season->info.completed<SEASON_CUT)
			{
				League_Deal(state,grid+heat.start,other-heat.start,NULL,0,heat.count,i+1);
			}
			if (season) { League_Shuffle(grid+heat.start,heat.count,&random); }
			League_SimulateHeat(book, round, grid + heat.start, heat, &random);
		}
	}
	LeagueHistory_Publish(state);
	state->data.rounds++;
	if (season) { Season_CompleteRound(book); }
	return true;
}
