#include "nsf/nsf.h"
#include "crashbash/crashbash.h"
#include "../music/catalog_internal.h"
#include "../music/seq/sony_seq.h"
#include <platform/native_external_file.h>
#include <platform/native_ini.h>

enum { NAME_BYTES = 48, MASK_SECTION = 2 };

static const struct RomMusic *const games[] = {&g_crash1, &g_crash2, &g_crash3, &g_crashBash};

const struct RomMusic *RomMusic_Game(enum NativeDiscImageId id)
{
	for (size_t i = 0; i < SDL_arraysize(games); i++)
	{
		if (games[i]->id == id) { return games[i]; }
	}
	return NULL;
}

const struct RomMusic *RomMusic_Folder(const char *folder)
{
	for (size_t i = 0; i < SDL_arraysize(games); i++)
	{
		if (!strcmp(games[i]->folder, folder)) { return games[i]; }
	}
	return NULL;
}

struct Exported
{
	uint64_t hash;
	char name[NAME_BYTES];
	unsigned start, end;
	struct Exported *next;
};

struct Export
{
	const char *directory, *prefix;
	FILE *index;
	struct ConvertedSong song;
	struct Exported *files;
	SDL_AtomicInt *cancel;
};

static bool ExportSection(void *context, unsigned archive, unsigned eid, unsigned section,
                          const unsigned char *seq, size_t length, const unsigned char *bank, size_t size)
{
	struct Export *out = context;
	if (out->cancel && SDL_GetAtomicInt(out->cancel)) { return false; }
	uint64_t hash = MusicHash(MusicHash(MUSIC_HASH_START, bank, size), seq, length);
	struct Exported *file = out->files;
	while (file && file->hash != hash) { file = file->next; }
	if (!file)
	{
		if (!SonySeq_Convert(seq, length, bank, size, &out->song)) { return false; }
		file = SDL_calloc(1, sizeof(*file));
		if (!file) { return false; }
		file->next = out->files;
		out->files = file;
		file->hash = hash;
		file->start = out->song.loopStart;
		file->end = out->song.loopEnd;
		SDL_snprintf(file->name, sizeof(file->name), "%s-%02X-%08X-%u.sca", out->prefix, archive, eid, section + 1);
		char *path = NULL;
		if (SDL_asprintf(&path, "%s/%s", out->directory, file->name) < 0) { return false; }
		bool ok = SonySeq_SaveSca(path, &out->song);
		SDL_free(path);
		if (!ok) { return false; }
	}
	/* Multiple levels and SEQ entries can refer to one exported song. */
	return fprintf(out->index, "%02X-%08X-%u = %s %u %u\n", archive, eid, section + 1,
	               file->name, file->start, file->end) > 0;
}

bool RomMusic_Export(const struct RomMusic *game, const char *path, const char *directory, SDL_AtomicInt *cancel)
{
	char *index = NULL;
	if (SDL_asprintf(&index, "%s/sources.ini", directory) < 0) { return false; }
	struct Export *out = SDL_calloc(1, sizeof(*out));
	if (!out) { SDL_free(index); return false; }
	out->directory = directory;
	out->prefix = game->nsf ? "NSF" : "DAT";
	out->cancel = cancel;
	out->index = NativeExternalFile_CreateExclusive(index);
	SDL_free(index);
	bool ok = out->index && (game->nsf
	    ? Nsf_Visit(game->nsf, path, ExportSection, out, cancel)
	    : CrashBash_Visit(path, ExportSection, out, cancel)) && out->files;
	if (out->index && fclose(out->index)) { ok = false; }
	while (out->files)
	{
		struct Exported *next = out->files->next;
		SDL_free(out->files);
		out->files = next;
	}
	SDL_free(out);
	return ok;
}

struct Origin
{
	struct MusicSource source;
	char name[NAME_BYTES], label[NAME_BYTES];
	struct Origin *next;
};

struct Scan
{
	struct MusicCatalog *catalog;
	const char *installed;
	SDL_AtomicInt *cancel;
	struct Origin *origins;
	const struct RomMusic *game;
	const char *invincibility;
};

/* The index is optional. Only files found by enumeration are opened, so a
 * renamed or copied SCA is still usable and INI values never control paths. */
