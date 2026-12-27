#pragma once
#include <SDL3/SDL.h>

#include <platform/music/music_sequence.h>

/* Limit boosts to the headroom between normal race and full song volume. */
static inline int MusicGain_Trim(double rms, double target)
{
	if (rms <= 0) { return MUSIC_GAIN_UNITY; }
	double gain = MUSIC_GAIN_UNITY * target / rms;
	return (int)(SDL_clamp(gain, MUSIC_GAIN_MIN, MUSIC_GAIN_MAX) + 0.5);
}

struct MusicPower
{
	Uint64 energy;
	unsigned count;
	int peak;
};

static inline void MusicPower_Add(struct MusicPower *power, const Sint16 *samples, int count)
{
	for (int i = 0; i < count; i++)
	{
		int sample = samples[i];
		power->energy += sample * sample;
		power->peak = SDL_max(power->peak, SDL_abs(sample));
	}
	power->count += count;
}

static inline int MusicPower_Trim(const struct MusicPower *power)
{
	if (!power->peak) { return MUSIC_GAIN_UNITY; }
	double rms = SDL_sqrt((double)power->energy / power->count);
	int trim = MusicGain_Trim(rms, MUSIC_PCM_RMS);
	int ceiling = MUSIC_GAIN_UNITY * 32768 / power->peak;
	return SDL_min(trim, ceiling);
}
