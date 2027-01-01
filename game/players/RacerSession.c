#include <common.h>
#include "RacerProfiles.h"
#include <game/league/LeagueSession.h>
#include <character_reference.h>
#include <level_info.h>
#include <platform/custom-tracks/native_track_registry.h>
#include <platform/native_input.h>
#include <platform/native_log.h>
#include <platform/native_racer_profiles.h>
#include <spectator_race.h>
#include <text/content_text.h>
#include <stdio.h>

// main.c has already entered the asset base. Keep this separate from the
// Vanilla/Expanded preset, Adventure slots and the shared retail high scores.
static const char *s_racerPath;
static RacerBook s_book;
static int s_selected[PLATFORM_INPUT_PAD_COUNT];
static uint32_t s_revision;
static bool s_enabled, s_unavailable, s_dirty, s_missingResult;

void RacerSession_Start(const char *path)
{
	s_racerPath = path;
	s_enabled = path != NULL;
	s_unavailable = s_enabled && !NativeRacers_Load(s_racerPath, &s_book, &s_revision);
	for (int i = 0; i < PLATFORM_INPUT_PAD_COUNT; ++i) { s_selected[i] = RACER_GUEST; }
	if (s_unavailable) { Platform_LogWarn("[Players] Cannot read %s. Keeping original and using Guest.\n", s_racerPath); }
}

static bool RacerSession_Flush(void)
{
	if (s_unavailable || !s_enabled || !NativeRacers_Save(s_racerPath, &s_book, &s_revision))
	{
		Platform_LogWarn("[Players] Could not update %s. Check permissions or another running game.\n", s_racerPath);
		return false;
	}
	s_dirty = false;
	return true;
}

RacerBook *RacerSession_LeagueBook(void)
{
	return s_enabled && !s_unavailable ? &s_book : NULL;
}

bool RacerSession_SaveLeague(bool retry)
{
	// A failed roster extension is rolled back. A completed Cup stays
	// in memory for a later retry alongside any unflushed race results.
	if (retry) { s_dirty = true; }
	return RacerSession_Flush();
}

void RacerSession_End(void)
{
	if (s_dirty) { RacerSession_Flush(); }
	RacerProfiles_Free(&s_book);
	s_enabled = s_dirty = s_unavailable = s_missingResult = false;
	s_revision = 0;
	s_racerPath = NULL;
}

bool RacerSession_Enabled(void) { return s_enabled; }
bool RacerSession_Unavailable(void) { return s_unavailable; }
bool RacerSession_Unsaved(void) { return s_dirty || s_missingResult; }
int RacerSession_Count(void) { return (int)s_book.count; }

const RacerProfile *RacerSession_Get(int index)
{
	return index >= 0 && index < (int)s_book.count ? &s_book.profiles[index] : NULL;
}

int RacerSession_Player(int seat)
{
	return s_enabled && seat >= 0 && seat < PLATFORM_INPUT_PAD_COUNT ? s_selected[seat] : RACER_GUEST;
}

bool RacerSession_Assign(int seat, int index)
{
	if (!s_enabled || seat < 0 || seat >= PLATFORM_INPUT_PAD_COUNT ||
	    (index != RACER_GUEST && !RacerSession_Get(index))) { return false; }
	for (int i = 0; i < seat; i++)
	{
		if (index != RACER_GUEST && s_selected[i] == index) { return false; }
	}
	s_selected[seat] = index;
	// Selections are confirmed in seat order. Re-entering setup must never
	// leave an old guest's successor attached to an unconfirmed seat.
	for (int i = seat + 1; i < PLATFORM_INPUT_PAD_COUNT; i++) { s_selected[i] = RACER_GUEST; }
	return true;
}

enum RacerEdit RacerSession_Name(int index, const char *name)
{
	if (!s_enabled || s_unavailable || index < 0 || index >= RACER_MAX_PROFILES) { return RACER_EDIT_FAILED; }
	uint32_t count = s_book.count;
	RacerStats previous = s_book.profiles[index].stats;
	enum RacerEdit status = RacerProfiles_Name(&s_book, index, name);
	if (status != RACER_EDIT_OK) { return status; }
	if (RacerSession_Flush()) { return RACER_EDIT_OK; }
	s_book.profiles[index].stats = previous;
	s_book.count = count;
	return RACER_EDIT_FAILED;
}

