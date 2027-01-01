#ifndef CTR_LEAGUE_HISTORY_H
#define CTR_LEAGUE_HISTORY_H
#include <stdint.h>

// Fixed-width records only inside the versioned archive. A track number
// is a one-based index in this save's catalogue, never the library slot.
enum { LEAGUE_TREND = 24, LEAGUE_RIVALS = 4, LEAGUE_NEWS = 24, LEAGUE_TRACK_MIN = 3 };
enum LeagueHeadline
{
	NEWS_WIN = 1, NEWS_STREAK, NEWS_UPSET, NEWS_DUEL, NEWS_CLIMB, NEWS_SLUMP,
	NEWS_RECORD, NEWS_CHAMPION, NEWS_PHOTO, NEWS_COUNT
};

typedef struct
{
	uint32_t round, rating;
	uint16_t course;
	uint8_t place, field;
} LeaguePoint;

typedef struct
{
	int32_t member;
	uint32_t heat, ahead, behind, close, hits;
} LeagueRival;

typedef struct
{
	uint32_t peak, podiums, streak, bestStreak, titles, upset, samples;
	int32_t upsetAgainst, morale;
	LeagueRival rivals[LEAGUE_RIVALS];
	LeaguePoint trend[LEAGUE_TREND]; // newest first
	char lastCup[64];
} LeagueCareer;

typedef struct
{
	uint64_t scoreSum;
	uint32_t starts, wins, bestTime, reserved;
} LeagueTrackRecord;

// Average share of the field beaten in basis points, without compounding rounding.
static inline uint32_t League_FinishScore(const LeagueTrackRecord *r)
{
	return r->starts ? (uint32_t)((r->scoreSum + r->starts/2) / r->starts) : 0;
}

typedef struct
{
	char key[264], title[64];
	uint32_t laps, rows;
} LeagueTrackID;

typedef struct
{
	LeagueTrackID data;
	LeagueTrackRecord *records;
} LeagueTrack;

typedef struct
{
	uint32_t round, kind, course, simulated;
	int32_t member, other, value;
	char cup[64];
} LeagueStory;

typedef struct
{
	uint32_t racers, courses, stories;
	LeagueStory news[LEAGUE_NEWS]; // newest first
} LeagueJournal;

typedef struct
{
	LeagueJournal log;
	LeagueCareer *careers;
	LeagueTrack *tracks;
} LeagueArchive;
#endif
