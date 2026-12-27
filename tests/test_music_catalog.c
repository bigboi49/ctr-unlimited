#include <shared/ctr_test_scratch.h>
#include <platform/native_external_file.h>
#include <platform/custom-tracks/native_track_registry.h>
#include <platform/music/xa/native_track_xa.h>
#include <platform/music/seq/sony_seq.h>
#include <platform/music/native_music_catalog.h>
#include <platform/native_bytes.h>
#include <platform/native_disc_image.c>
#include <platform/native_rom_catalog.c>
#include <platform/rom/crash2/crash2.h>

static void TestExport(struct ConvertedSong *song)
{
	char root[1024], folder[1100], first[1200], second[1200], index[1200];
	CtrTestScratch_Open(root, sizeof(root), "music-export", NULL);
	SDL_snprintf(folder, sizeof(folder), "%s/%s", root, CRASH2_FOLDER);
	SDL_snprintf(first, sizeof(first), "%s/first.sca", folder);
	SDL_snprintf(second, sizeof(second), "%s/second.sca", folder);
	SDL_snprintf(index, sizeof(index), "%s/sources.ini", folder);
	if (!SDL_CreateDirectory(folder) || !SonySeq_SaveSca(first, song)) { CtrTest_Bail("write converted SCA"); }
	CTR_TEST_CHECK(!SonySeq_SaveSca(first, song), "do not replace an existing song");
	size_t size = 0;
	unsigned char *bytes = SDL_LoadFile(first, &size);
	struct NativeSca sca;
	if (!bytes || !NativeSca_Parse(bytes, size, 528, &sca)) { CtrTest_Bail("read converted SCA"); }
	CTR_TEST_CHECK(sca.count == 1 && sca.units == 2 && !memcmp(sca.bank + CUSTOM_SCA_SECTOR, song->samples, 16),
	               "standalone bank contains the original ADPCM sample");
	unsigned slot = NativeBytes_ReadLE16(sca.bank + 2);
	CTR_TEST_CHECK(slot && slot == NativeBytes_ReadLE16(sca.song + 14) && NativeBytes_ReadLE16(song->bytes + 14) == 0,
	               "SCA relocation leaves source unchanged");
	SDL_free(bytes);
	song->bytes[43]--; /* First note velocity. */
	CTR_TEST_CHECK(SonySeq_SaveSca(second, song), "second sequence using same bank");
	const char aliases[] = "02-00000001-1 = first.sca 0 240\n03-00000002-1 = first.sca 0 240\n"
	                       "02-00000001-2 = second.sca 10 240\n";
	CTR_TEST_CHECK(SDL_SaveFile(index, aliases, sizeof(aliases) - 1), "write source metadata");
	struct MusicCatalog catalog = {0};
	CTR_TEST_CHECK(MusicCatalog_Refresh(&catalog, root, NULL, NULL, 0) && catalog.count == 2 &&
	               catalog.bankCount == 1 && !catalog.rejected, "one separately indexed bank for two songs");
	for (size_t i = 0; i < catalog.count; i++)
	{
		const struct MusicEntry *item = &catalog.songs[i];
		CTR_TEST_CHECK(item->format == MUSIC_CSEQ && item->sources->origin == MUSIC_DISC, "disc CSEQ");
		CTR_TEST_CHECK(item->category == MUSIC_VARIANT ? item->sources->loopStart == 10 : item->sources->next != NULL,
		               "variant loop and level aliases");
	}
	SDL_RemovePath(index);
	CTR_TEST_CHECK(MusicCatalog_Refresh(&catalog, root, NULL, NULL, 0) && catalog.count == 2 &&
	               catalog.bankCount == 1 && !catalog.rejected, "SCA files independent of source metadata");
	MusicCatalog_Clear(&catalog);
	SDL_RemovePath(first);
	SDL_RemovePath(second);
	SDL_RemovePath(folder);
	CtrTestScratch_Remove("music-export", NULL);
}

