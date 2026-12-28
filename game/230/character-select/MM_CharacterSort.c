// Included by MM_CharactersExpanded.c. Both grids use the same per-player pickers.
#include "../menu-helpers/MM_ChoicePicker.c"
#include <game/RectMenuFrame.h>

static void MM_CharacterSort_ActivateLists(void)
{
	if (s_expandedActive) { return; }
	for (int i = 0; i < GAME_TRACKER->numPlyrNextGame; i++)
	{
		int position = MM_CharactersExpanded_FamilyPosition(i, MM_Characters_HoveredEntry(i));
		s_expandedPlayers[i].cursor = position;
		MM_CharactersExpanded_SetCursor(i, position);
	}
	s_expandedActive = true;
}

static bool MM_CharacterSort_Apply(int index, struct CharacterFilter filter)
{
	struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[index];
	if (!s_expandedActive && filter.order == CHARACTER_SORT_DEFAULT && !filter.source &&
	    !filter.engine && !filter.author && !filter.favorites) { return true; }
	int count = CharacterSort_Prepare(s_sortItems, s_expandedCount, &filter, s_sortKeys);
	if (!count) { return false; }
	MM_CharacterSort_ActivateLists();
	player->filter = filter;
	player->count = count;
	if (!CharacterSort_UpdateEntries(player->entries, &player->cursor, s_sortKeys, count))
	{
		sdata->selectedEngineClass[index] = 0;
	}
	struct CharacterSelectList list = MM_CharactersExpanded_List(index);
	if (player->skinsOpen)
	{
		list.count = count;
	}
	player->firstRow = CharacterSelectList_ScrollTo(&list, player->firstRow, player->cursor);
	return true;
}

static void MM_CharacterSort_Favorite(int entry)
{
	if (entry < 0 || entry >= CHARACTER_SELECT_RETAIL_SLOT_COUNT + s_characterSelectCustomCount) { return; }
	struct CharacterSortItem *item = s_expandedFamilies[entry].item;
	if (!item) { return; }
	if (!NativeCharacterFavorites_Set(entry, item->identity, !item->favorite)) { return; }
	item->favorite = !item->favorite;
	for (int i = 0; i < GAME_TRACKER->numPlyrNextGame; i++)
	{
		struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[i];
		struct CharacterFilter filter = player->filter;
		if (filter.favorites || filter.order == CHARACTER_SORT_FAVORITES)
		{
			// Keep even a confirmed selection visible when its star is removed.
			if (!item->favorite && player->entries[player->cursor] == entry) { filter.favorites = false; }
			MM_CharacterSort_Apply(i, filter);
		}
		player->picker.empty = false;
	}
}

static int MM_CharacterSort_Count(const struct CharacterPicker *picker)
{
	return CharacterPicker_Count(picker->page, NUM_CLASSES, s_sortAuthorCount);
}

static void MM_CharacterSort_Input(int index)
{
	struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[index];
	struct CharacterPicker *picker = &player->picker;
	if (MM_Characters_IsConfirmed(index)) { return; }
	u32 taps = MM_GAME_BUTTON_TAPS[index];
	if (!taps) { return; }
	if (picker->page == CHAR_PICK_CLOSED)
	{
		if (taps & BTN_SQUARE_one)
		{
			int parent = s_expandedActive ? player->entries[player->cursor] : MM_Characters_HoveredEntry(index);
			MM_CharacterSort_Favorite(parent);
			MM_GAME_BUTTON_TAPS[index] = 0;
			OtherFX_Play(1, 1);
			return;
		}
		if (player->skinsOpen || !(taps & (BTN_L2 | BTN_R2))) { return; }
		CharacterPicker_Open(picker, (taps & BTN_L2) ? CHAR_PICK_ORDER : CHAR_PICK_FILTERS, &player->filter);
		MM_GAME_BUTTON_TAPS[index] = 0;
		OtherFX_Play(1, 1);
		return;
	}

	MM_GAME_BUTTON_TAPS[index] = 0;
	// Circle confirms on this screen, just like Cross.
	if (taps & BTN_CIRCLE) { taps = (taps & ~BTN_CIRCLE) | BTN_CROSS_one; }
	if (taps & (BTN_L2 | BTN_R2)) { taps = BTN_TRIANGLE; }
	if (taps & (BTN_UP | BTN_DOWN)) { picker->empty = false; }
	enum ChoicePickerResult result = ChoicePicker_Update(&picker->selected, MM_CharacterSort_Count(picker), taps);
	if (result == CHOICE_PICKER_CANCEL)
	{
		CharacterPicker_Back(picker);
		OtherFX_Play(2, 1);
	}
	else if (result == CHOICE_PICKER_CONFIRM)
	{
		struct CharacterFilter next = player->filter;
		if (CharacterPicker_Choose(picker, &next))
		{
			if (!MM_CharacterSort_Apply(index, next))
			{
				picker->empty = true;
				OtherFX_Play(2, 1);
				return;
			}
			if (index == 0 && picker->page == CHAR_PICK_ORDER && g_config.characterSortOrder != next.order)
			{
				g_config.characterSortOrder = next.order;
				NativeConfig_Save();
			}
			CharacterPicker_Back(picker);
		}
		OtherFX_Play(1, 1);
	}
}

