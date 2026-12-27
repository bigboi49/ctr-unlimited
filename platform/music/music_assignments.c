#include "catalog_internal.h"
#include <platform/custom-tracks/native_track_library.h>
#include <platform/music/music_assignments.h>
#include <platform/music/music_sequence.h>
#include <platform/native_assets.h>
#include <platform/native_disc_image.h>
#include <platform/native_external_file.h>
#include <platform/native_ini.h>
#include <platform/native_path.h>
#include <platform/config/native_config.h>
#include <platform/migrations/native_migrator.h>
#include <inttypes.h>

enum { TARGET_BYTES = NATIVE_DISC_IMAGE_PATH_MAX + 16 };

struct Assignment
{
	char *key;
	enum MusicMode mode;
	struct MusicSelection *items;
	size_t count, last;
	struct Assignment *next;
};

static struct Assignment *s_rules;
static bool s_loaded, s_catalogReady;
static struct MusicCatalog s_catalog;
static unsigned s_trackGeneration, s_importGeneration;
static Uint64 s_random;

static bool TargetKey(char key[TARGET_BYTES], struct MusicTarget target)
{
	int n;
	if (target.boss >= 0) { n = snprintf(key, TARGET_BYTES, "boss:%d", target.boss); }
	else if (target.track)
	{
		if (!*target.track) { return false; }
		n = snprintf(key, TARGET_BYTES, "track:%s", target.track);
	}
	else { n = snprintf(key, TARGET_BYTES, "level:%d", target.level); }
	return n > 0 && n < TARGET_BYTES && NativeIni_ValidText(key, TARGET_BYTES, false) && !SDL_isspace(key[n - 1]);
}

static void FreeRule(struct Assignment *rule)
{
	if (!rule) { return; }
	for (size_t i = 0; i < rule->count; i++) { SDL_free((void *)rule->items[i].corrections); }
	SDL_free(rule->items);
	SDL_free(rule->key);
	SDL_free(rule);
}

static struct Assignment **Find(const char *key)
{
	struct Assignment **slot = &s_rules;
	while (*slot && strcmp((*slot)->key, key)) { slot = &(*slot)->next; }
	return slot;
}

static struct Assignment *NewRule(const char *key, enum MusicMode mode)
{
	struct Assignment *r = SDL_calloc(1, sizeof(*r));
	if (!r) { return NULL; }
	r->key = SDL_strdup(key);
	if (!r->key) { FreeRule(r); return NULL; }
	r->mode = mode;
	r->last = SIZE_MAX;
	return r;
}

static bool AddSong(struct Assignment *r, uint64_t song, uint64_t bank)
{
	if (!song || (r->mode == MUSIC_FIXED && r->count) || r->count >= SIZE_MAX / sizeof(*r->items)) { return false; }
	struct MusicSelection *items = SDL_realloc(r->items, (r->count + 1) * sizeof(*items));
	if (!items) { return false; }
	r->items = items;
	items[r->count++] = (struct MusicSelection){.song = song, .bank = bank};
	return true;
}

static bool AddCorrection(struct Assignment *r, struct MusicCorrection c)
{
	if (!r->count || c.from.index == UINT8_MAX || c.to.index == UINT8_MAX) { return false; }
	struct MusicSelection *item = &r->items[r->count - 1];
	for (size_t i = 0; i < item->count; i++)
	{
		struct MusicTone from = item->corrections[i].from;
		if (from.drum == c.from.drum && from.index == c.from.index) { return false; }
	}
	struct MusicCorrection *map = SDL_realloc((void *)item->corrections, (item->count + 1) * sizeof(*map));
	if (!map) { return false; }
	item->corrections = map;
	map[item->count++] = c;
	return true;
}

static bool WriteRules(FILE *file, const void *context)
{
	for (const struct Assignment *r = context; r; r = r->next)
	{
		if (!NativeIni_WriteSection(file, r->mode == MUSIC_FIXED ? "fixed" : "pool") ||
		    !NativeIni_WriteValue(file, "target", r->key)) { return false; }
		for (size_t i = 0; i < r->count; i++)
		{
			const struct MusicSelection *s = &r->items[i];
			if (fprintf(file, "song = %016" PRIx64 " %016" PRIx64 "\n", s->song, s->bank) < 0) { return false; }
			for (size_t j = 0; j < s->count; j++)
			{
				struct MusicCorrection c = s->corrections[j];
				if (fprintf(file, "map = %c%02x %c%02x\n", c.from.drum ? 'd' : 'm', c.from.index,
				            c.to.drum ? 'd' : 'm', c.to.index) < 0) { return false; }
			}
		}
	}
	return true;
}

