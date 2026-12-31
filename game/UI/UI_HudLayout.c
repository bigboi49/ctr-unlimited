#include "UI_HudLayout.h"
#include <widescreen.h>
#include <string.h>

// Garage traverses four PLAYER threads even with a single viewport.
// Preserve the contiguous retail bank and its original row order.
enum
{
	HUD_SOLO = 0,
	HUD_HORIZONTAL = HUD_SOLO + UI_HUD_SLOT_COUNT,
	HUD_GRID = HUD_HORIZONTAL + 2 * UI_HUD_SLOT_COUNT,
};

static const struct UiElement2D hudRetail[HUD_GRID + 4 * UI_HUD_SLOT_COUNT] = {
	// 1P
	{232, 5, 0, 4096},    {484, 8, 0, 0},       {50, 191, 256, 5120}, {316, 24, 512, 4096}, {336, 16, 0, 0},
	{70, 171, 0, 0},      {491, 206, 0, 0},     {475, 164, 0, 0},     {490, 206, 0, 0},     {414, 145, 0, 4096},
	{20, 57, 0, 4096},    {209, -5, 0, 4096},   {286, 9, 0, 2457},    {454, 8, 0, 0},       {50, 24, 256, 1536},
	{256, 24, 512, 3072}, {406, 24, 512, 6144}, {389, 30, 512, 2048}, {145, 30, 512, 2048}, {200, 30, 256, 768},

	// 2P, player 1
	{20, 8, 0, 4096},    {501, 71, 0, 0},      {40, 83, 256, 4096},  {430, 18, 512, 4096}, {454, 10, 0, 0},
	{60, 80, 0, 0},      {490, 67, 0, 0},      {461, 72, 0, 0},      {498, 102, 0, 0},     {414, 22, 0, 2730},
	{20, 112, 0, 4096},  {-3, -2, 0, 4096},    {397, 4, 0, 2457},    {425, 83, 0, 0},      {430, 18, 256, 2048},
	{40, 83, 256, 4096}, {430, 18, 512, 4096}, {430, 18, 512, 4096}, {430, 18, 512, 4096}, {430, 18, 512, 4096},

	// Player 2
	{20, 112, 0, 4096},   {501, 181, 0, 0},      {40, 194, 257, 4112},  {430, 122, 512, 4096}, {454, 114, 0, 0},
	{60, 191, 0, 0},      {490, 177, 0, 0},      {461, 182, 0, 0},      {498, 212, 0, 0},      {414, 132, 0, 2730},
	{461, 182, 0, 0},     {-3, -8, 0, 4096},     {402, -2, 0, 2457},    {425, 193, 0, 0},      {430, 122, 256, 2048},
	{40, 194, 257, 4112}, {430, 122, 512, 4096}, {430, 122, 512, 4096}, {430, 122, 512, 4096}, {430, 122, 512, 4096},

	// 4P, player 1
	{10, 5, 0, 3072},    {207, 83, 0, 4096},   {10, 80, 256, 3584},  {225, 14, 512, 3072}, {213, 11, 0, 0},      {38, 77, 0, 0},
	{10, 72, 0, 0},      {10, 77, 0, 0},       {244, 102, 0, 0},

	{10, 77, 0, 0},      {20, 112, 0, 4096},   {-8, -1, 0, 3072},    {203, 3, 0, 1843},    {185, 87, 0, 4096},   {225, 14, 256, 1536},
	{10, 80, 256, 3584}, {225, 14, 512, 3072}, {225, 14, 512, 3072}, {225, 14, 512, 3072}, {225, 14, 512, 3072},

	// Player 2
	{470, 5, 0, 3072},    {267, 83, 0, 4096},   {434, 80, 256, 3584}, {279, 14, 512, 3072}, {267, 11, 0, 0},      {462, 77, 0, 0},
	{490, 72, 0, 0},      {461, 77, 0, 0},      {315, 102, 0, 0},

	{461, 77, 0, 0},      {461, 77, 0, 0},      {194, -1, 0, 3072},   {-1, 3, 0, 1843},     {267, 87, 0, 4096},   {279, 14, 256, 1536},
	{434, 80, 256, 3584}, {279, 14, 512, 3072}, {279, 14, 512, 3072}, {279, 14, 512, 3072}, {279, 14, 512, 3072},

	// Player 3
	{10, 112, 0, 3072},   {207, 193, 0, 4096},   {10, 192, 256, 3584},  {225, 120, 512, 3072}, {213, 117, 0, 0},      {38, 189, 0, 0},
	{10, 181, 0, 0},      {10, 186, 0, 0},       {244, 212, 0, 0},

	{10, 186, 0, 0},      {10, 186, 0, 0},       {-8, -4, 0, 3072},     {203, -1, 0, 1843},    {185, 197, 0, 4096},   {225, 120, 256, 1536},
	{10, 192, 256, 3584}, {225, 120, 512, 3072}, {225, 120, 512, 3072}, {225, 120, 512, 3072}, {225, 120, 512, 3072},

	// Player 4
	{470, 112, 0, 3072},   {267, 193, 0, 4096},   {434, 192, 256, 3584}, {279, 120, 512, 3072}, {267, 117, 0, 0},      {462, 189, 0, 0},
	{490, 181, 0, 0},      {461, 186, 0, 0},      {315, 212, 0, 0},

	{461, 186, 0, 0},      {461, 186, 0, 0},      {194, -4, 0, 3072},    {-1, -1, 0, 1843},     {267, 197, 0, 4096},   {279, 120, 256, 1536},
	{434, 192, 256, 3584}, {279, 120, 512, 3072}, {279, 120, 512, 3072}, {279, 120, 512, 3072}, {279, 120, 512, 3072},
};

