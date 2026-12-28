#pragma once

enum { UI_RANK_FLASH_WHITE = 0xffffff0 };

// Red carries the brightness of the red-to-yellow fill. Copying it to
// green and blue leaves black and gray vertices, and the packet byte, intact.
static inline u32 UI_RankFlashColor(u32 color)
{
	return (color & 0xff000000u) | (color & 0xff) * 0x010101u;
}
