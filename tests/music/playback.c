/* Included by test_xa_cache.c to exercise the real mixer with no device.
 * Fixtures are 80 ms of a 440 Hz test signal at 22050 Hz, mono. */
#include <platform/music/seq/sony_seq.h>

static void TestMusicStreams(void)
{
	CTR_TEST_SECTION("catalog streams and mixer commands");
	struct MusicPower silent = {0};
	CTR_TEST_CHECK(MusicPower_Trim(&silent) == MUSIC_GAIN_UNITY, "silence stays at unity");
	Sint16 quiet[] = {100, -100};
	MusicPower_Add(&silent, quiet, 2);
	CTR_TEST_CHECK(MusicPower_Trim(&silent) == MUSIC_GAIN_MAX, "quiet recordings get a bounded boost");
	struct MusicPower peaks = {.energy = 32768u * 32768u, .count = 1000, .peak = 32768};
	CTR_TEST_CHECK(MusicPower_Trim(&peaks) == MUSIC_GAIN_UNITY, "full-scale peaks prevent boosts");
	const struct { enum MusicFormat format; const char *path; } files[] = {
		{MUSIC_WAV, MUSIC_FIXTURES "/tone.wav"},
		{MUSIC_MP3, MUSIC_FIXTURES "/tone.mp3"},
		{MUSIC_OGG, MUSIC_FIXTURES "/tone.ogg"}
	};
	s_audio.masterVolumeLeft = s_audio.masterVolumeRight = 0x3fff;
	for (size_t i = 0; i < SDL_arraysize(files); i++)
	{
		struct MusicSource source = {.path = (char *)files[i].path};
		struct MusicEntry entry = {.id = 1, .format = files[i].format, .sources = &source};
		struct MusicCatalog catalog = {.songs = &entry, .count = 1};
		struct MusicSelection selection = {.song = 1, .bank = 2};
		CTR_TEST_CHECK(!MusicPlayback_Prepare(&catalog, &selection), "recordings reject soundfonts");
		selection.bank = MUSIC_BANK_RANDOM;
		CTR_TEST_CHECK(!MusicPlayback_Prepare(&catalog, &selection), "recordings reject random banks");
		selection.bank = 0;
		struct MusicPlayback *p = MusicPlayback_Prepare(&catalog, &selection);
		if (!p || !p->recording) { CtrTest_Bail(files[i].path); }
		MusicRecording_Attach(p->recording, 255);
		p->recording = NULL;
		MusicPlayback_Free(p);
		CTR_TEST_CHECK(NativeMusicXa_Control(MUSIC_XA_START, 0) && TestXaPeak(512) > 0, "prebuffered audio reaches mixer");
		NativeMusicXa_Control(MUSIC_XA_PAUSE, 0);
		CTR_TEST_CHECK(TestXaPeak(1024) == 0, "pause silences music");
		NativeMusicXa_Control(MUSIC_XA_RESUME, 0);
		NativeMusicXa_Control(MUSIC_XA_TEMPO, 15);
		CTR_TEST_CHECK(!s_musicXa.fast && TestXaPeak(256) > 0, "no final variant keeps normal stream");
		NativeMusicXa_Control(MUSIC_XA_MASTER, 0);
		CTR_TEST_CHECK(!TestXaPeak(128), "master gain applies to streams");
		NativeMusicXa_Control(MUSIC_XA_MASTER, 255);
		int audible = 0;
		Uint64 deadline = SDL_GetTicks() + 2000;
		while (audible < 24 && SDL_GetTicks() < deadline)
		{
			if (TestXaPeak(512)) { audible++; }
			else { SDL_Delay(1); }
		}
		CTR_TEST_CHECK(audible == 24, "decoder loops beyond the file and ring capacity");
		NativeMusicXa_Control(MUSIC_XA_STOP, 0);
		CTR_TEST_CHECK(!TestXaPeak(128), "stop is immediate");
		NativeMusicXa_Control(MUSIC_XA_START, 0);
		deadline = SDL_GetTicks() + 2000;
		while (!TestXaPeak(128) && SDL_GetTicks() < deadline) { SDL_Delay(1); }
		CTR_TEST_CHECK(SDL_GetTicks() < deadline, "restart refills the ring");
		NativeMusicXa_Control(MUSIC_XA_FADE_OUT, 255);
		CTR_TEST_CHECK(NativeMusicXa_TickFade() && !TestXaPeak(128), "fade completes");
	}
	NativeMusicXa_Load(NULL, 0);
	CTR_TEST_CHECK(!s_recording && !NativeMusicXa_Control(MUSIC_XA_START, 0), "release decoder on detach");
}

