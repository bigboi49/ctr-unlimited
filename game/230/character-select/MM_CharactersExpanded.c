// Each player browses an independent window onto the same roster. A skin
// selection only changes the owner's preview, never the underlying grid.
// Included by MM_Characters.c after the shared helpers.

#include "character_select_list.h"
#include "character_select_sections.h"
#include <platform/config/native_controls.h>
#include <platform/native_racer_profiles.h>

static const char *MM_TwinSeat(int player);
static int s_twinError;

static int MM_SeatPad(int player)
{
    return g_twin.crew && g_twin.crew!=TWIN_LOCAL ? 0 : player;
}

// A character confirmed by another player: dimmed and not selectable.
static const Color s_expandedTakenColor = COLOR_CODE_PACKED_INIT(0x404040);

struct MM_CharactersExpandedLayout
{
    SVec2 windowPos[MM_CHARACTER_SELECT_MAX_PLAYERS];
    s16 windowWidth;
    s16 windowHeight;
    s16 gridOffsetY;
    s16 columns;
    s16 visibleRows;
    s16 columnStep;
    s16 rowStep;
    s32 iconScale;
};

static struct MM_CharactersExpandedLayout s_expandedLayouts[MM_CHARACTER_SELECT_MAX_PLAYERS] = {
    {.windowPos = {{78, 6}}, .windowWidth = 168, .windowHeight = 70, .gridOffsetY = 93},
    {.windowPos = {{18, 6}, {266, 6}}, .windowWidth = 228, .windowHeight = 70, .gridOffsetY = 151},
    {.windowPos = {{18, 4}, {266, 4}, {142, 111}}, .windowWidth = 96, .windowHeight = 49, .gridOffsetY = 63},
    {.windowPos = {{18, 4}, {266, 4}, {18, 111}, {266, 111}}, .windowWidth = 96, .windowHeight = 49, .gridOffsetY = 63},
};

enum { MM_SHARED_PREVIEW_DISTANCE = 300, MM_SHARED_FOOTER_Y = 206,
       MM_ROSTER_PANEL_WIDTH = 228, MM_ROSTER_CARD_GAP = 6,
       MM_ROSTER_SCROLL_SPACE = 10, MM_ROSTER_ROLL_FRAMES = 21 };

static void MM_CharactersExpanded_FitGrids(void)
{
    for (int i = 0; i < MM_CHARACTER_SELECT_MAX_PLAYERS; i++)
    {
        const struct CharacterSelectPanel fit = CharacterSelectSections_Grid(i + 1, Widescreen_GetFactor());
        struct MM_CharactersExpandedLayout *layout = &s_expandedLayouts[i];
        layout->columns = fit.columns;
        layout->visibleRows = fit.rows;
        layout->columnStep = FP_MULT(CHARACTER_SHARED_COLUMN_STEP, fit.scale);
        layout->rowStep = FP_MULT(CHARACTER_SHARED_ROW_STEP, fit.scale);
        layout->iconScale = fit.scale;
    }
}

// A roster position's family: its entry, then the entries of its skins.
struct MM_CharactersExpandedFamily
{
	// Index into s_expandedMembers.
	int firstMember;
	int memberCount;
};

struct MM_CharactersExpandedPlayer
{
	// Index into s_expandedEntries.
	int cursor;
	int firstRow;
    // The Random action never enters the real character or League tables.
    bool randomTile;
    int rollFrames;
    int rollPortrait;
	// The skin table of the family under the cursor, and its position in it.
	bool skinsOpen;
	int skinCursor;
    struct CharacterSelectFilter filter;
    struct CharacterSelectFilter pending;
    bool filterOpen;
    bool browseTeams;
    bool cycleTeams;
    u32 repeatButton;
    int repeatDelay;
	u8 voiceVariants;
};

static bool s_expandedActive;
// Roster entries in list order: unlocked retail characters by ID, then standalone custom ones.
static int *s_expandedEntries;
static int s_expandedCount;
// Indexed by list position.
static struct MM_CharactersExpandedFamily *s_expandedFamilies;
static int *s_expandedMembers;
static int s_expandedMemberCount;
static struct CharacterSelectSections s_expandedSections;
static struct MM_CharactersExpandedPlayer s_expandedPlayers[MM_CHARACTER_SELECT_MAX_PLAYERS];
static int s_expandedPlayerIDs[MM_CHARACTER_SELECT_MAX_PLAYERS] = {0, 1, 2, 3};

static bool MM_CharactersExpanded_IsActive(void)
{
	return s_expandedActive;
}

static bool MM_CharactersExpanded_ShowRandom(int playerIndex)
{
    return s_expandedActive && s_expandedPlayers[playerIndex].randomTile;
}

static void MM_CharactersExpanded_Release(void)
{
	free(s_expandedEntries);
	free(s_expandedFamilies);
	free(s_expandedMembers);
    CharacterSelectSections_Clear(&s_expandedSections);
	s_expandedEntries = NULL;
	s_expandedFamilies = NULL;
	s_expandedMembers = NULL;
	s_expandedCount = 0;
	s_expandedMemberCount = 0;
	s_expandedActive = false;
}

static const char *MM_CharactersExpanded_Team(int position)
{
	const struct NativeCharacterMetadata *entry = MM_Characters_CustomEntry(s_expandedEntries[position]);
	return entry == NULL ? "Crash" : CharacterSelectSections_Team(entry->team, entry->universe);
}

static bool MM_CharactersExpanded_PrepareGroups(void)
{
    struct CharacterSelectLabels *labels = malloc((size_t)s_expandedCount * sizeof(*labels));
    if (!labels) { return false; }
    for (int position = 0; position < s_expandedCount; position++)
    {
        const struct NativeCharacterMetadata *entry = MM_Characters_CustomEntry(s_expandedEntries[position]);
        labels[position].game = entry ? CharacterSelectSections_Game(entry->universe) : "Crash Team Racing";
        labels[position].team = MM_CharactersExpanded_Team(position);
    }
    const bool built = CharacterSelectSections_Build(&s_expandedSections, labels, s_expandedCount);
    free(labels);
    return built;
}

// Appends a list position for entry, with the skins of its family.
static void MM_CharactersExpanded_AddEntry(int entry)
{
    if (g_twin.crew && !Twin_Eligible(MM_Characters_GetReference(entry))) { return; }
	const int family = MM_Characters_EntryFamily(entry);
	const int firstSkin = CHARACTER_SELECT_RETAIL_SLOT_COUNT + s_characterSelectCustomCount;
	s_expandedFamilies[s_expandedCount] = (struct MM_CharactersExpandedFamily){.firstMember = s_expandedMemberCount, .memberCount = 1};
	s_expandedMembers[s_expandedMemberCount++] = entry;
	for (int skin = firstSkin; skin < firstSkin + s_characterSelectSkinCount; skin++)
	{
		if (MM_Characters_EntryFamily(skin) == family && (!g_twin.crew || Twin_Eligible(MM_Characters_GetReference(skin))))
		{
			s_expandedMembers[s_expandedMemberCount++] = skin;
			s_expandedFamilies[s_expandedCount].memberCount++;
		}
	}
	s_expandedEntries[s_expandedCount++] = entry;
}

// Built when the screen is entered, after the custom roster snapshot. Skins of a
// locked retail character stay hidden with it.
static void MM_CharactersExpanded_Prepare(void)
{
	MM_CharactersExpanded_Release();
	if (!g_twin.crew && s_characterSelectCustomCount == 0 && s_characterSelectSkinCount == 0) { return; }
	const size_t positions = (size_t)(CHARACTER_SELECT_RETAIL_SLOT_COUNT + s_characterSelectCustomCount);
	s_expandedEntries = malloc(positions * sizeof(*s_expandedEntries));
	s_expandedFamilies = malloc(positions * sizeof(*s_expandedFamilies));
	s_expandedMembers = malloc((positions + (size_t)s_characterSelectSkinCount) * sizeof(*s_expandedMembers));
    if (s_expandedEntries == NULL || s_expandedFamilies == NULL || s_expandedMembers == NULL)
	{
		// The retail grid still offers the first custom characters.
		MM_CharactersExpanded_Release();
		return;
	}
	for (int id = 0; id < CHARACTER_SELECT_RETAIL_SLOT_COUNT; id++)
	{
		if (MM_Characters_IsCharacterUnlocked((s16)id)) { MM_CharactersExpanded_AddEntry(id); }
	}
	for (int index = 0; index < s_characterSelectCustomCount; index++)
	{
		MM_CharactersExpanded_AddEntry(CHARACTER_SELECT_RETAIL_SLOT_COUNT + index);
	}
	MM_CharactersExpanded_FitGrids();
    s_expandedActive = s_expandedCount > 0 && MM_CharactersExpanded_PrepareGroups();
	if (!s_expandedActive) { MM_CharactersExpanded_Release(); }
}

