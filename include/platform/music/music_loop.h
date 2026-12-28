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

static inline uint64_t MusicLoop_Seek(struct MusicLoopPoints *range, uint64_t length, uint64_t position)
{
	*range = MusicLoop_Validate(*range, length);
	uint64_t end = range->end ? range->end : length;
	return position >= range->start && position < end ? position : range->start;
}
