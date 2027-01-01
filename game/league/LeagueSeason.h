#ifndef CTR_LEAGUE_SEASON_H
#define CTR_LEAGUE_SEASON_H

// The optional lineup follows the header and used rows on disk.
enum
{
	SEASON_BASE = 1500,
	SEASON_UNKNOWN_CHANGE = -128,
	SEASON_LOCALS = 4,
	SEASON_CUPS = 5,
	SEASON_LEGS = 4,
	SEASON_ROUNDS = SEASON_LEGS * SEASON_CUPS,
	SEASON_CUT = SEASON_ROUNDS - SEASON_LEGS,
	SEASON_FINALISTS = 16,
	SEASON_DIVISIONS = 6,
	SEASON_CAP = LEAGUE_MAX_AI + RACER_MAX_PROFILES
};

typedef struct
{
	char key[264], title[64];
} LeagueCircuit;

typedef struct
{
	uint32_t number, seed, completed, rows;
	uint32_t lastRound, otherFinal;
	int32_t champion, previousChampion;
	LeagueCircuit schedule[SEASON_ROUNDS];
	int32_t winners[SEASON_ROUNDS];
} SeasonHeader;

typedef struct
{
	// Only title contenders score. The old five Cup totals are read during migration.
	uint16_t seed, points, legacyCup[SEASON_CUPS], wins;
	uint8_t places[SEASON_ROUNDS];
	uint32_t titles;
} SeasonRow;

// Use persistent opponent indices, never transient library indices. The
// family holds the AI seat, while the key remembers the exact chosen skin.
typedef struct
{
	int32_t member, family;
	char key[264];
} SeasonSeat;

typedef struct
{
	uint32_t locked, count;
	SeasonSeat seats[SEASON_LOCALS];
} SeasonLineup;

// One immutable Finals result. Keep the selected skin and the display name
// separately from the career ID, since local profiles can change both.
enum { SEASON_MEDALS=3 };
typedef struct
{
	SeasonSeat seat;
	char name[64];
	uint32_t paint;
	uint16_t seed;
	uint8_t points, wins;
} SeasonMedal;

typedef struct
{
	uint32_t number, titles, count;
	SeasonMedal podium[SEASON_MEDALS];
	uint8_t places[SEASON_ROUNDS];
	char tracks[SEASON_ROUNDS][64];
} SeasonHonour;

typedef struct
{
	SeasonHonour *entries;
	uint32_t count;
} SeasonHall;

// Parallel to the legacy rows so v5-v8 results retain their disk layout.
typedef struct
{
	int32_t rating;
	int8_t changes[SEASON_ROUNDS];
} SeasonRating;

typedef struct LeagueSeason
{
	SeasonHeader info;
	SeasonRow rows[SEASON_CAP];
	SeasonRating ladder[SEASON_CAP];
	SeasonLineup lineup;
	// Persist the opening order for the most recent awards. The seed does
	// not change within a qualifying stage, even when the standings move.
	uint16_t openingSeed[SEASON_CAP];
	uint32_t awardRound;
} LeagueSeason;

typedef struct
{
	int id, score, wins, tie, seed;
} SeasonStanding;

struct LeagueState;
LeagueSeason *Season_Create(const RacerBook *book, LeagueCircuit *pool, int count, const int *members, int total);
bool Season_Reserved(const LeagueSeason *s, int id);
bool Season_Entered(const LeagueSeason *s, int id);
const SeasonRow *Season_Row(const LeagueSeason *s, int id);
int Season_Division(const SeasonRow *r);
int Season_DivisionOfSeed(int seed);
int Season_CupSeed(const LeagueSeason *s,int id);
bool Season_AtAwards(const LeagueSeason *s);
const char *Season_DivisionName(int division);
const char *Season_CupName(int index);
bool Season_Finalist(const LeagueSeason *s, int id);
int Season_Standings(const LeagueSeason *s, int stage, int division, SeasonStanding *rows);
int Season_Points(int place);
int Season_Rating(const LeagueSeason *s, int id);
void Season_Seed(const RacerBook *book, LeagueSeason *s);
bool Season_UpgradeRatings(RacerBook *book);
bool Season_Valid(const RacerBook *book);
bool Season_ReserveTitle(struct LeagueState *state);
bool Season_ImportTitles(RacerBook *book);
void Season_CompleteRound(RacerBook *book);
int Season_Group(const LeagueSeason *s, int id);
static inline bool Season_RivalEvent(unsigned event)
{
	return event<SEASON_CUT && (event%SEASON_LEGS)%2==1;
}
static inline bool Season_RivalRound(const LeagueSeason *s)
{
	return s && Season_RivalEvent(s->info.completed);
}
#endif
