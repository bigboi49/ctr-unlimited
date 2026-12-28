#include <platform/native_ini.h>
#include <inttypes.h>
#include <platform/music/cseq_song.h>
#include <platform/native_external_file.h>
#include <platform/text/native_text_edit.h>
#include "catalog_internal.h"
#include <platform/music/music_stream.h>
#include "../rom/rom_music.h"
#include <platform/music/hwl/native_howl_file.h>
#include <platform/custom-tracks/native_track_registry.h>

void MusicCatalog_FreeSources(struct MusicSource *item)
{
	while (item)
	{
		struct MusicSource *next = item->next;
		SDL_free(item->name);
		SDL_free(item->author);
		SDL_free(item->path);
		SDL_free(item->companion);
		MusicStream_ReleaseIndex(item->mp3Index);
		SDL_free(item);
		item = next;
	}
}

void MusicCatalog_Clear(struct MusicCatalog *catalog)
{
	for (size_t i = 0; i < catalog->count; i++) { MusicCatalog_FreeSources(catalog->songs[i].sources); }
	SDL_free(catalog->songs);
	for (size_t i = 0; i < catalog->bankCount; i++) { SDL_free(catalog->banks[i].name); }
	SDL_free(catalog->banks);
	free(catalog->howl);
	*catalog = (struct MusicCatalog){0};
}

bool MusicCatalog_Reserve(struct MusicCatalog *catalog, size_t extra)
{
	size_t required = catalog->count + extra;
	if (required <= catalog->capacity) { return true; }
	size_t capacity = SDL_max(required, catalog->capacity ? catalog->capacity * 2 : 64);
	if (capacity > SIZE_MAX / sizeof(struct MusicEntry)) { return false; }
	struct MusicEntry *songs = SDL_realloc(catalog->songs, capacity * sizeof(*songs));
	if (!songs) { return false; }
	catalog->songs = songs;
	struct MusicBank *banks = SDL_realloc(catalog->banks, capacity * sizeof(*banks));
	if (!banks) { return false; }
	catalog->banks = banks;
	catalog->capacity = capacity;
	return true;
}

static void Insert(struct MusicCatalog *catalog, struct MusicEntry entry)
{
	struct MusicEntry *existing = MusicCatalog_Song(catalog, entry.id);
	if (existing)
	{
		struct MusicSource *tail = entry.sources;
		while (tail->next) { tail = tail->next; }
		tail->next = existing->sources;
		existing->sources = entry.sources;
		return;
	}
	size_t index = catalog->count++;
	if (entry.bankId)
	{
		struct MusicBank *bank = MusicCatalog_Bank(catalog, entry.bankId);
		if (!bank)
		{
			bank = &catalog->banks[catalog->bankCount++];
			*bank = (struct MusicBank){.id = entry.bankId, .songIndex = index};
		}
		entry.bankIndex = (size_t)(bank - catalog->banks);
	}
	catalog->songs[index] = entry;
}

void MusicCatalog_Merge(struct MusicCatalog *catalog, struct MusicCatalog *prepared)
{
	for (size_t i = 0; i < prepared->count; i++) { Insert(catalog, prepared->songs[i]); }
	for (size_t i = 0; i < prepared->bankCount; i++)
	{
		struct MusicBank *from = &prepared->banks[i];
		if (!from->name) { continue; }
		struct MusicBank *to = MusicCatalog_Bank(catalog, from->id);
		if (!to || to->name) { continue; }
		to->name = from->name;
		to->category = from->category;
		from->name = NULL;
	}
	prepared->count = 0;
	MusicCatalog_Clear(prepared);
}

static struct MusicSource *CopySource(const struct MusicSource *source)
{
	struct MusicSource *copy = SDL_calloc(1, sizeof(*copy));
	if (!copy) { return NULL; }
	*copy = *source;
	copy->next = NULL;
	copy->mp3Index = NULL;
	copy->name = SDL_strdup(source->name);
	copy->author = source->author ? SDL_strdup(source->author) : NULL;
	copy->path = SDL_strdup(source->path);
	copy->companion = source->companion ? SDL_strdup(source->companion) : NULL;
	if ((source->author && !copy->author) || !copy->name || !copy->path || (source->companion && !copy->companion))
	{
		MusicCatalog_FreeSources(copy);
		return NULL;
	}
	return copy;
}