static void MM_CharactersExpanded_ResetCursors(void)
{
	memset(s_expandedPlayers, 0, sizeof(s_expandedPlayers));
}

static struct MM_CharactersExpandedLayout *MM_CharactersExpanded_Layout(void)
{
	int players = GAME_TRACKER->numPlyrNextGame;
	if (players < 1) { players = 1; }
	if (players > MM_CHARACTER_SELECT_MAX_PLAYERS) { players = MM_CHARACTER_SELECT_MAX_PLAYERS; }
	return &s_expandedLayouts[players - 1];
}

// What a player browses: the roster, or the skin table of the family under its cursor.
struct MM_CharactersExpandedView
{
	const int *entries;
	int count;
	int cursor;
};

static const struct CharacterSelectSection *MM_CharactersExpanded_Range(int playerIndex)
{
    return CharacterSelectSections_Range(&s_expandedSections, s_expandedPlayers[playerIndex].filter);
}

static struct MM_CharactersExpandedView MM_CharactersExpanded_RosterView(int playerIndex)
{
    const struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[playerIndex];
    const int position = CharacterSelectSections_Find(&s_expandedSections, player->filter, player->cursor);
    return (struct MM_CharactersExpandedView){
        .count = MM_CharactersExpanded_Range(playerIndex)->count + 1,
        .cursor = player->randomTile ? 0 : (position < 0 ? -1 : position + 1),
    };
}

// Only called for real cells. Slot zero in every player's view is Random.
static int MM_CharactersExpanded_RosterPosition(int playerIndex, int cell)
{
    return s_expandedSections.members[MM_CharactersExpanded_Range(playerIndex)->first + cell - 1];
}

static struct MM_CharactersExpandedView MM_CharactersExpanded_View(int playerIndex)
{
    const struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[playerIndex];
    if (player->skinsOpen)
    {
        const struct MM_CharactersExpandedFamily *family = &s_expandedFamilies[player->cursor];
        return (struct MM_CharactersExpandedView){
            .entries = &s_expandedMembers[family->firstMember], .count = family->memberCount,
            .cursor = player->skinCursor,
        };
    }
    return MM_CharactersExpanded_RosterView(playerIndex);
}

static int MM_CharactersExpanded_HoveredEntry(int playerIndex)
{
    // Cursors already hold the unfiltered family index. Checking taken
    // portraits must not rescan the team list for every confirmed player.
    const struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[playerIndex];
    if (player->cursor < 0 || player->cursor >= s_expandedCount) { return CRASH_BANDICOOT; }
    if (!player->skinsOpen) { return s_expandedEntries[player->cursor]; }
	const struct MM_CharactersExpandedView view = MM_CharactersExpanded_View(playerIndex);
	return view.cursor >= 0 && view.cursor < view.count ? view.entries[view.cursor] : CRASH_BANDICOOT;
}

// Another player has confirmed this entry's character.
static bool MM_CharactersExpanded_IsEntryTaken(int entry, int playerIndex)
{
	for (int other = 0; other < GAME_TRACKER->numPlyrNextGame; other++)
	{
		if (other==playerIndex || !MM_Characters_IsConfirmed(other)) { continue; }
		int selected=MM_CharactersExpanded_HoveredEntry(other);
		if (selected==entry || ((g_twin.crew || GAME_TRACKER->leagueRace==LEAGUE_SCHEDULED) &&
		    MM_Characters_EntryFamily(selected)==MM_Characters_EntryFamily(entry))) { return true; }
	}
	return false;
}

// Keep a family selectable until all its members are taken, even when the
// owner is looking at a skin rather than the base character.
static bool MM_CharactersExpanded_IsFamilyTaken(int position, int playerIndex)
{
	const struct MM_CharactersExpandedFamily *family = &s_expandedFamilies[position];
	for (int member = 0; member < family->memberCount; member++)
	{
		if (!MM_CharactersExpanded_IsEntryTaken(s_expandedMembers[family->firstMember + member], playerIndex)) { return false; }
	}
	return true;
}

static bool MM_CharactersExpanded_IsFree(int position, void *context)
{
    int playerIndex = *(const int *)context;
    if (s_expandedPlayers[playerIndex].skinsOpen)
    {
        return !MM_CharactersExpanded_IsEntryTaken(MM_CharactersExpanded_View(playerIndex).entries[position], playerIndex);
    }
    return position == 0 || !MM_CharactersExpanded_IsFamilyTaken(MM_CharactersExpanded_RosterPosition(playerIndex, position), playerIndex);
}

static struct CharacterSelectList MM_CharactersExpanded_List(int playerIndex)
{
	const struct MM_CharactersExpandedLayout *layout = MM_CharactersExpanded_Layout();
	return (struct CharacterSelectList){
		.count = MM_CharactersExpanded_View(playerIndex).count,
		.columns = s_expandedPlayers[playerIndex].skinsOpen ? MM_CharactersExpanded_View(playerIndex).count : layout->columns,
		.visibleRows = layout->visibleRows,
		.selectable = MM_CharactersExpanded_IsFree, .context = &s_expandedPlayerIDs[playerIndex],
	};
}

static void MM_CharactersExpanded_SetCursor(int playerIndex, int position)
{
    struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[playerIndex];
    if (player->skinsOpen) { player->skinCursor = position; }
    else
    {
        player->randomTile = position == 0;
        if (!player->randomTile) { player->cursor = MM_CharactersExpanded_RosterPosition(playerIndex, position); }
    }
}

// Opens the skin table on its first free member.
static void MM_CharactersExpanded_OpenSkins(int playerIndex)
{
	struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[playerIndex];
	player->skinsOpen = true;
	struct CharacterSelectList list = MM_CharactersExpanded_List(playerIndex);
	const int member = CharacterSelectList_NearestSelectable(&list, 0);
	MM_CharactersExpanded_SetCursor(playerIndex, member >= 0 ? member : 0);
	sdata->selectedEngineClass[playerIndex] = 0;
}

static void MM_CharactersExpanded_CloseSkins(int playerIndex)
{
	s_expandedPlayers[playerIndex].skinsOpen = false;
	sdata->selectedEngineClass[playerIndex] = 0;
}

static void MM_CharactersExpanded_SetMenuLayout(void)
{
	struct MM_CharactersExpandedLayout *layout = MM_CharactersExpanded_Layout();
	const int layoutIndex = (int)(layout - s_expandedLayouts);
	MM_CHARACTER_SELECT_ROSTER_EXPANDED = true;
	MM_CHARACTER_SELECT_LAYOUT_INDEX = layoutIndex;
	MM_ACTIVE_CHARACTER_SELECT_WINDOW_POS = layout->windowPos;
	MM_ACTIVE_CHARACTER_SELECT_META = D230.characterSelectEntries;
	MM_CHARACTER_SELECT_WINDOW_WIDTH = layout->windowWidth;
	MM_CHARACTER_SELECT_WINDOW_HEIGHT = layout->windowHeight;
	MM_CHARACTER_SELECT_NAME_TEXT_Y = layout->windowHeight + 1;
	MM_CHARACTER_SELECT_DRIVER_POS.y = MM_CHARACTER_SELECT_LAYOUT_DRIVER_POS_Y[MM_CHARACTER_SELECT_LAYOUT_4P];
	MM_CHARACTER_SELECT_DRIVER_POS.z = MM_SHARED_PREVIEW_DISTANCE;
	MM_CHARACTER_SELECT_TRANSITION_META = MM_CHARACTER_SELECT_TRANSITION_BY_PLAYER_COUNT[layoutIndex];
}

// The list position of the family entry belongs to, or the first position.
static int MM_CharactersExpanded_FamilyPosition(int entry)
{
	for (int position = 0; position < s_expandedCount; position++)
	{
		const struct MM_CharactersExpandedFamily *family = &s_expandedFamilies[position];
		for (int member = 0; member < family->memberCount; member++)
		{
			if (s_expandedMembers[family->firstMember + member] == entry) { return position; }
		}
	}
	return 0;
}

