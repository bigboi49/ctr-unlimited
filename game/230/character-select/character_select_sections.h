#ifndef CTR_CHARACTER_SELECT_SECTIONS_H
#define CTR_CHARACTER_SELECT_SECTIONS_H

#include <platform/native_str8.h>
#include <stdlib.h>

// Index zero in either column means all. The team column belongs to
// the highlighted game, including a cross-game team list under All Games.
struct CharacterSelectSection { const char *name; int first; int count; };
struct CharacterSelectFilter { int game; int team; };
struct CharacterSelectSections
{
    // A game spans team sections. Each team spans roster positions.
    struct CharacterSelectSection *games;
    struct CharacterSelectSection *teams;
    int gameCount;
    int *members;
    int *slots;
};

struct CharacterSelectLabels { const char *game; const char *team; };

struct CharacterSelectPanel { int columns; int rows; int scale; };

enum { CHARACTER_ROSTER_COLUMNS = 8, CHARACTER_SOLO_ROWS = 4, CHARACTER_MULTIPLAYER_ROWS = 2,
       CHARACTER_SHARED_GRID_WIDTH = 468, CHARACTER_PANEL_WIDTH = 222,
       CHARACTER_SHARED_COLUMN_STEP = 60, CHARACTER_SHARED_ROW_STEP = 36,
       CHARACTER_SHARED_SCALE_ONE = 4096, CHARACTER_SHARED_SCALE_MAX = 3072,
       CHARACTER_COMPACT_SCALE_MAX = 2304 };

static inline int CharacterSelectSections_CompareName(const char *a, const char *b)
{
    while (*a && NativeStr8_ToLowerAscii((u8)*a) == NativeStr8_ToLowerAscii((u8)*b))
    {
        a++;
        b++;
    }
    return (int)NativeStr8_ToLowerAscii((u8)*a) - (int)NativeStr8_ToLowerAscii((u8)*b);
}

static inline int CharacterSelectSections_Compare(const void *a, const void *b)
{
    const struct CharacterSelectSection *left = a, *right = b;
    return CharacterSelectSections_CompareName(left->name, right->name);
}

static inline const char *CharacterSelectSections_Game(const char *universe)
{
    // These source titles were imported under two names in older packs.
    if (!CharacterSelectSections_CompareName(universe, "Tekken 3")) { return "Tekken"; }
    if (!CharacterSelectSections_CompareName(universe, "Toy Story Racer")) { return "Toy Story"; }
    return *universe ? universe : "Guests";
}

static inline const char *CharacterSelectSections_Team(const char *team, const char *universe)
{
    return *team ? team : CharacterSelectSections_Game(universe);
}

static inline void CharacterSelectSections_Clear(struct CharacterSelectSections *sections)
{
    free(sections->games);
    free(sections->teams);
    free(sections->members);
    free(sections->slots);
    *sections = (struct CharacterSelectSections){0};
}

static inline int CharacterSelectSections_Intern(struct CharacterSelectSection *rows, int *count, const char *name)
{
    for (int row = 1; row < *count; row++)
    {
        if (!CharacterSelectSections_CompareName(rows[row].name, name)) { return row; }
    }
    const int row = (*count)++;
    rows[row] = (struct CharacterSelectSection){.name = name};
    return row;
}

