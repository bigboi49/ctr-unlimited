#include <common.h>
#include <platform/native_audio.h>
#include <platform/music/music_assignments.h>
#include <platform/custom-tracks/native_track_registry.h>
#include <stdio.h>
#include <math.h>
#include "MusicBinding.h"

static struct MusicPlayback *s_previewPending, *s_activeMusic;
static bool s_temporaryMusic;
static enum MusicEvent s_musicEvent;
static struct MusicSelection s_musicOverride;
static struct MusicCorrection s_overrideCorrections[MUSIC_TONES];

enum { MUSIC_PREVIEW_MENU = -1, MUSIC_PREVIEW_CUSTOM = -2, MUSIC_PREVIEW_LIBRARY = -3 };
static int s_musicPreviewActive, s_musicPreviewLoading, s_musicPreviewWanted = MUSIC_PREVIEW_MENU;
static int s_musicPreviewCurrent = MUSIC_PREVIEW_MENU;
static bool s_menuAssignmentChanged;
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

static void MusicBinding_Release(void)
{
	if (s_levelBank) { NativeAudio_SetMusicSamples(CTR_SPU_BYTES, NULL, 0); }
	s_levelBank = s_levelSequence = NULL;
	MusicPlayback_Free(s_activeMusic);
	s_activeMusic = NULL;
	s_temporaryMusic = false;
	s_musicEvent = MUSIC_EVENT_NONE;
	s_musicOverride = (struct MusicSelection){0};
}

static void Music_ClearPlayback(void)
{
	Music_Stop();
	CseqMusic_StopAll();
	NativeAudio_SyncMusic(NULL);
	MusicBinding_Release();
}

void MusicPreview_Shutdown(void)
{
	MusicPreview_ClearPending();
	MusicBinding_Release();
	MusicRetail_Shutdown();
	NativeTrackRegistry_Destroy(s_musicPreviewCurrentRegistry);
	s_musicPreviewCurrentRegistry = NULL;
	s_musicPreviewActive = s_musicPreviewLoading = 0;
	s_menuAssignmentChanged = false;
	s_musicPreviewCurrent = s_musicPreviewWanted = MUSIC_PREVIEW_MENU;
	s_musicPreviewCurrentPath[0] = s_musicPreviewWantedPath[0] = 0;
}

static int MusicBinding_Trim(const struct MusicPlayback *p)
{
	return p->gainDb ? (int)(p->baseTrim * pow(10.0, p->gainDb / 20.0) + 0.5) : p->baseTrim;
}

void MusicPreview_SetGain(int gainDb)
{
	if (s_musicPreviewWanted != MUSIC_PREVIEW_LIBRARY) { return; }
	struct MusicPlayback *p = s_previewPending ? s_previewPending : s_activeMusic;
	if (!p) { return; }
	p->gainDb = gainDb;
	if (s_previewPending || s_musicPreviewLoading) { return; }
	int trim = MusicBinding_Trim(p);
	if (!p->sequence) { NativeMusicXa_Control(MUSIC_XA_TRIM, trim); return; }
	Smart_EnterCriticalSection();
	p->sequence->trim = trim;
	UpdateChannelVol_Music_All();
	Smart_ExitCriticalSection();
}

/* On success the new bank belongs to the binding. Event buffers stay put. */
static bool MusicBinding_ReplaceBank(struct MusicPlayback *playback)
{
	struct MusicSequence *next = playback->sequence;
	struct MusicSequence *active = s_levelBank;
	if (!next) { return false; }
	if (active)
	{
		if (active->song[4] != next->song[4] || active->song[5] != next->song[5]) { return false; }
	}
	else
	{
		const struct CseqHeader *header = sdata->ptrCseqHeader;
		if (s_activeMusic || !header || header->numLongSamples != next->song[4] ||
		    header->numShortSamples != next->song[5]) { return false; }
	}

	playback->baseTrim = next->trim;
	next->trim = MusicBinding_Trim(playback);
	Smart_EnterCriticalSection();
	NativeAudio_SetMusicSamples(CTR_SPU_BYTES, next->samples, next->sampleBytes);
	if (active)
	{
		size_t bytes = active->song[4] * sizeof(struct SampleInstrument) + active->song[5] * sizeof(struct SampleDrums);
		memcpy(active->song + 8, next->song + 8, bytes);
		unsigned char *old = active->samples;
		active->bankId = next->bankId;
		active->count = next->count;
		memcpy(active->mapping, next->mapping, next->count * sizeof(*next->mapping));
		memcpy(active->sampleOffsets, next->sampleOffsets, next->count * sizeof(*next->sampleOffsets));
		s_activeMusic->gainDb = playback->gainDb;
		s_activeMusic->baseTrim = playback->baseTrim;
		active->trim = next->trim;
		active->samples = next->samples;
		active->sampleBytes = next->sampleBytes;
		next->samples = old;
	}
	else
	{
		s_activeMusic = playback;
		s_levelBank = next;
	}
	for (struct ChannelStats *ch = (struct ChannelStats *)sdata->channelTaken.first; ch; ch = ch->link.links.next)
	{
		if (ch->type == HOWL_CHANNEL_TYPE_MUSIC && MusicBinding_UsesBank(&sdata->songSeq[ch->soundID]))
		{
			howl_UnPauseChannel(ch);
		}
	}
	Smart_ExitCriticalSection();
	if (active) { MusicPlayback_Free(playback); }
	return true;
}

