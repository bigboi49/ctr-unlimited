#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <platform/config/native_character_favorites.h>
#include <platform/custom-characters/native_character_library.h>
#include <platform/native_assets.h>
#include <platform/native_path.h>
#include <platform/native_ini.h>

// One tagged family identity per line. Keep absent packages on disk.
typedef char FavoriteKey[NATIVE_CHARACTER_TEXT_BYTES + sizeof("custom:")];
static FavoriteKey *s_keys;
static size_t s_count, s_capacity;
static char s_path[NATIVE_CHARACTER_PATH_BYTES];
static bool s_loaded;

static int Favorites_Compare(const void *a, const void *b)
{
    return strcmp(a, b);
}

static bool Favorites_ReserveOne(void)
{
    if (s_count < s_capacity) { return true; }
    if (s_capacity > SIZE_MAX / sizeof(*s_keys) / 2) { return false; }
    size_t capacity = s_capacity ? 2 * s_capacity : 1;
    FavoriteKey *keys = realloc(s_keys, capacity * sizeof(*keys));
    if (!keys) { return false; }
    s_keys = keys;
    s_capacity = capacity;
    return true;
}

bool NativeCharacterFavorites_Prepare(void)
{
    if (s_loaded) { return true; }
    s_count = 0;
    if (!NativePath_Join(s_path, sizeof(s_path), NativeStr8_FromCString(NativeAssets_GetBaseDir()),
                         NATIVE_STR8_LIT("character-favorites.txt"))) { return false; }
    FILE *file = fopen(s_path, "r");
    if (!file)
    {
        s_loaded = errno == ENOENT;
        return s_loaded;
    }
    char line[sizeof(FavoriteKey) + 2];
    bool valid = true;
    while (fgets(line, sizeof(line), file))
    {
        line[strcspn(line, "\r\n")] = 0;
        if (!line[0]) { continue; }
        if (strlen(line) >= sizeof(FavoriteKey)) { valid = false; break; }
        if (!Favorites_ReserveOne()) { valid = false; break; }
        strcpy(s_keys[s_count++], line);
    }
    s_loaded = valid && !ferror(file);
    fclose(file);
    if (s_loaded && s_count > 1)
    {
        qsort(s_keys, s_count, sizeof(*s_keys), Favorites_Compare);
        size_t unique = 1;
        for (size_t i = 1; i < s_count; i++)
        {
            if (strcmp(s_keys[i], s_keys[unique - 1]) == 0) { continue; }
            if (unique != i) { memcpy(s_keys[unique], s_keys[i], sizeof(FavoriteKey)); }
            unique++;
        }
        s_count = unique;
    }
    return s_loaded;
}

static bool Favorites_Find(int entry, const char *identity, FavoriteKey key, size_t *index)
{
    if (identity) { snprintf(key, sizeof(FavoriteKey), "custom:%s", identity); }
    else { snprintf(key, sizeof(FavoriteKey), "retail:%d", entry); }
    size_t first = 0, end = s_count;
    while (first < end)
    {
        size_t mid = first + (end - first) / 2;
        if (strcmp(s_keys[mid], key) < 0) { first = mid + 1; }
        else { end = mid; }
    }
    if (index) { *index = first; }
    return first < s_count && !strcmp(s_keys[first], key);
}

bool NativeCharacterFavorites_Has(int entry, const char *identity)
{
    FavoriteKey key;
    return s_loaded && Favorites_Find(entry, identity, key, NULL);
}

static bool Favorites_Write(FILE *file, const void *context)
{
    (void)context;
    for (size_t i = 0; i < s_count; i++)
    {
        if (fprintf(file, "%s\n", s_keys[i]) < 0) { return false; }
    }
    return true;
}

bool NativeCharacterFavorites_Set(int entry, const char *identity, bool favorite)
{
    if (!NativeCharacterFavorites_Prepare() || (identity && strpbrk(identity, "\r\n"))) { return false; }
    FavoriteKey key;
    size_t index;
    if (Favorites_Find(entry, identity, key, &index) == favorite) { return true; }
    if (favorite)
    {
        if (!Favorites_ReserveOne()) { return false; }
        memmove(s_keys + index + 1, s_keys + index, (s_count - index) * sizeof(*s_keys));
        strcpy(s_keys[index], key);
        s_count++;
    }
    else
    {
        s_count--;
        memmove(s_keys + index, s_keys + index + 1, (s_count - index) * sizeof(*s_keys));
    }
    if (NativeIni_Save(s_path, Favorites_Write, NULL)) { return true; }
    s_loaded = false;
    return false;
}
