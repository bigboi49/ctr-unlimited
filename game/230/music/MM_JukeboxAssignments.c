enum JukeGroup { JB_MENUS, JB_RACES, JB_ARENAS, JB_HUBS, JB_BOSSES, JB_CUSTOM_TRACKS };

static const int s_jukeGroups[] = {
	LNG_EXPANDED_JB_MENUS, LNG_EXPANDED_CONTENT_TRACKS, LNG_EXPANDED_JB_ARENAS,
	LNG_EXPANDED_JB_HUBS, LNG_EXPANDED_ADVENTURE_RANDOMIZE_BOSSES, LNG_EXPANDED_ADVENTURE_RANDOMIZE_POOL_CUSTOM,
};

static const struct
{
	int first, last;
} s_jukeLevels[] = {
	[JB_MENUS] = {MAIN_MENU_LEVEL, MAIN_MENU_LEVEL},
	[JB_RACES] = {DINGO_CANYON, TURBO_TRACK},
	[JB_ARENAS] = {NITRO_COURT, LAB_BASEMENT},
	[JB_HUBS] = {GEM_STONE_VALLEY, CITADEL_CITY},
};

static int Juke_TargetCount(void)
{
	if (s_juke.group == JB_BOSSES) { return len(data.lng_challenge); }
	if (s_juke.group == JB_CUSTOM_TRACKS) { return (int)NativeTrackRegistry_Count(NativeTrackLibrary_Current()); }
	return s_jukeLevels[s_juke.group].last - s_jukeLevels[s_juke.group].first + 1;
}

static const struct NativeTrackMetadata *Juke_CustomTarget(int row)
{
	return NativeTrackRegistry_Get(NativeTrackLibrary_Current(), NATIVE_TRACK_CUSTOM_ID_BASE + row - 1);
}

static struct MusicTarget Juke_Target(int row, char *name)
{
	int index = row - 1;
	struct MusicTarget target = {.boss = -1};
	const char *label = NULL;
	if (s_juke.group == JB_BOSSES)
	{
		target.boss = index;
		label = LANG_GetString(data.lng_challenge[index]);
	}
	else if (s_juke.group == JB_CUSTOM_TRACKS)
	{
		const struct NativeTrackMetadata *track = Juke_CustomTarget(row);
		if (track) { target.track = track->identity; label = track->title; }
	}
	else
	{
		target.level = s_jukeLevels[s_juke.group].first + index;
		label = s_juke.group == JB_MENUS ? LANG_GetString(LNG_EXPANDED_JB_MENU) :
		    sdata->lngStrings[data.metaDataLEV[target.level].name_LNG];
	}
	if (name) { Juke_Name(name, label); }
	return target;
}

static const struct MusicEntry *Juke_AssignedName(char *out, const struct MusicSelection *item)
{
	const struct MusicEntry *song = Juke_Song(item->song);
	const char *name = LANG_GetString(s_juke.scan == MUSIC_SCANNING ? LNG_LOADING : LNG_EXPANDED_ROM_MISSING);
	if (song && MusicAssignments_Available(&s_juke.catalog, item)) { name = song->sources->name; }
	Juke_Name(out, name);
	return song;
}

static void Juke_Summary(int row, struct JukeSummary *summary)
{
	summary->row = row;
	if (s_juke.page == JB_TARGETS)
	{
		struct MusicTarget target = Juke_Target(row, summary->name);
		struct MusicRule rule = MusicAssignments_Get(target);
		if (rule.count > 1)
		{
			snprintf(summary->value, sizeof(summary->value), "%.100s (%zu)", LANG_GetString(LNG_EXPANDED_JB_POOL), rule.count);
		}
		else if (rule.count) { Juke_AssignedName(summary->value, rule.items); }
		else { Juke_Name(summary->value, LANG_GetString(LNG_EXPANDED_JB_ORIGINAL)); }
	}
	else
	{
		const struct MusicSelection *item = &s_juke.draft.items[row - 1];
		const struct MusicEntry *song = Juke_AssignedName(summary->name, item);
		const char *value = !song ? "" : song->bankId ? Juke_BankLabel(item->bank) : s_jukeFormats[song->format];
		Juke_Name(summary->value, value);
	}
	ContentText_Trim(summary->name, FULLSCREEN_MENU_CONTENT_W / 2 - 3 * FULLSCREEN_MENU_ROW_PADDING, FONT_SMALL);
}

// Keep only the rows visible on screen. Menu rendering never loads assignment data.
static void Juke_PrepareSummaries(const struct JukeList *list, int rows)
{
	int start = list->scroll.offset + 1;
	int count = s_juke.page == JB_TARGETS ? rows - 1 : (int)s_juke.draft.count;
	int end = SDL_min(count, FullScreenMenu_VisibleEnd(&list->scroll, rows) - 1);
	for (int row = start; row <= end; row++)
	{
		struct JukeSummary *summary = &s_juke.summaries[row % len(s_juke.summaries)];
		if (summary->row != row) { Juke_Summary(row, summary); }
	}
}

static bool Juke_PreviewTarget(int row)
{
	struct MusicTarget target = Juke_Target(row, NULL);
	if (Juke_PreviewRule(&s_juke.catalog, MusicAssignments_Get(target), NULL)) { return true; }
	if (target.boss >= 0)
	{
		for (size_t i = 0; i < s_juke.catalog.count; i++)
		{
			const struct MusicEntry *song = &s_juke.catalog.songs[i];
			for (const struct MusicSource *src = song->sources; src; src = src->next)
			{
				if (!src->howl || src->song != HOWL_SONG_BOSS_RACE) { continue; }
				struct MusicSelection item = {.song = song->id};
				return Juke_PreviewRule(&s_juke.catalog, (struct MusicRule){&item, 1}, NULL);
			}
		}
		return false;
	}
	if (target.track) { Juke_PreviewLocal(Juke_CustomTarget(row)); }
	else { MusicPreview_Request(target.level, NULL); }
	return true;
}

static void Juke_PreviewAssignment(int row)
{
	if (s_juke.page == JB_EDIT && row > (int)s_juke.draft.count)
	{
		s_juke.pending = 0;
		return;
	}
	if (!Juke_PreviewDue(row)) { return; }
	if (s_juke.page == JB_EDIT)
	{
		s_juke.item = row - 1;
		Juke_Select(s_juke.draft.items[s_juke.item], NULL);
		return;
	}
	if (Juke_PreviewTarget(row)) { s_juke.preview = true; }
	else { Juke_PreviewFailed(); }
}

static void Juke_TargetInput(int row, bool confirm, u32 buttons)
{
	if (!row)
	{
		const struct FullScreenMenu_Row category = {.kind = FULLSCREEN_ROW_CHOICE, .numChoices = len(s_jukeGroups)};
		if (Juke_ChangeChoice(&category, &s_juke.group, buttons, confirm)) { SDL_zeroa(s_juke.summaries); }
	}
	else if (confirm)
	{
		char name[JB_NAME];
		struct MusicTarget target = Juke_Target(row, name);
		Juke_Edit(target, name);
	}
}
