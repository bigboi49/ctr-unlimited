#include <shared/ctr_test.h>
#include <common.h>
#include <game/230/character-select/character_select_list.h>
#include <game/230/character-select/character_select_sort.h>

enum
{
	TEST_LIST_COLUMNS = 8,
	// Three full rows and a last row of three entries.
	TEST_LIST_COUNT = 3 * TEST_LIST_COLUMNS + 3,
	TEST_LIST_LARGE_COUNT = 200,
};

static bool s_blocked[TEST_LIST_LARGE_COUNT];

static bool IsSelectable(int entry, void *context)
{
	(void)context;
	return !s_blocked[entry];
}

static struct CharacterSelectList MakeList(int count, int columns, int visibleRows)
{
	memset(s_blocked, 0, sizeof(s_blocked));
	return (struct CharacterSelectList){count, columns, visibleRows, IsSelectable, NULL};
}

static void TestWrap(void)
{
	CTR_TEST_SECTION("navigation wraps within rows and over rows");
	struct CharacterSelectList list = MakeList(TEST_LIST_COUNT, TEST_LIST_COLUMNS, 3);
	CTR_TEST_CHECK(CharacterSelectList_Rows(&list) == 4, "an incomplete last row still counts as a row");
	CTR_TEST_CHECK(CharacterSelectList_Move(&list, 0, CHARACTER_SELECT_DIR_LEFT) == TEST_LIST_COLUMNS - 1 &&
	               CharacterSelectList_Move(&list, TEST_LIST_COLUMNS - 1, CHARACTER_SELECT_DIR_RIGHT) == 0,
	               "left and right wrap within the same row instead of changing row");
	CTR_TEST_CHECK(CharacterSelectList_Move(&list, 24, CHARACTER_SELECT_DIR_LEFT) == 26 &&
	               CharacterSelectList_Move(&list, 26, CHARACTER_SELECT_DIR_RIGHT) == 24,
	               "the incomplete last row wraps over its own entries");
	CTR_TEST_CHECK(CharacterSelectList_Move(&list, 1, CHARACTER_SELECT_DIR_UP) == 25 &&
	               CharacterSelectList_Move(&list, 25, CHARACTER_SELECT_DIR_DOWN) == 1,
	               "up and down wrap within a column the last row has");
	CTR_TEST_CHECK(CharacterSelectList_Move(&list, 21, CHARACTER_SELECT_DIR_DOWN) == 26 &&
	               CharacterSelectList_Move(&list, 5, CHARACTER_SELECT_DIR_UP) == 26,
	               "a column missing from the last row enters it at its last entry");
	CTR_TEST_CHECK(CharacterSelectList_Move(&list, 26, CHARACTER_SELECT_DIR_UP) == 18 &&
	               CharacterSelectList_Move(&list, 26, CHARACTER_SELECT_DIR_DOWN) == 2,
	               "leaving the short last row keeps its column");
	CTR_TEST_CHECK(CharacterSelectList_Move(&list, 8, CHARACTER_SELECT_DIR_DOWN) == 16 &&
	               CharacterSelectList_Move(&list, 8, CHARACTER_SELECT_DIR_UP) == 0,
	               "moves inside the grid step one row");
}

