#include <platform/music/music_stream.h>
#include "MusicBinding.h"

static struct Song *MusicLoop_ActiveSong(void)
{
	for (size_t i = 0; i < len(sdata->songPool); i++)
	{
		struct Song *song = &sdata->songPool[i];
		if ((song->flags & 1) && song->id == CSEQ_SONG_LEVEL) { return song; }
	}
	return NULL;
}

void MusicPreview_LoopPause(bool paused)
{
	if (!s_levelSequence)
	{
		NativeMusicXa_Control(paused ? MUSIC_XA_PAUSE : MUSIC_XA_RESUME, 0);
		return;
	}
	Smart_EnterCriticalSection();
	struct Song *song = MusicLoop_ActiveSong();
	if (song)
	{
		if (paused) { song->flags |= 2; }
		else { song->flags &= ~2; }
		NativeAudio_PauseMusicSamples(paused);
	}
	Smart_ExitCriticalSection();
}

bool MusicPreview_LoopInfo(struct MusicStreamInfo *info)
{
	const struct MusicSequence *seq = s_levelSequence;
	if (!seq) { return MusicPreview_StreamInfo(info); }
	Smart_EnterCriticalSection();
	const struct Song *song = MusicLoop_ActiveSong();
	if (song)
	{
		uint64_t end = seq->range.end ? seq->range.end : seq->ticks;
		*info = (struct MusicStreamInfo){.frames = seq->ticks, .rate = song->tpqn * song->bpm / 60,
		    .loop = seq->range, .paused = (song->flags & 2) != 0};
		if (end) { info->position = seq->range.start + (unsigned)song->timeSpentPlaying % (end - seq->range.start); }
	}
	Smart_ExitCriticalSection();
	return song && info->frames && info->rate;
}

void MusicPreview_LoopSeek(uint64_t position, struct MusicLoopPoints range)
{
	struct MusicSequence *seq = s_levelSequence;
	if (!seq) { MusicPreview_StreamSeek(position, range); return; }
	position = MusicLoop_Seek(&range, seq->ticks, position);
	uint64_t end = range.end ? range.end : seq->ticks;

	// The first partial pass and subsequent repeats can have different cursors.
	struct MusicLoop partial[MUSIC_CHANNELS], repeat[MUSIC_CHANNELS] = {0};
	struct MusicLoop *first = range.end && position == range.start ? repeat : partial;
	if (!MusicSequence_Cursors(seq, (struct MusicLoopPoints){position, end}, first)) { return; }
	if (range.end && first != repeat && !MusicSequence_Cursors(seq, range, repeat)) { return; }
	Smart_EnterCriticalSection();
	struct Song *song = MusicLoop_ActiveSong();
	if (song)
	{
		seq->range = range;
		memcpy(seq->loops, repeat, sizeof(repeat));
		song->timeSpentPlaying = (int)(position - range.start);
		song->unk10 = 0;
		for (int i = 0; i < song->numSequences; i++)
		{
			struct SongSeq *channel = song->CseqSequences[i];
			channel->NoteTimeElapsed = 0;
			SongPool_Jump(channel, &first[i]);
		}
	}
	Smart_ExitCriticalSection();
}
