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
static bool Music_ChangeInPlace(void)
{
	if (!sdata->boolAudioEnabled || MusicPreview_Busy()) { return false; }
	struct MusicTarget target = Music_CurrentTarget();
	if (!s_activeMusic && MusicAssignments_Get(target).mode == MUSIC_ORIGINAL) { return false; }
	Music_Stop();
	CseqMusic_StopAll();
	NativeAudio_SyncMusic(NULL);
	bool wasAssigned = s_activeMusic != NULL;
	MusicBinding_Release();
	if (MusicAssignments_Play(target, NativeTrackLibrary_Current(), false, Music_Admit)) { return true; }
	if (!wasAssigned) { return true; }
	NativeMusicXa_Load(NULL, 0);
	const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(NativeTrackLibrary_Current(), target.level);
	if (target.boss < 0 && track && track->finalLapPath && NativeTrackLibrary_Music(track) < 0)
	{
		NativeMusicXa_Load(track->identity, sdata->vol_Music);
	}
	return true;
}

void Music_OnRaceRestart(void)
{
	Music_ChangeInPlace();
}

bool Music_OnHubChange(void)
{
	return Music_ChangeInPlace();
}
