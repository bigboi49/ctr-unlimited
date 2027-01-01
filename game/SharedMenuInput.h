#pragma once

#include <common.h>
#include <game/twin-turbo/TwinTurbo.h>

// The front end is shared before the player count has been chosen.
// During a race only the local seats in that race may operate pause.
static inline int SharedMenu_Count(void)
{
	int count = GAMEPADS->numGamepadsConnected;
	if (GAME_TRACKER && (GAME_TRACKER->gameMode1 & PAUSE_ALL) && !(GAME_TRACKER->gameMode1 & MAIN_MENU))
	{
		const int seats = g_twin.racing ? Twin_LocalPads(0) : GAME_TRACKER->numPlyrCurrGame;
		if (seats < count) { count = seats; }
	}
	if (count < 1) return 1;
	return count > 4 ? 4 : count;
}

// Prefer a fresh press over a held direction on another pad. Never
// combine a player's navigation with another player's confirmation.
static inline int SharedMenu_Seat(void)
{
	const int count = SharedMenu_Count();
	int held = -1;
	for (int i = 0; i < count; i++)
	{
		const struct GamepadBuffer *pad = &GAMEPADS->gamepad[i];
		if (pad->buttonsTapped) return i;
		if (held < 0 && pad->buttonsHeldCurrFrame) held = i;
	}
	return held < 0 ? 0 : held;
}

static inline struct GamepadBuffer *SharedMenu_Pad(void)
{
	return &GAMEPADS->gamepad[SharedMenu_Seat()];
}

// Rect menus consume a buffered edge. A submenu may have cleared it
// already, so do not fall back to the raw pad on this path.
static inline int SharedMenu_BufferedSeat(void)
{
	const int count = SharedMenu_Count();
	for (int i = 0; i < count; i++)
	{
		if (sdata->buttonTapPerPlayer[i]) return i;
	}
	return 0;
}

static inline u32 SharedMenu_Tapped(void)
{
	return sdata->buttonTapPerPlayer[SharedMenu_BufferedSeat()];
}
