#pragma once
#include <SDL3/SDL.h>
#include <string.h>
#include <platform/native_bytes.h>

static inline bool WavHeader(const unsigned char *p, size_t n, Sint64 size)
{
	return n >= 44 && !memcmp(p, "RIFF", 4) && !memcmp(p + 8, "WAVE", 4) &&
	       NativeBytes_ReadLE32(p + 4) <= size - 8 && !memcmp(p + 12, "fmt ", 4) &&
	       NativeBytes_ReadLE16(p + 22) && NativeBytes_ReadLE32(p + 24);
}
