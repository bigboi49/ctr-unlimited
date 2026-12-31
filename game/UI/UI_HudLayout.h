#pragma once

struct GameTracker;
struct UiElement2D;

// One UI_HUD_SLOT_COUNT row per player. Read the current layout again after mode or aspect changes.
const struct UiElement2D *UI_HudLayout_Get(const struct GameTracker *game);
const struct UiElement2D *UI_HudLayout_GetShared(void);