// Places the cursor on the family of the player's current character, or the first entry.
static void MM_CharactersExpanded_RestoreCursor(int playerIndex)
{
	int entry = GAME_CHARACTER_IDS[playerIndex];
	if (CustomCharacter_IsSelected(playerIndex))
	{
		for (int index = 0; index < s_characterSelectCustomCount + s_characterSelectSkinCount; index++)
		{
			if (strcmp(sdata->customCharacters[playerIndex].identity, s_characterSelectCustomEntries[index]->identity) == 0)
			{
				entry = CHARACTER_SELECT_RETAIL_SLOT_COUNT + index;
				break;
			}
		}
	}
    s_expandedPlayers[playerIndex].cursor = MM_CharactersExpanded_FamilyPosition(entry);
}

// Back closes an unconfirmed player's skin table, and confirming a family with skins
// opens it; true when either consumed the input.
static bool MM_CharactersExpanded_HandleSkinButtons(int playerIndex, u32 button)
{
	struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[playerIndex];
	if (player->skinsOpen && (button & MM_CHARACTER_SELECT_INPUT_BACK) != 0)
	{
		OtherFX_Play(2, 1);
		MM_CharactersExpanded_CloseSkins(playerIndex);
		return true;
	}
	if (!player->skinsOpen && (button & MM_CHARACTER_SELECT_INPUT_CONFIRM) != 0 &&
	    s_expandedFamilies[player->cursor].memberCount > 1)
	{
		OtherFX_Play(1, 1);
		MM_CharactersExpanded_OpenSkins(playerIndex);
		return true;
	}
	return false;
}

// One locked family needs at least one other player. Only a very small
// filter can be full, so hovering Random need not scan a large roster.
static bool MM_CharactersExpanded_CanRoll(int playerIndex)
{
    const struct CharacterSelectList list = MM_CharactersExpanded_List(playerIndex);
    if (list.count - 1 >= GAME_TRACKER->numPlyrNextGame) { return true; }
    for (int i = 1; i < list.count; ++i)
    {
        if (CharacterSelectList_IsSelectable(&list, i)) { return true; }
    }
    return false;
}

// Cycle cheap portrait icons, loading only the final 3D model. Resolve again
// on landing because another player may have locked a racer during the roll.
static void MM_CharactersExpanded_Roll(int playerIndex)
{
    struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[playerIndex];
    if (player->rollFrames % 3 != 0) { return; }
    const struct CharacterSelectList list = MM_CharactersExpanded_List(playerIndex);
    const int cell = CharacterSelectList_Roll(&list, NativeRacers_Seed());
    if (cell < 0)
    {
        player->rollFrames = 0;
        OtherFX_Play(2, 1);
        return;
    }
    if (player->rollFrames == 0)
    {
        MM_CharactersExpanded_SetCursor(playerIndex, cell);
        sdata->selectedEngineClass[playerIndex] = 0;
        OtherFX_Play(1, 1);
        return;
    }
    player->rollPortrait = s_expandedEntries[MM_CharactersExpanded_RosterPosition(playerIndex, cell)];
    OtherFX_Play(0, 1);
}

// Hold the player's left shoulder to audition the highlighted entry.
// A directional tap must not move the cursor or change a skin.
static bool MM_CharactersExpanded_VoiceHeld(int player)
{
    return (sdata->buttonHeldPerPlayer[MM_SeatPad(player)] & BTN_L1) != 0;
}

static bool MM_CharactersExpanded_RevsOnly(const struct NativeCharacterMetadata *entry)
{
    return entry && entry->voices == NATIVE_CHARACTER_SOURCE_CUSTOM &&
        !NativeCharacterLibrary_VoicePath(entry, 2, true) && NativeCharacterLibrary_VoicePath(entry, 12, true);
}

static void MM_CharactersExpanded_Audition(int playerIndex, u32 tap)
{
    struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[playerIndex];
    if (player->randomTile) { return; }
    const int cell = MM_CharactersExpanded_HoveredEntry(playerIndex);
    const int base = MM_Characters_GetReference(cell).baseID;
    const struct NativeCharacterMetadata *entry = MM_Characters_CustomEntry(cell);
    if (base < 0 || base >= GAME_CHARACTER_COUNT || (entry && entry->voices == NATIVE_CHARACTER_SOURCE_OFF)) { return; }
    // XA pairs in manifest order. Vehicle packs contain revs for boost
    // and overtake only. Let all four directions reach an available sound.
    const int direction = tap & BTN_UP ? 0 : tap & BTN_DOWN ? 1 : tap & BTN_LEFT ? 2 : 3;
    const int first[] = {0, 2, 8, 12};
    const bool revs = MM_CharactersExpanded_RevsOnly(entry);
    const int variant = revs ? (direction & 1) : (player->voiceVariants >> direction) & 1;
    const int pair = revs ? (direction < 2 ? 0 : 12) : first[direction];
    const int clips[] = {pair + variant, pair + 1 - variant, variant, 12 + variant, 1 - variant, 13 - variant};
    for (int i = 0; i < len(clips); ++i)
    {
        const int clip = clips[i];
        if (entry && entry->voices == NATIVE_CHARACTER_SOURCE_CUSTOM && entry->muteMissingVoices &&
            !NativeCharacterLibrary_VoicePath(entry, clip, true)) { continue; }
        const int xa = CustomCharacter_XAVoiceID(base, clip);
        if (xa < 0) { continue; }
        const struct NativeCharacterMetadata *previous = sdata->customCharacterVoicePreview;
        sdata->customCharacterVoicePreview = entry;
        if (!CustomCharacter_XAVoiceMuted(CDSYS_XA_TYPE_GAME, xa))
        {
            CDSYS_XAPauseForce();
            if (CDSYS_XAPlay(CDSYS_XA_TYPE_GAME, xa) && !revs) { player->voiceVariants ^= 1 << direction; }
        }
        sdata->customCharacterVoicePreview = previous;
        return;
    }
}

enum
{
    MM_FILTER_ROWS = 10,
    MM_FILTER_COMPACT_ROWS = 5,
    MM_ROSTER_HOLD_DELAY = 12,
    MM_ROSTER_HOLD_REPEAT = 5,
};

static int MM_CharactersExpanded_FilterRows(void)
{
    return GAME_TRACKER->numPlyrNextGame >= 3 ? MM_FILTER_COMPACT_ROWS : MM_FILTER_ROWS;
}

// Repeat only a direction that started as a navigation tap in this view.
// A held voice preview or Confirm must never leak across views.
static u32 MM_CharactersExpanded_Repeat(int index, u32 button)
{
    struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[index];
    const u32 held = sdata->buttonHeldPerPlayer[MM_SeatPad(index)];
    if (button || !(held & player->repeatButton) || (held & BTN_L1))
    {
        player->repeatButton = (held & BTN_L1) || (button & ~MM_CHARACTER_SELECT_INPUT_DPAD) ?
            0 : button & MM_CHARACTER_SELECT_INPUT_DPAD;
        player->repeatDelay = MM_ROSTER_HOLD_DELAY;
    }
    else if (--player->repeatDelay <= 0)
    {
        player->repeatDelay = player->filterOpen ? FULLSCREEN_MENU_STEP_REPEAT_FRAMES : MM_ROSTER_HOLD_REPEAT;
        return player->repeatButton;
    }
    return button;
}

static void MM_CharactersExpanded_ApplyFilter(int index, struct CharacterSelectFilter filter, bool teams)
{
    struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[index];
    player->filterOpen = false;
    player->cycleTeams = teams;
    if (!teams) { filter.team = 0; }
    if (player->filter.game == filter.game && player->filter.team == filter.team) { return; }
    player->filter = filter;
    player->firstRow = 0;
    sdata->selectedEngineClass[index] = 0;
    // Keep the highlighted family when broadening the filter. If it is
    // outside the new view, start on the first free racer, never a taken one.
    if (MM_CharactersExpanded_RosterView(index).cursor < 0)
    {
        const struct CharacterSelectList list = MM_CharactersExpanded_List(index);
        int cell = 1;
        while (cell < list.count && !CharacterSelectList_IsSelectable(&list, cell)) { cell++; }
        MM_CharactersExpanded_SetCursor(index, cell < list.count ? cell : 0);
    }
}

