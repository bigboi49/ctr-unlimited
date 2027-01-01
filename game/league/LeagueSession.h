#ifndef CTR_LEAGUE_SESSION_H
#define CTR_LEAGUE_SESSION_H
#include "League.h"
#include <character_reference.h>

struct LOAD_Roster;
struct NativeCharacterMetadata;
struct GameTracker;

// The profile owner commits the table and player results as one revision.
RacerBook *RacerSession_LeagueBook(void);
bool RacerSession_SaveLeague(bool retry);
bool LeagueSession_Open(uint32_t seed);
bool LeagueSession_Capture(SeasonLineup *lineup, int count);
bool LeagueSession_SeatDrivers(unsigned mask);

typedef struct
{
	int left, right; // Indices in preview order or classified finish order.
	uint32_t heat, previousHeat, hitsThisRace, closeThisRace;
	uint32_t ahead, behind, close, hits, priority;
} LeaguePreviewDuel;

// Owned snapshots survive icon and character library refreshes.
typedef struct
{
	int count, humans;
	SeasonSeat seats[SEASON_FINALISTS];
	int duelCount;
	LeaguePreviewDuel duels[SEASON_FINALISTS*LEAGUE_RIVALS];
} LeaguePreview;

typedef struct
{
	int pad, previous, rank, rating, delta, points, earned, clock;
} LeagueResultRow;

typedef struct
{
	LeaguePreview field;
	LeagueResultRow rows[SEASON_FINALISTS];
} LeagueResultHeat;

bool LeagueSession_HasResults(const LeagueState *state);
bool LeagueSession_Results(const RacerBook *book, int heat, LeagueResultHeat *out);
bool LeagueSession_Preview(unsigned mask, LeaguePreview *field);
int LeagueSession_LoadBots(int humans, int limit);
struct CharacterReference LeagueSession_Character(const SeasonSeat *seat);
int LeagueSession_Baseline(void);
bool LeagueSession_SaveBaseline(enum DifficultyLevel difficulty);
uint32_t LeagueSession_DrawSeed(void);
int LeagueSession_Total(void);
int LeagueSession_Member(int row);
const char *LeagueSession_Name(int member);
uint32_t LeagueSession_Paint(int base, const struct NativeCharacterMetadata *custom);
uint32_t LeagueSession_Color(int member);
const char *LeagueSession_EngineName(int member);
bool LeagueSession_IsFinal(int humans);
bool LeagueSession_MixedField(int humans);
void LeagueSession_Match(struct LOAD_Roster *available, int humans, int wanted);
void LeagueSession_Grid(struct GameTracker *game);
bool LeagueSession_Finish(struct GameTracker *game);
void LeagueSession_Hit(unsigned attacker, unsigned victim);
void LeagueSession_Cup(struct GameTracker *game, int winner, const char *title);

#endif
