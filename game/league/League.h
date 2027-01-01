#ifndef CTR_LEAGUE_H
#define CTR_LEAGUE_H
#include <game/players/RacerProfiles.h>
#include <race_field_limits.h>
#include <difficulty.h>
#include <vehicle_ai_types.h>
#include "LeagueHistory.h"

// AI slots are append-only. A negative ID is a local profile, never its pad.
enum
{
	LEAGUE_GUEST = -32768,
	LEAGUE_MAX_AI = 4096,
	LEAGUE_INITIAL_RATING = 1350,
	LEAGUE_ATTRIBUTE_COUNT = 13,
	LEAGUE_TRAIT_COUNT = 7,
	LEAGUE_RAMP_LIMIT = 8,
	LEAGUE_SHORTCUT_LIMIT = 4,
};

#include "LeagueSeason.h"

typedef struct
{
	uint32_t starts, wins;
	int32_t change;
} LeagueStats;

typedef struct
{
	char key[264];
	uint32_t seed;
	int32_t rating;
	LeagueStats stats;
	int32_t rival;
	VehAIAbilities talent;
	unsigned char line, awareness, defence, recovery, composure;
	unsigned char aggression, risk, revenge, patience, adaptability, flair, rivalry;
} LeagueOpponent;

typedef struct
{
	uint32_t seed, rounds, count, baseline, lastCount;
	LeagueStats humans[RACER_MAX_PROFILES];
	int32_t lastOrder[RACE_FIELD_CONFIG_MAX_RACERS];
} LeagueHeader;

typedef struct LeagueState
{
	LeagueHeader data;
	LeagueOpponent *opponents;
	// Latest off-screen heats in finishing order. Boundaries follow lastCount.
	uint32_t otherCount;
	uint16_t otherOrder[LEAGUE_MAX_AI];
	LeagueArchive archive;
	LeagueSeason *season;
	SeasonHall hall;
	// Transient classification state. Never serialized.
	int course;
	LeagueStory featured;
	struct LeagueResults *results;
} LeagueState;

typedef struct
{
	int member;
	int hits, spinTime, shortcuts, attempts;
	int clock, pace, slot;
	uint8_t received[RACE_FIELD_CONFIG_MAX_RACERS];
} LeagueFinish;

typedef struct
{
	VehAIAbilities abilities;
	VehAIStyle style;
	VehAIRaceProfile profile; // Transient, never written to the profile book.
} LeagueDrive;

// Prepared by the live session. No game objects survive the results boundary.
typedef struct
{
	uint16_t id;
	// Native class deltas relative to Balanced, sampled at League open.
	int16_t speed, turning, acceleration, turnLoss;
} LeagueEntry;

enum
{
	LEAGUE_SHOT = 1, LEAGUE_TRAP = 2, LEAGUE_COVER = 4, LEAGUE_BOOST = 8, LEAGUE_DISRUPT = 16,
	LEAGUE_ALL_ITEMS = LEAGUE_SHOT | LEAGUE_TRAP | LEAGUE_COVER | LEAGUE_BOOST | LEAGUE_DISRUPT
};

int League_EnginePace(const LeagueEntry *engine, int corners, int protectedTurns);

typedef struct
{
	const LeagueEntry *entries;
	int count;
	uint32_t raceSeed;
	int laps, corners, ramps, shortcuts; // Airborne shortcuts only, as counted by the live controller.
	unsigned items, gateItems; // Enabled families and the subset usable at an item gate.
	const char *trackKey, *trackTitle;
	bool scheduled;
} LeagueRound;

typedef struct { int start, count; } LeagueHeat;

// Scheduled qualifying only. Move the chosen opponents to the front.
void League_QualifyingGrid(const LeagueState *state, LeagueEntry *grid, int count,
                           const int *players, int humans, int wanted);
int League_HeatCount(const LeagueState *state);
LeagueHeat League_HeatAt(const LeagueState *state, int index);
static inline int League_Human(int index) { return index < 0 ? LEAGUE_GUEST : -index - 1; }
int League_Find(const LeagueState *state, const char *key);
// Relative strengths for scouting, without disclosing numerical ratings.
typedef struct { int best, weakest; bool rounded; } LeagueSpecialties;
LeagueSpecialties League_Scout(const LeagueOpponent *ai);
int League_Register(LeagueState *state, const char *key);
bool League_Valid(const RacerBook *book);
int League_CareerRating(const RacerBook *book, int member);
int League_Rating(const RacerBook *book, int member);
const LeagueStats *League_Stats(const RacerBook *book, int member);
bool League_Score(RacerBook *book, const LeagueFinish *order, int count, const LeagueRound *round);
LeagueDrive League_Driver(const LeagueOpponent *ai, enum DifficultyLevel difficulty, uint32_t raceSeed);

// Storage is prepared after classification validation, before any rating changes.
const LeagueCareer *League_Career(const LeagueState *state, int member);
const LeagueTrackRecord *League_TrackRecord(const LeagueTrack *track, int member);
const LeagueTrack *League_BestCourse(const LeagueState *state, int member);
bool LeagueHistory_Valid(const RacerBook *book);
bool LeagueHistory_Prepare(LeagueState *state, const LeagueRound *round);
void LeagueHistory_Field(RacerBook *book, const LeagueFinish *order, int count, const int *ratings, bool simulated);
void LeagueHistory_Publish(LeagueState *state);
bool League_Champion(RacerBook *book, int member, const char *title);
void LeagueHistory_SeasonTitle(RacerBook *book,int member,unsigned number);
LeagueDrive League_RaceDriver(const LeagueState *state, int member, uint32_t raceSeed);
#endif
