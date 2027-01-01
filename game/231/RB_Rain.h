#ifndef RB_RAIN_H
#define RB_RAIN_H
#include <common.h>

enum
{
	RAIN_CLOUD_DROPS = 30,
	RAIN_CLOUD_FADE_STEP = 2,
	RAIN_CLOUD_PASSES = 2
};

// The visual fade can outlast the rain, especially on scaled karts.
// The cloud's gameplay timer is independent of the optional rain emitter.
static inline void RB_RainCloud_FadeDrops(struct RainLocal *emitter)
{
	if (emitter)
	{
		emitter->frameCount = emitter->frameCount > RAIN_CLOUD_FADE_STEP ? emitter->frameCount - RAIN_CLOUD_FADE_STEP : 0;
	}
}

// Both layers use one line per visible drop and one draw-mode packet.
// Reserve the worst case before writing either layer to the shared arena.
static inline bool RB_RainCloud_Fits(const void *cursor, const void *guardEnd, int drops)
{
	if (drops <= 0 || drops > RAIN_CLOUD_DROPS || (uintptr_t)cursor >= (uintptr_t)guardEnd)
	{
		return false;
	}
	const size_t bytes = RAIN_CLOUD_PASSES * (drops * sizeof(LINE_G2) + sizeof(struct CtrGpuDrawModePacket));
	return bytes <= (uintptr_t)guardEnd - (uintptr_t)cursor;
}
#endif
