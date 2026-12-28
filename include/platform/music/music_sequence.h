#pragma once
#include <platform/music/music_playback.h>
#include <platform/music/music_loop.h>
enum
{
	MUSIC_GAIN_UNITY = 256,
	MUSIC_GAIN_MIN = MUSIC_GAIN_UNITY / 4,
	MUSIC_GAIN_MAX = MUSIC_GAIN_UNITY * 255 / 190,
	MUSIC_PCM_RMS = 3000
};

struct MusicRecording;
int MusicRecording_Attach(struct MusicRecording *recording, int volume);

enum { MUSIC_CHANNELS = 24, MUSIC_TONES = UINT8_MAX * 2 };

struct MusicLoop
{
	unsigned char *resume, *end;
	int delay, lastDelay;
	uint8_t program, volume, pan, bend, reverb;
};

struct MusicWave
{
	const unsigned char *data;
	size_t size;
};

struct MusicPlayback *MusicPlayback_Retail(const unsigned char *song, size_t size,
                                          const struct MusicWave *waves, size_t count);

struct MusicSequence
{
	uint64_t bankId;
	unsigned char *song, *samples;
	size_t sampleBytes, header, songBytes;
	size_t sampleOffsets[MUSIC_TONES];
	int trim;
	uint8_t hubMask;
	uint8_t tones[2];
	unsigned ticks;
	struct MusicLoopPoints range;
	struct MusicLoop loops[MUSIC_CHANNELS];
	struct MusicMapping mapping[MUSIC_TONES];
	size_t count;
};

bool MusicSequence_Cursors(const struct MusicSequence *seq, struct MusicLoopPoints range, struct MusicLoop *loops);

struct MusicPlayback
{
	uint64_t songId;
	int gainDb, baseTrim;
	uint16_t finalLapItem; /* One-based pool entry, zero for automatic. */
	struct MusicSequence *sequence;
	struct MusicRecording *recording;
};