const struct UiElement2D *UI_HudLayout_GetShared(void)
{
	return &hudRetail[HUD_SOLO];
}

struct UiElement2D UI_HudLayout_CtrLetter(const struct GameTracker *game, int modelID)
{
	struct UiElement2D slot = UI_HudLayout_GetShared()[UI_HUD_SLOT_TOKEN_OR_CTR];
	if (UI_HudLayout_IsVerticalToken(game))
	{
		// Anchor the R at the outer edge so the row clears the progress strip.
		enum { R_INSET = 24 };
		slot.x = SPLIT_WIDTH - R_INSET - 2 * UI_CTR_LETTER_STEP;
		slot.y = UI_CTR_VERTICAL_Y;
	}
	slot.x += (modelID - STATIC_C) * UI_CTR_LETTER_STEP;
	if (modelID == STATIC_T)
	{
		slot.y -= UI_CTR_T_RISE;
	}
	return slot;
}

struct UiElement2D UI_HudLayout_VerticalTimebox(int prefixX)
{
	enum { TEXT_GAP = 14 };
	struct UiElement2D box = UI_HudLayout_GetShared()[UI_HUD_SLOT_TIMEBOX];
	box.x = prefixX - Widescreen_ScaleWidth(TEXT_GAP);
	box.y = UI_RELIC_VERTICAL_BOX_Y;
	box.scale = box.scale * 2 / 3;
	return box;
}

static void UI_HudLayout_MoveItems(struct UiElement2D *hud, int weaponX, int weaponY, int fruitX, int fruitY)
{
	hud[UI_HUD_SLOT_WEAPON].x += weaponX;
	hud[UI_HUD_SLOT_WEAPON].y += weaponY;
	hud[UI_HUD_SLOT_BATTLE_WEAPON_BG].x += weaponX;
	hud[UI_HUD_SLOT_BATTLE_WEAPON_BG].y += weaponY;
	hud[UI_HUD_SLOT_FRUIT_MODEL].x += fruitX;
	hud[UI_HUD_SLOT_FRUIT_MODEL].y += fruitY;
	hud[UI_HUD_SLOT_WUMPA_COUNT].x += fruitX;
	hud[UI_HUD_SLOT_WUMPA_COUNT].y += fruitY;
	hud[UI_HUD_SLOT_RACING_WEAPON_BG].x += fruitX;
	hud[UI_HUD_SLOT_RACING_WEAPON_BG].y += fruitY;
}

