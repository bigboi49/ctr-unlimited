#include <platform/native_racer_profiles.h>
#include <platform/native_ini.h>
#include <game/league/League.h>
#include <SDL3/SDL_timer.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

uint32_t NativeRacers_Seed(void)
{
	const uint64_t clock = SDL_GetPerformanceCounter();
	return (uint32_t)(clock ^ (clock >> 32));
}

// Version 2 appends a League block. Version 3 also saves the last round's
// simulated finishers as a counted array of AI IDs in heat order.
// Counts precede each variable-length table. No pointers or game layouts on disk.
// Version 4 keeps the earlier prefix and adds a counted career archive.
// Empty heats are represented by a zero count in this format.
// Version 5 adds the shared calendar and active season after the optional
// archive. A new season can exist before any career result has been scored.
static const unsigned char kSeasonMagic[8] = {'C','T','R','P','L','R',5,0};
// Version 6 appends the locked local seats after the used season rows.
static const unsigned char kLineupMagic[8] = {'C','T','R','P','L','R',6,0};
// Version 7 stores the lineup, completed qualifying Cup and its prior order.
static const unsigned char kAwardMagic[8] = {'C','T','R','P','L','R',7,0};
// v8 includes the used award snapshot (zero round if absent) followed
// by all completed seasons. A truncated archive must fail the entire load.
static const unsigned char kHallMagic[8] = {'C','T','R','P','L','R',8,0};
// v9 adds seasonal ratings and round deltas before the counted honours.
static const unsigned char kRankMagic[8] = {'C','T','R','P','L','R',9,0};
_Static_assert(sizeof(SeasonRating)==24, "Version the seasonal rating rows before changing them");
_Static_assert(sizeof(SeasonHonour)==2344, "Version the Hall of Fame before changing its records");
_Static_assert(sizeof(SeasonLineup)==1096, "Version the lineup before changing seats");
_Static_assert(sizeof(SeasonHeader)==6672 && sizeof(SeasonRow)==40, "Version the season layout before changing it");
static const unsigned char kCareerMagic[8] = {'C','T','R','P','L','R',4,0};
_Static_assert(sizeof(LeagueJournal)==2220 && sizeof(LeagueCareer)==484 &&
               sizeof(LeagueTrackID)==336 && sizeof(LeagueTrackRecord)==24, "Version the career archive before changing records");
static const unsigned char kHeatsMagic[8] = {'C','T','R','P','L','R',3,0};
static const unsigned char kLeagueMagic[8] = {'C','T','R','P','L','R',2,0};
_Static_assert(sizeof(LeagueHeader) == 276, "Version the league header before extending it");
_Static_assert(sizeof(LeagueOpponent) == 308, "Version the opponent record before extending it");
static const unsigned char kRacerMagic[8] = {'C','T','R','P','L','R',1,0};
_Static_assert(sizeof(RacerStats) == 16 + 14 * sizeof(uint32_t), "Version the player stats format before extending it");
_Static_assert(sizeof(RacerUsage) == 328 + 3 * sizeof(uint32_t), "Version the player history format before extending it");

typedef struct
{
	FILE *file;
	uint32_t checksum;
} RacerStream;

static void RacerStream_Hash(RacerStream *stream, const void *data, size_t length)
{
	const unsigned char *bytes = data;
	for (size_t i = 0; i < length; ++i)
	{
		stream->checksum = (stream->checksum ^ bytes[i]) * 16777619u;
	}
}

static bool RacerStream_Read(RacerStream *stream, void *data, size_t length)
{
	if (fread(data, 1, length, stream->file) != length) { return false; }
	RacerStream_Hash(stream, data, length);
	return true;
}

static bool RacerStream_Write(RacerStream *stream, const void *data, size_t length)
{
	RacerStream_Hash(stream, data, length);
	return fwrite(data, 1, length, stream->file) == length;
}

