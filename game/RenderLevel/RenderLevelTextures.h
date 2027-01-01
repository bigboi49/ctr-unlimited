#ifndef CTR_RENDER_LEVEL_TEXTURES_H
#define CTR_RENDER_LEVEL_TEXTURES_H

#include <stdint.h>
#include <stdlib.h>

// The fourth near-detail entry is a union. Its first four bytes can
// be either packed UV/CLUT data or a pointer to a mosaic. Both can look
// like native addresses with a large arena. Keep the loader's exact
// relocation decisions before it releases the file pointer table.
// The loader and level overlays share the resident game unity.
static struct
{
	uintptr_t base;
	uint32_t length;
	unsigned char *slots;
} s_levelRelocations;

static void RenderLevelTextures_Record(const void *base, uint32_t bytes, const uint32_t *offsets, uint32_t count)
{
	free(s_levelRelocations.slots);
	s_levelRelocations.base = (uintptr_t)base;
	s_levelRelocations.length = bytes;
	s_levelRelocations.slots = bytes ? calloc((bytes + 31u) / 32u, 1) : NULL;
	if (s_levelRelocations.slots)
	{
		for (uint32_t i = 0; i < count; ++i)
		{
			const uint32_t offset = offsets[i] & ~3u;
			if (offset < bytes)
				s_levelRelocations.slots[offset >> 5] |= (unsigned char)(1u << ((offset >> 2) & 7));
		}
	}
}

static inline int RenderLevelTextures_IsInline(const void *slot)
{
	const uintptr_t offset = (uintptr_t)slot - s_levelRelocations.base;
	return offset < s_levelRelocations.length && s_levelRelocations.slots &&
	       !(s_levelRelocations.slots[offset >> 5] & (1u << ((offset >> 2) & 7)));
}

#endif
