#include <shared/ctr_test.h>
#include <common.h>
#include <game/230/character-select/character_select_list.h>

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
	CTR_TEST_SECTION("navigation wraps within rows and columns");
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
	CTR_TEST_CHECK(CharacterSelectList_Move(&list, 21, CHARACTER_SELECT_DIR_DOWN) == 5 &&
	               CharacterSelectList_Move(&list, 5, CHARACTER_SELECT_DIR_UP) == 21,
	               "a column missing from the last row wraps between its first and last full rows");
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

static void TestGrowingRoster(void)
{
	CTR_TEST_SECTION("compact rosters show new racers and navigate incomplete rows");
	struct CharacterSelectList list = MakeList(26, 10, 3);
	for (int entry = 0; entry < list.count; entry++)
	{
		CTR_TEST_CHECK(CharacterSelectList_ScrollTo(&list, 0, entry) == 0,
		               "the full 26-racer roster remains visible without scrolling");
	}
	CTR_TEST_CHECK(CharacterSelectList_Move(&list, 25, CHARACTER_SELECT_DIR_RIGHT) == 20,
	               "the final partial row wraps without highlighting empty cells");
	CTR_TEST_CHECK(CharacterSelectList_Move(&list, 5, CHARACTER_SELECT_DIR_UP) == 25,
	               "the last new racer remains reachable by wrapping vertically");
	list = MakeList(43, 10, 4);
	CTR_TEST_CHECK(CharacterSelectList_ScrollTo(&list, 0, 42) == 1,
	               "a roster beyond forty scrolls to reveal its last partial row");
	CTR_TEST_CHECK(CharacterSelectList_Move(&list, 42, CHARACTER_SELECT_DIR_DOWN) == 2,
	               "the larger roster still wraps to its first row");
}

static void TestRandomAndScroll(void)
{
    CTR_TEST_SECTION("random roster action and scrollbar");
    struct CharacterSelectList list = MakeList(8, TEST_LIST_COLUMNS, 2);
    s_blocked[2] = s_blocked[3] = s_blocked[7] = true;
    int counts[8] = {0};
    for (unsigned draw = 0; draw < 40; draw++)
    {
        int cell = CharacterSelectList_Roll(&list, draw);
        CTR_TEST_CHECK(cell >= 1 && cell < list.count, "rolls cannot choose the action itself");
        if (cell >= 1 && cell < list.count) { counts[cell]++; }
    }
    for (int i = 1; i < list.count; i++)
    {
        CTR_TEST_CHECK(counts[i] == (s_blocked[i] ? 0 : 10), "each free family has one ticket");
        s_blocked[i] = true;
    }
    CTR_TEST_CHECK(CharacterSelectList_Roll(&list, 1) == -1, "no candidates leaves the picker open");
    s_blocked[7] = false;
    CTR_TEST_CHECK(CharacterSelectList_Roll(&list, 13) == 7, "one free racer is always selected");
    CTR_TEST_CHECK(CharacterSelectList_Thumb(4, 4, 0, 96).length == 0, "no rail on a short team");
    struct CharacterSelectScrollThumb top = CharacterSelectList_Thumb(25, 2, 0, 42);
    struct CharacterSelectScrollThumb bottom = CharacterSelectList_Thumb(25, 2, 23, 42);
    CTR_TEST_CHECK(top.offset == 0 && top.length >= 6 && bottom.offset + bottom.length == 42,
        "the thumb reaches both ends even with a partial last row");
}

int main(void)
{
	TestWrap();
	TestBlocked();
	TestNearest();
	TestScroll();
	TestGrowingRoster();
    TestRandomAndScroll();
	return CtrTest_Summary();
}