static void TestSequence(void)
{
	unsigned char vab[3104 + 16] = {0};
	memcpy(vab, "pBAV", 4);
	NativeBytes_WriteLE32(vab + 12, sizeof(vab));
	vab[18] = vab[22] = vab[32] = 1;
	vab[20] = 1;
	unsigned char *tone = vab + 2080;
	tone[4] = 60;
	tone[7] = 127;
	tone[12] = tone[13] = 2;
	tone[22] = 1;
	vab[2594] = 2;
	unsigned char seq[] = {0,0,1,224,7,161,32,4,2,0,0,0,0,
		0,0x90,60,90, 0,0xe0,0,96, 0x83,96,0x90,60,0, 0,255,47,0};
	seq[12] = sizeof(seq) - 13;
	struct ConvertedSong *song = SDL_malloc(sizeof(*song));
	if (!song) { CtrTest_Bail("CSEQ allocation"); }
	CTR_TEST_CHECK(SonySeq_Convert(seq, sizeof(seq), vab, sizeof(vab), song), "convert one quarter note");
	CTR_TEST_CHECK(song->loopEnd == 240 && song->size == NativeBytes_ReadLE32(song->bytes), "tempo and size");
	const unsigned char expected[] = {0,9,0, 0,7,0, 0,5,60,180, 0,10,192, 0x81,112,1,60, 0,3};
	CTR_TEST_CHECK(!memcmp(song->bytes + 34, expected, sizeof(expected)), "note, bend and key release");
	TestExport(song);
	CTR_TEST_CHECK(!SonySeq_Convert(seq, sizeof(seq) - 1, vab, sizeof(vab), song), "truncated end");
	vab[20] = vab[32] = 2;
	memcpy(tone + 32, tone, 32);
	tone[7] = 60;
	tone[32 + 6] = 61;
	unsigned char split[] = {0,0,1,224,7,161,32,4,2,0,0,0,0,
		0,0x90,60,90, 0x83,96,0xb0,99,20, 0,0xff,81,15,66,64,
		0,0x90,61,80, 0x83,96,0xb0,99,30, 0,255,47,0};
	split[12] = sizeof(split) - 13;
	CTR_TEST_CHECK(SonySeq_Convert(split, sizeof(split), vab, sizeof(vab), song), "two key zones");
	CTR_TEST_CHECK_EQ(song->bytes[4], 2, "tone count");
	CTR_TEST_CHECK_EQ(song->bytes[48], 0, "lower zone");
	CTR_TEST_CHECK_EQ(song->bytes[59], 1, "upper zone");
	CTR_TEST_CHECK(song->loopStart == 240 && song->loopEnd == 720, "loop and tempo change");
	tone[22] = 2;
	CTR_TEST_CHECK(!SonySeq_Convert(seq, sizeof(seq), vab, sizeof(vab), song), "invalid sample");
	SDL_free(song);
}