static bool ReadOrigins(struct Scan *scan, FILE *index)
{
	char buffer[160];
	struct NativeIniLine line;
	enum NativeIniReadResult read;
	while ((read = NativeIni_Read(index, buffer, sizeof(buffer), true, &line)) != NATIVE_INI_READ_END)
	{
		if (read == NATIVE_INI_READ_TOO_LONG)
		{
			int c;
			do { c = fgetc(index); } while (c != EOF && c != '\n');
			continue;
		}
		if (read == NATIVE_INI_READ_ERROR) { break; }
		if (line.type != NATIVE_INI_VALUE) { continue; }
		unsigned archive, eid, section, start, end;
		char name[NAME_BYTES];
		if (sscanf(line.key, "%2x-%8x-%5u", &archive, &eid, &section) != 3 || !section ||
		    sscanf(line.value, "%47s %9u %9u", name, &start, &end) != 3 || start >= end) { continue; }
		struct Origin *origin = SDL_calloc(1, sizeof(*origin));
		if (!origin) { return false; }
		SDL_strlcpy(origin->name, name, sizeof(origin->name));
		SDL_snprintf(origin->label, sizeof(origin->label), "%s %02X / %08X / %u",
		             scan->game->nsf ? "NSF" : "DAT", archive, eid, section);
		origin->source = (struct MusicSource){.name = origin->label, .song = eid, .bank = archive,
			.section = section - 1, .loopStart = start, .loopEnd = end, .origin = MUSIC_DISC, .game = scan->game->name};
		// The second section repeats the same mask theme with each level's bank.
		if (scan->game->nsf && section == MASK_SECTION && !scan->invincibility) { scan->invincibility = origin->name; }
		origin->next = scan->origins;
		scan->origins = origin;
	}
	return true;
}

static SDL_EnumerationResult SDLCALL ScanFile(void *context, const char *directory, const char *name)
{
	struct Scan *scan = context;
	if (scan->cancel && SDL_GetAtomicInt(scan->cancel)) { return SDL_ENUM_FAILURE; }
	const char *ext = SDL_strrchr(name, '.');
	if (!ext || SDL_strcasecmp(ext, ".sca")) { return SDL_ENUM_CONTINUE; }
	char *path = NULL, *destination = NULL;
	if (SDL_asprintf(&path, "%s%s", directory, name) < 0) { return SDL_ENUM_FAILURE; }
	if (SDL_asprintf(&destination, "%s/%s", scan->installed, name) < 0)
	{
		SDL_free(path);
		return SDL_ENUM_FAILURE;
	}
	struct MusicSource *sources = NULL;
	for (struct Origin *item = scan->origins; item; item = item->next)
	{
		if (SDL_strcmp(item->name, name)) { continue; }
		if (scan->invincibility && item->source.section == MASK_SECTION - 1 && SDL_strcmp(scan->invincibility, name))
		{
			SDL_free(path);
			SDL_free(destination);
			return SDL_ENUM_CONTINUE;
		}
		item->source.path = destination;
		item->source.next = sources;
		sources = &item->source;
	}
	struct MusicSource fallback = {.path = destination, .name = (char *)name};
	if (!MusicCatalog_File(scan->catalog, path, sources ? sources : &fallback, ext, scan->cancel, NULL))
	{
		scan->catalog->rejected++;
	}
	SDL_free(path);
	SDL_free(destination);
	return SDL_ENUM_CONTINUE;
}

bool RomMusic_Scan(const struct RomMusic *game, struct MusicCatalog *catalog, const char *directory, const char *installed, SDL_AtomicInt *cancel)
{
	struct Scan scan = {.game = game, .catalog = catalog, .installed = installed, .cancel = cancel};
	char *path = NULL;
	if (SDL_asprintf(&path, "%s/sources.ini", directory) < 0) { return false; }
	FILE *index = fopen(path, "rb");
	SDL_free(path);
	bool ok = !index || ReadOrigins(&scan, index);
	if (index) { fclose(index); }
	if (ok) { ok = SDL_EnumerateDirectory(directory, ScanFile, &scan); }
	if (ok) { MusicCatalog_ApplyNames(catalog, game->name, game->metadata); }
	while (scan.origins)
	{
		struct Origin *next = scan.origins->next;
		SDL_free(scan.origins);
		scan.origins = next;
	}
	return ok;
}
