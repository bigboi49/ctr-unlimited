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

enum MusicChange { MUSIC_REDRAW, MUSIC_OVERRIDE, MUSIC_TEMPORARY, MUSIC_RESTORE };

static void Music_SaveOverride(struct MusicSelection selection)
{
	if (selection.bank == MUSIC_BANK_RANDOM) { selection.bank = s_activeMusic->sequence->bankId; }
	if (selection.count)
	{
		memcpy(s_overrideCorrections, selection.corrections, selection.count * sizeof(*s_overrideCorrections));
	}
	selection.corrections = selection.count ? s_overrideCorrections : NULL;
	s_musicOverride = selection;
}

static struct MusicPlayback *Music_PrepareSelection(const struct MusicSelection *selection)
{
	struct MusicPlayback *p = MusicPlayback_Prepare(MusicLibrary_Get(NativeTrackLibrary_Current()), selection);
	if (p && p->sequence && !Bank_MusicAddress(p->sequence->sampleBytes))
	{
		MusicPlayback_Free(p);
		return NULL;
	}
	return p;
}

/* Retries and direct hub crossings retain resident banks. Leave vanilla
 * transitions untouched when neither side has a music override. */
static bool Music_ChangeInPlace(enum MusicChange change, const struct MusicSelection *selection)
{
	if (!sdata->boolAudioEnabled || MusicPreview_Busy()) { return false; }
	struct MusicTarget target = Music_CurrentTarget();
	struct MusicSelection previous = s_musicOverride;
	if (change == MUSIC_RESTORE && previous.song) { selection = &previous; }
	struct MusicPlayback *replacement = selection ? Music_PrepareSelection(selection) : NULL;
	if (!replacement && (change == MUSIC_OVERRIDE || change == MUSIC_TEMPORARY)) { return false; }
	if (!replacement && !s_activeMusic && !MusicAssignments_Get(target).count) { return false; }
	Music_Stop();
	CseqMusic_StopAll();
	NativeAudio_SyncMusic(NULL);
	bool wasAssigned = s_activeMusic != NULL;
	MusicBinding_Release();
	if (replacement)
	{
		if (Music_Admit(replacement))
		{
			s_temporaryMusic = change == MUSIC_TEMPORARY;
			if (change == MUSIC_OVERRIDE) { Music_SaveOverride(*selection); }
			else { s_musicOverride = previous; }
			return true;
		}
		MusicPlayback_Free(replacement);
	}
	if (MusicAssignments_Play(target, NativeTrackLibrary_Current(), change != MUSIC_REDRAW, Music_Admit)) { return true; }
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

static bool Music_SwitchSong(enum MusicChange change, const struct MusicSelection *selection)
{
	int tempo = sdata->cseqTempo;
	if (!Music_ChangeInPlace(change, selection)) { return false; }
	if (sdata->audioState != AUDIO_RACE_END) { Music_Adjust(CSEQ_SONG_LEVEL, tempo, NULL, 0); }
	return true;
}

bool Music_SetOverride(const struct MusicSelection *selection)
{
	if (s_temporaryMusic || !selection || !selection->song || selection->count > MUSIC_TONES) { return false; }
	return Music_SwitchSong(MUSIC_OVERRIDE, selection) && s_musicOverride.song != 0;
}

static size_t Music_CurrentIndex(const struct MusicCatalog *catalog)
{
	const struct NativeTrackMetadata *track = NULL;
	if (!s_activeMusic) { track = NativeTrackRegistry_Get(NativeTrackLibrary_Current(), sdata->gGT->levelID); }
	for (size_t i = 0; i < catalog->count; i++)
	{
		const struct MusicEntry *entry = &catalog->songs[i];
		if (s_activeMusic)
		{
			if (entry->id == s_activeMusic->songId) { return i; }
			continue;
		}
		for (const struct MusicSource *source = entry->sources; source; source = source->next)
		{
			if (track && track->musicPath && source->origin == MUSIC_TRACK && !strcmp(track->musicPath, source->path)) { return i; }
			if (source->howl && !source->section && sdata->howl_songOffsets &&
			    sdata->howl_songOffsets[source->song] == sdata->songSectorOffset) { return i; }
		}
	}
	return catalog->count;
}

void Music_Shuffle(uint32_t random)
{
	if (s_temporaryMusic || !sdata->boolAudioEnabled || MusicPreview_Busy()) { return; }
	const struct MusicCatalog *catalog = MusicLibrary_Get(NativeTrackLibrary_Current());
	if (!catalog || !catalog->count) { return; }
	size_t current = Music_CurrentIndex(catalog);
	size_t choices = catalog->count - (current < catalog->count);
	if (!choices) { return; }
	size_t pick = random % choices;
	for (size_t i = 0; i < choices; i++, pick = (pick + 1) % choices)
	{
		const struct MusicEntry *entry = &catalog->songs[pick + (pick >= current)];
		if (Music_SetOverride(&(struct MusicSelection){.song = entry->id})) { return; }
	}
}

void Music_PlayTemporary(uint64_t song)
{
	if (!s_temporaryMusic) { Music_SwitchSong(MUSIC_TEMPORARY, &(struct MusicSelection){.song = song}); }
}

void Music_RestoreAssignment(void)
{
	if (s_temporaryMusic) { Music_SwitchSong(MUSIC_RESTORE, NULL); }
}

void Music_OnRaceRestart(void)
{
	Music_ChangeInPlace(MUSIC_REDRAW, NULL);
}

bool Music_OnHubChange(void)
{
	return Music_ChangeInPlace(MUSIC_REDRAW, NULL);
}
