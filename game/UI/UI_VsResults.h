#pragma once

#include <game/SplitScreen.h>

static inline int UI_VsResults_StatX(const RECT *view, int players, int columnX)
{
	return view->x + (players == 2 ? view->w / 2 : columnX);
}

static inline void UI_VsResults_ResizeWinner2P(struct PushBuffer *view)
{
	enum { WIDTH_STEP = 12, HEIGHT_STEP = 5, RESULT_LENS = 128 };
	// The winner moves while shrinking, so the initial split origin is no longer available.
	if (view->rect.w > SPLIT_WIDTH / 2)
	{
		view->rect.w -= WIDTH_STEP;
	}
	if (view->rect.h > SPLIT_ROW_HEIGHT)
	{
		view->rect.h -= HEIGHT_STEP;
		if (view->rect.h < SPLIT_ROW_HEIGHT)
		{
			view->rect.h = SPLIT_ROW_HEIGHT;
		}
	}
	view->distanceToScreen_CURR = RESULT_LENS;
}