bool MusicPreview_Play(struct MusicPlayback *playback)
{
	if (!playback || (!playback->sequence && !playback->recording) || !sdata->boolAudioEnabled) { return false; }
	struct MusicSequence *next = playback->sequence;
	if (s_musicPreviewCurrent == MUSIC_PREVIEW_LIBRARY && s_musicPreviewWanted == MUSIC_PREVIEW_LIBRARY &&
	    !s_musicPreviewLoading && s_levelSequence && next && s_activeMusic && playback->songId &&
	    playback->songId == s_activeMusic->songId &&
	    next->range.start == s_levelSequence->range.start && next->range.end == s_levelSequence->range.end &&
	    next->song[4] == s_levelSequence->song[4] && next->song[5] == s_levelSequence->song[5])
	{
		if (!MusicBinding_ReplaceBank(playback)) { return false; }
		MusicPreview_ClearPending();
		return true;
	}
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

bool MusicPreview_StreamReady(void)
{
	return s_musicPreviewCurrent == MUSIC_PREVIEW_LIBRARY && !s_musicPreviewLoading && MusicPreview_Matches();
}

static void MusicBinding_Apply(struct MusicPlayback *playback)
{
	if (!playback) { return; }
	if (playback->recording)
	{
		playback->baseTrim = MusicRecording_Attach(playback->recording, sdata->vol_Music);
		if (playback->gainDb) { NativeMusicXa_Control(MUSIC_XA_TRIM, MusicBinding_Trim(playback)); }
		playback->recording = NULL;
		return;
	}
	struct MusicSequence *seq = playback->sequence;
	playback->baseTrim = seq->trim;
	seq->trim = MusicBinding_Trim(playback);
	Smart_EnterCriticalSection();
	NativeAudio_SetMusicSamples(CTR_SPU_BYTES, seq->samples, seq->sampleBytes);
	s_levelBank = s_levelSequence = seq;
	Smart_ExitCriticalSection();
}

void MusicPreview_Request(int retail, const struct NativeTrackMetadata *track)
{
	if (!sdata->boolAudioEnabled) { return; }
	int wanted = track != NULL ? MUSIC_PREVIEW_CUSTOM : retail;
	const char *path = track != NULL && track->musicPath != NULL ? track->musicPath : "";
	if (wanted == s_musicPreviewWanted && strcmp(path, s_musicPreviewWantedPath) == 0 && s_musicPreviewActive) { return; }
	struct NativeTrackRegistry *registry = NULL;
	if (track && track->musicPath && !track->finalLapPath)
	{
		struct MusicPlayback *p = MusicPlayback_PreviewFile(0, MUSIC_CSEQ,
		    (struct MusicSource){.path = (char *)path, .origin = MUSIC_TRACK});
		if (p && !MusicPreview_Play(p)) { MusicPlayback_Free(p); }
		return;
	}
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

void Music_OnAssignmentSaved(struct MusicTarget target)
{
	if (!sdata->boolAudioEnabled || target.level != MAIN_MENU_LEVEL || target.boss >= 0 || target.track ||
	    sdata->gGT->levelID != MAIN_MENU_LEVEL) { return; }

	// The saved rule has no previous selection to resume. Reload even if no preview is playing.
	s_menuAssignmentChanged = true;
	s_musicPreviewActive = 1;
	MusicPreview_Restore();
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
		if (MusicPreview_Matches())
		{
			MusicBinding_Apply(s_activeMusic);
			if (s_musicPreviewCurrent == MUSIC_PREVIEW_MENU)
			{
				Music_ApplyAssignment(!s_menuAssignmentChanged);
				s_menuAssignmentChanged = false;
			}
			int hubMask = MusicBinding_HubMask(s_musicPreviewCurrent);
			Music_Adjust(CSEQ_SONG_LEVEL, 0, hubMask ? &sdata->advHubSongSet : NULL, hubMask);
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
		if (s_musicPreviewCurrent != MUSIC_PREVIEW_MENU) { return; }
		if (!s_menuAssignmentChanged) { s_musicPreviewActive = 0; return; }
	}
	Music_ClearPlayback();
	s_activeMusic = s_previewPending;
	s_previewPending = NULL;
	NativeTrackRegistry_Destroy(s_musicPreviewCurrentRegistry);
	s_musicPreviewCurrentRegistry = s_musicPreviewWantedRegistry;
	s_musicPreviewWantedRegistry = NULL;
	s_musicPreviewCurrent = s_musicPreviewWanted;
	snprintf(s_musicPreviewCurrentPath, sizeof(s_musicPreviewCurrentPath), "%s", s_musicPreviewWantedPath);
	Music_LoadBanks();
	s_musicPreviewLoading = 1;
}