static void TestBlocked(void)
{
	CTR_TEST_SECTION("grey and locked entries are skipped");
	struct CharacterSelectList list = MakeList(TEST_LIST_COUNT, TEST_LIST_COLUMNS, 3);
	s_blocked[1] = true;
	s_blocked[2] = true;
	CTR_TEST_CHECK(CharacterSelectList_Move(&list, 0, CHARACTER_SELECT_DIR_RIGHT) == 3,
	               "consecutive unselectable entries are skipped");
	s_blocked[0] = true;
	CTR_TEST_CHECK(CharacterSelectList_Move(&list, 3, CHARACTER_SELECT_DIR_LEFT) == TEST_LIST_COLUMNS - 1,
	               "skipping continues past the wrap");
	s_blocked[25] = true;
	CTR_TEST_CHECK(CharacterSelectList_Move(&list, 9, CHARACTER_SELECT_DIR_UP) == 17,
	               "a column skips its blocked first and last entries across the wrap");
	struct CharacterSelectList single = MakeList(TEST_LIST_COUNT, TEST_LIST_COLUMNS, 3);
	for (int entry = 0; entry < TEST_LIST_COUNT; entry++) { s_blocked[entry] = entry != 10; }
	CTR_TEST_CHECK(CharacterSelectList_Move(&single, 10, CHARACTER_SELECT_DIR_RIGHT) == 10 &&
	               CharacterSelectList_Move(&single, 10, CHARACTER_SELECT_DIR_DOWN) == 10,
	               "the only selectable entry keeps the cursor in place");
	CTR_TEST_CHECK(CharacterSelectList_NearestSelectable(&single, 3) == 10 &&
	               CharacterSelectList_NearestSelectable(&single, 10) == 10,
	               "the nearest selectable entry is found from anywhere, including itself");
	s_blocked[10] = true;
	CTR_TEST_CHECK(CharacterSelectList_NearestSelectable(&single, 10) == -1, "no selectable entry reports none");
}

static void TestNearest(void)
{
	CTR_TEST_SECTION("a confirmed character moves other cursors to the nearest free entry");
	struct CharacterSelectList list = MakeList(TEST_LIST_COUNT, TEST_LIST_COLUMNS, 3);
	s_blocked[12] = true;
	CTR_TEST_CHECK(CharacterSelectList_NearestSelectable(&list, 12) == 13, "a later neighbour wins at equal distance");
	s_blocked[13] = true;
	CTR_TEST_CHECK(CharacterSelectList_NearestSelectable(&list, 12) == 11, "the earlier neighbour is used when the later is taken");
	s_blocked[TEST_LIST_COUNT - 1] = true;
	CTR_TEST_CHECK(CharacterSelectList_NearestSelectable(&list, TEST_LIST_COUNT - 1) == TEST_LIST_COUNT - 2,
	               "the last entry looks back without reading past the list");
}

static void TestScroll(void)
{
	CTR_TEST_SECTION("scrolling keeps the cursor visible");
	struct CharacterSelectList list = MakeList(TEST_LIST_LARGE_COUNT, TEST_LIST_COLUMNS, 3);
	const int rows = CharacterSelectList_Rows(&list);
	CTR_TEST_CHECK(rows == 25, "two hundred entries fill twenty-five rows");
	CTR_TEST_CHECK(CharacterSelectList_ScrollTo(&list, 0, 2 * TEST_LIST_COLUMNS) == 0,
	               "a visible row does not scroll");
	CTR_TEST_CHECK(CharacterSelectList_ScrollTo(&list, 0, 3 * TEST_LIST_COLUMNS) == 1,
	               "moving below the window scrolls by one row");
	int last = CharacterSelectList_Move(&list, 0, CHARACTER_SELECT_DIR_UP);
	CTR_TEST_CHECK(last == (rows - 1) * TEST_LIST_COLUMNS && CharacterSelectList_ScrollTo(&list, 0, last) == rows - 3,
	               "wrapping from the first to the last row shows the last rows");
	int first = CharacterSelectList_Move(&list, last, CHARACTER_SELECT_DIR_DOWN);
	CTR_TEST_CHECK(first == 0 && CharacterSelectList_ScrollTo(&list, rows - 3, first) == 0,
	               "wrapping from the last to the first row returns to the top");
	CTR_TEST_CHECK(CharacterSelectList_ScrollTo(&list, rows, 0) == 0 && CharacterSelectList_ScrollTo(&list, rows + 5, 199) == rows - 3,
	               "a stale scroll position is clamped to the list");
	struct CharacterSelectList shortList = MakeList(5, TEST_LIST_COLUMNS, 3);
	CTR_TEST_CHECK(CharacterSelectList_ScrollTo(&shortList, 2, 4) == 0, "a list shorter than the window never scrolls");
}