static bool RacerSession_Result(struct GameTracker *game, int seat, const struct LevelInfo *level, RacerResult *event)
{
	const struct Driver *driver = game->drivers[seat];
	if (!driver || driver->drivingAI.enabled) { return false; }
	const struct CharacterReference ref = Character_FromDriver(seat);
	const struct NativeCharacterMetadata *custom = ref.identity ? NativeCharacterLibrary_Find(ref.identity) : NULL;
	if (!ref.identity && (ref.baseID < 0 || ref.baseID >= GAME_CHARACTER_COUNT)) { return false; }
	char driverKey[24], trackKey[24], driverName[64], trackName[64];
	snprintf(driverKey, sizeof(driverKey), "#%d", ref.baseID);
	snprintf(trackKey, sizeof(trackKey), "#%d", game->levelID);
	const char *name = custom ? custom->name : ref.identity ? ref.identity : GAME_CHARACTER_METADATA[ref.baseID].name_LNG_long >= 0 ?
	                   sdata->lngStrings[GAME_CHARACTER_METADATA[ref.baseID].name_LNG_long] : driverKey;
	ContentText_Copy(driverName, sizeof(driverName), name);
	const char *title = LevelInfo_Title(level, sdata->lngStrings);
	ContentText_Copy(trackName, sizeof(trackName), title ? title : trackKey);
	event->characterKey = ref.identity ? ref.identity : driverKey;
	event->characterTitle = driverName;
	event->trackKey = level->custom ? level->custom->identity : trackKey;
	event->trackTitle = trackName;
	event->place = driver->driverRank + 1;
	event->complete = driver->lapIndex >= game->numLaps;
	event->laps = event->battle ? 0 : driver->lapIndex;
	event->clock = driver->timeElapsedInRace > 0 ? driver->timeElapsedInRace : 0;
	event->drift = driver->timeSpentDrifting;
	event->attacks = driver->numTimesAttacking;
	event->boxes = driver->numTimesHitWeaponBox;
	return RacerProfiles_AddResult(&s_book.profiles[s_selected[seat]], event);
}

#include <game/twin-turbo/TwinTurbo.h>
void RacerSession_Record(struct GameTracker *game)
{
    if (g_twin.racing) { return; }
	const bool leagueScored = game->leagueRace && LeagueSession_Finish(game);
	if (leagueScored)
	{
		s_dirty = true;
		if (SpectatorRace_Active(game)) { RacerSession_Flush(); return; }
	}
	if (!s_enabled || s_unavailable || game->boolDemoMode || SpectatorRace_Active(game) ||
	    game->gameMode1 & (MAIN_MENU | ADVENTURE_ARENA | GAME_CUTSCENE | CRYSTAL_CHALLENGE)) { return; }
	const struct LevelInfo level = LevelInfo_Lookup(game->levelID);
	if (level.kind == LEVEL_INFO_UNKNOWN) { return; }
	const bool battle = (game->gameMode1 & BATTLE_MODE) != 0;
	const bool timed = (game->gameMode1 & (TIME_TRIAL | RELIC_RACE)) != 0;
	const bool trial = (game->gameMode1 & (TIME_TRIAL | RELIC_RACE)) == TIME_TRIAL;
	const bool ranked = !battle && !timed && game->drivers[1] != NULL;
	// An official League classification must commit with the profile even
	// when the final player was classified without a personal finish time.
	bool finished = battle || leagueScored;
	for (int i = 0; i < game->numPlyrCurrGame && i < PLATFORM_INPUT_PAD_COUNT; i++)
	{
		if (game->drivers[i] && !game->drivers[i]->drivingAI.enabled && game->numLaps > 0 &&
		    game->drivers[i]->lapIndex >= game->numLaps) { finished = true; }
	}
	// In VS the last player is classified when the others finish. A quit,
	// practice restart or debug skip with no finish should not count.
	if (!finished) { return; }
	for (int i = 0; i < game->numPlyrCurrGame && i < PLATFORM_INPUT_PAD_COUNT; ++i)
	{
		if (!RacerSession_Get(s_selected[i]) || !game->drivers[i] || game->drivers[i]->drivingAI.enabled) { continue; }
		RacerResult event = {.battle = battle, .trial = trial, .competitive = ranked};
		if (RacerSession_Result(game, i, &level, &event)) { s_dirty = true; }
		else { s_missingResult = true; }
	}
	if (s_dirty) { RacerSession_Flush(); }
}