static void TestMusicBanks(void)
{
	CTR_TEST_SECTION("retired music samples");
	s_audio.voices[0].active = s_audio.voices[1].active = s_audio.voices[2].active = 1;
	s_audio.voices[0].attr.addr = 80;
	s_audio.voices[1].attr.addr = 96;
	s_audio.voices[2].attr.addr = 112;
	NativeAudio_StopSampleRange(96, 16);
	CTR_TEST_CHECK(s_audio.voices[0].active && !s_audio.voices[1].active && s_audio.voices[2].active,
	               "only notes reading the old sample bank are silenced");
	s_audio.voices[0].active = s_audio.voices[2].active = 0;
	CTR_TEST_SECTION("owned soundfont selections");
	char dir[900], a[1024], b[1024];
	CtrTestScratch_Open(dir, sizeof(dir), "test-music-banks", "a.sca");
	CtrTestScratch_Remove("test-music-banks", "b.sca");
	SDL_CreateDirectory(dir);
	snprintf(a, sizeof(a), "%sa.sca", dir);
	snprintf(b, sizeof(b), "%sb.sca", dir);
	unsigned char samples[32] = {1, 1, 0x11, [16] = 2, [17] = 1}, sizes[] = {2,0,2,0};
	struct ConvertedSong song = {.samples = samples, .sizes = sizes, .sampleBytes = 32, .waves = 2};
	const unsigned char notes[] = {0,1,120,0,60,0,0,0, 0,0, 0,9,0, 0,5,60,90, 60,1,60, 60,3};
	for (int i = 1; i <= 2; i++)
	{
		size_t header = 12 + i * 12;
		song.size = header + 24;
		memset(song.bytes, 0, song.size);
		NativeBytes_WriteLE32(song.bytes, (unsigned)song.size);
		song.bytes[4] = (u8)i;
		song.bytes[6] = 1;
		for (int j = 0; j < i; j++)
		{
			u8 *tone = song.bytes + 8 + j * 12;
			tone[0] = 1;
			tone[1] = 90 + j;
			tone[5] = 16 + j;
			tone[6] = j;
			tone[8] = 20 + j;
		}
		memcpy(song.bytes + header, notes, sizeof(notes));
		if (!SonySeq_SaveSca(i == 1 ? a : b, &song)) { CtrTest_Bail("synthetic SCA"); }
	}
	struct MusicSource first = {.path = a, .section = 1, .loopStart = 20, .loopEnd = 100}, second = {.path = b};
	struct MusicEntry entries[] = {{.id = 1, .bankId = 3, .sources = &first}, {.id = 2, .bankId = 4, .sources = &second}};
	struct MusicCatalog catalog = {.songs = entries, .count = 2};
	struct MusicBank banks[] = {{3, 0, NULL, MUSIC_LEVEL}, {4, 1, NULL, MUSIC_LEVEL}};
	catalog.banks = banks;
	struct MusicSelection randomBank = {.song = 2, .bank = MUSIC_BANK_RANDOM};
	CTR_TEST_CHECK(!MusicPlayback_Prepare(&catalog, &randomBank), "random requires available banks");
	catalog.bankCount = 1;
	struct MusicPlayback *draw = MusicPlayback_Prepare(&catalog, &randomBank);
	CTR_TEST_CHECK(draw && draw->sequence->bankId == 3 && draw->sequence->sampleBytes == 16 &&
	               randomBank.bank == MUSIC_BANK_RANDOM, "resolve an alternate bank without changing the saved rule");
	MusicPlayback_Free(draw);
	catalog.bankCount = 2;
	struct MusicSelection selection = {.song = 2, .bank = 3};
	struct MusicPlayback *p = MusicPlayback_Prepare(&catalog, &selection);
	size_t count;
	const struct MusicMapping *map = MusicPlayback_Mapping(p, &count);
	CTR_TEST_CHECK(count == 2 && map[1].uncertain && !map[1].pair.to.index && p->sequence->sampleBytes == 16,
	               "two instruments can share one target sample");
	MusicPlayback_Free(p);
	struct MusicCorrection correction = {.to = {.index = 2}};
	selection = (struct MusicSelection){1, 4, &correction, 1};
	CTR_TEST_CHECK(!MusicPlayback_Prepare(&catalog, &selection), "out of range correction rejected");
	correction.to.index = 1;
	p = MusicPlayback_Prepare(&catalog, &selection);
	/* Full velocity and a constant 20480 sample give a known note RMS.
	 * The unused quiet instrument must receive the very same trim. */
	samples[0] = 0;
	memset(samples + 2, 0x55, 14);
	song.bytes[9] = 204;
	song.bytes[21] = 102;
	song.bytes[12 + 2 * 12 + 16] = 255;
	SDL_RemovePath(b);
	if (!SonySeq_SaveSca(b, &song)) { CtrTest_Bail("loud SCA"); }
	struct MusicSelection loud = {.song = 2};
	struct MusicPlayback *normalized = MusicPlayback_Prepare(&catalog, &loud);
	CTR_TEST_CHECK(normalized && normalized->sequence->trim == MUSIC_GAIN_MIN &&
	               normalized->sequence->song[9] == 204 && normalized->sequence->song[21] == 102,
	               "one attenuation for the entire soundfont");
	MusicPlayback_Free(normalized);
	loud.bank = 3;
	normalized = MusicPlayback_Prepare(&catalog, &loud);
	CTR_TEST_CHECK(normalized && normalized->sequence->song[9] == 90 && normalized->sequence->trim == MUSIC_GAIN_MAX,
	               "quiet replacement bank receives a bounded boost");
	MusicPlayback_Free(normalized);
	SDL_RemovePath(a);
	SDL_RemovePath(b);
	CTR_TEST_CHECK(!MusicPlayback_Prepare(&catalog, &selection), "removed song is unavailable");
	map = MusicPlayback_Mapping(p, &count);
	CTR_TEST_CHECK(count == 1 && map->manual && p->sequence->samples[0] == 2 && p->sequence->song[9] == 91 &&
	               p->sequence->song[13] == 17 && p->sequence->song[16] == 21, "owned sample, volume, tuning and envelope");
	CTR_TEST_CHECK(p && p->sequence->loops[0].delay == 40 && p->sequence->loops[0].lastDelay == 40,
	               "loop points split delays between events");
	MusicPlayback_Free(p);
	CtrTestScratch_Remove("test-music-banks", NULL);
}