static void TestCharacterSort(void)
{
	const struct CharacterSortItem items[] = {
		{.entry = 0, .name = "Charlie", .engine = SPEED},
		{.entry = 3, .name = "Beta", .engine = ACCEL, .favorite = true},
		{.entry = 16, .name = "alpha", .identity = "z", .author = 1, .createdAt = 30},
		{.entry = 17, .name = "Alpha", .identity = "a", .author = 2, .createdAt = 40, .favorite = true}
	};
	struct CharacterSortKey keys[len(items)];
	struct CharacterFilter first = {.order = CHARACTER_SORT_NAME};
	struct CharacterFilter second = first;
	int entries[4][len(items)] = {{0}};
	int cursors[4] = {0};
	int initial = CharacterSort_Prepare(items, len(items), &first, keys);
	for (int p = 0; p < 4; p++)
	{
		CharacterSort_UpdateEntries(entries[p], &cursors[p], keys, initial);
	}
	struct CharacterFilter changes[] = {
		{.order = CHARACTER_SORT_CUSTOM}, {.order = CHARACTER_SORT_ENGINE}, {.author = 2}
	};
	for (int p = 2; p >= 0; p--)
	{
		int size = CharacterSort_Prepare(items, len(items), &changes[p], keys);
		bool kept = CharacterSort_UpdateEntries(entries[p], &cursors[p], keys, size);
		CTR_TEST_CHECK(kept == (p != 2), "only P3 loses the original selection to an author filter");
	}
	CTR_TEST_CHECK(entries[0][0] == 16 && entries[1][0] == 16 && entries[2][0] == 17 &&
	               entries[3][0] == 17 && entries[3][1] == 16 && entries[3][cursors[3]] == 0,
	               "P1 changing order preserves independent views and P4's initial alphabetical order");
	CTR_TEST_CHECK(entries[0][cursors[0]] == 0 && entries[1][cursors[1]] == 0 && cursors[2] == 0,
	               "reorder keeps identity, filtered cursors fall back to the first result");
	int count = CharacterSort_Prepare(items, len(items), &first, keys);
	CTR_TEST_CHECK(count == 4 && keys[0].item->entry == 17 && keys[1].item->entry == 16 &&
	               keys[2].item->entry == 3, "alphabetical ties use identity, independent of case");
	second.order = CHARACTER_SORT_ENGINE;
	CharacterSort_Prepare(items, len(items), &second, keys);
	CTR_TEST_CHECK(keys[0].item->entry == 16 && keys[1].item->entry == 17 && first.order == CHARACTER_SORT_NAME,
	               "class sort preserves ties and leaves P1 alone");
	second.order = CHARACTER_SORT_CUSTOM;
	CharacterSort_Prepare(items, len(items), &second, keys);
	CTR_TEST_CHECK(keys[0].item->entry == 16 && keys[2].item->entry == 0, "custom families first");
	second.order = CHARACTER_SORT_RECENT;
	CharacterSort_Prepare(items, len(items), &second, keys);
	CTR_TEST_CHECK(keys[0].item->entry == 17 && keys[2].item->entry == 0, "newest first with stable unknown dates");
	second.order = CHARACTER_SORT_FAVORITES;
	CharacterSort_Prepare(items, len(items), &second, keys);
	CTR_TEST_CHECK(keys[0].item->entry == 3 && keys[1].item->entry == 17, "favorite groups retain default order");
	second = (struct CharacterFilter){.source = CHARACTER_SOURCE_CUSTOM, .engine = BALANCED + 1, .author = 2, .favorites = true};
	count = CharacterSort_Prepare(items, len(items), &second, keys);
	CTR_TEST_CHECK(count == 1 && keys[0].item->entry == 17, "filters intersect");
	second.source = CHARACTER_SOURCE_RETAIL;
	CTR_TEST_CHECK(!CharacterSort_Prepare(items, len(items), &second, keys), "empty intersections are safe");
	second = (struct CharacterFilter){0};
	CTR_TEST_CHECK(CharacterSort_Prepare(items, len(items), &second, keys) == 4 && keys[0].item->entry == 0,
	               "reset restores default roster");
}

