#include <shared/ctr_test.h>
#include <common.h>
#include <game/230/character-select/character_select_sections.h>
#include <game/230/character-select/character_select_list.h>

static void TestRosterWindows(void)
{
    const int factors[] = {1000, 750, 833, 563};
    for (int i = 0; i < (int)len(factors); i++)
    {
        for (int players = 1; players <= 4; players++)
        {
            const struct CharacterSelectPanel panel = CharacterSelectSections_Grid(players, factors[i]);
            const int width = panel.columns * CHARACTER_SHARED_COLUMN_STEP * panel.scale / CHARACTER_SHARED_SCALE_ONE;
            const int height = panel.rows * CHARACTER_SHARED_ROW_STEP * panel.scale / CHARACTER_SHARED_SCALE_ONE;
            CTR_TEST_CHECK(panel.columns == 8 && panel.rows == (players == 1 ? 4 : 2),
                "every panel has eight columns, four solo rows or two multiplayer rows");
            CTR_TEST_CHECK(width * factors[i] / 1000 <= (players == 1 ? CHARACTER_SHARED_GRID_WIDTH : CHARACTER_PANEL_WIDTH),
                "portrait panels fit the selected aspect ratio");
            CTR_TEST_CHECK(height <= (players == 1 ? 108 : players == 2 ? 54 : 41),
                "the grid leaves room for the preview and ratings");

            const int counts[] = {1, 3, 16, 32, 38, 41, 60, 84, 100, 187, 256, 551, 1025};
            for (int j = 0; j < (int)len(counts); j++)
            {
                const struct CharacterSelectList list = {
                    .count = counts[j], .columns = panel.columns, .visibleRows = panel.rows,
                };
                const int first = CharacterSelectList_ScrollTo(&list, 0, list.count - 1);
                CTR_TEST_CHECK(first >= 0 && first * list.columns < list.count &&
                    (first + panel.rows) * list.columns >= list.count, "growing rosters never hide the last racer");
            }
        }
    }
    const struct CharacterSelectPanel duo = CharacterSelectSections_Grid(2, 750);
    struct CharacterSelectList list = {.count = 187, .columns = duo.columns, .visibleRows = duo.rows};
    int first[2] = {0, 0};
    first[0] = CharacterSelectList_ScrollTo(&list, first[0], 16);
    CTR_TEST_CHECK(first[0] == 1 && first[1] == 0, "the third row scrolls only the first panel");
    first[1] = CharacterSelectList_ScrollTo(&list, first[1], 186);
    CTR_TEST_CHECK(first[0] == 1 && first[1] == 22, "player two can wrap to the partial last row independently");
    list.visibleRows = CharacterSelectSections_Grid(1, 750).rows;
    CTR_TEST_CHECK(CharacterSelectList_ScrollTo(&list, 0, 31) == 0 &&
        CharacterSelectList_ScrollTo(&list, 0, 32) == 1, "solo scroll starts at racer 33");
    list.count = 3;
    CTR_TEST_CHECK(CharacterSelectList_ScrollTo(&list, 20, 2) == 0, "small teams clear a stale scroll");
}