static bool RacerStream_History(RacerStream *stream, RacerHistory *history, uint32_t expected)
{
	if (!RacerStream_Read(stream, &history->count, sizeof(history->count)) || history->count > RACER_HISTORY_LIMIT)
	{
		return false;
	}
	if (!history->count) { return expected == 0; }
	size_t length = history->count * sizeof(RacerUsage);
	history->rows = malloc(length);
	if (!history->rows || !RacerStream_Read(stream, history->rows, length)) { return false; }
	uint64_t total = 0;
	for (uint32_t i = 0; i < history->count; ++i)
	{
		const RacerUsage *entry = &history->rows[i];
		if (!entry->key[0] || !memchr(entry->key, 0, sizeof(entry->key)) || !memchr(entry->title, 0, sizeof(entry->title)) ||
		    !entry->plays || entry->wins > entry->plays || (i && history->rows[i-1].plays < entry->plays))
		{
			return false;
		}
		total += entry->plays;
	}
	return total == expected;
}

static bool RacerStream_ReadCareers(RacerStream *stream, LeagueState *state)
{
	LeagueArchive *a = &state->archive;
	if (!RacerStream_Read(stream,&a->log,sizeof(a->log)) || !a->log.racers ||
	    a->log.racers > state->data.count + RACER_MAX_PROFILES || a->log.courses > RACER_HISTORY_LIMIT ||
	    a->log.stories > LEAGUE_NEWS) { return false; }
	size_t bytes = a->log.racers * sizeof(*a->careers);
	a->careers = malloc(bytes);
	if (!a->careers || !RacerStream_Read(stream,a->careers,bytes)) { return false; }
	if (!a->log.courses) { return true; }
	a->tracks = calloc(a->log.courses,sizeof(*a->tracks));
	if (!a->tracks) { return false; }
	for (unsigned i = 0; i < a->log.courses; i++)
	{
		LeagueTrack *track = &a->tracks[i];
		if (!RacerStream_Read(stream,&track->data,sizeof(track->data)) ||
		    !track->data.rows || track->data.rows > a->log.racers) { return false; }
		bytes = track->data.rows * sizeof(*track->records);
		track->records = malloc(bytes);
		if (!track->records || !RacerStream_Read(stream,track->records,bytes)) { return false; }
	}
	return true;
}

static bool RacerStream_WriteCareers(RacerStream *stream, const LeagueArchive *a)
{
	if (!RacerStream_Write(stream,&a->log,sizeof(a->log)) ||
	    !RacerStream_Write(stream,a->careers,a->log.racers*sizeof(*a->careers))) { return false; }
	for (unsigned i = 0; i < a->log.courses; i++)
	{
		const LeagueTrack *track = &a->tracks[i];
		if (!RacerStream_Write(stream,&track->data,sizeof(track->data)) ||
		    !RacerStream_Write(stream,track->records,track->data.rows*sizeof(*track->records))) { return false; }
	}
	return true;
}

static bool RacerStream_ReadHall(RacerStream *stream,LeagueState *state,bool allowEmpty)
{
	SeasonHall *hall=&state->hall;
	if (!RacerStream_Read(stream,&hall->count,sizeof(hall->count)) || (!allowEmpty && !hall->count) ||
	    hall->count>state->season->info.number || hall->count>state->data.rounds/SEASON_ROUNDS ||
	    hall->count>SIZE_MAX/sizeof(SeasonHonour)) { return false; }
	size_t bytes=hall->count*sizeof(SeasonHonour);
	long pos=ftell(stream->file);
	if (pos<0 || fseek(stream->file,0,SEEK_END)) { return false; }
	long end=ftell(stream->file);
	if (end<pos || (size_t)(end-pos)!=bytes+sizeof(uint32_t) || fseek(stream->file,pos,SEEK_SET)) { return false; }
	if (!bytes) { return true; }
	hall->entries=malloc(bytes);
	return hall->entries && RacerStream_Read(stream,hall->entries,bytes);
}

