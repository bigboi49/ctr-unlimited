#pragma once

#include <common.h>

enum
{
	UI_ARCADE_RESULT_MENU_Y = 170,
	UI_VERTICAL_RESULT_NUMBER_Y = 26,
	UI_VERTICAL_RESULT_NUMBER_SCALE = FP(0.875),
	UI_VERTICAL_RESULT_TIMES_Y = 52,
	UI_VERTICAL_RESULT_PADDING_X = 6,
	UI_VERTICAL_RESULT_PADDING_Y = 3,
};

struct UiPositionBlock UI_PositionBlockCentered(struct Driver *driver, int centerX, int centerY, int font);

static inline RECT UI_VerticalResults_Box(const RECT *view, int laps, int rowHeight, int labelWidth, int timeWidth)
{
	const int width = labelWidth + timeWidth + 2 * UI_VERTICAL_RESULT_PADDING_X;
	const int height = (laps + 1) * rowHeight + 2 * UI_VERTICAL_RESULT_PADDING_Y;
	return (RECT){view->x + (view->w - width) / 2, UI_VERTICAL_RESULT_TIMES_Y, width, height};
}