bool MusicCatalog_TrackSources(const struct NativeTrackRegistry *tracks, struct MusicSource **out)
{
	for (size_t i = 0; i < NativeTrackRegistry_Count(tracks); i++)
	{
		const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(tracks, NATIVE_TRACK_CUSTOM_ID_BASE + (int)i);
		if (!track->musicPath) { continue; }
		*out = CopySource(&(struct MusicSource){.path = (char *)track->musicPath, .name = (char *)track->title,
		                                       .companion = (char *)track->finalLapPath, .origin = MUSIC_TRACK});
		if (!*out) { return false; }
		out = &(*out)->next;
	}
	return true;
}

bool MusicCatalog_Add(struct MusicCatalog *catalog, enum MusicFormat format, enum MusicCategory category,
                      uint64_t id, uint64_t bank, const struct MusicSource *source)
{
	if (!MusicCatalog_Reserve(catalog, 1)) { return false; }
	struct MusicSource *copy = CopySource(source);
	if (!copy) { return false; }
	if (format == MUSIC_MP3 && !MusicStream_IndexMp3(copy))
	{
		MusicCatalog_FreeSources(copy);
		return false;
	}
	Insert(catalog, (struct MusicEntry){id, bank, format, category, copy, 0});
	return true;
}

/* Hash instrument descriptors and their actual waves, excluding unrelated FX. */
bool MusicCatalog_AppendHowl(struct MusicCatalog *catalog, const unsigned char *bytes, size_t size)
{
	enum { BOSS = 25, HUB = 26, MENU = 27, HUB_BANK = 31, SONGS = 33, HUBS = 5 };
	struct PatchHowl h = {.bytes = {(unsigned char *)bytes, size}};
	struct PatchBank common;
	if (!PatchMusic_Howl(&h) || h.songs != SONGS || !PatchMusic_Bank(&h, 0, &common)) { return false; }
	for (unsigned i = 0; i < h.songs; i++)
	{
		size_t length;
		const unsigned char *song = PatchMusic_Song(&h, i, &length);
		if (!song || !NativeBytes_ReadLE16(song + 6) ||
		    8 + 12u * song[4] + 8u * song[5] + 2u * NativeBytes_ReadLE16(song + 6) >= length) { return false; }
		unsigned bank = i < HUB ? i + 1 : HUB_BANK + (i - HUB);
		struct PatchBank local;
		if (!PatchMusic_Bank(&h, bank, &local)) { return false; }
		uint64_t hash = MusicHash(MUSIC_HASH_START, song + 4, 2);
		const unsigned char *tone = song + 8;
		for (unsigned j = 0; j < song[4] + song[5]; j++)
		{
			bool melodic = j < song[4];
			unsigned slotOffset = melodic ? 6 : 4;
			unsigned slot = NativeBytes_ReadLE16(tone + slotOffset);
			size_t bytes;
			const unsigned char *wave = PatchMusic_Sample(&h, &local, slot, &bytes);
			if (!wave) { wave = PatchMusic_Sample(&h, &common, slot, &bytes); }
			if (!wave) { return false; }
			unsigned stride = melodic ? 12 : 8;
			/* A wave may occupy different SPU slots in different releases. */
			hash = MusicHash(hash, tone, slotOffset);
			hash = MusicHash(hash, tone + slotOffset + 2, stride - slotOffset - 2);
			hash = MusicHash(hash, wave, bytes);
			tone += stride;
		}
		enum MusicCategory category = i < BOSS ? MUSIC_LEVEL : i == BOSS ? MUSIC_BOSS :
		                              i == HUB ? MUSIC_HUB : i == MENU ? MUSIC_MENU : MUSIC_SCENE;
		uint64_t id = MusicHash(hash, tone, length - (size_t)(tone - song));
		struct MusicSource source = {.path = "SOUNDS/KART.HWL", .song = i, .bank = bank,
		                             .origin = MUSIC_DISC, .howl = true, .game = "CTR"};
		// Race packs repeat the mask themes. Expose them once with the first pack's instruments.
		unsigned contexts = i == HUB ? HUBS : 1;
		if (i == 0 && NativeBytes_ReadLE16(song + 6) > CSEQ_SONG_UKA) { contexts = CSEQ_SONG_UKA + 1; }
		for (unsigned k = 0; k < contexts; k++)
		{
			char label[32];
			SDL_snprintf(label, sizeof(label), "HOWL %02u / %u", i, k + 1);
			source.name = label;
			uint64_t songId = id;
			if (i == HUB)
			{
				source.hubMask = (uint8_t)(1u << k);
				// The merged entry previously displayed the last hub (Citadel City).
				if (k + 1 != contexts) { songId = MusicHash(id, &source.hubMask, sizeof(source.hubMask)); }
			}
			else if (k >= CSEQ_SONG_AKU)
			{
				source.section = k;
				category = MUSIC_INVINCIBILITY;
				songId = MusicHash(id, tone + 2 * k, 2);
			}
			if (!MusicCatalog_Add(catalog, MUSIC_CSEQ, category, songId, hash, &source)) { return false; }
		}
	}
	return true;
}