static void TestFilters(void)
{
    CTR_TEST_SECTION("game and team filters share the same roster identities");
    const struct CharacterSelectLabels labels[] = {
        {"Crash Team Racing", "Crash"}, {"Kingdom Hearts", "Wonderland"},
        {"Warcraft", "Horde"}, {"Kingdom Hearts", "Destiny Islands"},
        {"Crash Nitro Kart", "Crash"}, {"Kingdom Hearts", "Wonderland"},
        {"kingdom hearts", "wonderland"}, {"Warcraft", "Alliance"},
    };
    struct CharacterSelectSections sections = {0};
    const bool ready = CharacterSelectSections_Build(&sections, labels, len(labels));
    CTR_TEST_CHECK(ready, "filter index prepared");
    if (!ready) { return; }

    const struct CharacterSelectFilter all = {0}, crash = {0, 2}, hearts = {3, 0}, wonderland = {3, 2};
    CTR_TEST_CHECK(sections.gameCount == 5 && sections.games[0].count == 6 &&
        !strcmp(sections.games[hearts.game].name, "Kingdom Hearts"), "both columns are alphabetical and ignore case");
    const int expected[] = {0, 4, 1, 5, 6, 2, 3, 7};
    CTR_TEST_CHECK(!memcmp(sections.members, expected, sizeof(expected)), "all preserves the familiar team order");
    CTR_TEST_CHECK(CharacterSelectSections_Range(&sections, all)->count == len(labels) &&
        CharacterSelectSections_Range(&sections, hearts)->count == 4 &&
        CharacterSelectSections_Range(&sections, wonderland)->count == 3, "all games, whole game or one world");
    CTR_TEST_CHECK(CharacterSelectSections_Range(&sections, crash)->count == 2 &&
        CharacterSelectSections_Range(&sections, (struct CharacterSelectFilter){1, 1})->count == 1,
        "a team shared by two games can be browsed together or separately");
    CTR_TEST_CHECK(CharacterSelectSections_Find(&sections, hearts, 3) == 3 &&
        CharacterSelectSections_Find(&sections, wonderland, 3) == -1 &&
        CharacterSelectSections_Find(&sections, wonderland, 5) == 1 &&
        CharacterSelectSections_Find(&sections, all, 5) == 3, "preserve a family when widening a filter");
    CTR_TEST_CHECK(CharacterSelectSections_Find(&sections, hearts, -1) == -1 &&
        CharacterSelectSections_Find(&sections, hearts, len(labels)) == -1, "invalid positions are never indexed");

    struct CharacterSelectFilter seats[] = {hearts, crash, wonderland, all};
    CharacterSelectSections_Step(&sections, &seats[0], true, -1);
    CharacterSelectSections_Step(&sections, &seats[1], true, 10);
    CTR_TEST_CHECK(seats[0].team == 2 && seats[1].team == 5 && seats[2].team == 2 && !seats[3].team,
        "wrap and last-page jumps use the correct player's list");
    CharacterSelectSections_Step(&sections, &seats[0], false, 1);
    CTR_TEST_CHECK(seats[0].game == 4 && seats[0].team == 0 && seats[2].game == 3 && seats[2].team == 2,
        "changing game resets only the owner's team");
    CharacterSelectSections_Step(&sections, &seats[0], false, 1);
    CTR_TEST_CHECK(seats[0].game == 0, "quick cycling wraps through all games");
    CTR_TEST_CHECK(CharacterSelectSections_Build(&sections, labels, 1) &&
        sections.gameCount == 2 && sections.games[0].count == 2 && sections.teams[0].count == 1,
        "refresh replaces old filters, even for a one-driver library");
    CharacterSelectSections_Clear(&sections);
    CTR_TEST_CHECK(!sections.gameCount && !sections.members && !sections.games && !sections.teams && !sections.slots,
        "all index storage is released with the roster");
    CTR_TEST_CHECK(!strcmp(CharacterSelectSections_Team("Wonderland", "Kingdom Hearts"), "Wonderland") &&
        !strcmp(CharacterSelectSections_Team("", "Kingdom Hearts"), "Kingdom Hearts") &&
        !strcmp(CharacterSelectSections_Team("", ""), "Guests"), "older packages retain fallback groups");
    CTR_TEST_CHECK(!strcmp(CharacterSelectSections_Game("teKKen 3"), "Tekken") &&
        !strcmp(CharacterSelectSections_Game("Toy Story Racer"), "Toy Story") &&
        !strcmp(CharacterSelectSections_Game("New Game"), "New Game"), "merge duplicate import labels and accept new games");
}

static void TestLargeRoster(void)
{
    CTR_TEST_SECTION("large roster navigation and membership");
    enum { COUNT = 550, GROUPS = 63 };
    struct CharacterSelectLabels labels[COUNT];
    char names[GROUPS][16];
    for (int i = 0; i < GROUPS; ++i) { snprintf(names[i], sizeof(names[i]), "Group %02d", i); }
    for (int i = 0; i < COUNT; ++i)
    {
        labels[i] = (struct CharacterSelectLabels){names[i % 26], names[(i * 5) % GROUPS]};
    }
    struct CharacterSelectSections sections = {0};
    const bool ready = CharacterSelectSections_Build(&sections, labels, COUNT);
    CTR_TEST_CHECK(ready, "large filter index prepared");
    if (!ready) { return; }
    bool complete = true;
    for (int g = 0; g < sections.gameCount; ++g)
    {
        const struct CharacterSelectSection game = sections.games[g];
        for (int t = 0; t < game.count; ++t)
        {
            const struct CharacterSelectFilter filter = {g, t};
            const struct CharacterSelectSection *team = CharacterSelectSections_Range(&sections, filter);
            for (int i = 0; i < COUNT; ++i)
            {
                const int index = CharacterSelectSections_Find(&sections, filter, i);
                const bool match = (!g || !strcmp(labels[i].game, game.name)) &&
                                   (!t || !strcmp(labels[i].team, team->name));
                if (match != (index >= 0) || (index >= 0 && sections.members[team->first + index] != i)) { complete = false; }
            }
        }
    }
    CTR_TEST_CHECK(complete, "every family's forward and reverse lookups match its game and team");
    CharacterSelectSections_Clear(&sections);
    for (int rows = 5; rows <= 10; rows += 5)
    {
        for (int count = 1; count <= GROUPS; ++count)
        {
            for (int selected = 0; selected < count; ++selected)
            {
                const int first = CharacterSelectSections_FirstVisible(count, selected, rows);
                CTR_TEST_CHECK(first >= 0 && first <= selected && selected < first + rows &&
                    (count < rows ? first == 0 : first + rows <= count), "visible filter rows follow the selection");
            }
        }
    }
}

int main(void)
{
    TestFilters();
    TestLargeRoster();
    TestRosterWindows();
    return CtrTest_Summary();
}
