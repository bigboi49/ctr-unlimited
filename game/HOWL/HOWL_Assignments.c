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

static bool Music_SwitchSong(enum MusicChange change, const struct MusicSelection *selection)
{
	int tempo = sdata->cseqTempo;
	if (!Music_ChangeInPlace(change, selection)) { return false; }
	if (sdata->audioState != AUDIO_RACE_END) { Music_Adjust(CSEQ_SONG_LEVEL, tempo, NULL, 0); }
	return true;
}

static struct MusicSelection s_residentMusic;
static bool s_hasAlternateBank;

static const struct MusicEntry *Music_ResidentSong(const struct MusicCatalog *catalog)
{
	const struct GameTracker *g = sdata->gGT;
	const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(NativeTrackLibrary_Current(), g->levelID);
	bool custom = track && track->musicPath && NativeTrackLibrary_Music(track) < 0 && !IS_BOSS_RACE(g->gameMode1);
	for (size_t i = 0; i < catalog->count; i++)
	{
		const struct MusicEntry *entry = &catalog->songs[i];
		for (const struct MusicSource *source = entry->sources; source; source = source->next)
		{
			if (custom)
			{
				if (source->origin == MUSIC_TRACK && !strcmp(track->musicPath, source->path)) { return entry; }
			}
			else if (source->howl && !source->section && sdata->howl_songOffsets &&
			         sdata->howl_songOffsets[source->song] == sdata->songSectorOffset) { return entry; }
		}
	}
	return NULL;
}

void Music_PreloadCatalog(void)
{
	const struct MusicCatalog *catalog = sdata->boolAudioEnabled ? MusicLibrary_Get(NativeTrackLibrary_Current()) : NULL;
	const struct MusicEntry *entry = catalog ? Music_ResidentSong(catalog) : NULL;
	// Keep IDs only. The library may be rebuilt from the pause menu.
	s_residentMusic = entry ? (struct MusicSelection){.song = entry->id, .bank = entry->bankId} : (struct MusicSelection){0};
	s_hasAlternateBank = catalog && catalog->bankCount > 1;
}

static struct MusicSelection Music_CurrentSong(void)
{
	if (!s_activeMusic) { return s_residentMusic; }
	return (struct MusicSelection){.song = s_activeMusic->songId, .bank = s_levelBank ? s_levelBank->bankId : 0};
}

static bool Music_CanShuffle(void)
{
	return sdata->boolAudioEnabled && !s_temporaryMusic && !MusicPreview_Busy();
}

bool Music_CanChangeBank(void)
{
	return Music_CanShuffle() && sdata->cseqBoolPlay && sdata->cseqHighestIndex == CSEQ_SONG_LEVEL &&
	       s_hasAlternateBank && Music_CurrentSong().bank;
}

bool Music_SetOverride(const struct MusicSelection *selection)
{
	if (!Music_CanShuffle() || !selection || !selection->song || selection->count > MUSIC_TONES) { return false; }
	if (!selection->bank || selection->song != Music_CurrentSong().song || !Music_CanChangeBank())
	{
		return Music_SwitchSong(MUSIC_OVERRIDE, selection) && s_musicOverride.song != 0;
	}

	struct MusicPlayback *playback = Music_PrepareSelection(selection);
	if (!playback) { return false; }
	if (!MusicBinding_ReplaceBank(playback))
	{
		MusicPlayback_Free(playback);
		return false;
	}
	Music_SaveOverride(*selection);
	return true;
}

static uint64_t Music_ShuffleId(const struct MusicCatalog *catalog, enum MusicShuffleTarget target, size_t index)
{
	return target == MUSIC_SHUFFLE_BANK ? catalog->banks[index].id : catalog->songs[index].id;
}

void Music_Shuffle(enum MusicShuffleTarget target, uint32_t random)
{
	bool bank = target == MUSIC_SHUFFLE_BANK;
	if (bank ? !Music_CanChangeBank() : !Music_CanShuffle()) { return; }
	const struct MusicCatalog *catalog = MusicLibrary_Get(NativeTrackLibrary_Current());
	if (!catalog) { return; }

	struct MusicSelection selection = Music_CurrentSong();
	if (!bank) { selection.bank = 0; }
	uint64_t *id = bank ? &selection.bank : &selection.song;
	size_t count = bank ? catalog->bankCount : catalog->count;
	size_t current = 0;
	while (current < count && Music_ShuffleId(catalog, target, current) != *id) { current++; }
	size_t choices = count - (current < count);
	if (!choices) { return; }
	size_t pick = random % choices;
	for (size_t i = 0; i < choices; i++, pick = (pick + 1) % choices)
	{
		*id = Music_ShuffleId(catalog, target, pick + (pick >= current));
		if (Music_SetOverride(&selection)) { return; }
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
