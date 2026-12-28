#pragma once
#include <SDL3/SDL.h>
#include <string.h>

static inline bool OggHeader(const unsigned char *p, size_t n)
{
	return n >= 35 && !memcmp(p, "OggS\0", 5) && 27u + p[26] + 7 <= n &&
	       !memcmp(p + 27 + p[26], "\1vorbis", 7);
}
