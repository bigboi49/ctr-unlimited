#include <shared/ctr_test.h>
#include <common.h>
#include <platform/music/music_sequence.h>
#include <platform/native_audio.h>

struct MusicRecording { int unused; };
struct sData sdata_static;
struct Data data;
static int s_freed, s_started, s_loading, s_bound;
static bool s_cacheFull;

static u16 Bank_UploadCachedSample(const unsigned char *bytes, size_t size)
{
	return bytes && size && !s_cacheFull ? 100 : 0;
}

#include <game/HOWL/HOWL_MusicPreview.c>

void MusicPlayback_Free(struct MusicPlayback *p) { s_freed += p != NULL; }
void MusicRecording_Attach(struct MusicRecording *r, int volume) { (void)volume; s_bound += r != NULL; }
void Smart_EnterCriticalSection(void) {}
void Smart_ExitCriticalSection(void) {}
void Music_LoadBanks(void) { s_loading = 1; }
u32 Music_AsyncParseBanks(void) { return !s_loading; }
void Music_Stop(void) {}
void CseqMusic_StopAll(void) {}
bool NativeAudio_SyncMusic(void (*tick)(void)) { (void)tick; return true; }
void Music_Adjust(u32 song, int tempo, struct SongSet *set, u32 bits)
{
	(void)song; (void)tempo; (void)set; (void)bits;
	s_started++;
}

static void FinishLoad(void)
{
	s_loading = 0;
	MusicPreview_Update();
}

int main(void)
{
	u8 sample[16] = {0};
	struct MusicSequence seq = {.samples = sample, .sampleBytes = sizeof(sample)};
	struct MusicPlayback first = {.sequence = &seq}, next = {.sequence = &seq};
	struct MusicRecording recording = {0};
	struct MusicPlayback stream = {.recording = &recording};
	CTR_TEST_CHECK(!MusicPreview_Play(&first) && !MusicPreview_Busy() && !s_freed, "disabled audio retains caller ownership");
	sdata->boolAudioEnabled = 1;
	CTR_TEST_CHECK(MusicPreview_Play(&first) && MusicPreview_Play(&next) && s_freed == 1, "replace pending selection");
	MusicPreview_Update();
	CTR_TEST_CHECK(MusicPreview_Level(CRASH_COVE) == MAIN_MENU_LEVEL && s_loading, "load preview with menu FX");
	MusicPreview_Play(&stream);
	MusicPreview_Update();
	CTR_TEST_CHECK(!s_bound && !s_started, "no early publication");
	FinishLoad();
	CTR_TEST_CHECK(s_loading && s_freed == 2 && !s_started, "superseded load never starts");
	FinishLoad();
	CTR_TEST_CHECK(s_started == 1 && s_bound == 1 && !stream.recording, "transfer recording once");
	MusicPreview_Update();
	CTR_TEST_CHECK(s_started == 1, "idle update does not restart");
	MusicPreview_Play(&first);
	MusicPreview_Update();
	FinishLoad();
	CTR_TEST_CHECK(s_levelSequence == &seq && s_levelSamples == 100 && s_started == 2, "private sequence attached");
	MusicPreview_Play(&next);
	MusicPreview_Update();
	MusicPreview_Restore();
	FinishLoad();
	CTR_TEST_CHECK(s_loading && !s_levelSequence && s_started == 2, "exit during loading skips stale song");
	FinishLoad();
	CTR_TEST_CHECK(!MusicPreview_Busy() && s_started == 3 && s_freed == 5, "menu restored and selections released");
	s_cacheFull = true;
	MusicPreview_Play(&first);
	MusicPreview_Update();
	FinishLoad();
	FinishLoad();
	CTR_TEST_CHECK(!MusicPreview_Busy() && !s_levelSequence && s_started == 4, "failed upload returns to menu");
	MusicPreview_Play(&next);
	MusicPreview_Shutdown();
	CTR_TEST_CHECK(!MusicPreview_Busy() && s_freed == 7, "shutdown releases queued selection");
	return CtrTest_Summary();
}