static bool Hex(const char *text, size_t count, uint64_t *value)
{
	*value = 0;
	for (size_t i = 0; i < count; i++)
	{
		int ch = SDL_tolower(text[i]);
		if (!SDL_isxdigit(ch)) { return false; }
		*value = (*value << 4) | (unsigned)(ch <= '9' ? ch - '0' : ch - 'a' + 10);
	}
	return true;
}

static bool ReadItem(struct Assignment *r, const struct NativeIniLine *line)
{
	const char *v = line->value;
	uint64_t a, b;
	if (!strcmp(line->key, "song"))
	{
		return strlen(v) == 33 && v[16] == ' ' && Hex(v, 16, &a) && Hex(v + 17, 16, &b) && AddSong(r, a, b);
	}
	if (strcmp(line->key, "map") || strlen(v) != 7 || v[3] != ' ' ||
	    !strchr("md", v[0]) || !strchr("md", v[4]) || !Hex(v + 1, 2, &a) || !Hex(v + 5, 2, &b)) { return false; }
	return AddCorrection(r, (struct MusicCorrection){{v[0] == 'd', (uint8_t)a}, {v[4] == 'd', (uint8_t)b}});
}

static bool ReadRules(FILE *file)
{
	char buffer[TARGET_BYTES + 32];
	struct NativeIniLine line;
	enum NativeIniReadResult result;
	struct Assignment *current = NULL;
	enum MusicMode mode = MUSIC_ORIGINAL;
	while ((result = NativeIni_Read(file, buffer, sizeof(buffer), true, &line)) == NATIVE_INI_READ_RECORD)
	{
		if (line.type == NATIVE_INI_SECTION)
		{
			if (!line.section || line.trailingSectionText || (mode != MUSIC_ORIGINAL && !current) ||
			    (current && current->mode == MUSIC_FIXED && !current->count)) { return false; }
			if (!strcmp(line.section, "pool")) { mode = MUSIC_POOL; }
			else if (!strcmp(line.section, "fixed")) { mode = MUSIC_FIXED; }
			else { return false; }
			current = NULL;
		}
		else if (line.type != NATIVE_INI_VALUE || mode == MUSIC_ORIGINAL) { return false; }
		else if (!current)
		{
			if (strcmp(line.key, "target") || !NativeIni_ValidText(line.value, TARGET_BYTES, false) || *Find(line.value)) { return false; }
			current = NewRule(line.value, mode);
			if (!current) { return false; }
			current->next = s_rules;
			s_rules = current;
		}
		else if (!ReadItem(current, &line)) { return false; }
	}
	return result == NATIVE_INI_READ_END && (mode == MUSIC_ORIGINAL || (current && (mode == MUSIC_POOL || current->count)));
}

static bool Path(char *path)
{
	return NativePath_Join(path, NATIVE_DISC_IMAGE_PATH_MAX, NativeStr8_FromCString(NativeAssets_GetBaseDir()), NATIVE_STR8_LIT("music.ini"));
}

static void ClearRules(void)
{
	while (s_rules)
	{
		struct Assignment *r = s_rules;
		s_rules = r->next;
		FreeRule(r);
	}
}

static bool Load(void)
{
	if (s_loaded) { return true; }
	char path[NATIVE_DISC_IMAGE_PATH_MAX];
	if (!Path(path)) { return false; }
	FILE *file = fopen(path, "rb");
	if (!file) { s_loaded = NativeExternalFile_Inspect(path) == NATIVE_PATH_MISSING; }
	else
	{
		bool valid = ReadRules(file);
		s_loaded = fclose(file) == 0 && valid;
		if (!s_loaded) { ClearRules(); SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "Invalid music settings: %s", path); }
	}
	return s_loaded;
}

bool MusicAssignments_Uses(uint64_t song, uint64_t bank)
{
	if (!Load()) { return true; }
	for (const struct Assignment *r = s_rules; r; r = r->next)
	{
		for (size_t i = 0; i < r->count; i++)
		{
			if (r->items[i].song == song || (bank && r->items[i].bank == bank)) { return true; }
		}
	}
	return false;
}

struct MusicRule MusicAssignments_Get(struct MusicTarget target)
{
	char key[TARGET_BYTES];
	const struct Assignment *r = Load() && TargetKey(key, target) ? *Find(key) : NULL;
	return r ? (struct MusicRule){r->mode, r->items, r->count} : (struct MusicRule){0};
}

