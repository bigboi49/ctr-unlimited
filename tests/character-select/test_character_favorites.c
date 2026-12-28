#include <shared/ctr_test_scratch.h>
#include <platform/config/native_character_favorites.c>

static char s_base[NATIVE_CHARACTER_PATH_BYTES];
const char *NativeAssets_GetBaseDir(void) { return s_base; }

int main(void)
{
	const char *suite = "test-character-favorites";
	const char *file = "character-favorites.txt";
	CtrTestScratch_Open(s_base, sizeof(s_base), suite, file);
	CTR_TEST_CHECK(!NativeCharacterFavorites_Has(0, NULL), "missing file starts empty");
	CTR_TEST_CHECK(NativeCharacterFavorites_Set(0, NULL, true) &&
	               NativeCharacterFavorites_Set(20, "pkg", true) &&
	               NativeCharacterFavorites_Set(21, "other", true), "save retail and custom families");
	s_loaded = false;
	CTR_TEST_CHECK(NativeCharacterFavorites_Has(0, NULL) && NativeCharacterFavorites_Has(42, "pkg") &&
	               !NativeCharacterFavorites_Has(20, "different"), "favorites follow identity after reordering");
	CTR_TEST_CHECK(NativeCharacterFavorites_Set(42, "pkg", false), "remove a custom favorite");
	s_loaded = false;
	CTR_TEST_CHECK(!NativeCharacterFavorites_Has(20, "pkg") && NativeCharacterFavorites_Has(0, NULL) &&
	               NativeCharacterFavorites_Has(21, "other"), "other favorites survive removal and reload");
	CTR_TEST_CHECK(NativeCharacterFavorites_Set(0, NULL, false) &&
	               NativeCharacterFavorites_Set(21, "other", false), "clear last favorites");
	s_loaded = false;
	CTR_TEST_CHECK(!NativeCharacterFavorites_Has(21, "other"), "empty file reloads");
	const char duplicates[] = "retail:0\ncustom:pkg\nretail:0\ncustom:pkg\n";
	CTR_TEST_CHECK(SDL_SaveFile(s_path, duplicates, sizeof(duplicates) - 1), "write repeated keys");
	s_loaded = false;
	CTR_TEST_CHECK(NativeCharacterFavorites_Set(0, NULL, false) && NativeCharacterFavorites_Set(20, "pkg", false),
	               "each duplicate favorite can be removed once");
	s_loaded = false;
	CTR_TEST_CHECK(!NativeCharacterFavorites_Has(0, NULL) && !NativeCharacterFavorites_Has(42, "pkg"),
	               "duplicate favorites stay removed after reload");
	free(s_keys);
	CtrTestScratch_Remove(suite, file);
	return CtrTest_Summary();
}
