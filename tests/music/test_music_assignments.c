#include <shared/ctr_test_scratch.h>
#include <platform/music/native_music_catalog.h>
#include <platform/music/music_sequence.h>
#include <platform/music/music_assignments.h>
#include <platform/native_disc_image.h>

static char s_base[900];
static bool s_blockSave;
static unsigned s_loads, s_attempts;
static uint64_t s_song, s_bank;
static struct MusicEntry s_songs[] = {
	{.id = UINT64_C(0xfedcba9876543210), .format = MUSIC_CSEQ, .bankId = 7},
	{.id = 2, .format = MUSIC_WAV},
	{.id = 3, .format = MUSIC_CSEQ, .bankId = 8}
};
static struct MusicBank s_banks[] = {{7, 0, NULL, MUSIC_LEVEL}, {8, 2, NULL, MUSIC_LEVEL}};
static struct MusicSequence s_sequence;
static struct MusicPlayback s_playback = {.sequence = &s_sequence};

const char *NativeAssets_GetBaseDir(void) { return s_base; }
bool NativeConfig_CanSave(void) { return true; }
bool NativeMigrator_EnsureVersion(void) { return !s_blockSave; }
struct MusicCatalog *MusicLibrary_Get(const struct NativeTrackRegistry *tracks)
{
	static struct MusicCatalog catalog;
	(void)tracks;
	s_loads++;
	catalog = (struct MusicCatalog){.songs = s_songs, .count = SDL_arraysize(s_songs),
	                                .banks = s_banks, .bankCount = SDL_arraysize(s_banks)};
	return &catalog;
}

struct MusicPlayback *MusicPlayback_Prepare(const struct MusicCatalog *catalog, const struct MusicSelection *item)
{
	if (!MusicCatalog_Resolve(catalog, item)) { return NULL; }
	s_attempts++;
	s_song = item->song;
	s_bank = item->bank;
	s_sequence.bankId = s_bank == MUSIC_BANK_RANDOM ? 8 : s_bank;
	return item->song == 3 ? NULL : &s_playback;
}

static bool Play(struct MusicTarget target, bool resume)
{
	return MusicAssignments_Prepare(target, NULL, resume) == &s_playback;
}

