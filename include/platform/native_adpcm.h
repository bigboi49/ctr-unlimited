#pragma once

// streaming ADPCM decode like the real SPU: 16-byte blocks decoded on the fly
// per voice, reading SPU RAM live (psx-spx "SPU ADPCM Samples/Pitch") -penta3
#define NATIVE_AUDIO_ADPCM_BLOCK_BYTES       16
#define NATIVE_AUDIO_ADPCM_SAMPLES_PER_BLOCK 28

enum
{
	ADPCM_LOOP_END = 1 << 0,
	ADPCM_REPEAT = 1 << 1,
	ADPCM_LOOP_START = 1 << 2
};

static const int s_posTable[5] = {0, 60, 115, 98, 122};
static const int s_negTable[5] = {0, 0, -52, -55, -60};

static inline int NativeAudio_Clamp16(int value)
{
	if (value > 32767)
	{
		return 32767;
	}
	if (value < -32768)
	{
		return -32768;
	}
	return value;
}

static inline int NativeAudio_DecodeAdpcmNibble(unsigned char soundParameter, int nibble, int *old, int *older)
{
	int shift = soundParameter & 0xf;
	int weight = (soundParameter >> 4) & 0xf;

	if (weight > 4)
	{
		weight = 4;
	}

	if (nibble > 7)
	{
		nibble -= 16;
	}

	int sample = nibble * 0x1000;
	sample >>= shift;
	sample += (*old * s_posTable[weight]) >> 6;
	sample += (*older * s_negTable[weight]) >> 6;
	sample = NativeAudio_Clamp16(sample);

	*older = *old;
	*old = sample;
	return sample;
}
