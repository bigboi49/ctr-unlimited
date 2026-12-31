#pragma once

#include <game/SplitScreen.h>
#include <widescreen.h>
#include "rank/UI_VerticalResults.h"

enum
{
	UI_BATTLE_RESULT_QUIP_Y = UI_VERTICAL_RESULT_TIMES_Y,
	UI_BATTLE_RESULT_PROMPT_Y = UI_BATTLE_RESULT_QUIP_Y + 26,
	UI_BATTLE_RESULT_ICON_SCALE = FP(1.5),
};

static inline bool UI_VsResults_VerticalBattle(const struct GameTracker *game)
{
	return (game->gameMode1 & (BATTLE_MODE | END_OF_RACE)) == (BATTLE_MODE | END_OF_RACE) && SplitScreen_IsVertical2P(game);
}

static inline struct UiPositionBlock UI_VsResults_BattleRank(const RECT *view, const struct Icon *icon, int suffixWidth, int suffixHeight)
{
	const int width = FP_Mult(icon->texLayout.u1 - icon->texLayout.u0, UI_BATTLE_RESULT_ICON_SCALE);
	const int height = FP_Mult(icon->texLayout.v2 - icon->texLayout.v0, UI_BATTLE_RESULT_ICON_SCALE);
	const int visibleWidth = Widescreen_ScaleWidth(width);
	const int centerY = view->y + UI_VERTICAL_RESULT_NUMBER_Y;
	const int left = view->x + (view->w - visibleWidth - suffixWidth) / 2;
	// DrawPolyGT4 compresses the quad around its original center.
	return (struct UiPositionBlock){
	    .number = {left - (width - visibleWidth) / 2, centerY - height / 2},
	    .suffix = {left + visibleWidth, centerY - suffixHeight / 2},
	};
}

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
