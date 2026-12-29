#include <SDL3/SDL.h>
#include <string.h>
#include "migration.h"
#include "../music/catalog_internal.h"
#include "../music/seq/sony_seq.h"
#include "../rom/nsf/nsf.h"
#include <platform/native_external_file.h>
#include <platform/native_ini.h>
#include <platform/native_rom_catalog.h>
#include "music_4_4_0.h"

struct Upgrade
{
	const struct RomMusic *game;
	char folder[NATIVE_DISC_IMAGE_PATH_MAX];
	bool ready[SDL_arraysize(updates)];
	struct ConvertedSong song;
};

static bool FileHash(const char *path, uint64_t *hash)
{
	SDL_PathInfo info;
	if (!SDL_GetPathInfo(path, &info)) { return false; }
	*hash = 0;
	if (info.size > CUSTOM_SCA_LIMIT) { return true; }
	size_t size;
	unsigned char *bytes = SDL_LoadFile(path, &size);
	if (!bytes) { return false; }
	*hash = MusicHash(MUSIC_HASH_START, bytes, size);
	SDL_free(bytes);
	return true;
}

static bool UpgradeSection(void *context, unsigned archive, unsigned eid, unsigned section,
                           const unsigned char *seq, size_t length, const unsigned char *bank, size_t size)
{
	struct Upgrade *upgrade = context;
	char name[48];
	SDL_snprintf(name, sizeof(name), "NSF-%02X-%08X-%u.sca", archive, eid, section + 1);
	size_t i = 0;
	while (i < SDL_arraysize(updates) && (updates[i].game != upgrade->game || strcmp(name, updates[i].name))) { i++; }
	if (i == SDL_arraysize(updates)) { return true; }

	char path[NATIVE_DISC_IMAGE_PATH_MAX], temporary[NATIVE_DISC_IMAGE_PATH_MAX];
	if (SDL_snprintf(path, sizeof(path), "%s/%s", upgrade->folder, name) >= (int)sizeof(path)) { return false; }
	enum NativePathKind kind = NativeExternalFile_Inspect(path);
	if (kind != NATIVE_PATH_REGULAR) { return kind != NATIVE_PATH_ERROR; }
	uint64_t hash;
	if (!FileHash(path, &hash)) { return false; }
	if (hash == updates[i].oldFile)
	{
		if (!SonySeq_Convert(seq, length, bank, size, &upgrade->song) ||
		    !NativeExternalFile_FreePath(temporary, sizeof(temporary), upgrade->folder, ".migration-440") ||
		    !SonySeq_SaveSca(temporary, &upgrade->song)) { return false; }
		if (!FileHash(temporary, &hash) || hash != updates[i].newFile || !SDL_RenamePath(temporary, path))
		{
			SDL_RemovePath(temporary);
			return false;
		}
	}
	upgrade->ready[i] = hash == updates[i].newFile;
	return true;
}

static bool EndOfLine(const char *text)
{
	return text[strspn(text, " \t\r")] == 0;
}

static bool UpdateLine(char *line, const bool *ready)
{
	if (!strncmp(line, "song", 4)) { line += 4; }
	else if (!strncmp(line, "final_lap", 9)) { line += 9; }
	else { return false; }
	line += strspn(line, " \t");
	if (*line != '=') { return false; }
	line++;
	char *value = line + strspn(line, " \t");
	enum { ID_LENGTH = 16 };
	const char *hex = "0123456789abcdefABCDEF";
	if (strspn(value, hex) != ID_LENGTH || value[ID_LENGTH] != ' ') { return false; }
	const char *bank = value + ID_LENGTH + 1;
	if (strspn(bank, hex) != ID_LENGTH || !EndOfLine(bank + ID_LENGTH)) { return false; }
	for (size_t i = 0; i < SDL_arraysize(updates); i++)
	{
		if (ready[i] && !SDL_strncasecmp(value, updates[i].oldId, ID_LENGTH))
		{
			memcpy(value, updates[i].newId, ID_LENGTH);
			return true;
		}
	}
	return false;
}

static bool WriteAssignments(FILE *file, const void *context)
{
	return fputs(context, file) >= 0;
}

static bool UpdateAssignments(const char *base, const bool *ready)
{
	size_t i = 0;
	while (i < SDL_arraysize(updates) && !ready[i]) { i++; }
	if (i == SDL_arraysize(updates)) { return true; }
	char path[NATIVE_DISC_IMAGE_PATH_MAX];
	if (SDL_snprintf(path, sizeof(path), "%s/music.ini", base) >= (int)sizeof(path)) { return false; }
	enum NativePathKind kind = NativeExternalFile_Inspect(path);
	if (kind != NATIVE_PATH_REGULAR) { return kind == NATIVE_PATH_MISSING; }
	size_t size;
	char *text = SDL_LoadFile(path, &size);
	if (!text) { return false; }
	bool changed = false, pool = false;
	for (char *line = text; *line; )
	{
		char *end = strchr(line, '\n');
		if (end) { *end = 0; }
		char *start = line + strspn(line, " \t");
		if (*start == '[') { pool = !strncmp(start, "[pool]", 6) && EndOfLine(start + 6); }
		else if (pool && UpdateLine(start, ready)) { changed = true; }
		if (!end) { break; }
		*end = '\n';
		line = end + 1;
	}
	bool ok = !changed || (strlen(text) == size && NativeIni_Save(path, WriteAssignments, text));
	SDL_free(text);
	return ok;
}

static bool UpgradeMusic(const char *base, const char *assets)
{
	const struct RomMusic *games[] = {&g_crash1, &g_crash2, &g_crash3};
	struct NativeRomCatalog catalog = {0};
	struct Upgrade *upgrade = SDL_calloc(1, sizeof(*upgrade));
	if (!upgrade) { return false; }
	bool scanned = false, ok = true;
	for (size_t i = 0; ok && i < SDL_arraysize(games); i++)
	{
		const struct RomMusic *game = games[i];
		upgrade->game = game;
		if (SDL_snprintf(upgrade->folder, sizeof(upgrade->folder), "%s/music/%s", assets, game->folder) >=
		    (int)sizeof(upgrade->folder)) { ok = false; break; }
		if (NativeExternalFile_Inspect(upgrade->folder) != NATIVE_PATH_OTHER) { continue; }
		if (!scanned)
		{
			if (!NativeRom_Scan(&catalog, assets)) { SDL_Log("[Migration] ROM library unavailable, skipping music"); break; }
			scanned = true;
		}
		const struct NativeRomFile *rom = &catalog.files[game->id];
		if (rom->status != NATIVE_ROM_VERIFIED)
		{
			SDL_Log("[Migration] %s ROM unavailable, keeping music and assignments", game->name);
			continue;
		}
		ok = Nsf_Visit(game->nsf, rom->path, UpgradeSection, upgrade, NULL);
	}
	if (ok) { ok = UpdateAssignments(base, upgrade->ready); }
	SDL_free(upgrade);
	return ok;
}

const struct Migration Migration440 = {
	.release = "4.4.0",
	.moveFiles = UpgradeMusic,
};