static const char *MM_CharacterSort_Title(enum CharacterPickerPage page)
{
	static const int titles[] = {
		[CHAR_PICK_ORDER] = LNG_EXPANDED_CONFIG_CHARACTER_SORT,
		[CHAR_PICK_FILTERS] = LNG_EXPANDED_CHARACTER_FILTERS,
		[CHAR_PICK_SOURCE] = LNG_EXPANDED_SORT_SOURCE,
		[CHAR_PICK_ENGINE] = LNG_EXPANDED_SORT_ENGINE,
		[CHAR_PICK_AUTHOR] = LNG_EXPANDED_TRACKS_AUTHOR,
		[CHAR_PICK_FAVORITE] = LNG_EXPANDED_SORT_FAV_ONLY,
		[CHAR_PICK_RESET] = LNG_EXPANDED_SORT_RESET
	};
	return LANG_GetString(titles[page]);
}

static const char *MM_CharacterSort_Option(enum CharacterPickerPage page, int row)
{
	switch (page)
	{
	case CHAR_PICK_ORDER: return LANG_GetString(g_characterSortValues[row].lngKey);
	case CHAR_PICK_FILTERS: return MM_CharacterSort_Title(CHAR_PICK_SOURCE + row);
	case CHAR_PICK_SOURCE:
		if (row == CHARACTER_SOURCE_CUSTOM) { return LANG_GetString(LNG_EXPANDED_CHARACTERS_SOURCE_CUSTOM); }
		if (row == CHARACTER_SOURCE_RETAIL) { return LANG_GetString(LNG_EXPANDED_CONFIG_ORIGINAL); }
		break;
	case CHAR_PICK_ENGINE:
		if (row) { return UI_EngineStats_ClassName(row - 1); }
		break;
	case CHAR_PICK_AUTHOR:
		if (row) { return s_sortAuthors[row]; }
		break;
	case CHAR_PICK_FAVORITE: return LANG_GetString(row ? LNG_EXPANDED_TRACKS_YES : LNG_EXPANDED_TRACKS_NO);
	case CHAR_PICK_CLOSED:
	case CHAR_PICK_RESET: break;
	}
	return LANG_GetString(LNG_EXPANDED_SORT_ALL);
}

static const char *MM_CharacterSort_Label(const void *context, int row)
{
	const struct MM_CharactersExpandedPlayer *player = context;
	return MM_CharacterSort_Option(player->picker.page, row);
}

static const char *MM_CharacterSort_FilterValue(const void *context, int row)
{
	const struct MM_CharactersExpandedPlayer *player = context;
	enum CharacterPickerPage page = CHAR_PICK_SOURCE + row;
	if (page == CHAR_PICK_RESET) { return NULL; }
	return MM_CharacterSort_Option(page, CharacterPicker_Current(page, &player->filter));
}

static void MM_CharacterSort_DrawFavorite(int entry, RECT cell, const struct MM_CharacterIconLayout *layout)
{
	const struct CharacterSortItem *item = s_expandedFamilies ? s_expandedFamilies[entry].item : NULL;
	if (item && item->favorite)
	{
		MM_IconFrame_Inset(&cell, layout->side, layout->top);
		DecalFont_DrawLine("+", cell.x + cell.w, cell.y, FONT_SMALL, JUSTIFY_RIGHT | ORANGE);
	}
}


