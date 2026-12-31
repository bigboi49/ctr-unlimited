#pragma once

#include <platform/graphics/native_level_faces.h>

// Commands take 1.5 RGBA32UI texels. Points are also viewed as four
// RGBA8 texels for the shader's normalized color fetch.
static inline size_t NativeCommands_Capacity(size_t texels)
{
	const size_t pairs = texels / 3;
	const size_t maximum = MAX_VERTEX_BUFFER_SIZE / 3;
	return pairs * 2 < maximum ? pairs * 2 : maximum;
}

static inline size_t NativePoints_Capacity(size_t texels)
{
	return texels / (sizeof(struct NativeLevelPoint) / 4);
}

// Scratch is only touched for oversized submissions. Keep each page
// bounded even if every triangle uses three unrelated generated points.
enum { LEVEL_PAGE_TRIANGLES = 4096 };
struct NativeLevelPage
{
	struct NativeLevelTriangle commands[LEVEL_PAGE_TRIANGLES];
	struct NativeLevelPoint points[LEVEL_PAGE_TRIANGLES * 3];
	size_t pointsUsed;
};

static size_t NativeCommands_Page(struct NativeLevelPage *page, const struct NativeLevelTriangle *input,
                                  size_t count, const struct NativeLevelPoint *points, size_t texels)
{
	const size_t limit = NativePoints_Capacity(texels);
	if (count > len(page->commands)) { count = len(page->commands); }
	if (count > NativeCommands_Capacity(texels)) { count = NativeCommands_Capacity(texels); }
	page->pointsUsed = 0;
	for (size_t i = 0; i < count; i++)
	{
		struct NativeLevelTriangle *out = &page->commands[i];
		*out = input[i];
		if (out->source & 1)
		{
			if (page->pointsUsed + 3 > limit) { return i; }
			out->base = page->pointsUsed;
			for (size_t k = 0; k < len(out->corners); k++)
			{
				page->points[page->pointsUsed++] = points[input[i].base + input[i].corners[k]];
				out->corners[k] = k;
			}
		}
	}
	return count;
}