static void TestImport(void)
{
	char root[1024], path[1200], directory[1200], installed[1300];
	CtrTestScratch_Open(root, sizeof(root), "music-catalog", NULL);
	SDL_snprintf(path, sizeof(path), "%s/song.xa", root);
	SDL_snprintf(directory, sizeof(directory), "%s/music", root);
	SDL_snprintf(installed, sizeof(installed), "%s/song.xa", directory);
	NativeExternalFile_RemoveTree(directory);
	unsigned char sector[TRACK_XA_SECTOR] = {0,0,0x64,1,0,0,0x64,1};
	if (!SDL_SaveFile(path, sector, sizeof(sector))) { CtrTest_Bail("XA fixture"); }
	struct MusicCatalog catalog = {0};
	SDL_AtomicInt cancel = {0};
	SDL_SetAtomicInt(&cancel, 1);
	CTR_TEST_CHECK(!MusicImport_Prepare(directory, path, &cancel), "cancel before copy");
	struct MusicImport *job = MusicImport_Prepare(directory, path, NULL);
	if (!job) { CtrTest_Bail("XA preparation"); }
	CTR_TEST_CHECK(MusicImport_Review(job)->count == 1 && !SDL_GetPathInfo(installed, NULL), "review before publish");
	MusicImport_Discard(job);
	CTR_TEST_CHECK(!SDL_GetPathInfo(installed, NULL), "discard unpublished import");
	CTR_TEST_CHECK(MusicImport_Commit(MusicImport_Prepare(directory, path, NULL), &catalog), "publish XA");
	if (catalog.count != 1) { CtrTest_Bail("committed snapshot"); }
	uint64_t id = catalog.songs[0].id;
	CTR_TEST_CHECK(id && !catalog.bankCount, "stream has an ID and no instrument bank");
	CTR_TEST_CHECK(MusicImport_Commit(MusicImport_Prepare(directory, path, NULL), &catalog) &&
	               catalog.count == 1 && !catalog.songs[0].sources->next, "idempotent import");
	sector[100]++;
	SDL_SaveFile(path, sector, sizeof(sector));
	CTR_TEST_CHECK(!MusicImport_Commit(MusicImport_Prepare(directory, path, NULL), &catalog), "never overwrite a different file");
	struct NativeTrackRegistry *tracks = NativeTrackRegistry_Create();
	struct NativeTrackMetadata track = {.identity = "test", .title = "Title", .levPath = "track.lev",
	                                    .vrmPath = "track.vrm", .musicPath = installed, .finalLapPath = path};
	if (!NativeTrackRegistry_Add(tracks, &track, NULL)) { CtrTest_Bail("track fixture"); }
	CTR_TEST_CHECK(MusicCatalog_Refresh(&catalog, directory, tracks, NULL, 0) && catalog.count == 2, "paired XA and standalone XA");
	NativeTrackRegistry_Destroy(tracks);
	CTR_TEST_CHECK(catalog.count == 2 && !strcmp(catalog.songs[1].sources->name, "Title"), "snapshot owns metadata");
	struct MusicHowl invalid = {sector, sizeof(sector), false};
	CTR_TEST_CHECK(!MusicCatalog_Refresh(&catalog, directory, NULL, &invalid, 1) &&
	               catalog.count == 2, "bad HOWL leaves old snapshot intact");
	SDL_RemovePath(path);
	char renamed[1300];
	SDL_snprintf(renamed, sizeof(renamed), "%s/new.XA", directory);
	CTR_TEST_CHECK(SDL_RenamePath(installed, renamed) && MusicCatalog_Refresh(&catalog, directory, NULL, NULL, 0) &&
	               catalog.count == 1 && catalog.songs[0].id == id, "rename keeps content identity");
	SDL_RemovePath(renamed);
	SDL_SaveFile(path, sector, sizeof(sector) - 1);
	CTR_TEST_CHECK(!MusicImport_Prepare(directory, path, NULL), "reject partial sector");
	CTR_TEST_CHECK(MusicCatalog_Refresh(&catalog, directory, NULL, NULL, 0) &&
	               !catalog.count && !catalog.rejected, "removed files and cancelled jobs leave nothing indexed");
	MusicCatalog_Clear(&catalog);
	SDL_RemovePath(directory);
	CtrTestScratch_Remove("music-catalog", "song.xa");
}

