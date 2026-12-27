#include <common.h>
#include <platform/native_audio.h>
#include <platform/custom-tracks/native_track_registry.h>
#include <stdio.h>
#include "MusicBinding.h"

static struct MusicPlayback *s_previewPending, *s_previewPlaying;

enum { MUSIC_PREVIEW_MENU = -1, MUSIC_PREVIEW_CUSTOM = -2, MUSIC_PREVIEW_LIBRARY = -3 };
static int s_musicPreviewActive, s_musicPreviewLoading, s_musicPreviewWanted = MUSIC_PREVIEW_MENU;
static int s_musicPreviewCurrent = MUSIC_PREVIEW_MENU;
static char s_musicPreviewWantedPath[1024], s_musicPreviewCurrentPath[1024];
static struct NativeTrackRegistry *s_musicPreviewWantedRegistry, *s_musicPreviewCurrentRegistry;

static int MusicPreview_Level(int level)
{
	if (!s_musicPreviewActive || s_musicPreviewCurrent == MUSIC_PREVIEW_MENU) { return level; }
	if (s_musicPreviewCurrent == MUSIC_PREVIEW_LIBRARY) { return MAIN_MENU_LEVEL; }
	return s_musicPreviewCurrent == MUSIC_PREVIEW_CUSTOM ? CRASH_COVE : s_musicPreviewCurrent;
}

static void MusicPreview_ClearPending(void)
{
	MusicPlayback_Free(s_previewPending);
	s_previewPending = NULL;
	NativeTrackRegistry_Destroy(s_musicPreviewWantedRegistry);
	s_musicPreviewWantedRegistry = NULL;
}

void MusicPreview_Shutdown(void)
{
	MusicPreview_ClearPending();
	s_levelSequence = NULL;
	MusicPlayback_Free(s_previewPlaying);
	s_previewPlaying = NULL;
	NativeTrackRegistry_Destroy(s_musicPreviewCurrentRegistry);
	s_musicPreviewCurrentRegistry = NULL;
	s_musicPreviewActive = s_musicPreviewLoading = 0;
	s_musicPreviewCurrent = s_musicPreviewWanted = MUSIC_PREVIEW_MENU;
	s_musicPreviewCurrentPath[0] = s_musicPreviewWantedPath[0] = 0;
}

bool MusicPreview_Play(struct MusicPlayback *playback)
{
	if (!playback || (!playback->sequence && !playback->recording) || !sdata->boolAudioEnabled) { return false; }
	MusicPreview_ClearPending();
	s_previewPending = playback;
	s_musicPreviewWanted = MUSIC_PREVIEW_LIBRARY;
	s_musicPreviewWantedPath[0] = 0;
	s_musicPreviewActive = 1;
	return true;
}

static bool MusicPreview_Matches(void)
{
	return !s_previewPending && s_musicPreviewCurrent == s_musicPreviewWanted &&
	       strcmp(s_musicPreviewCurrentPath, s_musicPreviewWantedPath) == 0;
}

static bool MusicPreview_Bind(void)
{
	if (!s_previewPlaying) { return true; }
	if (s_previewPlaying->recording)
	{
		MusicRecording_Attach(s_previewPlaying->recording, sdata->vol_Music);
		s_previewPlaying->recording = NULL;
		return true;
	}
	struct MusicSequence *seq = s_previewPlaying->sequence;
	u16 base = Bank_UploadCachedSample(seq->samples, seq->sampleBytes);
	if (!base) { return false; }
	Smart_EnterCriticalSection();
	s_levelSamples = base;
	s_levelSequence = seq;
	Smart_ExitCriticalSection();
	return true;
}

void MusicPreview_Request(int retail, const struct NativeTrackMetadata *track)
{
	if (!sdata->boolAudioEnabled) { return; }
	int wanted = track != NULL ? MUSIC_PREVIEW_CUSTOM : retail;
	const char *path = track != NULL && track->musicPath != NULL ? track->musicPath : "";
	if (wanted == s_musicPreviewWanted && strcmp(path, s_musicPreviewWantedPath) == 0 && s_musicPreviewActive) { return; }
	struct NativeTrackRegistry *registry = NULL;
	if (track != NULL)
	{
		registry = NativeTrackRegistry_Create();
		if (registry == NULL || !NativeTrackRegistry_Add(registry, track, NULL))
		{
			NativeTrackRegistry_Destroy(registry);
			return;
		}
	}
	MusicPreview_ClearPending();
	s_musicPreviewWantedRegistry = registry;
	s_musicPreviewWanted = wanted;
	snprintf(s_musicPreviewWantedPath, sizeof(s_musicPreviewWantedPath), "%s", path);
	s_musicPreviewActive = 1;
}

void MusicPreview_Restore(void)
{
	if (!s_musicPreviewActive) { return; }
	MusicPreview_ClearPending();
	s_musicPreviewWanted = MUSIC_PREVIEW_MENU;
	s_musicPreviewWantedPath[0] = '\0';
}

int MusicPreview_Busy(void)
{
	return s_musicPreviewActive;
}

void MusicPreview_Update(void)
{
	if (!s_musicPreviewActive || !sdata->boolAudioEnabled) { return; }
	if (s_musicPreviewLoading)
	{
		if (!Music_AsyncParseBanks()) { return; }
		s_musicPreviewLoading = 0;
		if (MusicPreview_Matches() && !MusicPreview_Bind()) { MusicPreview_Restore(); }
		if (MusicPreview_Matches())
		{
			Music_Adjust(CSEQ_SONG_LEVEL, 0, NULL, 0);
			if (s_musicPreviewCurrent == MUSIC_PREVIEW_MENU)
			{
				s_musicPreviewActive = 0;
				NativeTrackRegistry_Destroy(s_musicPreviewCurrentRegistry);
				s_musicPreviewCurrentRegistry = NULL;
			}
		}
	}
	if (MusicPreview_Matches())
	{
		if (s_musicPreviewCurrent == MUSIC_PREVIEW_MENU) { s_musicPreviewActive = 0; }
		return;
	}
	Music_Stop();
	CseqMusic_StopAll();
	NativeAudio_SyncMusic(NULL);
	s_levelSequence = NULL;
	MusicPlayback_Free(s_previewPlaying);
	s_previewPlaying = s_previewPending;
	s_previewPending = NULL;
	NativeTrackRegistry_Destroy(s_musicPreviewCurrentRegistry);
	s_musicPreviewCurrentRegistry = s_musicPreviewWantedRegistry;
	s_musicPreviewWantedRegistry = NULL;
	s_musicPreviewCurrent = s_musicPreviewWanted;
	snprintf(s_musicPreviewCurrentPath, sizeof(s_musicPreviewCurrentPath), "%s", s_musicPreviewWantedPath);
	Music_LoadBanks();
	s_musicPreviewLoading = 1;
}
