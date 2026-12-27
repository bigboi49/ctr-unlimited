#include <platform/music/music_assignments.h>

static struct MusicTarget Music_CurrentTarget(void)
{
	const struct GameTracker *g = sdata->gGT;
	const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(NativeTrackLibrary_Current(), g->levelID);
	return (struct MusicTarget){
		.level = g->levelID,
		.boss = IS_BOSS_RACE(g->gameMode1) ? AdventureSession_BossIdentity(g->bossID) : -1,
		.track = track ? track->identity : NULL,
	};
}

static bool Music_Admit(struct MusicPlayback *p)
{
	if (!MusicBinding_Apply(p)) { return false; }
	/* A local XA pair otherwise intercepts song zero before HOWL. */
	if (p->sequence) { NativeMusicXa_Load(NULL, 0); }
	s_activeMusic = p;
	return true;
}

static void Music_ApplyAssignment(bool resume)
{
	if (!sdata->boolAudioEnabled) { return; }
	MusicAssignments_Play(Music_CurrentTarget(), NativeTrackLibrary_Current(), resume, Music_Admit);
}

/* Retries and direct hub crossings retain resident banks. Leave vanilla
 * transitions untouched when neither side has a music override. */
static bool Music_ChangeInPlace(bool resume, struct MusicPlayback *temporary)
{
	if (!sdata->boolAudioEnabled || MusicPreview_Busy()) { return false; }
	struct MusicTarget target = Music_CurrentTarget();
	if (!temporary && !s_activeMusic && !MusicAssignments_Get(target).count) { return false; }
	Music_Stop();
	CseqMusic_StopAll();
	NativeAudio_SyncMusic(NULL);
	bool wasAssigned = s_activeMusic != NULL;
	MusicBinding_Release();
	if (temporary)
	{
		if (Music_Admit(temporary))
		{
			s_temporaryMusic = true;
			return true;
		}
		MusicPlayback_Free(temporary);
	}
	if (MusicAssignments_Play(target, NativeTrackLibrary_Current(), resume, Music_Admit)) { return true; }
	if (!wasAssigned) { return true; }
	NativeMusicXa_Load(NULL, 0);
	const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(NativeTrackLibrary_Current(), target.level);
	if (target.boss < 0 && track && track->finalLapPath && NativeTrackLibrary_Music(track) < 0)
	{
		NativeMusicXa_Load(track->identity, sdata->vol_Music);
	}
	return true;
}

void Music_PreloadCatalog(void)
{
	if (sdata->boolAudioEnabled) { MusicLibrary_Get(NativeTrackLibrary_Current()); }
}

static void Music_SwitchTemporary(struct MusicPlayback *temporary)
{
	int tempo = sdata->cseqTempo;
	if (Music_ChangeInPlace(true, temporary) && sdata->audioState != AUDIO_RACE_END)
	{
		Music_Adjust(CSEQ_SONG_LEVEL, tempo, NULL, 0);
	}
}

void Music_PlayTemporary(uint64_t song)
{
	if (s_temporaryMusic || !sdata->boolAudioEnabled || MusicPreview_Busy()) { return; }
	const struct MusicSelection selection = {.song = song};
	struct MusicPlayback *playback = MusicPlayback_Prepare(MusicLibrary_Get(NativeTrackLibrary_Current()), &selection);
	if (!playback) { return; }
	if (playback->sequence && !Bank_MusicAddress(playback->sequence->sampleBytes))
	{
		MusicPlayback_Free(playback);
		return;
	}
	Music_SwitchTemporary(playback);
}

void Music_RestoreAssignment(void)
{
	if (s_temporaryMusic) { Music_SwitchTemporary(NULL); }
}

void Music_OnRaceRestart(void)
{
	Music_ChangeInPlace(false, NULL);
}

bool Music_OnHubChange(void)
{
	return Music_ChangeInPlace(false, NULL);
}
