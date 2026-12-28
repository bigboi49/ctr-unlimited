#pragma once
#include <platform/music/music_sequence.h>
#include <platform/native_spu_memory.h>

// A live bank change can leave the event cursors in the resident CSEQ.
static struct MusicSequence *s_levelSequence, *s_levelBank;
static struct MusicPlayback *s_retailMusic;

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

static inline const struct MusicSequence *MusicBinding_Bank(const struct SongSeq *seq)
{
	if (MusicBinding_UsesBank(seq)) { return s_levelBank; }
	return s_retailMusic ? s_retailMusic->sequence : NULL;
}

static inline int MusicBinding_Volume(const struct SongSeq *seq, int volume)
{
	const struct MusicSequence *bank = MusicBinding_Bank(seq);
	return bank ? volume * bank->trim / MUSIC_GAIN_UNITY : volume;
}

static inline struct SampleInstrument *MusicBinding_Instruments(const struct SongSeq *seq)
{
	const struct MusicSequence *bank = MusicBinding_Bank(seq);
	return bank ? (struct SampleInstrument *)(bank->song + 8) : sdata->ptrCseqLongSamples;
}

static inline struct SampleDrums *MusicBinding_Drums(const struct SongSeq *seq)
{
	const struct MusicSequence *bank = MusicBinding_Bank(seq);
	if (!bank) { return sdata->ptrCseqShortSamples; }
	return (struct SampleDrums *)((struct SampleInstrument *)(bank->song + 8) + bank->song[4]);
}

static inline void *MusicBinding_Address(const struct SongSeq *seq, u16 slot)
{
	const struct MusicSequence *bank = MusicBinding_Bank(seq);
	if (!bank) { return (void *)CTR_SPU_BYTES_AT((u32)sdata->howl_spuAddrs[slot].spuAddr); }
	u32 base = bank == s_levelBank ? CTR_SPU_BYTES : CTR_MUSIC_RETAIL_BASE;
	return (void *)(base + bank->sampleOffsets[slot]);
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
