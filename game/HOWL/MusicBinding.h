#pragma once
#include <platform/music/music_sequence.h>
#include <platform/native_spu_memory.h>

/* The resident CSEQ stays available to jingles. Only song zero borrows
 * this private sequence and the level cache's allocation. */
// A live bank change can leave the event cursors in the resident CSEQ.
static struct MusicSequence *s_levelSequence, *s_levelBank;
static u16 s_levelSamples;

static inline int MusicBinding_HubMask(int level)
{
	return level >= GEM_STONE_VALLEY && level <= CITADEL_CITY ? 1 << (level - GEM_STONE_VALLEY) : 0;
}

static inline bool MusicBinding_Uses(const struct SongSeq *seq)
{
	return s_levelSequence && sdata->songPool[seq->songPoolIndex].id == CSEQ_SONG_LEVEL;
}

static inline bool MusicBinding_UsesBank(const struct SongSeq *seq)
{
	return s_levelBank && sdata->songPool[seq->songPoolIndex].id == CSEQ_SONG_LEVEL;
}

static inline int MusicBinding_Volume(const struct SongSeq *seq, int volume)
{
	if (!MusicBinding_UsesBank(seq)) { return volume; }
	return volume * s_levelBank->trim / MUSIC_GAIN_UNITY;
}

static inline struct SampleInstrument *MusicBinding_Instruments(const struct SongSeq *seq)
{
	return MusicBinding_UsesBank(seq) ? (struct SampleInstrument *)(s_levelBank->song + 8) : sdata->ptrCseqLongSamples;
}

static inline struct SampleDrums *MusicBinding_Drums(const struct SongSeq *seq)
{
	if (!MusicBinding_UsesBank(seq)) { return sdata->ptrCseqShortSamples; }
	return (struct SampleDrums *)(MusicBinding_Instruments(seq) + s_levelBank->song[4]);
}

static inline void *MusicBinding_Address(const struct SongSeq *seq, u16 slot)
{
	u32 units = MusicBinding_UsesBank(seq) ? s_levelSamples + slot : sdata->howl_spuAddrs[slot].spuAddr;
	return (void *)CTR_SPU_BYTES_AT(units);
}

static inline void MusicBinding_Loop(struct SongSeq *seq, const struct MusicLoop *loop)
{
	seq->instrumentID = loop->program;
	seq->vol_Curr = seq->vol_New = loop->volume;
	seq->distort = loop->bend;
	seq->LR = loop->pan;
	seq->reverb = loop->reverb;
	seq->currNote = loop->resume;
	seq->NoteLength = loop->delay;
}