static void MM_CharactersExpanded_FilterInput(int index, u32 button)
{
    struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[index];
    if (button & (MM_CHARACTER_SELECT_INPUT_BACK | BTN_R1))
    {
        player->filterOpen = false;
        OtherFX_Play(2, 1);
    }
    else if (button & BTN_L1)
    {
        MM_CharactersExpanded_ApplyFilter(index, (struct CharacterSelectFilter){0}, false);
        OtherFX_Play(1, 1);
    }
    else if (button & MM_CHARACTER_SELECT_INPUT_CONFIRM)
    {
        MM_CharactersExpanded_ApplyFilter(index, player->pending, player->browseTeams);
        OtherFX_Play(1, 1);
    }
    else if (button & (BTN_LEFT | BTN_RIGHT))
    {
        const bool teams = (button & BTN_RIGHT) != 0;
        if (teams != player->browseTeams)
        {
            player->browseTeams = teams;
            OtherFX_Play(0, 1);
        }
    }
    else if (button & (BTN_UP | BTN_DOWN | BTN_L2 | BTN_R2))
    {
        const int step = (button & (BTN_L2 | BTN_R2)) ? MM_CharactersExpanded_FilterRows() : 1;
        CharacterSelectSections_Step(&s_expandedSections, &player->pending, player->browseTeams,
            button & (BTN_UP | BTN_L2) ? -step : step);
        OtherFX_Play(0, 1);
    }
}

static void MM_CharactersExpanded_HandleInput(int playerIndex)
{
    struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[playerIndex];

    if (MM_CHARACTER_SELECT_MENU_STATE != IN_MENU) { return; }
    u32 button = MM_GAME_BUTTON_TAPS[playerIndex];
    MM_GAME_BUTTON_TAPS[playerIndex] = 0;
    const bool confirmed = MM_Characters_IsConfirmed(playerIndex);
    if (player->rollFrames > 0)
    {
        if (button & MM_CHARACTER_SELECT_INPUT_BACK)
        {
            player->rollFrames = 0;
            OtherFX_Play(2, 1);
        }
        else
        {
            player->rollFrames--;
            MM_CharactersExpanded_Roll(playerIndex);
        }
        return;
    }
    if (!confirmed)
    {
        button = MM_CharactersExpanded_Repeat(playerIndex, button);
        if (player->filterOpen)
        {
            MM_CharactersExpanded_FilterInput(playerIndex, button);
            return;
        }
    }
    if ((button & MM_CHARACTER_SELECT_INPUT_DPAD) && MM_CharactersExpanded_VoiceHeld(playerIndex))
    {
        MM_CharactersExpanded_Audition(playerIndex, button);
        return;
    }
    if (!confirmed && !player->skinsOpen && (button & (BTN_R1 | BTN_L2 | BTN_R2)))
    {
        if (button & BTN_R1)
        {
            player->pending = player->filter;
            player->browseTeams = player->cycleTeams;
            player->filterOpen = true;
            OtherFX_Play(1, 1);
        }
        else
        {
            struct CharacterSelectFilter next = player->filter;
            CharacterSelectSections_Step(&s_expandedSections, &next, player->cycleTeams, button & BTN_L2 ? -1 : 1);
            MM_CharactersExpanded_ApplyFilter(playerIndex, next, player->cycleTeams);
            OtherFX_Play(0, 1);
        }
        return;
    }
    if ((button & (MM_CHARACTER_SELECT_INPUT_DPAD | MM_CHARACTER_SELECT_INPUT_MENU)) == 0) { return; }
    struct CharacterSelectList list = MM_CharactersExpanded_List(playerIndex);
    int cursor = MM_CharactersExpanded_View(playerIndex).cursor;
    if (!confirmed && (button & MM_CHARACTER_SELECT_INPUT_DPAD) != 0)
    {
        int direction = MM_Characters_ReadDirection(playerIndex, button);
        if (player->skinsOpen)
        {
            direction = direction == CHARACTER_SELECT_DIR_UP ? CHARACTER_SELECT_DIR_LEFT :
                        direction == CHARACTER_SELECT_DIR_DOWN ? CHARACTER_SELECT_DIR_RIGHT : direction;
        }
        int next = CharacterSelectList_Move(&list, cursor, direction);
        if (next != cursor)
        {
            OtherFX_Play(0, 1);
            MM_CharactersExpanded_SetCursor(playerIndex, next);
            sdata->selectedEngineClass[playerIndex] = 0;
        }
    }
    if (!confirmed && player->randomTile && (button & MM_CHARACTER_SELECT_INPUT_CONFIRM))
    {
        if (MM_CharactersExpanded_CanRoll(playerIndex))
        {
            player->rollFrames = MM_ROSTER_ROLL_FRAMES;
            MM_CharactersExpanded_Roll(playerIndex);
        }
        else { OtherFX_Play(2, 1); }
        return;
    }
    // Two players pressing confirm in the same frame cannot claim the same entry.
    if (!confirmed && !CharacterSelectList_IsSelectable(&list, MM_CharactersExpanded_View(playerIndex).cursor))
    {
        button &= ~MM_CHARACTER_SELECT_INPUT_CONFIRM;
    }
    if (confirmed || !MM_CharactersExpanded_HandleSkinButtons(playerIndex, button))
    {
        MM_Characters_HandleButtons(playerIndex, button, confirmed);
    }
}

// Moves an unconfirmed cursor resting on a taken position to the nearest free one;
// false when its view has none.
static bool MM_CharactersExpanded_ReleaseCursor(int playerIndex)
{
	struct CharacterSelectList list = MM_CharactersExpanded_List(playerIndex);
	int cursor = MM_CharactersExpanded_View(playerIndex).cursor;
	if (CharacterSelectList_IsSelectable(&list, cursor)) { return true; }
	int nearest = CharacterSelectList_NearestSelectable(&list, cursor);
	if (nearest < 0) { return false; }
	MM_CharactersExpanded_SetCursor(playerIndex, nearest);
	sdata->selectedEngineClass[playerIndex] = 0;
	return true;
}

// Cursors resting on a character another player has just confirmed move to the
// nearest free one; a skin table without free members closes.
static void MM_CharactersExpanded_ReleaseTaken(void)
{
	for (int playerIndex = 0; playerIndex < GAME_TRACKER->numPlyrNextGame; playerIndex++)
	{
		if (MM_Characters_IsConfirmed(playerIndex) || MM_CharactersExpanded_ReleaseCursor(playerIndex)) { continue; }
		if (s_expandedPlayers[playerIndex].skinsOpen)
		{
			MM_CharactersExpanded_CloseSkins(playerIndex);
			MM_CharactersExpanded_ReleaseCursor(playerIndex);
		}
	}
}

static void MM_CharactersExpanded_ApplySelections(void)
{
	for (int playerIndex = 0; playerIndex < MM_CHARACTER_SELECT_MAX_PLAYERS; playerIndex++)
	{
		int entry = MM_CharactersExpanded_HoveredEntry(playerIndex);
		GAME_CHARACTER_IDS[playerIndex] = (s16)MM_Characters_GetReference(entry).baseID;
		CustomCharacter_Select(playerIndex, playerIndex < GAME_TRACKER->numPlyrNextGame ? MM_Characters_CustomEntry(entry) : NULL);
	}
}

struct MM_CharactersExpandedGrid
{
	int originX;
	int originY;
	int centerX;
	int firstRow;
	int cellW;
	int cellH;
	int scale;
	const struct MM_CharactersExpandedLayout *layout;
};

static struct MM_CharactersExpandedGrid MM_CharactersExpanded_Grid(int owner, const struct MM_CharactersExpandedView *view)
{
    const struct MM_CharactersExpandedLayout *layout = MM_CharactersExpanded_Layout();
    const struct TransitionMeta *transition = &MM_CHARACTER_SELECT_TRANSITION_META[MM_CHARACTER_SELECT_DRIVER_WINDOW_TRANSITION_FIRST + owner];
    const int center = GAME_TRACKER->numPlyrNextGame == 1 ? MM_CHARACTER_SELECT_SCREEN_W / 2 :
        layout->windowPos[owner].x + (MM_ROSTER_PANEL_WIDTH - MM_ROSTER_SCROLL_SPACE) / 2;
    // The portrait grid stays on the roster while its player browses skins.
    const struct CharacterSelectList roster = {
        .count = view->count, .columns = layout->columns, .visibleRows = layout->visibleRows,
    };
    struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[owner];
    player->firstRow = CharacterSelectList_ScrollTo(&roster, player->firstRow, view->cursor);
    const int shownColumns = view->count < layout->columns ? view->count : layout->columns;
    int cellW = FP_MULT(MM_CHARACTER_SELECT_ICON_RECT_W, layout->iconScale);
    struct MM_CharactersExpandedGrid grid = {
        .centerX = center + transition->currX,
        .originX = center + transition->currX - ((shownColumns - 1) * layout->columnStep + cellW) / 2,
        .originY = layout->windowPos[owner].y + layout->gridOffsetY + transition->currY,
        .firstRow = player->firstRow,
        .cellW = cellW, .cellH = FP_MULT(MM_CHARACTER_SELECT_ICON_RECT_H, layout->iconScale),
        .scale = layout->iconScale, .layout = layout,
    };
    return grid;
}