#define MUSIC_METADATA_SUFFIX ".music.ini"

char *MusicFile_MetadataPath(const char *path)
{
	char *result = NULL;
	return SDL_asprintf(&result, "%s" MUSIC_METADATA_SUFFIX, path) < 0 ? NULL : result;
}

static bool WriteMetadata(FILE *file, const void *context)
{
	const struct MusicFileMetadata *fields = context;
	return NativeIni_WriteSection(file, "Music") && NativeIni_WriteValue(file, "Name", fields->name) &&
	       NativeIni_WriteValue(file, "Author", fields->author) && NativeIni_WriteInt(file, "GainDb", fields->gainDb) &&
	       (!fields->loop.end || fprintf(file, "LoopStart = %" PRIu64 "\nLoopEnd = %" PRIu64 "\n",
	                                     fields->loop.start, fields->loop.end) >= 0);
}

bool MusicFile_Write(const char *path, struct MusicFileMetadata fields, bool replace)
{
	const char *name = fields.name, *author = fields.author;
	int gainDb = fields.gainDb;
	if ((fields.loop.start || fields.loop.end) && fields.loop.start >= fields.loop.end) { return false; }
	if (gainDb < -MUSIC_GAIN_DB_LIMIT || gainDb > MUSIC_GAIN_DB_LIMIT) { return false; }
	if (!name || !*name || !author || strpbrk(name, "\r\n") || strpbrk(author, "\r\n") ||
	    strlen(name) >= NATIVE_TEXT_EDIT_MAX || strlen(author) >= NATIVE_TEXT_EDIT_MAX) { return false; }
	char *file = MusicFile_MetadataPath(path);
	if (!file) { return false; }
	bool ok = replace ? NativeExternalFile_SaveAtomic(file, WriteMetadata, &fields) :
	                    NativeExternalFile_PublishNew(NativeExternalFile_Stage(file, WriteMetadata, &fields), file);
	SDL_free(file);
	return ok;
}

static void ReadMetadata(struct MusicSource *source, char *name, char *author)
{
	char *path = MusicFile_MetadataPath(source->path);
	if (!path) { return; }
	FILE *file = NativeExternalFile_Inspect(path) == NATIVE_PATH_REGULAR ? fopen(path, "rb") : NULL;
	SDL_free(path);
	if (!file) { return; }
	char buffer[NATIVE_TEXT_EDIT_MAX * 2];
	struct NativeIniLine line;
	bool music = false;
	struct MusicLoopPoints loop = {0};
	bool hasStart = false;
	while (NativeIni_Read(file, buffer, sizeof(buffer), true, &line) == NATIVE_INI_READ_RECORD)
	{
		if (line.type == NATIVE_INI_SECTION) { music = line.section && !strcmp(line.section, "Music"); }
		else if (music && line.type == NATIVE_INI_VALUE)
		{
			if (!strcmp(line.key, "LoopStart")) { hasStart = MusicLoop_ParseFrame(line.value, &loop.start); }
			if (!strcmp(line.key, "LoopEnd")) { MusicLoop_ParseFrame(line.value, &loop.end); }
			if (!strcmp(line.key, "GainDb"))
			{
				char *end;
				long db = SDL_strtol(line.value, &end, 10);
				if (end != line.value && !*end && db >= -MUSIC_GAIN_DB_LIMIT && db <= MUSIC_GAIN_DB_LIMIT)
				{
					source->gainDb = (int)db;
				}
			}
			if (!strcmp(line.key, "Name")) { SDL_strlcpy(name, line.value, NATIVE_TEXT_EDIT_MAX); }
			if (!strcmp(line.key, "Author")) { SDL_strlcpy(author, line.value, NATIVE_TEXT_EDIT_MAX); }
		}
	}
	fclose(file);
	if (hasStart && loop.start < loop.end) { source->loop = loop; }
	if (*name) { source->name = name; source->author = author; }
}

