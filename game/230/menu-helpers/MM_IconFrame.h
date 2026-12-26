#ifndef MM_ICON_FRAME_H
#define MM_ICON_FRAME_H

#include <common.h>

enum { MM_ICON_SIDE = 3, MM_ICON_TOP = 2 };

static inline int MM_IconFrame_Width(int width)
{
	return (width * Widescreen_GetFactor() + 500) / 1000;
}

static inline int MM_IconFrame_Top(int scale)
{
	return FP_MULT(MM_ICON_TOP, scale);
}

static inline int MM_IconFrame_Side(int scale)
{
	// Match the vertical border after it snaps to whole menu pixels.
	const int width = MM_ICON_SIDE * MM_IconFrame_Top(scale) * Widescreen_GetFactor();
	return (width + MM_ICON_TOP * 500) / (MM_ICON_TOP * 1000);
}

// Round the complete frame once, then derive both the highlight and image from its edges.
static inline void MM_IconFrame_Compress(RECT *frame)
{
	const int width = MM_IconFrame_Width(frame->w);
	frame->x += (frame->w - width) / 2;
	frame->w = width;
}

static inline void MM_IconFrame_Inset(RECT *frame, int scale)
{
	const int side = MM_IconFrame_Side(scale);
	const int top = MM_IconFrame_Top(scale);
	frame->y += top;
	frame->h -= 2 * top;
	frame->x += side;
	frame->w -= 2 * side;
}

#endif