// Cell rectangle at a list position, narrowed toward the grid's centre in widescreen.
static RECT MM_CharactersExpanded_CellRect(const struct MM_CharactersExpandedGrid *grid, int position)
{
	const int columns = grid->layout->columns;
	const int x = grid->originX + (position % columns) * grid->layout->columnStep;
	const int cellCenter = x + grid->cellW / 2;
	return (RECT){
		.x = (s16)(grid->centerX + Widescreen_ScaleWidth(cellCenter - grid->centerX) - grid->cellW / 2),
		.y = (s16)(grid->originY + (position / columns - grid->firstRow) * grid->layout->rowStep),
		.w = (s16)grid->cellW,
		.h = (s16)grid->cellH,
	};
}

static void MM_CharactersExpanded_DrawCursor(int playerIndex, const struct MM_CharactersExpandedGrid *grid, int cursor)
{
    if (cursor < 0) { return; }
    RECT rect = MM_CharactersExpanded_CellRect(grid, cursor);
    Widescreen_CompressRect(&rect);
    Color color;
    MM_Characters_AnimateColors((u8 *)&color, playerIndex, MM_Characters_IsConfirmed(playerIndex));
    RECT outline = {rect.x - 1, rect.y - 1, rect.w + 2, rect.h + 2};
    u32 *ot = GAME_TRACKER->backBuffer->otMem.uiOT;
    RECTMENU_DrawOuterRect_HighLevel(&rect, &color, 0, ot);
    RECTMENU_DrawOuterRect_HighLevel(&outline, &MM_CHARACTER_SELECT_OUTLINE_COLOR, 0, ot);
}

// Fit the actual display glyphs. Reserve enough width for the class on long
// team names, including the narrower three- and four-player cards.
static int MM_CharactersExpanded_FitLabel(char *text, size_t size, const char *source, int width, int scale)
{
    ContentText_Copy(text, size, source);
    const int pixels = DecalFont_GetLineWidth(text, FONT_SMALL);
    if (pixels > 0 && pixels * scale > width * FP(1.0))
    {
        scale = width * FP(1.0) / pixels;
        if (scale < FP(0.5))
        {
            scale = FP(0.5);
            ContentText_Trim(text, width * FP(1.0) / scale, FONT_SMALL);
        }
    }
    return scale;
}

static void MM_CharactersExpanded_Box(RECT box, Color color)
{
    struct GameTracker *gGT = GAME_TRACKER;
    CTR_Box_DrawSolidBox(&box, &color, gGT->pushBuffer_UI.ptrOT, &gGT->backBuffer->primMem);
}

static const Color s_filterBackground = {.r = 27, .g = 23, .b = 47};
static const Color s_filterStrip = {.r = 48, .g = 42, .b = 78};
static const Color s_filterGold = {.r = 255, .g = 184, .b = 47};
static const Color s_filterWhite = {.r = 243, .g = 246, .b = 255};
static const Color s_filterFocus = {.r = 111, .g = 51, .b = 16};

// Keep the glyph height consistent across long game and team names.
// Button artwork is permitted only in prompts assembled from menu controls.
static void MM_CharactersExpanded_FitText(char *text, int x, int y, int width, int scale, int flags)
{
    const int pixels = DecalFont_GetLineWidth(text, FONT_SMALL);
    int fit = scale;
    if (pixels > 0 && pixels * scale > width * FP(1.0))
    {
        fit = width * FP(1.0) / pixels;
        const int minimum = FP(0.29);
        if (fit < minimum)
        {
            fit = minimum;
            ContentText_Trim(text, width * FP(1.0) / fit, FONT_SMALL);
        }
    }
    const Color tint = (flags & ~(JUSTIFY_CENTER | JUSTIFY_RIGHT)) == ORANGE ? s_filterGold : s_filterWhite;
    DecalFont_DrawTintedOT(text, x, y, FONT_SMALL, flags & (JUSTIFY_CENTER | JUSTIFY_RIGHT),
        fit, scale, tint, GAME_TRACKER->pushBuffer_UI.ptrOT);
}

static void MM_CharactersExpanded_Label(const char *text, int x, int y, int width, int scale, int flags)
{
    char fitted[NATIVE_CHARACTER_TEXT_BYTES];
    ContentText_Copy(fitted, sizeof(fitted), text);
    MM_CharactersExpanded_FitText(fitted, x, y, width, scale, flags);
}

// The same binding opens the filter for each local player. A keyboard
// player sees their actual key, including custom mappings.
static void MM_CharactersExpanded_Button(int owner, int binding, const char *pad, char *key, size_t capacity)
{
    const int device = NativeControls_GetPlayerDevice(MM_SeatPad(owner));
    if (NativeControls_GetDeviceKind(device) == NATIVE_CONTROLS_DEVICE_KEYBOARD)
    {
        NativeControls_GetBindingLabel(device, binding, key, capacity);
        if (*key)
        {
            if (!strcmp(key, "Right Shift")) { snprintf(key, capacity, "RShift"); }
            else if (!strcmp(key, "Left Shift")) { snprintf(key, capacity, "LShift"); }
            else if (!strcmp(key, "Left Ctrl")) { snprintf(key, capacity, "LCtrl"); }
            else if (!strcmp(key, "Right Ctrl")) { snprintf(key, capacity, "RCtrl"); }
            return;
        }
    }
    snprintf(key, capacity, "%s", pad);
}

static void MM_CharactersExpanded_DrawFilterBar(int owner, const struct MM_CharactersExpandedGrid *grid)
{
    const bool solo = GAME_TRACKER->numPlyrNextGame == 1;
    const bool compact = GAME_TRACKER->numPlyrNextGame >= 3;
    const struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[owner];
    const struct CharacterSelectSection *range = MM_CharactersExpanded_Range(owner);
    const char *title = player->filter.team ? range->name : player->filter.game ?
        s_expandedSections.games[player->filter.game].name : "All Racers";
    const int width = solo ? Widescreen_ScaleWidth(CHARACTER_SHARED_GRID_WIDTH) : MM_ROSTER_PANEL_WIDTH + 6;
    const int center = grid->centerX + (solo ? 0 : MM_ROSTER_SCROLL_SPACE / 2);
    const int left = center - width / 2;
    const int top = grid->originY - (compact ? 13 : 15);
    const int height = compact ? 10 : 11;
    const int y = top + 2;
    const int scale = compact ? FP(0.625) : FP(0.75);
    const int badge = solo ? 85 : 65;
    const int tail = solo ? badge : 32;
    char key[24], text[64];
    if (MM_Characters_IsConfirmed(owner)) { snprintf(text, sizeof(text), "READY"); }
    else if (player->skinsOpen) { snprintf(text, sizeof(text), "SKINS"); }
    else if (player->rollFrames) { snprintf(text, sizeof(text), "ROLLING"); }
    else
    {
        MM_CharactersExpanded_Button(owner, NATIVE_CONTROLS_BIND_R1, "R1", key, sizeof(key));
        snprintf(text, sizeof(text), "%s FILTER", key);
    }
    MM_CharactersExpanded_Label(text, left + badge / 2, y, badge - 6, scale, JUSTIFY_CENTER | ORANGE);
    MM_CharactersExpanded_Label(title, left + (width + badge - tail) / 2, y, width - badge - tail - 10,
        scale, JUSTIFY_CENTER | WHITE);
    if (solo)
    {
        snprintf(text, sizeof(text), "%d RACER%s", range->count, range->count == 1 ? "" : "S");
    }
    else { snprintf(text, sizeof(text), "%d", range->count); }
    MM_CharactersExpanded_Label(text, left + width - tail / 2, y, tail - 4, scale, JUSTIFY_CENTER | ORANGE);
    MM_CharactersExpanded_Box((RECT){left, top, badge, height}, s_filterStrip);
    MM_CharactersExpanded_Box((RECT){left, top, width, height}, s_filterBackground);
}

