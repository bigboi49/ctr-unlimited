#pragma once
#include <SDL3/SDL.h>
#include <string.h>

static inline bool Mp3Frame(const unsigned char *p, size_t n)
{
	return n >= 4 && p[0] == 255 && (p[1] & 0xe6) == 0xe2 && (p[1] & 0x18) != 8 &&
	       (p[2] & 0xf0) != 0xf0 && (p[2] & 12) != 12;
}

static bool Mp3Header(SDL_IOStream *file, const unsigned char *p, size_t n, Sint64 size)
{
	if (n < 10 || memcmp(p, "ID3", 3)) { return Mp3Frame(p, n); }
	if ((p[6] | p[7] | p[8] | p[9]) >= 128) { return false; }
	Sint64 start = 10 + (p[6] << 21) + (p[7] << 14) + (p[8] << 7) + p[9];
	if (p[3] == 4 && (p[5] & 16)) { start += 10; }
	unsigned char frame[4];
	return start <= size - 4 && SDL_SeekIO(file, start, SDL_IO_SEEK_SET) == start &&
	       SDL_ReadIO(file, frame, sizeof(frame)) == sizeof(frame) &&
	       SDL_SeekIO(file, (Sint64)n, SDL_IO_SEEK_SET) == (Sint64)n && Mp3Frame(frame, sizeof(frame));
}