static void TestAuthorIndex(void)
{
	struct CharacterSortItem items[] = {
		{.entry = 0}, {.entry = 16, .authorName = "Zed"}, {.entry = 17, .authorName = ""},
		{.entry = 18, .authorName = "Ada"}, {.entry = 19, .authorName = "Zed"},
		{.entry = 20, .authorName = "Ada"}, {.entry = 21, .authorName = "ada"},
	};
	struct CharacterSortKey keys[len(items)];
	const char *authors[len(items) + 1] = {0};
	int total = CharacterSort_IndexAuthors(items, len(items), keys, authors);
	CTR_TEST_CHECK(total == 3 && !strcmp(authors[1], "Zed") && !strcmp(authors[2], "Ada") && !strcmp(authors[3], "ada"),
	               "authors retain first appearance and exact spelling");
	CTR_TEST_CHECK(!items[0].author && !items[2].author && items[1].author == 1 && items[4].author == 1,
	               "empty authors are skipped and duplicate authors share a row");
	struct CharacterFilter filter = {.author = 2};
	CTR_TEST_CHECK(CharacterSort_Prepare(items, len(items), &filter, keys) == 2 &&
	               keys[0].item->entry == 18 && keys[1].item->entry == 20, "filter matches both nonadjacent entries");
}

static void TestCharacterPickers(void)
{
	struct CharacterFilter filter = {.order = CHARACTER_SORT_CUSTOM, .engine = SPEED + 1, .author = 15};
	struct CharacterPicker sort, filters;
	CharacterPicker_Open(&sort, CHAR_PICK_ORDER, &filter);
	CharacterPicker_Open(&filters, CHAR_PICK_FILTERS, &filter);
	CTR_TEST_CHECK(sort.selected == CHARACTER_SORT_CUSTOM &&
	               CharacterPicker_Count(sort.page, NUM_CLASSES, 20) == CHARACTER_SORT_COUNT,
	               "sort opens directly on the selected order");
	CTR_TEST_CHECK(filters.selected == 0 && CharacterPicker_Count(filters.page, NUM_CLASSES, 20) == 5,
	               "filters starts with four categories and reset");
	filters.selected = CHAR_PICK_AUTHOR - CHAR_PICK_SOURCE;
	CTR_TEST_CHECK(!CharacterPicker_Choose(&filters, &filter) && filters.page == CHAR_PICK_AUTHOR &&
	               filters.selected == 15 && CharacterPicker_Count(filters.page, NUM_CLASSES, 20) == 21,
	               "opening authors selects the current author beyond the first page");
	filters.selected = 0;
	CharacterPicker_Back(&filters);
	CTR_TEST_CHECK(filters.page == CHAR_PICK_FILTERS && filters.selected == CHAR_PICK_AUTHOR - CHAR_PICK_SOURCE &&
	               filter.author == 15 && sort.selected == CHARACTER_SORT_CUSTOM, "back cancels one level independently");
	filters.selected = CHAR_PICK_ENGINE - CHAR_PICK_SOURCE;
	CTR_TEST_CHECK(!CharacterPicker_Choose(&filters, &filter) && filters.selected == SPEED + 1,
	               "opening engine values restores the current class");
	filters.selected = 0;
	CTR_TEST_CHECK(CharacterPicker_Choose(&filters, &filter) && !filter.engine && filter.author == 15,
	               "All clears only the chosen category");
	CharacterPicker_Back(&filters);
	filters.selected = CHAR_PICK_RESET - CHAR_PICK_SOURCE;
	CTR_TEST_CHECK(CharacterPicker_Choose(&filters, &filter) && !filter.author && filter.order == CHARACTER_SORT_CUSTOM,
	               "reset keeps the character order");
	CharacterPicker_Back(&filters);
	CTR_TEST_CHECK(filters.page == CHAR_PICK_CLOSED && sort.page == CHAR_PICK_ORDER, "closing P2 keeps P1 open");
	sort.selected = CHARACTER_SORT_ENGINE;
	CTR_TEST_CHECK(CharacterPicker_Choose(&sort, &filter) && filter.order == CHARACTER_SORT_ENGINE,
	               "select an order without a second menu");
}

int main(void)
{
	TestCharacterPickers();
	TestAuthorIndex();
	TestCharacterSort();
	TestWrap();
	TestBlocked();
	TestNearest();
	TestScroll();
	return CtrTest_Summary();
}
