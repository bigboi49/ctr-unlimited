#ifndef CTR_NATIVE_TRACK_MAP_H
#define CTR_NATIVE_TRACK_MAP_H

#include <stddef.h>
#include <stdint.h>

enum { NATIVE_TRACK_MAP_MAX_WIDTH = 96, NATIVE_TRACK_MAP_MAX_HEIGHT = 96,
       NATIVE_TRACK_MAP_TEXTURE_SIZE = 128 };

/* Builder maps use 64 or 128 columns and two 47-texel vertical spans.
   One logical pixel on a 512 x 216 HUD at 4:3 is 9/16 as wide as it is tall. */
enum { NATIVE_TRACK_MAP_U = 63, NATIVE_TRACK_MAP_WIDE_U = 127, NATIVE_TRACK_MAP_HALF_V = 47,
       NATIVE_TRACK_MAP_RACE_WIDTH = 112, NATIVE_TRACK_MAP_RACE_HEIGHT = 94 };

static inline int NativeTrackMap_IsBuilderSize(int width, int halfHeight)
{
	return (width == NATIVE_TRACK_MAP_U || width == NATIVE_TRACK_MAP_WIDE_U) &&
	       halfHeight == NATIVE_TRACK_MAP_HALF_V;
}

struct NativeTrackMapSize { int width, height; };

static inline struct NativeTrackMapSize NativeTrackMap_Fit(int spanX, int spanZ, int maxWidth, int maxHeight)
{
	struct NativeTrackMapSize size = {maxWidth, maxHeight};
	if (spanX <= 0 || spanZ <= 0) { return size; }
	const int x = spanX * 16;
	const int z = spanZ * 9;
	if (maxWidth * z <= maxHeight * x)
	{
		size.height = 2 * ((maxWidth * z + x) / (2 * x));
		if (size.height < 2) { size.height = 2; }
	}
	else
	{
		size.width = (maxHeight * x + z / 2) / z;
		if (size.width < 1) { size.width = 1; }
	}
	return size;
}

/* Project to the rendered rectangle and round just once, including the
   sprite's half extent. Widescreen compression keeps the sprite centre. */
static inline int NativeTrackMap_IconEdge(int value, int start, int end, int pixels, int sprite)
{
	const int span = end - start;
	if (span <= 0) { return 0; }
	const int64_t twice = 2 * ((int64_t)value - start) * pixels - (int64_t)sprite * span;
	return (int)((twice + (twice < 0 ? -span : span)) / (2 * span));
}

struct NativeTrackMap
{
	int width, height, topHeight;
	uint16_t pixels[NATIVE_TRACK_MAP_TEXTURE_SIZE * NATIVE_TRACK_MAP_TEXTURE_SIZE];
};

/* Decode a track's map into an independent 16-bit image, without modifying VRAM. */
int NativeTrackMap_Decode(struct NativeTrackMap *out, const void *lev, size_t levSize, const void *vrm, size_t vrmSize);
int NativeTrackMap_Load(struct NativeTrackMap *out, int levelID);

#endif
