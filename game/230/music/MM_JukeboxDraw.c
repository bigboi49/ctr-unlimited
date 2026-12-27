static void Juke_DrawRow(const void *context, int row, int y, bool selected, u32 *ot)
{
	(void)context;
	(void)selected;
	char text[JB_NAME] = {0}, value[32] = {0};
	const char *label = text, *right = value;
	bool enabled = true;
	switch (s_juke.page)
	{
	case JB_TARGETS:
		Juke_Target(row, text);
		break;
	case JB_EDIT:
		if (!row) { label = LANG_GetString(s_jukeModes[s_juke.draft.mode]); }
		else if (row == Juke_Rows() - 1) { label = LANG_GetString(LNG_EXPANDED_JB_SAVE); }
		else if ((size_t)row > s_juke.draft.count) { label = LANG_GetString(LNG_EXPANDED_JB_ADD); }
		else
		{
			label = s_juke.itemNames[row - 1];
		}
		break;
	case JB_SONGS: case JB_BANKS:
		if (row == JB_TAB) { label = LANG_GetString(s_juke.page == JB_SONGS ? LNG_EXPANDED_JB_SONGS : LNG_EXPANDED_JB_BANKS); right = "L1 / R1"; }
		else if (row == JB_FIRST && row < Juke_FirstSong()) { label = LANG_GetString(LNG_EXPANDED_JB_IMPORT); enabled = s_juke.scan == MUSIC_READY; }
		else if (row < JB_FIRST)
		{
			int filter = s_juke.filters[row];
			label = LANG_GetString(LNG_EXPANDED_JB_GAME + row - JB_GAME);
			if (row == JB_GAME) { right = filter ? s_jukeGames[filter - 1] : LANG_GetString(LNG_EXPANDED_JB_ALL); }
			else { FullScreenMenu_DrawRowValue(&s_jukeChoices[row], filter, y, ot); }
		}
		else
		{
			Juke_Name(text, s_juke.visible[row - Juke_FirstSong()].source->name);
		}
		break;
	case JB_DETAIL:
	{
		static const int keys[] = {LNG_EXPANDED_JB_PLAY, LNG_EXPANDED_JB_BANKS, LNG_EXPANDED_JB_MAP, LNG_EXPANDED_JB_USE};
		label = LANG_GetString(keys[row]);
		if (row == JB_BANK)
		{
			enabled = *s_juke.bankName != 0;
			if (!enabled) { right = s_juke.format; }
		}
		if (row == JB_MAPPING) { enabled = s_juke.toneCount != 0; }
		if (row == JB_USE) { enabled = s_juke.prepared; }
		break;
	}
	case JB_MAP:
	{
		struct MusicMapping m = s_juke.mappings[row];
		snprintf(text, sizeof(text), "%c%u", m.pair.from.drum ? 'D' : 'M', m.pair.from.index);
		snprintf(value, sizeof(value), "%c%u %s", m.pair.to.drum ? 'D' : 'M', m.pair.to.index, m.manual ? "+" : m.uncertain ? "?" : "");
		break;
	}
	case JB_CLOSED: case JB_PAGES: return;
	}
	FullScreenMenu_DrawRowLabelEnabled(label, enabled, y, ot);
	if (*right) { FullScreenMenu_DrawValueText(right, y, ot); }
}

static void Juke_Draw(void)
{
	struct GameTracker *g = sdata->gGT;
	u32 *ot = g->backBuffer->otMem.uiOT;
	struct JukeList *list = &s_juke.lists[s_juke.page];
	int rows = Juke_Rows();
	FullScreenMenu_FollowScroll(&list->scroll, &list->row, rows);
	const char *title = LANG_GetString(s_juke.page == JB_TARGETS ? LNG_EXPANDED_JB_TARGETS : LNG_EXPANDED_JB_BOX);
	char action[JB_NAME];
	const char *prompt = NULL;
	const char *above = NULL;
	if (s_juke.page == JB_EDIT)
	{
		prompt = action;
		above = s_juke.targetName;
		if (list->row > 0 && list->row < rows - 1 && list->row <= (int)s_juke.draft.count)
		{
			snprintf(action, sizeof(action), "[ - %.100s", LANG_GetString(LNG_EXPANDED_JB_REMOVE));
		}
		else { snprintf(action, sizeof(action), "< %.110s >", LANG_GetString(s_jukeModes[s_juke.draft.mode])); }
	}
	else if (s_juke.page == JB_DETAIL || s_juke.page == JB_MAP)
	{
		prompt = s_juke.songName;
		above = s_juke.page == JB_MAP ? "[ - AUTO" : *s_juke.bankName ? s_juke.bankName : s_juke.format;
	}
	else if (s_juke.page == JB_SONGS || s_juke.page == JB_BANKS)
	{
		title = LANG_GetString(s_juke.page == JB_SONGS ? LNG_EXPANDED_JB_SONGS : LNG_EXPANDED_JB_BANKS);
		if (!s_juke.count) { prompt = LANG_GetString(LNG_EXPANDED_JB_EMPTY); }
		else if (list->row >= Juke_FirstSong())
		{
			const struct MusicSource *src = s_juke.visible[list->row - Juke_FirstSong()].source;
			prompt = src->game ? src->game : LANG_GetString(s_jukeOrigins[src->origin + 1]);
		}
	}
	if (s_juke.scan == MUSIC_SCANNING && s_juke.page != JB_TARGETS) { FullScreenMenu_DrawPrompt(LANG_GetString(LNG_LOADING), ot); }
	else if (s_juke.message) { FullScreenMenu_DrawPrompt(LANG_GetString(s_juke.message), ot); }
	else if (prompt && *prompt) { FullScreenMenu_DrawPromptLines(prompt, above, ot); }
	FullScreenMenu_DrawScreen(title, 0, &list->scroll, rows, list->row, Juke_DrawRow, NULL, g, ot);
}
