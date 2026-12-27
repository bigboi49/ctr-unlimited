#include "catalog_internal.h"
#include "../rom/crash2/crash2.h"
#include <platform/music/hwl/native_howl_file.h>
#include <platform/custom-tracks/native_track_registry.h>

static void FreeSources(struct MusicSource *item)
{
	while (item)
	{
		struct MusicSource *next = item->next;
		SDL_free(item->name);
		SDL_free(item->path);
		SDL_free(item->companion);
		SDL_free(item);
		item = next;
	}
}

void MusicCatalog_Clear(struct MusicCatalog *catalog)
{
	for (size_t i = 0; i < catalog->count; i++) { FreeSources(catalog->songs[i].sources); }
	SDL_free(catalog->songs);
	SDL_free(catalog->banks);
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
	size_t index = 0;
	while (index < catalog->count && catalog->songs[index].id != entry.id) { index++; }
	if (index < catalog->count)
	{
		struct MusicSource *tail = entry.sources;
		while (tail->next) { tail = tail->next; }
		tail->next = catalog->songs[index].sources;
		catalog->songs[index].sources = entry.sources;
		return;
	}
	catalog->songs[catalog->count++] = entry;
	if (entry.bankId)
	{
		size_t i = 0;
		while (i < catalog->bankCount && catalog->banks[i].id != entry.bankId) { i++; }
		if (i == catalog->bankCount) { catalog->banks[catalog->bankCount++] = (struct MusicBank){entry.bankId, index}; }
	}
}

void MusicCatalog_Merge(struct MusicCatalog *catalog, struct MusicCatalog *prepared)
{
	for (size_t i = 0; i < prepared->count; i++) { Insert(catalog, prepared->songs[i]); }
	prepared->count = 0;
	MusicCatalog_Clear(prepared);
}

bool MusicCatalog_Add(struct MusicCatalog *catalog, enum MusicFormat format, enum MusicCategory category,
                      uint64_t id, uint64_t bank, const struct MusicSource *source)
{
	if (!MusicCatalog_Reserve(catalog, 1)) { return false; }
	struct MusicSource *copy = SDL_calloc(1, sizeof(*copy));
	if (!copy) { return false; }
	*copy = *source;
	copy->next = NULL;
	copy->name = SDL_strdup(source->name);
	copy->path = SDL_strdup(source->path);
	copy->companion = source->companion ? SDL_strdup(source->companion) : NULL;
	if (!copy->name || !copy->path || (source->companion && !copy->companion))
	{
		FreeSources(copy);
		return false;
	}
	Insert(catalog, (struct MusicEntry){id, bank, format, category, copy});
	return true;
}

/* Only the first song in a retail pack is the level theme. Aku/Uka are cues.
 * Hash instrument descriptors and their actual waves, excluding unrelated FX. */
