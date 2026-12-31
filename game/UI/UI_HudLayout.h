#pragma once

#include <game/SplitScreen.h>

enum
{
	UI_CTR_LETTER_STEP = 29,
	UI_CTR_T_RISE = 1,
	UI_CTR_VERTICAL_Y = 50,
	UI_CTR_VERTICAL_BOTTOM = UI_CTR_VERTICAL_Y + 14,
	UI_RELIC_VERTICAL_MARGIN = 10,
	UI_RELIC_VERTICAL_TOP = UI_RELIC_VERTICAL_MARGIN,
	UI_RELIC_VERTICAL_LINE_HEIGHT = 8,
	UI_RELIC_VERTICAL_CLOCK_BOTTOM = UI_RELIC_VERTICAL_TOP + 8 * UI_RELIC_VERTICAL_LINE_HEIGHT,
	UI_RELIC_VERTICAL_BOX_Y = UI_RELIC_VERTICAL_TOP + UI_RELIC_VERTICAL_LINE_HEIGHT,
	UI_RELIC_VERTICAL_FRUIT_OFFSET = 20,
	UI_RELIC_VERTICAL_FRUIT_BOTTOM = UI_RELIC_VERTICAL_FRUIT_OFFSET + 40,
};

static inline bool UI_HudLayout_IsVerticalToken(const struct GameTracker *game)
{
	return (game->gameMode2 & TOKEN_RACE) && SplitScreen_IsVertical2P(game);
}

static inline bool UI_HudLayout_IsVerticalRelic(const struct GameTracker *game)
{
	return (game->gameMode1 & RELIC_RACE) && SplitScreen_IsVertical2P(game);
}

// One UI_HUD_SLOT_COUNT row per player. Read the current layout again after mode or aspect changes.
const struct UiElement2D *UI_HudLayout_Get(const struct GameTracker *game);
const struct UiElement2D *UI_HudLayout_GetShared(void);
struct UiElement2D UI_HudLayout_CtrLetter(const struct GameTracker *game, int modelID);
struct UiElement2D UI_HudLayout_VerticalTimebox(int prefixX);