bool MusicAssignments_Save(struct MusicTarget target, const struct MusicRule *rule)
{
	char key[TARGET_BYTES], path[NATIVE_DISC_IMAGE_PATH_MAX];
	if (!rule || !NativeConfig_CanSave() || !TargetKey(key, target) || !Path(path) || !Load() ||
	    (unsigned)rule->mode > MUSIC_POOL || (rule->mode == MUSIC_FIXED && rule->count != 1) ||
	    (rule->count && (!rule->items || rule->mode == MUSIC_ORIGINAL))) { return false; }
	struct Assignment **slot = Find(key), *old = *slot, *next = old ? old->next : NULL;
	struct Assignment *replacement = NULL;
	if (rule->mode != MUSIC_ORIGINAL)
	{
		replacement = NewRule(key, rule->mode);
		if (!replacement) { return false; }
		for (size_t i = 0; i < rule->count; i++)
		{
			const struct MusicSelection *item = &rule->items[i];
			if (!AddSong(replacement, item->song, item->bank) || (item->count && !item->corrections))
			{
				FreeRule(replacement);
				return false;
			}
			for (size_t j = 0; j < item->count; j++)
			{
				if (!AddCorrection(replacement, item->corrections[j])) { FreeRule(replacement); return false; }
			}
		}
		replacement->next = next;
	}
	*slot = replacement ? replacement : next;
	if (!NativeMigrator_EnsureVersion() || !NativeIni_Save(path, WriteRules, s_rules))
	{
		*slot = old;
		FreeRule(replacement);
		return false;
	}
	FreeRule(old);
	MusicAssignments_Invalidate();
	return true;
}

void MusicAssignments_Invalidate(void)
{
	s_catalogReady = false;
}

void MusicAssignments_Shutdown(void)
{
	ClearRules();
	MusicCatalog_Clear(&s_catalog);
	s_catalogReady = s_loaded = false;
}

bool MusicAssignments_Available(const struct MusicCatalog *catalog, const struct MusicSelection *item)
{
	if (!catalog || !item) { return false; }
	for (size_t i = 0; i < catalog->count; i++)
	{
		if (catalog->songs[i].id != item->song) { continue; }
		if (!item->bank) { return !item->count || catalog->songs[i].format == MUSIC_CSEQ; }
		if (catalog->songs[i].format != MUSIC_CSEQ) { return false; }
		for (size_t j = 0; j < catalog->bankCount; j++)
		{
			if (catalog->banks[j].id == item->bank) { return true; }
		}
		return false;
	}
	return false;
}

static bool TryItem(struct Assignment *r, size_t index, MusicAdmit admit)
{
	const struct MusicSelection *item = &r->items[index];
	if (!MusicAssignments_Available(&s_catalog, item)) { return false; }
	struct MusicPlayback *p = MusicPlayback_Prepare(&s_catalog, item);
	if (!p || !admit(p))
	{
		MusicPlayback_Free(p);
		return false;
	}
	r->last = index;
	return true;
}

bool MusicAssignments_Play(struct MusicTarget target, const struct NativeTrackRegistry *tracks,
                           bool resume, MusicAdmit admit)
{
	char key[TARGET_BYTES];
	if (!admit || !Load() || !TargetKey(key, target)) { return false; }
	struct Assignment *r = *Find(key);
	if (!r || !r->count || (resume && r->last == SIZE_MAX)) { return false; }
	unsigned trackGeneration = NativeTrackLibrary_Generation();
	unsigned importGeneration = MusicImport_Generation();
	if (!s_catalogReady || s_trackGeneration != trackGeneration ||
	    s_importGeneration != importGeneration)
	{
		s_catalogReady = NativeMusicLibrary_Load(&s_catalog, tracks);
		if (!s_catalogReady) { return false; }
		s_trackGeneration = trackGeneration;
		s_importGeneration = importGeneration;
	}
	if (resume) { return TryItem(r, r->last, admit); }
	size_t last = r->last;
	r->last = SIZE_MAX;
	if (r->count == 1) { return TryItem(r, 0, admit); }
	size_t *order = SDL_malloc(r->count * sizeof(*order));
	if (!order) { return false; }
	if (!s_random) { s_random = SDL_GetPerformanceCounter(); }
	for (size_t i = 0; i < r->count; i++)
	{
		size_t j = (size_t)SDL_rand_r(&s_random, (Sint32)(i + 1));
		if (i != j) { order[i] = order[j]; }
		order[j] = i;
	}
	/* Prefer a different composition, then a different version of the
	 * previous composition, then the previous entry as a last resort. */
	bool ok = false;
	for (int pass = 0; !ok && pass < 3; pass++)
	{
		for (size_t i = 0; i < r->count; i++)
		{
			size_t j = order[i];
			int priority = last == j ? 2 : last != SIZE_MAX && r->items[last].song == r->items[j].song ? 1 : 0;
			if (priority == pass && TryItem(r, j, admit)) { ok = true; break; }
		}
	}
	SDL_free(order);
	return ok;
}
