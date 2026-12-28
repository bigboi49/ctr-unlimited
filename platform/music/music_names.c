#include "catalog_internal.h"
#include <inttypes.h>
#include <limits.h>
#include <string.h>
#include <tomlc17.h>

static toml_datum_t MusicMetadata(toml_datum_t table, uint64_t id)
{
	char key[17];
	SDL_snprintf(key, sizeof(key), "%016" PRIx64, id);
	return toml_get(table, key);
}

static void MusicLabel(char **label, toml_datum_t value)
{
	if (value.type != TOML_STRING || !value.u.str.len || strlen(value.u.s) != (size_t)value.u.str.len) { return; }
	char *copy = SDL_strdup(value.u.s);
	if (!copy) { return; }
	SDL_free(*label);
	*label = copy;
}

static enum MusicCategory MusicGroup(toml_datum_t value, enum MusicCategory fallback)
{
	static const char *const names[] = {
		[MUSIC_LEVEL] = "level", [MUSIC_HUB] = "hub", [MUSIC_BOSS] = "boss",
		[MUSIC_MENU] = "menu", [MUSIC_SCENE] = "scene", [MUSIC_BONUS] = "bonus",
		[MUSIC_DEATH_ROUTE] = "death_route", [MUSIC_INVINCIBILITY] = "invincibility"
	};
	if (value.type == TOML_STRING)
	{
		for (size_t i = 0; i < SDL_arraysize(names); i++)
		{
			if (names[i] && !strcmp(names[i], value.u.s)) { return (enum MusicCategory)i; }
		}
	}
	return fallback;
}

void MusicCatalog_ApplyNames(struct MusicCatalog *catalog, const char *game, const char *file)
{
	const char *base = SDL_GetBasePath();
	char *path = NULL;
	if (!base || SDL_asprintf(&path, "%sresources/music/%s", base, file) < 0) { return; }
	size_t size = 0;
	char *text = SDL_LoadFile(path, &size);
	SDL_free(path);
	if (!text || size > INT_MAX) { SDL_free(text); return; }
	toml_result_t doc = toml_parse(text, (int)size);
	SDL_free(text);
	if (!doc.ok) { toml_free(doc); return; }

	toml_datum_t songs = toml_get(doc.toptab, "songs");
	toml_datum_t banks = toml_get(doc.toptab, "soundfonts");
	for (size_t i = 0; i < catalog->count; i++)
	{
		struct MusicEntry *song = &catalog->songs[i];
		toml_datum_t item = MusicMetadata(songs, song->id);
		if (item.type != TOML_TABLE) { continue; }
		toml_datum_t title = toml_get(item, "name");
		for (struct MusicSource *src = song->sources; src; src = src->next)
		{
			if (!src->game || strcmp(game, src->game)) { continue; }
			MusicLabel(&src->name, title);
			song->category = MusicGroup(toml_get(item, "category"), song->category);
		}
	}
	for (size_t i = 0; i < catalog->bankCount; i++)
	{
		struct MusicBank *bank = &catalog->banks[i];
		toml_datum_t item = MusicMetadata(banks, bank->id);
		if (item.type != TOML_TABLE) { continue; }
		MusicLabel(&bank->name, toml_get(item, "name"));
		bank->category = MusicGroup(toml_get(item, "category"), bank->category);
	}
	toml_free(doc);
}
