static const int s_lapLabels[] = {LNG_EXPANDED_CONFIG_FPS_AUTO, LNG_EXPANDED_JB_UNCHANGED, LNG_EXPANDED_TRACKS_CUSTOM};

static void Juke_DrawRow(const void *context, int row, int y, bool selected, u32 *ot)
{
	(void)context;
	(void)selected;
	char text[JB_NAME] = {0}, value[32] = {0};
	const char *label = text, *right = value;
	bool enabled = true;
	switch (s_juke.page)
	{
	case JB_TARGETS: case JB_EDIT:
		if (s_juke.page == JB_TARGETS && !row)
		{
			label = LANG_GetString(LNG_EXPANDED_JB_CATEGORY);
			right = LANG_GetString(s_jukeGroups[s_juke.group]);
		}
		else if (!row) { label = LANG_GetString(LNG_EXPANDED_JB_ADD); }
		else if (s_juke.page == JB_EDIT && row == Juke_Rows() - 1) { label = LANG_GetString(LNG_MEMCARD_SAVE_ACTION); }
		else if (s_juke.page == JB_EDIT && row == Juke_Rows() - 2)
		{
			label = LANG_GetString(LNG_EXPANDED_JB_RESET);
			enabled = s_juke.draft.count != 0;
		}
		else
		{
			const struct JukeSummary *summary = &s_juke.summaries[row % len(s_juke.summaries)];
			label = summary->name;
			right = summary->value;
			if (s_juke.page == JB_EDIT && *summary->origin)
			{
				DecalFont_DrawLineOT((char *)summary->origin, FULLSCREEN_MENU_LABEL_X + FULLSCREEN_MENU_ROW_PADDING,
				                     y + FULLSCREEN_MENU_ROW_SPACING, FONT_SMALL, WHITE, ot);
			}
		}
		break;
	case JB_SONGS: case JB_BANKS:
	{
		const struct JukeBrowser *b = Juke_Browser();
		if (row < b->headers)
		{
			switch (b->fields[row])
			{
			case JB_ORIGIN:
				label = LANG_GetString(LNG_EXPANDED_CHARACTERS_VOICE_SOURCE);
				right = LANG_GetString(s_jukeOrigins[b->source]);
				break;
			case JB_ROM:
				label = LANG_GetString(LNG_EXPANDED_JB_ROM);
				right = s_juke.romCount ? s_juke.roms[b->rom] : "-";
				break;
			case JB_CATEGORY:
				label = LANG_GetString(LNG_EXPANDED_JB_CATEGORY);
				right = LANG_GetString(s_jukeCategories[b->positions[b->source].category]);
				break;
			case JB_FONT:
				label = LANG_GetString(LNG_EXPANDED_JB_BANKS);
				enabled = !s_juke.selection.song || *s_juke.bankName;
				right = enabled ? (*s_juke.bankName ? s_juke.bankName : LANG_GetString(LNG_EXPANDED_CONFIG_ORIGINAL)) : s_juke.format;
				break;
			case JB_FIELDS: break;
			}
		}
		else if (row < Juke_FirstSong())
		{
			label = s_juke.page == JB_BANKS ? Juke_BankLabel(Juke_BankChoice(row)) : LANG_GetString(LNG_EXPANDED_JB_IMPORT);
			enabled = s_juke.scan == MUSIC_READY;
		}
		else { Juke_Name(text, s_juke.visible[row - Juke_FirstSong()].name); }
		break;
	}
	case JB_FINAL: label = LANG_GetString(s_lapLabels[row]); break;
	case JB_DETAIL:
	{
		row = Juke_DetailRow(row);
		static const int keys[] = {LNG_EXPANDED_TRACKS_MUSIC_TRACK, LNG_EXPANDED_CHARACTERS_VOICE_SOURCE, LNG_EXPANDED_JB_BANKS,
		                           LNG_EXPANDED_JB_MAP, LNG_EXPANDED_JB_CHANGE, LNG_FINAL_LAP, LNG_EXPANDED_CONFIRM};
		label = LANG_GetString(keys[row]);
		if (row == JB_SONG) { right = s_juke.songName; enabled = false; }
		if (row == JB_SOURCE) { right = s_juke.origin; enabled = false; }
		if (row == JB_BANK)
		{
			enabled = *s_juke.bankName != 0;
			right = enabled ? s_juke.bankName : s_juke.format;
		}
		if (row == JB_MAPPING) { enabled = s_juke.toneCount != 0; }
		if (row == JB_LAP)
		{
			int choice = Juke_LapChoice();
			right = choice == JB_CUSTOM ? s_juke.finalName : LANG_GetString(s_lapLabels[choice]);
		}
		if (row == JB_USE) { enabled = s_juke.prepared; }
		break;
	}
	case JB_MAP:
	{
		if (!row) { label = LANG_GetString(LNG_EXPANDED_ADVENTURE_RANDOMIZE); break; }
		struct MusicMapping m = s_juke.mappings[row - 1];
		snprintf(text, sizeof(text), "%c%u", m.pair.from.drum ? 'D' : 'M', m.pair.from.index);
		snprintf(value, sizeof(value), "%c%u %s", m.pair.to.drum ? 'D' : 'M', m.pair.to.index, m.manual ? "+" : m.uncertain ? "?" : "");
		break;
	}
	case JB_CLOSED: case JB_PAGES: return;
	}
	FullScreenMenu_DrawRowLabelEnabled(label, enabled, y, ot);
	if (*right) { ContentMenu_DrawValue(right, y, ot); }
}

