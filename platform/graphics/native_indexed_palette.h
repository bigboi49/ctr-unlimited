#ifndef CTR_NATIVE_INDEXED_PALETTE_H
#define CTR_NATIVE_INDEXED_PALETTE_H

#define NATIVE_VRAM_TILE_SIZE      8
#define NATIVE_VRAM_TILE_COLS      (VRAM_WIDTH / NATIVE_VRAM_TILE_SIZE)
#define NATIVE_VRAM_TILE_ROWS      (VRAM_HEIGHT / NATIVE_VRAM_TILE_SIZE)
#define NATIVE_VRAM_TILE_COUNT     (NATIVE_VRAM_TILE_COLS * NATIVE_VRAM_TILE_ROWS)
#define NATIVE_VRAM_TILE_WORDS     (NATIVE_VRAM_TILE_COUNT / 32)

// Only inspect indexed colours in the texture half of VRAM. Direct colour,
// wrapping palettes and feedback pages keep their original pass selection.
// A zero entry is still a cutout, discarded by the normal texture shader.
static inline bool NativePalette_NoBlend(const u16 *pixels, const u32 *gpuNewer, TexFormat format, u16 clut)
{
	const unsigned x = (clut & 63u) * 16u;
	const unsigned y = clut >> 6;
	const unsigned count = format == TF_4_BIT ? 16 : format == TF_8_BIT ? 256 : 0;
	if (!count || x < VRAM_WIDTH / 2 || x + count > VRAM_WIDTH || y >= VRAM_HEIGHT)
	{
		return false;
	}

	// Never force a GPU readback to make this decision.
	const unsigned first = (y / NATIVE_VRAM_TILE_SIZE) * NATIVE_VRAM_TILE_COLS + x / NATIVE_VRAM_TILE_SIZE;
	for (unsigned i = first; i < first + count / NATIVE_VRAM_TILE_SIZE; ++i)
	{
		if (gpuNewer[i >> 5] & (1u << (i & 31))) { return false; }
	}
	const u16 *colours = pixels + y * VRAM_WIDTH + x;
	for (unsigned i = 0; i < count; ++i)
	{
		if (colours[i] & 0x8000) { return false; }
	}
	return true;
}
#endif