// Keep full metadata in the top heading. In the narrower lists, wrap a long
// title at its most balanced word boundary before squeezing the lettering.
static void MM_CharactersExpanded_FilterName(const char *source, int x, int y, int width,
                                             int height, int scale, int flags)
{
    char name[NATIVE_CHARACTER_TEXT_BYTES];
    ContentText_Copy(name, sizeof(name), source);
    const int pixels = DecalFont_GetLineWidth(name, FONT_SMALL);
    if (pixels * FP(0.44) > width * FP(1.0))
    {
        char *lineBreak = NULL;
        int best = pixels;
        for (char *space = name; *space; space++)
        {
            if (space == name || *space != ' ' || !space[1]) { continue; }
            *space = '\0';
            const int first = DecalFont_GetLineWidth(name, FONT_SMALL);
            const int last = DecalFont_GetLineWidth(space + 1, FONT_SMALL);
            *space = ' ';
            const int longest = first > last ? first : last;
            if (longest < best) { best = longest; lineBreak = space; }
        }
        if (lineBreak && best * 5 < pixels * 4)
        {
            *lineBreak = '\0';
            const int splitScale = height == 12 ? FP(0.50) : FP(0.625);
            const int inset = height == 12 ? 0 : 1;
            MM_CharactersExpanded_FitText(name, x, y + inset, width, splitScale, flags);
            MM_CharactersExpanded_FitText(lineBreak + 1, x, y + height / 2, width, splitScale, flags);
            return;
        }
    }
    MM_CharactersExpanded_FitText(name, x, y + (height - (height == 12 ? 6 : 8)) / 2, width, scale, flags);
}

// Two columns fit within the owner's preview and grid, even with four
// players browsing different parts of the roster on the same frame.
static void MM_CharactersExpanded_FilterColumn(int owner, RECT column, int rowHeight, bool teams)
{
    const struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[owner];
    const struct CharacterSelectSection *game = &s_expandedSections.games[player->pending.game];
    const struct CharacterSelectSection *rows = teams ? &s_expandedSections.teams[game->first] : s_expandedSections.games;
    const int count = teams ? game->count : s_expandedSections.gameCount;
    const int selected = teams ? player->pending.team : player->pending.game;
    const bool active = teams == player->browseTeams;
    const int visible = MM_CharactersExpanded_FilterRows();
    const int first = CharacterSelectSections_FirstVisible(count, selected, visible);
    const bool compact = GAME_TRACKER->numPlyrNextGame >= 3;
    const int scale = compact ? FP(0.625) : FP(0.75);
    const int iconScale = compact ? FP(0.36) : FP(0.48);
    const int iconWidth = FP_MULT(NATIVE_CHARACTER_ICON_WIDTH, iconScale);
    const int iconHeight = FP_MULT(NATIVE_CHARACTER_ICON_HEIGHT, iconScale);
    const int inset = Widescreen_ScaleWidth(iconWidth) + 6;
    const int right = column.x + column.w - 7;
    char number[24];
    snprintf(number, sizeof(number), "%d/%d", selected + 1, count);
    MM_CharactersExpanded_Label(number, right, column.y + 2, 34, FP(0.625), JUSTIFY_RIGHT | WHITE);
    MM_CharactersExpanded_Label(teams ? "TEAMS" : "GAMES", column.x + 6, column.y + 2,
        column.w - 48, scale, active ? ORANGE : WHITE);
    MM_CharactersExpanded_Box((RECT){column.x, column.y, column.w, 11}, active ? s_filterFocus : s_filterStrip);

    const int top = column.y + (compact ? 12 : 14);
    for (int line = 0; line < visible && first + line < count; ++line)
    {
        const int row = first + line;
        const struct CharacterSelectSection *group = teams ? &rows[row] : &s_expandedSections.teams[rows[row].first];
        const bool highlight = row == selected && active;
        const bool parent = !teams && !active && row == selected;
        const int y = top + line * rowHeight;
        const int baseline = y + (rowHeight - (compact ? 6 : 8)) / 2;
        const int start = column.x + (row ? inset : 6);
        if (row)
        {
            const int position = s_expandedSections.members[group->first];
            Color tint = MM_CHARACTER_SELECT_NEUTRAL_COLOR;
            MM_RECTMENU_DRAW_POLY_GT4(LOAD_GetCharacterIcon(MM_Characters_GetReference(s_expandedEntries[position])),
                column.x + inset / 2 + 1 - iconWidth / 2, y + (rowHeight - iconHeight) / 2,
                &GAME_TRACKER->backBuffer->primMem, GAME_TRACKER->pushBuffer_UI.ptrOT,
                tint, tint, tint, tint, TRANS_50_DECAL, iconScale);
        }
        snprintf(number, sizeof(number), "%d", group->count);
        const int numberWidth = FP_MULT(DecalFont_GetLineWidth(number, FONT_SMALL), scale) + 5;
        MM_CharactersExpanded_Label(number, right, baseline, numberWidth, scale, JUSTIFY_RIGHT | ORANGE);
        MM_CharactersExpanded_FilterName(rows[row].name, start, y, right - start - numberWidth,
            rowHeight, scale, highlight || parent ? ORANGE : WHITE);
        if (highlight || parent)
        {
            MM_CharactersExpanded_Box((RECT){column.x, y, 2, rowHeight - 1}, s_filterGold);
            MM_CharactersExpanded_Box((RECT){column.x, y, column.w - 4, rowHeight - 1},
                highlight ? s_filterFocus : s_filterStrip);
        }
        else if (line % 2 == 0)
        {
            MM_CharactersExpanded_Box((RECT){column.x, y, column.w - 4, rowHeight - 1}, s_filterStrip);
        }
    }
    const struct CharacterSelectScrollThumb thumb = CharacterSelectList_Thumb(count, visible, first, rowHeight * visible);
    if (thumb.length)
    {
        MM_CharactersExpanded_Box((RECT){column.x + column.w - 2, top + thumb.offset, 2, thumb.length},
            active ? s_filterGold : MM_CHARACTER_SELECT_NEUTRAL_COLOR);
    }
}

static void MM_CharactersExpanded_DrawFilter(int owner)
{
    const bool solo = GAME_TRACKER->numPlyrNextGame == 1;
    const bool compact = GAME_TRACKER->numPlyrNextGame >= 3;
    const struct MM_CharactersExpandedLayout *layout = MM_CharactersExpanded_Layout();
    const struct TransitionMeta *transition = &MM_CHARACTER_SELECT_TRANSITION_META[MM_CHARACTER_SELECT_DRIVER_WINDOW_TRANSITION_FIRST + owner];
    const int width = solo ? 408 : MM_ROSTER_PANEL_WIDTH + 6;
    const int x = (solo ? (MM_CHARACTER_SELECT_SCREEN_W - width) / 2 : layout->windowPos[owner].x - 3) + transition->currX;
    const int y = layout->windowPos[owner].y + transition->currY;
    const int height = compact ? 100 : 204;
    const int rowHeight = compact ? 12 : 16;
    const int center = x + width / 2;
    const int scale = compact ? FP(0.625) : FP(0.75);
    const RECT panel = {x, y, width, height};
    Color color;
    MM_Characters_AnimateColors((u8 *)&color, owner, false);
    char title[64], apply[16], prev[16], next[16], reset[16], back[16], hint[128];
    const struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[owner];
    const struct CharacterSelectSection *game = &s_expandedSections.games[player->pending.game];
    const struct CharacterSelectSection *scope = CharacterSelectSections_Range(&s_expandedSections, player->pending);
    const char *label = player->browseTeams && player->pending.team ? scope->name :
        player->pending.game ? game->name : "Filter Racers";
    snprintf(title, sizeof(title), "P%d   %s", owner + 1, label);
    MM_CharactersExpanded_Label(title, center, y + 3, width - 8, scale, JUSTIFY_CENTER | WHITE);
    const int top = y + (compact ? 12 : 15);
    RECT column = {x + 3, top, width / 2 - 5, rowHeight * MM_CharactersExpanded_FilterRows()};
    MM_CharactersExpanded_FilterColumn(owner, column, rowHeight, false);
    column.x = center + 2;
    MM_CharactersExpanded_FilterColumn(owner, column, rowHeight, true);
    MM_CharactersExpanded_Button(owner, NATIVE_CONTROLS_BIND_CROSS, "*", apply, sizeof(apply));
    MM_CharactersExpanded_Button(owner, NATIVE_CONTROLS_BIND_L2, "L2", prev, sizeof(prev));
    MM_CharactersExpanded_Button(owner, NATIVE_CONTROLS_BIND_R2, "R2", next, sizeof(next));
    MM_CharactersExpanded_Button(owner, NATIVE_CONTROLS_BIND_L1, "L1", reset, sizeof(reset));
    MM_CharactersExpanded_Button(owner, NATIVE_CONTROLS_BIND_TRIANGLE, "^", back, sizeof(back));
    snprintf(hint, sizeof(hint), "%s APPLY   %s/%s PAGE   %s ALL   %s BACK", apply, prev, next, reset, back);
    MM_CharactersExpanded_FitText(hint, center, y + height - (compact ? 10 : 11), width - 10,
        scale, JUSTIFY_CENTER | WHITE);
    MM_CharactersExpanded_Box(panel, s_filterBackground);
    MM_CharactersExpanded_Box((RECT){x - 2, y - 2, width + 4, height + 4}, color);
}