static void Juke_Draw(void)
{
	struct GameTracker *g = sdata->gGT;
	u32 *ot = g->backBuffer->otMem.uiOT;
	struct JukeList *list = &s_juke.lists[s_juke.page];
	int rows = Juke_Rows();
	const char *title = LANG_GetString(s_juke.page == JB_TARGETS ? LNG_EXPANDED_JB_TARGETS : LNG_EXPANDED_JB_BOX);
	char action[JB_NAME];
	const char *prompt = NULL;
	const char *above = NULL;
	char heading[JB_NAME];
	if (s_juke.page == JB_TARGETS && rows == 1) { prompt = LANG_GetString(LNG_EXPANDED_JB_EMPTY); }
	else if (s_juke.page == JB_EDIT)
	{
		ContentText_Fit(heading, sizeof(heading), s_juke.targetName, FULLSCREEN_MENU_CONTENT_W, FONT_BIG);
		title = heading;
		if (list->row > 0 && list->row <= (int)s_juke.draft.count)
		{
			snprintf(action, sizeof(action), "[ - %.100s", LANG_GetString(LNG_EXPANDED_CUPS_REMOVE));
			prompt = action;
		}
		else if (!s_juke.draft.count) { prompt = LANG_GetString(LNG_EXPANDED_CONFIG_ORIGINAL); }
	}
	else if (s_juke.page == JB_FINAL || (s_juke.page == JB_DETAIL && s_juke.mainSong.song)) { title = LANG_GetString(LNG_FINAL_LAP); }
	else if (s_juke.page == JB_DETAIL) { title = LANG_GetString(LNG_EXPANDED_JB_DETAILS); }
	else if (s_juke.page == JB_MAP)
	{
		title = LANG_GetString(LNG_EXPANDED_JB_MAP);
		prompt = s_juke.songName;
		snprintf(action, sizeof(action), "[ - %.100s", LANG_GetString(LNG_EXPANDED_CONFIG_FPS_AUTO));
		above = action;
	}
	else if (s_juke.page == JB_SONGS || s_juke.page == JB_BANKS)
	{
		if (s_juke.page == JB_BANKS) { title = LANG_GetString(LNG_EXPANDED_JB_BANKS); }
		else if (s_juke.editing) { title = LANG_GetString(LNG_EXPANDED_JB_PICK); }
		if (!s_juke.count) { prompt = LANG_GetString(LNG_EXPANDED_JB_EMPTY); }
		else if (s_juke.selection.song)
		{
			prompt = s_juke.credit;
			above = s_juke.songName;
			if (!s_juke.editing && s_juke.page == JB_SONGS && s_juke.toneCount)
			{
				snprintf(action, sizeof(action), "%.75s  [ - %.38s", s_juke.credit, LANG_GetString(LNG_EXPANDED_JB_MAP));
				prompt = action;
			}
		}
	}
	if (s_juke.scan == MUSIC_SCANNING && s_juke.page != JB_TARGETS) { FullScreenMenu_DrawPrompt(LANG_GetString(LNG_LOADING), ot); }
	else if (s_juke.message) { FullScreenMenu_DrawPrompt(LANG_GetString(s_juke.message), ot); }
	else if (prompt && *prompt) { FullScreenMenu_DrawPromptLines(prompt, above, ot); }
	int pinned = Juke_PinnedRows();
	if (pinned)
	{
		int doubleRows = s_juke.page == JB_EDIT ? (int)s_juke.draft.count : 0;
		int layout = FullScreenMenu_VisibleRows(rows + doubleRows);
		FullScreenMenu_DrawTitle(title, layout, 0, ot);
		FullScreenMenu_DrawPinnedRows(pinned, doubleRows, &list->scroll, rows, list->row, Juke_DrawRow, NULL, g, ot);
		FullScreenMenu_DrawFrame(layout);
	}
	else { FullScreenMenu_DrawScreen(title, 0, &list->scroll, rows, list->row, Juke_DrawRow, NULL, g, ot); }
}
