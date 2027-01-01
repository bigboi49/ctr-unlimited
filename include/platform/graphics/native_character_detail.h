#ifndef NATIVE_CHARACTER_DETAIL_H
#define NATIVE_CHARACTER_DETAIL_H

#include <platform/config/native_config.h>

// Camera depth is in 64ths of a metre. Switch back a metre closer to
// avoid alternating every frame when two karts are travelling together.
static inline bool NativeCharacterDetail_Reduced(int mode, bool performance, bool followed,
                                               int depth, bool wasReduced)
{
	if (mode == CHARACTER_DETAIL_LOW) { return true; }
	if (mode == CHARACTER_DETAIL_FULL || followed) { return false; }
	const int distance = mode == CHARACTER_DETAIL_AUTO && performance ? 5 : 11;
	return depth > (distance - (wasReduced ? 1 : 0)) * 64;
}

#endif
