#pragma once

#include <game/SplitScreen.h>
#include "UI_Clock.h"

enum
{
	UI_CTR_LETTER_STEP = 29,
	UI_CTR_T_RISE = 1,
	UI_CTR_VERTICAL_Y = 50,
	UI_CTR_VERTICAL_BOTTOM = UI_CTR_VERTICAL_Y + 14,
	UI_CHALLENGE_VERTICAL_MARGIN = 10,
	UI_CHALLENGE_VERTICAL_TOP = UI_CHALLENGE_VERTICAL_MARGIN,
	UI_CHALLENGE_VERTICAL_LINE_HEIGHT = 8,
	UI_CRYSTAL_VERTICAL_CLOCK_BOTTOM = UI_CHALLENGE_VERTICAL_TOP + 2 * UI_CHALLENGE_VERTICAL_LINE_HEIGHT,
	UI_RELIC_VERTICAL_CLOCK_BOTTOM = UI_CHALLENGE_VERTICAL_TOP + 8 * UI_CHALLENGE_VERTICAL_LINE_HEIGHT,
	UI_CHALLENGE_VERTICAL_COUNTER_Y = UI_CHALLENGE_VERTICAL_TOP + UI_CHALLENGE_VERTICAL_LINE_HEIGHT,
	UI_CHALLENGE_VERTICAL_FRUIT_OFFSET = 20,
	UI_CHALLENGE_VERTICAL_FRUIT_BOTTOM = UI_CHALLENGE_VERTICAL_FRUIT_OFFSET + 40,
};

static inline SVec2 UI_HudLayout_ClockOrigin(bool compact)
{
	return compact ? (SVec2){UI_CHALLENGE_VERTICAL_MARGIN, UI_CHALLENGE_VERTICAL_TOP}
	               : (SVec2){UI_RACE_CLOCK_HUD_X, UI_RACE_CLOCK_HUD_Y};
}

static inline bool UI_HudLayout_IsVerticalToken(const struct GameTracker *game)
{
	return (game->gameMode2 & TOKEN_RACE) && SplitScreen_IsVertical2P(game);
}

static inline bool UI_HudLayout_IsVerticalChallenge(const struct GameTracker *game)
{
	return (game->gameMode1 & (RELIC_RACE | CRYSTAL_CHALLENGE)) && SplitScreen_IsVertical2P(game);
}

// One UI_HUD_SLOT_COUNT row per player. Read the current layout again after mode or aspect changes.
const struct UiElement2D *UI_HudLayout_Get(const struct GameTracker *game);
const struct UiElement2D *UI_HudLayout_GetShared(void);
struct UiElement2D UI_HudLayout_CtrLetter(const struct GameTracker *game, int modelID);
struct UiElement2D UI_HudLayout_VerticalCounter(int slot, int prefixX);
