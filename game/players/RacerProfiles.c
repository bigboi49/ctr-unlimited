#include "RacerProfiles.h"
#include <game/league/League.h>
#include <stdlib.h>
#include <string.h>

bool RacerProfiles_ValidName(const char *name)
{
	if (!name || !name[0] || name[0] == ' ' || strlen(name) > RACER_NAME_LIMIT || name[strlen(name)-1] == ' ' ||
	    strcmp(name, "GUEST") == 0)
	{
		return false;
	}
	return strspn(name, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 -_") == strlen(name);
}

enum RacerEdit RacerProfiles_Name(RacerBook *book, int index, const char *name)
{
	if (!RacerProfiles_ValidName(name) || index < 0 || index > (int)book->count) { return RACER_EDIT_INVALID; }
	if (index >= RACER_MAX_PROFILES) { return RACER_EDIT_FULL; }
	for (int i = 0; i < (int)book->count; i++)
	{
		if (i != index && !strcmp(book->profiles[i].stats.name, name)) { return RACER_EDIT_TAKEN; }
	}
	RacerStats *stats = &book->profiles[index].stats;
	if (index == (int)book->count)
	{
		book->count++;
		stats->leagueRating = RACER_UNRANKED;
	}
	memset(stats->name, 0, sizeof(stats->name));
	memcpy(stats->name, name, strlen(name));
	return RACER_EDIT_OK;
}

static int RacerUsage_Prepare(RacerHistory *list, const char *key)
{
	if (!key || !*key || strlen(key) >= sizeof(list->rows->key)) { return -1; }
	for (uint32_t i = 0; i < list->count; ++i)
	{
		if (strcmp(list->rows[i].key, key) == 0) { return (int)i; }
	}
	if (list->count >= RACER_HISTORY_LIMIT) { return -1; }
	RacerUsage *rows = realloc(list->rows, (list->count + 1) * sizeof(*rows));
	if (!rows) { return -1; }
	list->rows = rows;
	return (int)list->count;
}

static void RacerUsage_Advance(RacerHistory *list, int index, const char *key, const char *title, bool win, int trial)
{
	RacerUsage *entry = &list->rows[index];
	if (index == (int)list->count)
	{
		list->count++;
		*entry = (RacerUsage){0};
		memcpy(entry->key, key, strlen(key));
	}
	if (title && *title)
	{
		size_t size = strlen(title);
		if (size >= sizeof(entry->title)) { size = sizeof(entry->title)-1; }
		memset(entry->title, 0, sizeof(entry->title));
		memcpy(entry->title, title, size);
	}
	entry->plays++;
	entry->wins += win;
	if (trial > 0 && (!entry->bestTrial || (uint32_t)trial < entry->bestTrial)) { entry->bestTrial = trial; }

	// Stable on ties. Keep the first racer or track to reach the top count.
	while (index > 0 && list->rows[index-1].plays < list->rows[index].plays)
	{
		RacerUsage previous = list->rows[index-1];
		list->rows[index-1] = list->rows[index];
		list->rows[index--] = previous;
	}
}

bool RacerProfiles_AddResult(RacerProfile *profile, const RacerResult *event)
{
	enum { CLOCK_HZ = 960, STANDARD_TRIAL_LAPS = 3 };
	if (!profile || !event || event->laps < 0 || event->clock < 0) { return false; }
	const int character = RacerUsage_Prepare(&profile->characters, event->characterKey);
	const int track = RacerUsage_Prepare(&profile->tracks, event->trackKey);
	if (character < 0 || track < 0) { return false; }

	const bool ranked = event->competitive && !event->trial && !event->battle && event->place > 0;
	const bool win = ranked && event->place == 1;
	const int personalBest = event->complete && event->trial && event->laps == STANDARD_TRIAL_LAPS ? event->clock : 0;
	RacerUsage_Advance(&profile->characters, character, event->characterKey, event->characterTitle, win, 0);
	RacerUsage_Advance(&profile->tracks, track, event->trackKey, event->trackTitle, win, personalBest);
	RacerStats *stats = &profile->stats;
	stats->events++;
	stats->trials += event->trial;
	stats->battles += event->battle;
	if (ranked)
	{
		stats->races++;
		stats->wins += win;
		stats->podiums += event->place <= 3;
		stats->currentStreak = win ? stats->currentStreak + 1 : 0;
		if (stats->currentStreak > stats->bestStreak) { stats->bestStreak = stats->currentStreak; }
	}
	stats->laps += event->laps;
	stats->seconds += event->clock / CLOCK_HZ;
	if (event->drift > 0) { stats->driftSeconds += event->drift / CLOCK_HZ; }
	if (event->boxes > 0) { stats->boxes += event->boxes; }
	if (event->attacks > 0) { stats->attacks += event->attacks; }
	return true;
}

void RacerProfiles_Free(RacerBook *book)
{
	for (uint32_t i = 0; i < book->count; i++)
	{
		free(book->profiles[i].characters.rows);
		free(book->profiles[i].tracks.rows);
	}
	if (book->league)
	{
		LeagueArchive *archive = &book->league->archive;
		if (archive->tracks)
		{
			for (uint32_t i = 0; i < archive->log.courses; i++) { free(archive->tracks[i].records); }
		}
		free(archive->tracks);
		free(archive->careers);
		free(book->league->results);
		free(book->league->hall.entries);
		free(book->league->season);
		free(book->league->opponents);
		free(book->league);
	}
	*book = (RacerBook){0};
}