static void MM_CharactersExpanded_DrawScroll(const struct MM_CharactersExpandedGrid *grid, int count)
{
    const struct MM_CharactersExpandedLayout *layout = grid->layout;
    const int height = (layout->visibleRows - 1) * layout->rowStep + grid->cellH;
    const int rows = (count + layout->columns - 1) / layout->columns;
    const struct CharacterSelectScrollThumb thumb =
        CharacterSelectList_Thumb(rows, layout->visibleRows, grid->firstRow, height);
    if (thumb.length == 0) { return; }
    const int right = GAME_TRACKER->numPlyrNextGame == 1 ?
        Widescreen_ScaleWidth(layout->columnStep * layout->columns / 2) + 5 : MM_ROSTER_PANEL_WIDTH / 2 - 1;
    RECT rail = {grid->centerX + right, grid->originY, 7, height};
    RECT marker = {rail.x + 1, rail.y + thumb.offset + 1, rail.w - 2, thumb.length - 2};
    Color shadow = {.r = 25, .g = 21, .b = 38};
    Color gold = {.r = 255, .g = 174, .b = 24};
    Color shine = {.r = 255, .g = 242, .b = 141};
    RECT highlight = {marker.x, marker.y, marker.w, 1};
    struct GameTracker *gGT = GAME_TRACKER;
    u32 *ot = gGT->pushBuffer_UI.ptrOT;
    CTR_Box_DrawSolidBox(&highlight, &shine, ot, &gGT->backBuffer->primMem);
    CTR_Box_DrawSolidBox(&marker, &gold, ot, &gGT->backBuffer->primMem);
    CTR_Box_DrawSolidBox(&rail, &shadow, ot, &gGT->backBuffer->primMem);
}

static void MM_CharactersExpanded_DrawGrid(int owner)
{
    struct GameTracker *gGT = GAME_TRACKER;
    const struct MM_CharactersExpandedView view = MM_CharactersExpanded_RosterView(owner);
    const struct MM_CharactersExpandedGrid grid = MM_CharactersExpanded_Grid(owner, &view);
    const int first = grid.firstRow * grid.layout->columns;
    const int limit = first + grid.layout->visibleRows * grid.layout->columns;
    const int end = limit < view.count ? limit : view.count;
    MM_CharactersExpanded_DrawCursor(owner, &grid, view.cursor);
    MM_CharactersExpanded_DrawScroll(&grid, view.count);
    for (int position = first; position < end; position++)
    {
        RECT cell = MM_CharactersExpanded_CellRect(&grid, position);
        if (position == 0)
        {
            Widescreen_CompressRect(&cell);
            DecalFont_DrawLineScaledOT("?", cell.x + cell.w / 2, cell.y + 2, FONT_BIG,
                JUSTIFY_CENTER | ORANGE, grid.scale * 3 / 2, gGT->pushBuffer_UI.ptrOT);
            RECTMENU_DrawInnerRect(&cell, MM_CHARACTER_SELECT_PANEL_NO_SHADOW, gGT->backBuffer->otMem.uiOT);
            continue;
        }
        const int rosterPosition = MM_CharactersExpanded_RosterPosition(owner, position);
        const bool taken = MM_CharactersExpanded_IsFamilyTaken(rosterPosition, owner);
        Color color = taken ? s_expandedTakenColor : MM_CHARACTER_SELECT_NEUTRAL_COLOR;
        MM_RECTMENU_DRAW_POLY_GT4(LOAD_GetCharacterIcon(MM_Characters_GetReference(s_expandedEntries[rosterPosition])),
            cell.x + FP_MULT(MM_CHARACTER_SELECT_ICON_DECAL_OFFSET_X, grid.scale),
            cell.y + FP_MULT(MM_CHARACTER_SELECT_ICON_DECAL_OFFSET_Y, grid.scale),
            &gGT->backBuffer->primMem, gGT->pushBuffer_UI.ptrOT, color, color, color, color, TRANS_50_DECAL, grid.scale);
        Widescreen_CompressRect(&cell);
        RECTMENU_DrawInnerRect(&cell, MM_CHARACTER_SELECT_PANEL_NO_SHADOW, gGT->backBuffer->otMem.uiOT);
    }
    const bool solo = gGT->numPlyrNextGame == 1;
    MM_CharactersExpanded_DrawFilterBar(owner, &grid);
    if (!solo)
    {
        const int width = MM_ROSTER_PANEL_WIDTH + 10;
        RECT box = {grid.centerX + MM_ROSTER_SCROLL_SPACE / 2 - width / 2, grid.originY - 4, width,
            grid.layout->rowStep + grid.cellH + 8};
        RECTMENU_DrawInnerRect(&box, MM_CHARACTER_SELECT_PANEL_NO_SHADOW, gGT->backBuffer->otMem.uiOT);
    }
    if (gGT->numPlyrNextGame <= 2)
    {
        char footer[64];
        const int y = MM_SHARED_FOOTER_Y + grid.originY - grid.layout->windowPos[owner].y - grid.layout->gridOffsetY;
        const struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[owner];
        char prev[16], next[16];
        MM_CharactersExpanded_Button(owner, NATIVE_CONTROLS_BIND_L2, "L2", prev, sizeof(prev));
        MM_CharactersExpanded_Button(owner, NATIVE_CONTROLS_BIND_R2, "R2", next, sizeof(next));
        snprintf(footer, sizeof(footer), "%s/%s %s    %d-%d OF %d", prev, next, player->cycleTeams ? "TEAM" : "GAME",
            first ? first : 1, end - 1, view.count - 1);
        MM_CharactersExpanded_Label(footer, grid.centerX + (solo ? 0 : MM_ROSTER_SCROLL_SPACE / 2), y,
            solo ? CHARACTER_SHARED_GRID_WIDTH : MM_ROSTER_PANEL_WIDTH, FP(0.75), JUSTIFY_CENTER | ORANGE);
    }
}