static const struct UiElement2D *UI_HudLayout_Vertical(bool relic, bool crystal)
{
	enum { TURBO_RIGHT = 239, TURBO_BOTTOM = 206, LAP_OFFSET_X = 3, LAP_OFFSET_Y = 36 };
	static struct UiElement2D race[2 * UI_HUD_SLOT_COUNT] = {
	    [UI_HUD_SLOT_WEAPON] = {10, 10, 0, 4096},
	    [UI_HUD_SLOT_LAP_COUNT] = {TURBO_RIGHT + LAP_OFFSET_X, TURBO_BOTTOM - LAP_OFFSET_Y, 0, 0},
	    [UI_HUD_SLOT_BIG1] = {27, 195, 256, 2560},
	    [UI_HUD_SLOT_FRUIT_MODEL] = {181, 20, 512, 4096},
	    [UI_HUD_SLOT_WUMPA_COUNT] = {205, 12, 0, 0},
	    [UI_HUD_SLOT_RANK] = {40, 192, 0, 0},
	    [UI_HUD_SLOT_SLIDE_METER] = {TURBO_RIGHT, TURBO_BOTTOM, 0, 0},
	    [UI_HUD_SLOT_BATTLE_WEAPON_BG] = {-13, 0, 0, 4096},
	    [UI_HUD_SLOT_RACING_WEAPON_BG] = {148, 6, 0, 2457},
	    [UI_HUD_SLOT_BATTLE_SCORE] = {16, 186, 0, 0},
	};
	static struct UiElement2D relicHud[len(race)];
	static struct UiElement2D crystalHud[len(race)];
	static bool prepared;
	if (!prepared)
	{
		for (int i = 0; i < UI_HUD_SLOT_COUNT; i++)
		{
			race[UI_HUD_SLOT_COUNT + i] = race[i];
			// Shine quads use the player's viewport, while icons use the full screen.
			if (i != UI_HUD_SLOT_BATTLE_WEAPON_BG && i != UI_HUD_SLOT_RACING_WEAPON_BG)
			{
				race[UI_HUD_SLOT_COUNT + i].x += SPLIT_RIGHT_X;
			}
		}
		// Only the two outer corners share space with the relic clock and crate counter.
		enum { SHINE_GAP = 4 };
		memcpy(relicHud, race, sizeof(race));
		UI_HudLayout_MoveItems(relicHud, 0, UI_RELIC_VERTICAL_CLOCK_BOTTOM + SHINE_GAP, 0, 0);
		UI_HudLayout_MoveItems(&relicHud[UI_HUD_SLOT_COUNT], 0, 0, 0, UI_RELIC_VERTICAL_FRUIT_OFFSET);

		// Keep crystal challenge items below the shared counters.
		enum { ITEM_OFFSET_Y = 150, FRUIT_OFFSET_X = -106 };
		memcpy(crystalHud, race, sizeof(race));
		for (int i = 0; i < 2; i++)
		{
			UI_HudLayout_MoveItems(&crystalHud[i * UI_HUD_SLOT_COUNT], 0, ITEM_OFFSET_Y, FRUIT_OFFSET_X, ITEM_OFFSET_Y);
		}
		prepared = true;
	}
	return crystal ? crystalHud : relic ? relicHud : race;
}

static const struct UiElement2D *UI_HudLayout_Horizontal(bool relic, bool crystal)
{
	const struct UiElement2D *race = &hudRetail[HUD_HORIZONTAL];
	if (!relic && !crystal)
	{
		return race;
	}

	static struct UiElement2D relicHud[2 * UI_HUD_SLOT_COUNT];
	static struct UiElement2D crystalHud[2 * UI_HUD_SLOT_COUNT];
	static bool prepared;
	if (!prepared)
	{
		// Only the top player shares space with the challenge counters.
		enum { RELIC_ITEM_X = 320, CRYSTAL_ITEM_Y = 32, CRYSTAL_FRUIT_X = -120 };
		memcpy(relicHud, race, sizeof(relicHud));
		memcpy(crystalHud, race, sizeof(crystalHud));
		UI_HudLayout_MoveItems(relicHud, RELIC_ITEM_X, 0, 0, 0);
		UI_HudLayout_MoveItems(crystalHud, 0, CRYSTAL_ITEM_Y, CRYSTAL_FRUIT_X, 0);
		prepared = true;
	}
	return crystal ? crystalHud : relicHud;
}

static const struct UiElement2D *UI_HudLayout_SoloChallenge(bool crystal)
{
	// The horizontal clearances follow the current widescreen compression.
	enum { RELIC_ITEM_X = 40, CRYSTAL_FRUIT_X = -4 };
	const int shift = Widescreen_ScaleWidth(crystal ? CRYSTAL_FRUIT_X : RELIC_ITEM_X);
	static struct UiElement2D hud[UI_HUD_SLOT_COUNT];
	static int previousShift;
	if (shift != previousShift)
	{
		memcpy(hud, UI_HudLayout_GetShared(), sizeof(hud));
		UI_HudLayout_MoveItems(hud, crystal ? 0 : shift, 0, shift, 0);
		previousShift = shift;
	}
	return shift ? hud : UI_HudLayout_GetShared();
}

const struct UiElement2D *UI_HudLayout_Get(const struct GameTracker *game)
{
	const bool relic = (game->gameMode1 & RELIC_RACE) != 0;
	const bool crystal = (game->gameMode1 & CRYSTAL_CHALLENGE) != 0;
	if (game->numPlyrCurrGame >= 3)
	{
		return &hudRetail[HUD_GRID];
	}
	if (game->numPlyrCurrGame == 2)
	{
		return SplitScreen_IsVertical2P(game) ? UI_HudLayout_Vertical(relic, crystal) : UI_HudLayout_Horizontal(relic, crystal);
	}
	return relic || crystal ? UI_HudLayout_SoloChallenge(crystal) : UI_HudLayout_GetShared();
}
