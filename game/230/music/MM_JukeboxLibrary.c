static const int s_jukeCategories[] = {
	LNG_EXPANDED_JB_ALL, LNG_EXPANDED_JB_LEVEL, LNG_EXPANDED_JB_HUB,
	LNG_EXPANDED_JB_BOSS, LNG_EXPANDED_JB_MENU, LNG_EXPANDED_JB_SCENE, LNG_EXPANDED_CHARACTERS_SOURCE_CUSTOM,
	LNG_BONUS_ROUND, LNG_EXPANDED_JB_DEATH_ROUTE, LNG_EXPANDED_JB_INVINCIBILITY,
};
static const int s_jukeOrigins[] = {
	LNG_EXPANDED_TRACKS_RETAIL, LNG_EXPANDED_ADVENTURE_RANDOMIZE_POOL_CUSTOM, LNG_EXPANDED_JB_LIBRARY, LNG_EXPANDED_JB_EXTRA,
};

static struct JukeBrowser *Juke_Browser(void)
{
	return &s_juke.browsers[s_juke.page == JB_BANKS];
}

static enum JukeSource Juke_Source(const struct MusicSource *source)
{
	if (source->origin == MUSIC_TRACK) { return JB_TRACKS; }
	if (source->origin == MUSIC_FILE) { return JB_LIBRARY; }
	return source->game && strcmp(source->game, "CTR") ? JB_EXTRA : JB_RETAIL;
}

static const char *Juke_Origin(const struct MusicSource *source)
{
	return source->game ? source->game : LANG_GetString(s_jukeOrigins[Juke_Source(source)]);
}

static void Juke_Roms(void)
{
	for (size_t i = 0; i < s_juke.catalog.count; i++)
	{
		for (const struct MusicSource *src = s_juke.catalog.songs[i].sources; src; src = src->next)
		{
			if (Juke_Source(src) != JB_EXTRA) { continue; }
			int j = 0;
			while (j < s_juke.romCount && strcmp(src->game, s_juke.roms[j])) { j++; }
			if (j < s_juke.romCount) { continue; }
			const char **roms = SDL_realloc(s_juke.roms, (j + 1) * sizeof(*roms));
			if (!roms) { s_juke.message = LNG_EXPANDED_JB_FAILED; return; }
			s_juke.roms = roms;
			roms[s_juke.romCount++] = src->game;
		}
	}
}

static const struct MusicBank *Juke_Bank(uint64_t id)
{
	for (size_t i = 0; i < s_juke.catalog.bankCount; i++)
	{
		const struct MusicBank *bank = &s_juke.catalog.banks[i];
		if (bank->id == id) { return bank; }
	}
	return NULL;
}

static const char *Juke_BankName(const struct MusicBank *bank)
{
	return bank->name ? bank->name : s_juke.catalog.songs[bank->songIndex].sources->name;
}

static const char *Juke_BankLabel(uint64_t id)
{
	if (!id) { return LANG_GetString(LNG_EXPANDED_CONFIG_ORIGINAL); }
	if (id == MUSIC_BANK_RANDOM) { return LANG_GetString(LNG_EXPANDED_RANDOM); }
	const struct MusicBank *bank = Juke_Bank(id);
	return bank ? Juke_BankName(bank) : LANG_GetString(LNG_EXPANDED_ROM_MISSING);
}

static uint64_t Juke_BankChoice(int row)
{
	return row - Juke_Browser()->headers == JB_BANK_RANDOM ? MUSIC_BANK_RANDOM : 0;
}

static int Juke_FirstSong(void)
{
	return Juke_Browser()->headers + (s_juke.page == JB_BANKS ? JB_BANK_CHOICES : s_juke.custom);
}

static const struct MusicSource *Juke_Matches(const struct MusicEntry *song, const struct JukeBrowser *browser)
{
	for (const struct MusicSource *src = song->sources; src; src = src->next)
	{
		if (Juke_Source(src) != browser->source) { continue; }
		if (browser->source != JB_EXTRA ||
		    (browser->rom < s_juke.romCount && !strcmp(src->game, s_juke.roms[browser->rom]))) { return src; }
	}
	return NULL;
}

static void Juke_Filter(enum JukePage page)
{
	s_juke.page = page;
	s_juke.pending = 0;
	bool banks = page == JB_BANKS;
	struct JukeBrowser *b = Juke_Browser();
	struct JukePosition *position = &b->positions[b->source];
	bool categories = b->source == JB_RETAIL || b->source == JB_EXTRA;
	b->headers = 0;
	b->fields[b->headers++] = JB_ORIGIN;
	if (b->source == JB_EXTRA) { b->fields[b->headers++] = JB_ROM; }
	if (categories) { b->fields[b->headers++] = JB_CATEGORY; }
	if (!banks && !s_juke.editing) { b->fields[b->headers++] = JB_FONT; }

	struct MusicCatalog *c = &s_juke.catalog;
	s_juke.count = 0;
	b->categoryCount = 1;
	if (s_juke.capacity < c->count)
	{
		struct JukeVisible *rows = SDL_realloc(s_juke.visible, c->count * sizeof(*rows));
		if (!rows) { s_juke.message = LNG_EXPANDED_JB_FAILED; return; }
		s_juke.visible = rows;
		s_juke.capacity = c->count;
	}
	bool available[len(s_jukeCategories)] = {true};
	for (size_t i = 0; i < c->count; i++)
	{
		const struct MusicEntry *song = &c->songs[i];
		if (banks && !song->bankId) { continue; }
		const struct MusicSource *src = Juke_Matches(song, b);
		if (!src) { continue; }
		const struct MusicBank *bank = banks ? Juke_Bank(song->bankId) : NULL;
		if (banks && !bank) { continue; }
		int category = (bank ? bank->category : song->category) + 1;
		available[category] = true;
		s_juke.visible[s_juke.count++] = (struct JukeVisible){
			.song = i, .source = src, .category = category, .name = bank ? Juke_BankName(bank) : src->name};
	}
	if (!available[position->category]) { position->category = 0; }
	b->categoryCount = 0;
	for (int i = 0; i < (int)len(available); i++)
	{
		if (available[i]) { b->categories[b->categoryCount++] = i; }
	}
	size_t shown = 0;
	for (size_t i = 0; i < s_juke.count && shown < (size_t)(INT16_MAX - Juke_FirstSong()); i++)
	{
		struct JukeVisible row = s_juke.visible[i];
		const struct MusicEntry *song = &c->songs[row.song];
		if (position->category && position->category != row.category) { continue; }
		if (banks)
		{
			size_t j = 0;
			while (j < shown && c->songs[s_juke.visible[j].song].bankId != song->bankId) { j++; }
			if (j < shown) { continue; }
		}
		s_juke.visible[shown++] = row;
	}
	s_juke.count = shown;
	if (position->index >= (int)shown) { position->index = 0; }
	struct JukeList *list = &s_juke.lists[page];
	if (list->row >= Juke_FirstSong() + (int)shown) { *list = (struct JukeList){0}; }
}