static void MM_CharactersExpanded_DrawPreview(int playerIndex)
{
    struct GameTracker *gGT = GAME_TRACKER;
    struct MM_CharactersExpandedLayout *layout = MM_CharactersExpanded_Layout();
    const struct TransitionMeta *transition = &MM_CHARACTER_SELECT_TRANSITION_META[MM_CHARACTER_SELECT_DRIVER_WINDOW_TRANSITION_FIRST + playerIndex];
    RECT rect = {layout->windowPos[playerIndex].x + transition->currX,
                 layout->windowPos[playerIndex].y + transition->currY,
                 layout->windowWidth, layout->windowHeight};
    int entry = MM_CharactersExpanded_HoveredEntry(playerIndex);
    const struct NativeCharacterMetadata *custom = MM_Characters_CustomEntry(entry);
    const char *name = custom != NULL ? custom->name : GAME_LANGUAGE_STRINGS[GAME_CHARACTER_METADATA[MM_Characters_GetReference(entry).baseID].name_LNG_long];
    char fitted[NATIVE_CHARACTER_TEXT_BYTES];
    const bool solo = gGT->numPlyrNextGame == 1;
    const bool compact = gGT->numPlyrNextGame >= 3;
    RECT details = {rect.x, rect.y + rect.h + 4, rect.w, 58};
    if (solo) { details = (RECT){rect.x + rect.w + 10, rect.y, 178, rect.h}; }
    if (compact)
    {
        details = (RECT){rect.x + rect.w + MM_ROSTER_CARD_GAP, rect.y,
            MM_ROSTER_PANEL_WIDTH - rect.w - MM_ROSTER_CARD_GAP, rect.h};
    }
    const int center = details.x + details.w / 2;
    const int top = details.y + (solo ? 6 : 4);
    Color color;
    MM_Characters_AnimateColors((u8 *)&color, playerIndex, MM_Characters_IsConfirmed(playerIndex));
    char playerLabel[48], key[20];
    const bool preview = !MM_CharactersExpanded_ShowRandom(playerIndex) &&
        (!custom || custom->voices != NATIVE_CHARACTER_SOURCE_OFF);
    MM_CharactersExpanded_Button(playerIndex, NATIVE_CONTROLS_BIND_L1, "L1", key, sizeof(key));
    if (g_twin.crew)
    {
        snprintf(playerLabel,sizeof(playerLabel),"%s%s",MM_TwinSeat(playerIndex),
            MM_Characters_IsConfirmed(playerIndex)?"   READY":
            g_twin.crew!=TWIN_LOCAL && (MM_Characters_IsConfirmed(0)?1:0)==playerIndex?"   CHOOSE":"");
    }
    else if (MM_Characters_IsConfirmed(playerIndex)) { snprintf(playerLabel, sizeof(playerLabel), "P%d READY", playerIndex + 1); }
    else if (preview)
    {
        snprintf(playerLabel, sizeof(playerLabel), "P%d  %s %s", playerIndex + 1, key,
            MM_CharactersExpanded_RevsOnly(custom) ? "REV" : "VOICE");
    }
    else { snprintf(playerLabel, sizeof(playerLabel), "P%d", playerIndex + 1); }
    MM_CharactersExpanded_Label(playerLabel, rect.x + rect.w / 2, rect.y + 4, rect.w - 8,
        FP(0.75), JUSTIFY_CENTER | WHITE);
    MenuModelPreview_DrawFrame(&rect, &color);
    if (MM_CharactersExpanded_ShowRandom(playerIndex))
    {
        const struct MM_CharactersExpandedPlayer *player = &s_expandedPlayers[playerIndex];
        const int x = rect.x + rect.w / 2;
        const int y = rect.y + rect.h / 2 + 4;
        u32 *ot = gGT->pushBuffer_UI.ptrOT;
        if (player->rollFrames)
        {
            const int iconScale = compact ? FP(1.0) : FP(1.5);
            Color tint = MM_CHARACTER_SELECT_NEUTRAL_COLOR;
            MM_RECTMENU_DRAW_POLY_GT4(LOAD_GetCharacterIcon(MM_Characters_GetReference(player->rollPortrait)),
                x - FP_MULT(22, iconScale), y - FP_MULT(13, iconScale), &gGT->backBuffer->primMem, ot,
                tint, tint, tint, tint, TRANS_50_DECAL, iconScale);
        }
        else
        {
            DecalFont_DrawLineScaledOT("?", x, y - (compact ? 13 : 18), FONT_BIG,
                JUSTIFY_CENTER | ORANGE, compact ? FP(1.5) : FP(2.0), ot);
        }
        const bool full = !MM_CharactersExpanded_CanRoll(playerIndex);
        DecalFont_DrawLineScaledOT(full ? "TAKEN" : "RANDOM", center, details.y + details.h / 2 - 13, FONT_BIG,
            JUSTIFY_CENTER | ORANGE, compact ? FP(0.75) : FP(1.0), ot);
        DecalFont_DrawLineScaledOT(full ? "CHANGE FILTER" : player->rollFrames ? "ROLLING..." : "CONFIRM TO ROLL", center,
            details.y + details.h / 2 + 6, FONT_SMALL, JUSTIFY_CENTER | WHITE,
            compact ? FP(0.625) : FP(0.75), ot);
        RECTMENU_DrawInnerRect(&details, MM_CHARACTER_SELECT_PANEL_NO_SHADOW, gGT->backBuffer->otMem.uiOT);
        return;
    }
    const int scale = MM_CharactersExpanded_FitLabel(fitted, sizeof(fitted), name,
        details.w - 10, compact ? FP(0.75) : FP(1.0));
    MM_Characters_NameLabel(fitted, center, top,
        FONT_SMALL, scale, MM_Characters_GetReference(entry).baseID, custom);
    char info[128];
    int engine = Character_DriverEngine(playerIndex);
    if (s_expandedPlayers[playerIndex].skinsOpen && !MM_Characters_IsConfirmed(playerIndex))
    {
        snprintf(info, sizeof(info), "< SKIN %d/%d >  %s", s_expandedPlayers[playerIndex].skinCursor + 1,
            MM_CharactersExpanded_View(playerIndex).count, UI_EngineStats_ClassAbbreviation(engine));
    }
    else
    {
        const char *team = MM_CharactersExpanded_Team(s_expandedPlayers[playerIndex].cursor);
        const char *engineName = compact ? UI_EngineStats_ClassAbbreviation(engine) : UI_EngineStats_ClassName(engine);
        snprintf(info, sizeof(info), "%s / %s", engineName, team);
    }
    const int infoScale = MM_CharactersExpanded_FitLabel(fitted, sizeof(fitted), info,
        details.w - 10, compact ? FP(0.625) : FP(0.75));
    DecalFont_DrawLineScaledOT(fitted, center, top + (compact ? 9 : 12),
        FONT_SMALL, JUSTIFY_CENTER | WHITE, infoScale, gGT->pushBuffer_UI.ptrOT);
    RECT stats = {details.x + 5, top + (compact ? 18 : 22), details.w - 10, compact ? 24 : solo ? 36 : 30};
    if (preview && MM_CharactersExpanded_VoiceHeld(playerIndex))
    {
        const bool car = MM_CharactersExpanded_RevsOnly(custom);
        const char *lines[] = {car ? "UP/DOWN  BOOST" : "UP BOOST   DOWN HURT",
                               car ? "LEFT/RIGHT  PASS" : "LEFT TAUNT   RIGHT PASS"};
        for (int line = 0; line < len(lines); ++line)
        {
            int fit = MM_CharactersExpanded_FitLabel(fitted, sizeof(fitted), lines[line], stats.w, FP(0.75));
            DecalFont_DrawLineScaledOT(fitted, center, stats.y + stats.h * line / 2, FONT_SMALL,
                JUSTIFY_CENTER | ORANGE, fit, gGT->pushBuffer_UI.ptrOT);
        }
    }
    else if (g_twin.crew && playerIndex==1)
    {
        MM_CharactersExpanded_Label(s_twinError>0?"PICK A DIFFERENT RIDER":"AIM / DEFEND / REPAIR",
            center,stats.y+2,stats.w,FP(.9),JUSTIFY_CENTER|ORANGE);
        MM_CharactersExpanded_Label("LEAN TO EXTEND BOOSTS",center,stats.y+16,stats.w,FP(.77),JUSTIFY_CENTER|WHITE);
        if (s_twinError>0) { --s_twinError; }
    }
    else { UI_EngineStats_DrawRatings(stats, engine); }
    RECTMENU_DrawInnerRect(&details, MM_CHARACTER_SELECT_PANEL_NO_SHADOW, gGT->backBuffer->otMem.uiOT);
}

#include "MM_TwinGarage.c"

static void MM_CharactersExpanded_Update(void)
{
    const int players = GAME_TRACKER->numPlyrNextGame;
    if (g_twin.crew)
    {
        MM_TwinPick();
        if (g_twin.garage)
        {
            MM_CharactersExpanded_ApplySelections();
            return;
        }
    }
    else
    {
        for (int player = 0; player < players; player++) { MM_CharactersExpanded_HandleInput(player); }
    }
    MM_CharactersExpanded_ReleaseTaken();
    MM_CharactersExpanded_ApplySelections();
    for (int player = 0; player < players; player++)
    {
        if (!s_expandedPlayers[player].filterOpen) { MM_CharactersExpanded_DrawPreview(player); }
        MM_CHARACTER_SELECT_ANGLE[player] += MM_CHARACTER_SELECT_SPIN_STEP;
    }
    for (int player = 0; player < players; player++)
    {
        if (s_expandedPlayers[player].filterOpen) { MM_CharactersExpanded_DrawFilter(player); }
        else { MM_CharactersExpanded_DrawGrid(player); }
    }
}
