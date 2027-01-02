#ifndef NATIVE_CHARACTER_DETAIL_H
#define NATIVE_CHARACTER_DETAIL_H

#include <platform/config/native_config.h>
#include <platform/custom-characters/native_character_model.h>

// Keep the user's global setting. A single field can contain mixed downloads.
static inline int NativeCharacterDetail_Capped(int mode, unsigned char installedQuality)
{
	if (installedQuality == NATIVE_CHARACTER_QUALITY_LOW) { return CHARACTER_DETAIL_LOW; }
	if (installedQuality == NATIVE_CHARACTER_QUALITY_MEDIUM && mode == CHARACTER_DETAIL_FULL)
	{
		return CHARACTER_DETAIL_BALANCED;
	}
	return mode;
}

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