int main(void)
{
	CtrTestScratch_Open(s_base, sizeof(s_base), "test-music-assignments", "music.ini");
	struct MusicTarget level = {.level = 3, .boss = -1};
	struct MusicTarget boss = {.level = 3, .boss = 2};
	struct MusicTarget custom = {.level = 256, .boss = -1, .track = "pack:name=a]b"};
	struct MusicCorrection correction = {{true, 42}, {false, 13}};
	uint64_t first = s_songs[0].id;
	struct MusicSelection entries[] = {{first, 7, &correction, 1, NULL}, {.song = 2}, {.song = 3}, {.song = 99}};
	struct MusicRule pool = {entries, SDL_arraysize(entries)};
	struct MusicRule fixed = {entries, 1};
	struct MusicRule original = {0};
	CTR_TEST_SECTION("persistent assignments and stable identities");
	CTR_TEST_CHECK(!Play(level, false) && !s_loads, "defaults require no catalog scan");
	CTR_TEST_CHECK(MusicAssignments_Save(level, &pool) && MusicAssignments_Save(boss, &fixed) &&
	               MusicAssignments_Save(custom, &fixed), "write three independent targets");
	correction.to.index = 9;
	CTR_TEST_CHECK(MusicAssignments_Get(level).items[0].corrections[0].to.index == 13, "save owns corrected instruments");
	MusicAssignments_Shutdown();
	custom.level++;
	struct MusicRule stored = MusicAssignments_Get(custom);
	if (stored.count != 1 || stored.items[0].count != 1) { CtrTest_Bail("reload custom identity"); }
	CTR_TEST_CHECK(stored.items[0].song == first && stored.items[0].bank == 7 &&
	               stored.items[0].corrections[0].from.drum && stored.items[0].corrections[0].to.index == 13,
	               "64-bit IDs, version and drum correction survive restart and slot change");
	CTR_TEST_CHECK(MusicAssignments_Get(boss).count == 1 && MusicAssignments_Get(level).count == 4,
	               "boss is independent of underlying level");
	CTR_TEST_SECTION("pool events, availability and fallback");
	CTR_TEST_CHECK(Play(level, false) && (s_song == first || s_song == 2), "skip stale and unpreparable entries");
	uint64_t last = s_song;
	CTR_TEST_CHECK(Play(boss, false) && s_song == first && s_bank == 7, "fixed song and soundfont");
	CTR_TEST_CHECK(Play(level, true) && s_song == last, "return from preview keeps the current song");
	for (int i = 0; i < 10; i++)
	{
		CTR_TEST_CHECK(Play(level, false) && last != s_song, "no immediate repeat across retries");
		last = s_song;
	}
	struct MusicEntry tmp = s_songs[0];
	s_songs[0] = s_songs[1];
	s_songs[1] = tmp;
	CTR_TEST_CHECK(Play(custom, false) && s_song == first, "reordered catalog uses IDs");
	s_banks[0].id = 10;
	CTR_TEST_CHECK(!Play(custom, false) && MusicAssignments_Get(custom).items[0].bank == 7, "missing bank leaves preference intact");
	CTR_TEST_CHECK(Play(level, false) && s_song == 2 && Play(level, false) && s_song == 2, "only available song can repeat");
	s_songs[0].id = 11;
	CTR_TEST_CHECK(!Play(level, false) && MusicAssignments_Get(level).count == 4, "unavailable pool falls back without deletion");
	s_banks[0].id = 7;
	CTR_TEST_CHECK(Play(level, false) && s_song == first, "reimport is automatically eligible again");
	struct MusicRule unavailable = {&entries[2], 1};
	CTR_TEST_CHECK(MusicAssignments_Save(level, &unavailable) && !Play(level, false) && !Play(level, true),
	               "a failed preparation cannot be resumed");
	struct MusicSelection variants[] = {{.song = first, .bank = 7}, {.song = first, .bank = 8}};
	struct MusicRule versions = {variants, 2};
	CTR_TEST_CHECK(MusicAssignments_Save(level, &versions) && Play(level, false), "two versions of one song");
	CTR_TEST_CHECK(MusicAssignments_Uses(first, 0) && MusicAssignments_Uses(0, 8) &&
	               !MusicAssignments_Uses(999, 999), "deletion warning includes songs and alternate banks in pools");
	uint64_t bank = s_bank;
	CTR_TEST_CHECK(Play(level, false) && bank != s_bank, "alternate soundfont preferred over exact repetition");
	s_blockSave = true;
	CTR_TEST_CHECK(!MusicAssignments_Save(level, &original) && MusicAssignments_Get(level).count == 2, "save rollback");
	s_blockSave = false;
	CTR_TEST_CHECK(MusicAssignments_Save(level, &original), "reset to original");
	MusicAssignments_Shutdown();
	CTR_TEST_CHECK(!Play(level, false) && Play(boss, false), "reset only removes one rule");
	unsigned before = s_attempts;
	CTR_TEST_CHECK(MusicAssignments_Save(level, &original) && !Play(level, false) && before == s_attempts, "empty pool uses original");
	MusicAssignments_Shutdown();
	CTR_TEST_SECTION("runtime soundfont selection");
	struct MusicSelection randomItem = {.song = first, .bank = MUSIC_BANK_RANDOM};
	struct MusicRule randomRule = {&randomItem, 1};
	CTR_TEST_CHECK(MusicAssignments_Save(level, &randomRule), "store the random choice");
	MusicAssignments_Shutdown();
	CTR_TEST_CHECK(Play(level, false) && s_bank == MUSIC_BANK_RANDOM, "draw a bank on entry after reload");
	CTR_TEST_CHECK(Play(level, true) && s_bank == 8, "return from preview keeps the prepared bank");
	CTR_TEST_CHECK(Play(level, false) && s_bank == MUSIC_BANK_RANDOM, "restart draws again");
	randomItem.count = 1;
	randomItem.corrections = &correction;
	CTR_TEST_CHECK(!MusicAssignments_Save(level, &randomRule), "fixed overrides require a stable bank");
	MusicAssignments_Shutdown();
	CTR_TEST_SECTION("independent boss assignments");
	for (int i = 0; i < 5; i++)
	{
		boss.boss = i;
		struct MusicSelection theme = {.song = first, .bank = 7, .corrections = &correction, .count = 1};
		correction.to.index = (uint8_t)i;
		CTR_TEST_CHECK(MusicAssignments_Save(boss, &(struct MusicRule){&theme, 1}), "save boss mapping");
	}
	MusicAssignments_Shutdown();
	for (int i = 0; i < 5; i++)
	{
		boss.boss = i;
		struct MusicRule rule = MusicAssignments_Get(boss);
		CTR_TEST_CHECK(rule.count == 1 && rule.items[0].count == 1 && rule.items[0].corrections[0].to.index == i,
		               "each boss retains its mapping for the shared song");
	}
	MusicAssignments_Shutdown();
	CTR_TEST_SECTION("event identity");
	struct MusicTarget event = {.event = MUSIC_EVENT_AKU, .boss = -1};
	CTR_TEST_CHECK(MusicAssignments_Save(event, &pool), "save mask pool");
	MusicAssignments_Shutdown();
	CTR_TEST_CHECK(MusicAssignments_Get(event).count == pool.count, "reload mask pool");
	event.event = MUSIC_EVENT_UKA;
	CTR_TEST_CHECK(!MusicAssignments_Get(event).count, "mask assignments are independent");
	MusicAssignments_Shutdown();
	struct MusicSelection final = {.song = 55, .bank = 66, .corrections = &correction, .count = 1};
	struct MusicSelection unchanged = {0};
	variants[0].finalLap = &final;
	variants[1].finalLap = &unchanged;
	CTR_TEST_CHECK(MusicAssignments_Save(level, &versions), "pair variants with individual pool entries");
	MusicAssignments_Shutdown();
	struct MusicRule restored = MusicAssignments_Get(level);
	if (restored.count != 2 || !restored.items[0].finalLap || !restored.items[1].finalLap) { CtrTest_Bail("final lap reload"); }
	const struct MusicSelection *lap = restored.items[0].finalLap;
	CTR_TEST_CHECK(lap->song == 55 && lap->bank == 66 && lap->count == 1 && !restored.items[0].count &&
	               !restored.items[1].finalLap->song && MusicAssignments_Uses(55, 0) && MusicAssignments_Uses(0, 66),
	               "final mappings and references remain separate from the main song");
	CTR_TEST_CHECK(Play(level, false) && s_playback.finalLapItem == (s_bank == 7 ? 1 : 2),
	               "draw carries the matching final lap even for two versions of one song");
	MusicAssignments_Shutdown();
	char path[1024];
	SDL_snprintf(path, sizeof(path), "%smusic.ini", s_base);
	const char malformed[] = "[pool]\ntarget = level:3\nsong = bad\n";
	CTR_TEST_CHECK(SDL_SaveFile(path, malformed, sizeof(malformed) - 1) && !MusicAssignments_Save(level, &fixed),
	               "refuse to overwrite malformed settings");
	MusicAssignments_Shutdown();
	CtrTestScratch_Remove("test-music-assignments", "music.ini");
	return CtrTest_Summary();
}