static bool Retail(struct MusicCatalog *catalog, const struct MusicHowl *image)
{
	static const char *const names[] = {
		"Dingo Canyon", "Dragon Mines", "Blizzard Bluff", "Crash Cove", "Tiger Temple",
		"Papu's Pyramid", "Roo's Tubes", "Hot Air Skyway", "Sewer Speedway", "Mystery Caves",
		"Cortex Castle", "N. Gin Labs", "Polar Pass", "Oxide Station", "Coco Park", "Tiny Arena",
		"Slide Coliseum", "Turbo Track", "Nitro Court", "Rampage Ruins", "Parking Lot", "Skull Rock",
		"The North Bowl", "Rocky Road", "Lab Basement", "Boss", "Adventure", "Main Menu",
		"Naughty Dog", "Intro Race", "Oxide Ending", "Oxide True Ending", "Credits"
	};
	enum { FIRST_ARENA = 18, BOSS = 25, HUB = 26, MENU = 27 };
	/* PAL inserts language banks for the menu and the race intro. */
	static const unsigned char usBanks[] = {31, 32, 33, 34, 35, 36, 37};
	static const unsigned char euBanks[] = {31, 32, 39, 40, 46, 47, 48};
	struct PatchHowl h = {.bytes = {(unsigned char *)image->bytes, image->size}};
	struct PatchBank common;
	if (!PatchMusic_Howl(&h) || h.songs != SDL_arraysize(names) || !PatchMusic_Bank(&h, 0, &common)) { return false; }
	for (unsigned i = 0; i < h.songs; i++)
	{
		size_t length;
		const unsigned char *song = PatchMusic_Song(&h, i, &length);
		if (!song || !NativeBytes_ReadLE16(song + 6) ||
		    8 + 12u * song[4] + 8u * song[5] + 2u * NativeBytes_ReadLE16(song + 6) >= length) { return false; }
		unsigned bank = i < HUB ? i + 1 : (image->european ? euBanks : usBanks)[i - HUB];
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
		enum MusicCategory category = i < FIRST_ARENA ? MUSIC_RACE : i < BOSS ? MUSIC_ARENA : i == BOSS ? MUSIC_BOSS :
		                              i == HUB ? MUSIC_HUB : i == MENU ? MUSIC_MENU : MUSIC_SCENE;
		uint64_t id = MusicHash(hash, tone, length - (size_t)(tone - song));
		struct MusicSource source = {.path = "SOUNDS/KART.HWL", .song = i, .bank = bank,
		                             .origin = MUSIC_DISC, .howl = true, .european = image->european, .game = image->european ? "CTR PAL" : "CTR NTSC-U"};
		static const char *const hubs[] = {"Gem Stone Valley", "N. Sanity Beach", "The Lost Ruins", "Glacier Park", "Citadel City"};
		static const char *const bosses[] = {"Ripper Roo", "Papu Papu", "Komodo Joe", "Pinstripe", "Oxide"};
		size_t contexts = i == HUB ? SDL_arraysize(hubs) : i == BOSS ? SDL_arraysize(bosses) : 1;
		for (size_t k = 0; k < contexts; k++)
		{
			source.name = (char *)(i == HUB ? hubs[k] : i == BOSS ? bosses[k] : names[i]);
			source.bank = bank + (i == BOSS ? (unsigned)k : 0);
			if (!MusicCatalog_Add(catalog, MUSIC_CSEQ, category, id, hash, &source)) { return false; }
		}
	}
	return true;
}

static SDL_EnumerationResult SDLCALL ScanMusic(void *userdata, const char *directory, const char *name)
{
	struct MusicCatalog *catalog = userdata;
	if (!SDL_strcmp(name, CRASH2_FOLDER))
	{
		char *folder = NULL;
		if (SDL_asprintf(&folder, "%s%s", directory, name) < 0) { return SDL_ENUM_FAILURE; }
		bool ok = Crash2_Scan(catalog, folder, folder, NULL);
		SDL_free(folder);
		return ok ? SDL_ENUM_CONTINUE : SDL_ENUM_FAILURE;
	}
	const char *ext = SDL_strrchr(name, '.');
	if (!ext || name[0] == '.') { return SDL_ENUM_CONTINUE; }
	char *path = NULL;
	if (SDL_asprintf(&path, "%s%s", directory, name) < 0) { return SDL_ENUM_FAILURE; }
	struct MusicSource source = {.path = path, .name = (char *)name};
	if (!MusicCatalog_File(catalog, path, &source, ext, NULL)) { catalog->rejected++; }
	SDL_free(path);
	return SDL_ENUM_CONTINUE;
}

bool MusicCatalog_Refresh(struct MusicCatalog *catalog, const char *directory,
                          const struct NativeTrackRegistry *tracks, const struct MusicHowl *images, size_t count)
{
	struct MusicCatalog next = {0};
	SDL_PathInfo info;
	for (size_t i = 0; i < count; i++)
	{
		if (!Retail(&next, &images[i])) { MusicCatalog_Clear(&next); return false; }
	}
	if (SDL_GetPathInfo(directory, &info) && !SDL_EnumerateDirectory(directory, ScanMusic, &next))
	{
		MusicCatalog_Clear(&next);
		return false;
	}
	for (size_t i = 0; i < NativeTrackRegistry_Count(tracks); i++)
	{
		const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(tracks, NATIVE_TRACK_CUSTOM_ID_BASE + (int)i);
		if (!track->musicPath) { continue; }
		struct MusicSource source = {.path = (char *)track->musicPath, .name = (char *)track->title,
		                              .companion = (char *)track->finalLapPath, .origin = MUSIC_TRACK};
		if (!MusicCatalog_File(&next, track->musicPath, &source, track->finalLapPath ? ".xa" : ".sca", NULL))
		{
			next.rejected++;
		}
	}
	MusicCatalog_Clear(catalog);
	*catalog = next;
	return true;
}
