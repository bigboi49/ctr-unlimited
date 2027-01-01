#ifndef CTR_RACER_PROFILES_H
#define CTR_RACER_PROFILES_H

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

enum
{
	RACER_GUEST = -1,
	RACER_UNRANKED = -1,
	RACER_MAX_PROFILES = 16,
	RACER_NAME_LIMIT = 12,
	RACER_HISTORY_LIMIT = 4096,
};

typedef struct
{
	char key[264]; // Scoped retail ID or full custom package identity
	char title[64];
	uint32_t plays, wins, bestTrial;
} RacerUsage;

typedef struct
{
	RacerUsage *rows;
	uint32_t count;
} RacerHistory;

typedef struct
{
	char name[16];
	int32_t leagueRating;
	uint32_t events, races, wins, podiums, currentStreak, bestStreak;
	uint32_t laps, trials, battles, attacks, boxes, seconds, driftSeconds;
} RacerStats;

typedef struct
{
	RacerStats stats;
	RacerHistory characters, tracks;
} RacerProfile;

typedef struct
{
	RacerProfile profiles[RACER_MAX_PROFILES];
	struct LeagueState *league;
	uint32_t count;
} RacerBook;

typedef struct
{
	const char *trackKey, *trackTitle, *characterKey, *characterTitle;
	bool trial, battle, competitive, complete;
	int place, laps, clock, drift, attacks, boxes;
} RacerResult;

enum RacerEdit { RACER_EDIT_OK, RACER_EDIT_INVALID, RACER_EDIT_TAKEN, RACER_EDIT_FULL, RACER_EDIT_FAILED };

bool RacerProfiles_ValidName(const char *name);
enum RacerEdit RacerProfiles_Name(RacerBook *book, int index, const char *name);
bool RacerProfiles_AddResult(RacerProfile *profile, const RacerResult *event);
void RacerProfiles_Free(RacerBook *book);

// Session selections are never persisted. An unassigned seat is always Guest.
// The save path is borrowed for this session. NULL disables recording and prompts.
void RacerSession_Start(const char *path);
void RacerSession_End(void);
bool RacerSession_Enabled(void);
bool RacerSession_Unavailable(void);
bool RacerSession_Unsaved(void);
int RacerSession_Count(void);
const RacerProfile *RacerSession_Get(int index);
int RacerSession_Player(int seat);
bool RacerSession_Assign(int seat, int index);
enum RacerEdit RacerSession_Name(int index, const char *name);
struct RectMenu;
bool MM_Racers_AdventureLoad(struct RectMenu *next, int count);
struct GameTracker;
void RacerSession_Record(struct GameTracker *game);
#endif