struct MusicFileScan
{
	struct MusicCatalog *catalog;
	struct MusicHashCache cache;
};

static SDL_EnumerationResult SDLCALL ScanMusic(void *userdata, const char *directory, const char *name)
{
	struct MusicFileScan *scan = userdata;
	struct MusicCatalog *catalog = scan->catalog;
	const struct RomMusic *game = RomMusic_Folder(name);
	if (game)
	{
		char *folder = NULL;
		if (SDL_asprintf(&folder, "%s%s", directory, name) < 0) { return SDL_ENUM_FAILURE; }
		bool ok = RomMusic_Scan(game, catalog, folder, folder, NULL);
		if (!ok)
		{
			SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Music: cannot scan %s: %s", folder, SDL_GetError());
			catalog->rejected++;
		}
		SDL_free(folder);
		return SDL_ENUM_CONTINUE;
	}
	const char *ext = SDL_strrchr(name, '.');
	if (!ext || name[0] == '.' || (strlen(name) >= sizeof(MUSIC_METADATA_SUFFIX) - 1 &&
	    !strcmp(name + strlen(name) - (sizeof(MUSIC_METADATA_SUFFIX) - 1), MUSIC_METADATA_SUFFIX))) { return SDL_ENUM_CONTINUE; }
	char *path = NULL;
	if (SDL_asprintf(&path, "%s%s", directory, name) < 0) { return SDL_ENUM_FAILURE; }
	struct MusicSource source = {.path = path, .name = (char *)name};
	char title[NATIVE_TEXT_EDIT_MAX] = {0}, author[NATIVE_TEXT_EDIT_MAX] = {0};
	ReadMetadata(&source, title, author);
	if (!MusicCatalog_File(catalog, path, &source, ext, NULL, &scan->cache)) { catalog->rejected++; }
	SDL_free(path);
	return SDL_ENUM_CONTINUE;
}

bool MusicCatalog_Finish(struct MusicCatalog *catalog, struct MusicCatalog *next, const char *directory,
                         const struct MusicSource *tracks)
{
	SDL_PathInfo info;
	bool retailFailed = next->rejected != 0;
	struct MusicFileScan scan = {.catalog = next};
	MusicHashCache_Open(&scan.cache, directory);
	bool scanned = !SDL_GetPathInfo(directory, &info) || SDL_EnumerateDirectory(directory, ScanMusic, &scan);
	if (!scanned)
	{
		SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "Music: cannot scan %s: %s", directory, SDL_GetError());
		next->rejected++;
	}
	for (const struct MusicSource *source = tracks; source; source = source->next)
	{
		// Only aliases of the same file may be passed as a source chain.
		struct MusicSource track = *source;
		track.next = NULL;
		if (!MusicCatalog_File(next, track.path, &track, track.companion ? ".xa" : ".sca", NULL, &scan.cache))
		{
			next->rejected++;
		}
	}
	MusicHashCache_Close(&scan.cache, scanned);
	if (!next->count && (retailFailed || !scanned))
	{
		MusicCatalog_Clear(next);
		return false;
	}
	MusicCatalog_Clear(catalog);
	*catalog = *next;
	*next = (struct MusicCatalog){0};
	return true;
}
