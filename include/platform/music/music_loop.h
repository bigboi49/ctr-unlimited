#pragma once
#include <stdint.h>

struct MusicLoopPoints
{
	uint64_t start, end; /* Source PCM frames or CSEQ ticks, exclusive end. Zero end loops the full file. */
};

static inline struct MusicLoopPoints MusicLoop_Validate(struct MusicLoopPoints loop, uint64_t length)
{
	return loop.start < loop.end && loop.end <= length ? loop : (struct MusicLoopPoints){0};
}