static void TestFileChecks(void)
{
	char root[1024], path[1200];
	CtrTestScratch_Open(root, sizeof(root), "music-files", NULL);
	struct MusicCatalog catalog = {0};
	/* One sample, one instrument, one sequence ending after one tick. */
	unsigned char sca[12 + 2048 + 16 + 12 + 8 + 40] = {0};
	memcpy(sca, "SCA\1BANK", 8);
	NativeBytes_WriteLE32(sca + 8, 2048 + 16);
	sca[12] = sca[14] = 1;
	unsigned char *sizes = sca + 12 + 2048 + 16;
	memcpy(sizes, "SIZE", 4);
	sizes[4] = sizes[8] = 2;
	memcpy(sizes + 12, "CSEQ", 4);
	sizes[16] = 40;
	unsigned char *song = sizes + 20;
	song[0] = 40;
	song[4] = song[6] = song[8] = song[14] = 1;
	song[25] = 1;
	song[26] = 120;
	song[28] = 96;
	song[34] = 1;
	song[35] = 3;
	SDL_snprintf(path, sizeof(path), "%s/first.sca", root);
	if (!SDL_SaveFile(path, sca, sizeof(sca))) { CtrTest_Bail("SCA fixture"); }
	CTR_TEST_CHECK(MusicCatalog_Refresh(&catalog, root, NULL, NULL, 0) &&
	               catalog.count == 1 && catalog.bankCount == 1, "standalone SCA without tracks");
	if (catalog.count)
	{
		CTR_TEST_CHECK(catalog.songs[0].format == MUSIC_CSEQ && catalog.songs[0].sources->origin == MUSIC_FILE,
		               "custom container carries CSEQ");
	}
	song[30] = 255;
	SDL_SaveFile(path, sca, sizeof(sca));
	CTR_TEST_CHECK(MusicCatalog_Refresh(&catalog, root, NULL, NULL, 0) &&
	               catalog.count == 0 && catalog.rejected == 1, "bad channel offset");
	SDL_RemovePath(path);
	SDL_snprintf(path, sizeof(path), "%s/truncated.sca", root);
	SDL_SaveFile(path, "SCA\1", 4);
	CTR_TEST_CHECK(MusicCatalog_Refresh(&catalog, root, NULL, NULL, 0) &&
	               catalog.count == 0 && catalog.rejected == 1, "truncated SCA publishes no entries");
	SDL_RemovePath(path);
	SDL_snprintf(path, sizeof(path), "%s/sample.wav", root);
	unsigned char wave[46] = {0};
	memcpy(wave, "RIFF", 4);
	wave[4] = sizeof(wave) - 8;
	memcpy(wave + 8, "WAVEfmt ", 8);
	wave[16] = wave[34] = 16;
	wave[20] = wave[22] = 1;
	NativeBytes_WriteLE32(wave + 24, 44100);
	NativeBytes_WriteLE32(wave + 28, 88200);
	wave[32] = 2;
	memcpy(wave + 36, "data", 4);
	wave[40] = 2;
	SDL_SaveFile(path, wave, sizeof(wave));
	CTR_TEST_CHECK(MusicCatalog_Refresh(&catalog, root, NULL, NULL, 0) && catalog.count == 1 &&
	               catalog.songs[0].format == MUSIC_WAV && !catalog.bankCount, "WAV stream has no soundfont");
	SDL_RemovePath(path);
	SDL_snprintf(path, sizeof(path), "%s/sample.mp3", root);
	unsigned char mp3[427] = {'I','D','3',4,0,0,0,0,0,0,0xff,0xfb,0x90,0};
	SDL_SaveFile(path, mp3, sizeof(mp3));
	CTR_TEST_CHECK(MusicCatalog_Refresh(&catalog, root, NULL, NULL, 0) && catalog.count == 1 &&
	               catalog.songs[0].format == MUSIC_MP3 && !catalog.bankCount, "MP3 frame after ID3 tag");
	mp3[10] = 0;
	SDL_SaveFile(path, mp3, sizeof(mp3));
	CTR_TEST_CHECK(MusicCatalog_Refresh(&catalog, root, NULL, NULL, 0) && catalog.rejected == 1, "ID3 without frame");
	SDL_RemovePath(path);
	SDL_snprintf(path, sizeof(path), "%s/sample.ogg", root);
	unsigned char ogg[58] = {0};
	memcpy(ogg, "OggS", 4);
	ogg[26] = 1;
	ogg[27] = 30;
	memcpy(ogg + 28, "\1vorbis", 7);
	SDL_SaveFile(path, ogg, sizeof(ogg));
	CTR_TEST_CHECK(MusicCatalog_Refresh(&catalog, root, NULL, NULL, 0) && catalog.count == 1 &&
	               catalog.songs[0].format == MUSIC_OGG && !catalog.bankCount, "Vorbis identification header");
	MusicCatalog_Clear(&catalog);
	CtrTestScratch_Remove("music-files", "sample.ogg");
}

int main(void)
{
	TestSequence();
	TestImport();
	TestFileChecks();
	return CtrTest_Summary();
}