static bool RacerStream_Load(FILE *file, RacerBook *book, uint32_t *revision)
{
	RacerStream stream = {file, 2166136261u};
	unsigned char magic[sizeof(kRacerMagic)];
	uint32_t count, checksum;
	if (!RacerStream_Read(&stream, magic, sizeof(magic))) { return false; }
	const bool ranked = !memcmp(magic,kRankMagic,sizeof(magic));
	const bool hall = ranked || !memcmp(magic,kHallMagic,sizeof(magic));
	const bool awards = hall || !memcmp(magic,kAwardMagic,sizeof(magic));
	const bool lineup = awards || !memcmp(magic,kLineupMagic,sizeof(magic));
	const bool season = lineup || !memcmp(magic,kSeasonMagic,sizeof(magic));
	const bool careers = season || !memcmp(magic,kCareerMagic,sizeof(magic));
	const bool heats = careers || !memcmp(magic, kHeatsMagic, sizeof(magic));
	const bool league = heats || !memcmp(magic, kLeagueMagic, sizeof(magic));
	if ((!league && memcmp(magic, kRacerMagic, sizeof(magic))) ||
	    !RacerStream_Read(&stream, revision, sizeof(*revision)) || !*revision ||
	    !RacerStream_Read(&stream, &count, sizeof(count)) || count > RACER_MAX_PROFILES)
	{
		return false;
	}
	for (uint32_t i = 0; i < count; ++i)
	{
		RacerStats stats;
		RacerProfile *entry = &book->profiles[i];
		if (!RacerStream_Read(&stream, &stats, sizeof(stats)) || !memchr(stats.name, 0, sizeof(stats.name)) ||
		    stats.leagueRating < RACER_UNRANKED || stats.leagueRating > 100000 ||
		    stats.wins > stats.podiums || stats.podiums > stats.races || stats.races > stats.events ||
		    RacerProfiles_Name(book, i, stats.name) != RACER_EDIT_OK)
		{
			return false;
		}
		entry->stats = stats;
		if (!RacerStream_History(&stream, &entry->characters, stats.events) || !RacerStream_History(&stream, &entry->tracks, stats.events))
		{
			return false;
		}
	}
	if (league)
	{
		LeagueState *state = book->league = calloc(1, sizeof(LeagueState));
		if (!state || !RacerStream_Read(&stream, &state->data, sizeof(state->data)) ||
		    !state->data.count || state->data.count > LEAGUE_MAX_AI) { return false; }
		size_t bytes = state->data.count * sizeof(LeagueOpponent);
		state->opponents = malloc(bytes);
		if (!state->opponents || !RacerStream_Read(&stream, state->opponents, bytes)) { return false; }
		if (heats && (!RacerStream_Read(&stream, &state->otherCount, sizeof(state->otherCount)) ||
		              (state->otherCount < 2 && (!careers || state->otherCount)) || state->otherCount > state->data.count ||
		              (state->otherCount && !RacerStream_Read(&stream, state->otherOrder, state->otherCount * sizeof(state->otherOrder[0]))))) { return false; }
		uint32_t hasHistory = 1;
		if (season && (!RacerStream_Read(&stream,&hasHistory,sizeof(hasHistory)) || hasHistory > 1)) { return false; }
		if (careers && hasHistory && !RacerStream_ReadCareers(&stream,state)) { return false; }
		if (season)
		{
			LeagueSeason *s = state->season = calloc(1,sizeof(*s));
			if (!s || !RacerStream_Read(&stream,&s->info,sizeof(s->info)) || s->info.rows > SEASON_CAP ||
			    !RacerStream_Read(&stream,s->rows,s->info.rows*sizeof(SeasonRow)) ||
			    (lineup && (!RacerStream_Read(&stream,&s->lineup,sizeof(s->lineup)) || (!awards && !s->lineup.locked))) ||
			    (awards && (!RacerStream_Read(&stream,&s->awardRound,sizeof(s->awardRound)) || (!hall && !s->awardRound) ||
			                 (s->awardRound && !RacerStream_Read(&stream,s->openingSeed,s->info.rows*sizeof(s->openingSeed[0]))))) ||
			    (ranked && !RacerStream_Read(&stream,s->ladder,s->info.rows*sizeof(SeasonRating))) ||
			    (hall && !RacerStream_ReadHall(&stream,state,ranked)) ||
			    (!ranked && !Season_UpgradeRatings(book)) ||
			    (!hasHistory && s->info.completed)) { return false; }
		}
		if (!League_Valid(book)) { return false; }
		if (season && !state->hall.count && (!Season_ImportTitles(book) || !League_Valid(book))) { return false; }
	}
	return fread(&checksum, sizeof(checksum), 1, file) == 1 && checksum == stream.checksum && fgetc(file) == EOF && !ferror(file);
}

bool NativeRacers_Load(const char *path, RacerBook *book, uint32_t *revision)
{
	RacerBook loaded = {0};
	uint32_t version = 0;
	FILE *file = fopen(path, "rb");
	if (file)
	{
		bool ok = RacerStream_Load(file, &loaded, &version);
		fclose(file);
		if (!ok)
		{
			RacerProfiles_Free(&loaded);
			return false;
		}
	}
	else if (errno != ENOENT) { return false; }
	RacerProfiles_Free(book);
	*book = loaded;
	*revision = version;
	return true;
}