static void MM_CharacterSort_Draw(int index)
{
	const struct CharacterPicker *picker = &s_expandedPlayers[index].picker;
	const SVec2 pos = MM_ACTIVE_CHARACTER_SELECT_WINDOW_POS[index];
	const bool compact = GAME_TRACKER->numPlyrNextGame >= 3;
	const struct ChoicePickerLayout layout = {
		.centerX = pos.x + MM_CHARACTER_SELECT_WINDOW_WIDTH / 2,
		.centerY = pos.y + MM_CHARACTER_SELECT_WINDOW_HEIGHT / 2,
		.width = MM_CHARACTER_SELECT_WINDOW_WIDTH - 2 * RECTMENU_FRAME_SIDE,
		.scale = compact ? FP(0.5) : FP(0.625),
		.visibleRows = CHARACTER_SORT_COUNT,
		.scrollLabels = picker->page == CHAR_PICK_AUTHOR,
		.value = picker->page == CHAR_PICK_FILTERS ? MM_CharacterSort_FilterValue : NULL,
	};
	char title[NATIVE_CHARACTER_TEXT_BYTES];
	snprintf(title, sizeof(title), "%s%s", MM_CharacterSort_Title(picker->page), picker->empty ? " (0)" : "");
	ChoicePicker_DrawList(&layout, title, MM_CharacterSort_Count(picker), picker->selected,
	                      MM_CharacterSort_Label, &s_expandedPlayers[index], GAME_TRACKER, GAME_TRACKER->pushBuffer_UI.ptrOT);
}

static void MM_CharacterSort_Hints(void)
{
	const int scale = FP(0.5);
	static const struct { int label; char *button; } hints[] = {
		{LNG_EXPANDED_SORT_HINT, "L2"},
		{LNG_EXPANDED_CHARACTER_FILTERS, "R2"},
		{LNG_EXPANDED_FAVORITE_HINT, "["},
		{LNG_EXPANDED_CHARACTERS_ENGINE, "L1/R1"},
	};
	const int count = len(hints) - (MM_Characters_ChoosesEngine() ? 0 : 1);
	char *labels[len(hints)];
	int labelWidth = 0, buttonWidth = 0;
	for (int i = 0; i < count; i++)
	{
		labels[i] = (char *)LANG_GetString(hints[i].label);
		int width = DecalFont_GetLineWidth(labels[i], FONT_SMALL);
		if (width > labelWidth) { labelWidth = width; }
		width = DecalFont_GetLineWidth(hints[i].button, FONT_SMALL);
		if (width > buttonWidth) { buttonWidth = width; }
	}
	const int width = FP_MULT(labelWidth + buttonWidth, scale) + Widescreen_ScaleWidth(4);
	u32 *ot = GAME_TRACKER->pushBuffer_UI.ptrOT;
	for (int player = 0; player < GAME_TRACKER->numPlyrNextGame; player++)
	{
		if (s_expandedPlayers[player].picker.page != CHAR_PICK_CLOSED) { continue; }
		const SVec2 pos = MM_ACTIVE_CHARACTER_SELECT_WINDOW_POS[player];
		const int buttonX = pos.x + MM_CHARACTER_SELECT_WINDOW_WIDTH - 4;
		const int top = MM_Characters_WindowAtScreenBottom(player)
		                    ? pos.y + MM_CHARACTER_SELECT_WINDOW_HEIGHT - 4 - 8 * count
		                    : pos.y + 4;
		for (int i = 0; i < count; i++)
		{
			const int y = top + 8 * i;
			DecalFont_DrawLineScaledOT(labels[i], buttonX - width, y, FONT_SMALL, ORANGE, scale, ot);
			DecalFont_DrawLineScaledOT(hints[i].button, buttonX, y, FONT_SMALL, JUSTIFY_RIGHT | ORANGE, scale, ot);
		}
	}
}

static void MM_CharacterSort_Update(void)
{
	if (!s_expandedCount || MM_CHARACTER_SELECT_MENU_STATE != IN_MENU) { return; }
	for (int i = 0; i < GAME_TRACKER->numPlyrNextGame; i++)
	{
		MM_CharacterSort_Input(i);
	}
	// Applying a choice may have switched from the classic layout this frame.
	if (s_expandedActive) { MM_CharactersExpanded_SetMenuLayout(); }
	for (int i = 0; i < GAME_TRACKER->numPlyrNextGame; i++)
	{
		if (s_expandedPlayers[i].picker.page != CHAR_PICK_CLOSED) { MM_CharacterSort_Draw(i); }
	}
	MM_CharacterSort_Hints();
}