// Each family occurs twice, once in All Games and once under its own game.
// Sort the labels after packing members to preserve the original grid order.
// Reverse slots keep drawing and input independent of the full roster size.
static inline bool CharacterSelectSections_Build(struct CharacterSelectSections *sections,
    const struct CharacterSelectLabels *labels, int count)
{
    CharacterSelectSections_Clear(sections);
    if (count <= 0) { return false; }
    const size_t families = (size_t)count;
    sections->games = malloc((families + 1) * sizeof(*sections->games));
    sections->members = malloc(2 * families * sizeof(*sections->members));
    sections->slots = malloc(2 * families * sizeof(*sections->slots));
    if (!sections->games || !sections->members || !sections->slots)
    {
        CharacterSelectSections_Clear(sections);
        return false;
    }
    sections->games[0] = (struct CharacterSelectSection){.name = "All Games"};
    sections->gameCount = 1;
    for (int i = 0; i < count; i++)
    {
        CharacterSelectSections_Intern(sections->games, &sections->gameCount, labels[i].game);
    }
    qsort(sections->games + 1, sections->gameCount - 1, sizeof(*sections->games), CharacterSelectSections_Compare);
    // One catch-all per game, at most one global and one game-specific team per family.
    sections->teams = malloc((sections->gameCount + 2 * families) * sizeof(*sections->teams));
    if (!sections->teams)
    {
        CharacterSelectSections_Clear(sections);
        return false;
    }
    int team = 0, member = 0;
    for (int g = 0; g < sections->gameCount; g++)
    {
        struct CharacterSelectSection *game = &sections->games[g];
        game->first = team;
        game->count = 1;
        struct CharacterSelectSection *teams = &sections->teams[team];
        teams[0] = (struct CharacterSelectSection){.name = "All Teams", .first = member};
        int *slots = &sections->slots[g ? count : 0];
        for (int i = 0; i < count; i++)
        {
            if (g && CharacterSelectSections_CompareName(game->name, labels[i].game)) { continue; }
            const int row = CharacterSelectSections_Intern(teams, &game->count, labels[i].team);
            teams[row].count++;
            slots[i] = row;
        }
        for (int row = 1; row < game->count; row++)
        {
            teams[row].first = member;
            member += teams[row].count;
            teams[row].count = 0;
        }
        teams[0].count = member - teams[0].first;
        for (int i = 0; i < count; i++)
        {
            if (g && CharacterSelectSections_CompareName(game->name, labels[i].game)) { continue; }
            struct CharacterSelectSection *group = &teams[slots[i]];
            slots[i] = group->first + group->count++;
            sections->members[slots[i]] = i;
        }
        qsort(teams + 1, game->count - 1, sizeof(*teams), CharacterSelectSections_Compare);
        team += game->count;
    }
    return true;
}

static inline const struct CharacterSelectSection *CharacterSelectSections_Range(
    const struct CharacterSelectSections *sections, struct CharacterSelectFilter filter)
{
    return &sections->teams[sections->games[filter.game].first + filter.team];
}

static inline int CharacterSelectSections_Find(const struct CharacterSelectSections *sections,
    struct CharacterSelectFilter filter, int position)
{
    const struct CharacterSelectSection *range = CharacterSelectSections_Range(sections, filter);
    const int total = sections->teams[0].count;
    if (position < 0 || position >= total) { return -1; }
    const int slot = sections->slots[(filter.game ? total : 0) + position] - range->first;
    return slot >= 0 && slot < range->count ? slot : -1;
}

// A single step wraps. Page jumps land on the first or last entry before
// wrapping so a partial last page cannot be skipped.
static inline void CharacterSelectSections_Step(const struct CharacterSelectSections *sections,
    struct CharacterSelectFilter *filter, bool teams, int step)
{
    const int count = teams ? sections->games[filter->game].count : sections->gameCount;
    const int row = teams ? filter->team : filter->game;
    int next = row + step;
    if (next < 0) { next = row == 0 ? count - 1 : 0; }
    if (next >= count) { next = row == count - 1 ? 0 : count - 1; }
    if (teams) { filter->team = next; }
    else if (next != row)
    {
        filter->game = next;
        filter->team = 0;
    }
}

static inline int CharacterSelectSections_FirstVisible(int count, int selected, int rows)
{
    int first = selected - rows / 2;
    if (first + rows > count) { first = count - rows; }
    return first < 0 ? 0 : first;
}

// Fixed navigation stride in every filter. Each multiplayer panel has half
// the available width. Stacked panels are also capped by their vertical space.
static inline struct CharacterSelectPanel CharacterSelectSections_Grid(int players, int aspectFactor)
{
    const int rows = players == 1 ? CHARACTER_SOLO_ROWS : CHARACTER_MULTIPLAYER_ROWS;
    int scale = players >= 3 ? CHARACTER_COMPACT_SCALE_MAX : CHARACTER_SHARED_SCALE_MAX;
    if (players > 1)
    {
        const int fit = CHARACTER_PANEL_WIDTH * 1000 * CHARACTER_SHARED_SCALE_ONE /
            (CHARACTER_ROSTER_COLUMNS * CHARACTER_SHARED_COLUMN_STEP * aspectFactor);
        if (fit < scale) { scale = fit; }
    }
    return (struct CharacterSelectPanel){CHARACTER_ROSTER_COLUMNS, rows, scale};
}
#endif