typedef struct
{
	const RacerBook *book;
	uint32_t next;
} RacerSave;

static bool RacerStream_Save(FILE *file, const void *context)
{
	const RacerSave *save = context;
	const RacerBook *book = save->book;
	RacerStream stream = {file, 2166136261u};
	const unsigned char *magic = !book->league ? kRacerMagic : book->league->season ?
	    kRankMagic : book->league->archive.log.racers ?
	                             kCareerMagic : book->league->otherCount ? kHeatsMagic : kLeagueMagic;
	if (!RacerStream_Write(&stream, magic, sizeof(kRacerMagic)) ||
	    !RacerStream_Write(&stream, &save->next, sizeof(save->next)) ||
	    !RacerStream_Write(&stream, &book->count, sizeof(book->count))) { return false; }
	for (uint32_t i = 0; i < book->count; i++)
	{
		const RacerProfile *profile = &book->profiles[i];
		if (!RacerStream_Write(&stream, &profile->stats, sizeof(profile->stats))) { return false; }
		const RacerHistory *lists[] = {&profile->characters, &profile->tracks};
		for (size_t j = 0; j < sizeof(lists)/sizeof(*lists); j++)
		{
			const RacerHistory *list = lists[j];
			if (!RacerStream_Write(&stream, &list->count, sizeof(list->count)) ||
			    (list->count && !RacerStream_Write(&stream, list->rows, list->count * sizeof(RacerUsage)))) { return false; }
		}
	}
	if (book->league)
	{
		const LeagueState *state = book->league;
		if (!League_Valid(book) || !state->data.count ||
		    !RacerStream_Write(&stream, &state->data, sizeof(state->data)) ||
		    !RacerStream_Write(&stream, state->opponents, state->data.count * sizeof(LeagueOpponent))) { return false; }
		if ((state->otherCount || magic == kCareerMagic || state->season) && !RacerStream_Write(&stream,&state->otherCount,sizeof(state->otherCount))) { return false; }
		if (state->otherCount && !RacerStream_Write(&stream,state->otherOrder,state->otherCount*sizeof(state->otherOrder[0]))) { return false; }
		const uint32_t hasHistory = state->archive.log.racers != 0;
		if (state->season && !RacerStream_Write(&stream,&hasHistory,sizeof(hasHistory))) { return false; }
		if (hasHistory && !RacerStream_WriteCareers(&stream,&state->archive)) { return false; }
		if (state->season)
		{
			const LeagueSeason *s = state->season;
			if (!RacerStream_Write(&stream,&s->info,sizeof(s->info)) ||
			    !RacerStream_Write(&stream,s->rows,s->info.rows*sizeof(SeasonRow)) ||
			    !RacerStream_Write(&stream,&s->lineup,sizeof(s->lineup)) ||
			    !RacerStream_Write(&stream,&s->awardRound,sizeof(s->awardRound)) ||
			    (s->awardRound && !RacerStream_Write(&stream,s->openingSeed,s->info.rows*sizeof(s->openingSeed[0]))) ||
			    !RacerStream_Write(&stream,s->ladder,s->info.rows*sizeof(SeasonRating)) ||
			    !RacerStream_Write(&stream,&state->hall.count,sizeof(state->hall.count)) ||
			    (state->hall.count && !RacerStream_Write(&stream,state->hall.entries,state->hall.count*sizeof(SeasonHonour)))) { return false; }
		}
	}
	return fwrite(&stream.checksum, sizeof(stream.checksum), 1, file) == 1;
}

bool NativeRacers_Save(const char *path, const RacerBook *book, uint32_t *revision)
{
	// Refuse to overwrite a damaged file or advances made by another running copy.
	RacerBook disk = {0};
	uint32_t current;
	if (!NativeRacers_Load(path, &disk, &current)) { return false; }
	RacerProfiles_Free(&disk);
	if (*revision != current || current == UINT32_MAX) { return false; }
	RacerSave save = {book, current + 1};
	if (!NativeIni_Save(path, RacerStream_Save, &save)) { return false; }
	*revision = save.next;
	return true;
}
