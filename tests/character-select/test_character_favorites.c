#include <shared/ctr_test_scratch.h>
#include <platform/config/native_character_favorites.c>

static char s_base[NATIVE_CHARACTER_PATH_BYTES];
const char *NativeAssets_GetBaseDir(void) { return s_base; }

static void ReloadFavorites(void)
{
	s_loaded = false;
	CTR_TEST_CHECK(NativeCharacterFavorites_Prepare(), "prepare favorites after restart");
}

int main(void)
{
	const char *suite = "test-character-favorites";
	const char *file = "character-favorites.txt";
	CtrTestScratch_Open(s_base, sizeof(s_base), suite, file);
	CTR_TEST_CHECK(NativeCharacterFavorites_Prepare(), "missing file is a valid empty roster");
	CTR_TEST_CHECK(!NativeCharacterFavorites_Has(0, NULL), "missing file starts empty");
	CTR_TEST_CHECK(NativeCharacterFavorites_Set(0, NULL, true) &&
	               NativeCharacterFavorites_Set(20, "pkg", true) &&
	               NativeCharacterFavorites_Set(21, "other", true), "save retail and custom families");
	ReloadFavorites();
	CTR_TEST_CHECK(NativeCharacterFavorites_Has(0, NULL) && NativeCharacterFavorites_Has(42, "pkg") &&
	               !NativeCharacterFavorites_Has(20, "different"), "favorites follow identity after reordering");
	CTR_TEST_CHECK(NativeCharacterFavorites_Set(42, "pkg", false), "remove a custom favorite");
	ReloadFavorites();
	CTR_TEST_CHECK(!NativeCharacterFavorites_Has(20, "pkg") && NativeCharacterFavorites_Has(0, NULL) &&
	               NativeCharacterFavorites_Has(21, "other"), "other favorites survive removal and reload");
	CTR_TEST_CHECK(NativeCharacterFavorites_Set(0, NULL, false) &&
	               NativeCharacterFavorites_Set(21, "other", false), "clear last favorites");
	ReloadFavorites();
	CTR_TEST_CHECK(!NativeCharacterFavorites_Has(21, "other"), "empty file reloads");
	const char duplicates[] = "retail:0\ncustom:pkg\nretail:0\ncustom:pkg\n";
	CTR_TEST_CHECK(SDL_SaveFile(s_path, duplicates, sizeof(duplicates) - 1), "write repeated keys");
	ReloadFavorites();
	CTR_TEST_CHECK(NativeCharacterFavorites_Set(0, NULL, false) && NativeCharacterFavorites_Set(20, "pkg", false),
	               "each duplicate favorite can be removed once");
	ReloadFavorites();
	CTR_TEST_CHECK(!NativeCharacterFavorites_Has(0, NULL) && !NativeCharacterFavorites_Has(42, "pkg"),
	               "duplicate favorites stay removed after reload");
	char invalid[sizeof(FavoriteKey) + 32];
	memset(invalid, 'x', sizeof(invalid));
	memcpy(invalid, "retail:0\n", sizeof("retail:0\n") - 1);
	s_loaded = false;
	CTR_TEST_CHECK(SDL_SaveFile(s_path, invalid, sizeof(invalid)) && !NativeCharacterFavorites_Prepare(),
	               "an overlong line rejects the entire file");
	CTR_TEST_CHECK(!NativeCharacterFavorites_Has(0, NULL) && !NativeCharacterFavorites_Set(1, NULL, true),
	               "no partial favorites or writes after a failed load");
	CTR_TEST_CHECK(SDL_SaveFile(s_path, duplicates, sizeof(duplicates) - 1) && !NativeCharacterFavorites_Has(0, NULL),
	               "queries do not retry failed reads for each character");
	CTR_TEST_CHECK(NativeCharacterFavorites_Prepare() && NativeCharacterFavorites_Has(0, NULL),
	               "the next roster preparation retries a repaired file");
	free(s_keys);
	CtrTestScratch_Remove(suite, file);
	return CtrTest_Summary();
}
