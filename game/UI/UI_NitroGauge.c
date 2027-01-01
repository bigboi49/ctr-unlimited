#include <common.h>
#include <game/Vehicle/VehDrift.h>
#include <widescreen.h>
#include <platform/native_pgxp.h>

// Screen-space HUD only. Read the same 32 ms tuning units as the vehicle
// code without advancing a timer or generating input on a render frame.
enum
{
	NITRO_SCALE = 1024,
	NITRO_FACETS = 16,
	NITRO_STEP = NITRO_SCALE / NITRO_FACETS,
	NITRO_CAP = 37,
	NITRO_RIM = 133,
	NITRO_SHINE = 242,
	NITRO_RESERVES_MAX = 8400, // same scale as the 49-unit classic meter
	NITRO_BAR_WIDTH = 52,
	NITRO_BAR_WIDTH_SMALL = 44,
	NITRO_FLASH_MS = 160,
	NITRO_BURST_MS = 288,
	NITRO_TRIPLE_MS = 352,
	NITRO_LAUNCH_MS = 480,
};

struct NitroGauge
{
	int fill;
	int marker;
	bool ready;
	Color color;
};

static int UI_NitroRatio(int value, int total)
{
	if (value <= 0 || total <= 0)
	{
		return 0;
	}
	return value >= total ? NITRO_SCALE : value * NITRO_SCALE / total;
}

static Color UI_NitroBlend(Color from, Color to, int amount)
{
	return MakeColor(from.r + (to.r - from.r) * amount / NITRO_SCALE,
	                 from.g + (to.g - from.g) * amount / NITRO_SCALE,
	                 from.b + (to.b - from.b) * amount / NITRO_SCALE);
}

static struct NitroGauge UI_NitroTiming(const struct Driver *driver)
{
	const int maximum = driver->const_turboMaxRoom * ELAPSED_MS;
	const int window = driver->const_turboLowRoomWarning * ELAPSED_MS;
	const int left = driver->turbo_MeterRoomLeft;
	const bool rev = driver->kartState == KS_ENGINE_REVVING;
	struct NitroGauge gauge = {0};
	// The strict remaining-time check first succeeds one tick below
	// the warning value. RevEngine maps its own threshold to the warning.
	const int firstReady = rev ? window : window - ELAPSED_MS;
	gauge.marker = UI_NitroRatio(maximum - firstReady, maximum);
	gauge.fill = left > 0 ? UI_NitroRatio(maximum - left, maximum) : 0;
	gauge.ready = left > 0 && left < window;
	if (rev)
	{
		gauge.ready = driver->KartStates.RevEngine.fireLevel > driver->const_AccelSpeed_ClassStat &&
		              !(driver->KartStates.RevEngine.lockoutFlags & REV_ENGINE_LOCKOUT_ALL);
	}
	if (gauge.ready)
	{
		// A partial simulation step may cross the strict threshold
		// before the next whole tuning tick. Never light up short of the cut.
		if (!rev && gauge.fill < gauge.marker)
		{
			gauge.fill = gauge.marker;
		}
		// Hold light orange for the very first eligible tick. Reach
		// scarlet on the last playable tick, before the meter clears.
		const bool crossed = !rev && window - left <= GAME_TRACKER->elapsedTimeMS;
		const int hot = crossed ? 0 : UI_NitroRatio(window - left - ELAPSED_MS, window - 2 * ELAPSED_MS);
		gauge.color = UI_NitroBlend(MakeColor(255, 173, 70), MakeColor(245, 26, 26), hot);
	}
	else if (rev && (driver->KartStates.RevEngine.lockoutFlags & REV_ENGINE_LOCKOUT_ALL))
	{
		gauge.color = MakeColor(145, 53, 40);
	}
	else
	{
		const int warm = UI_NitroRatio(gauge.fill * 2 - gauge.marker, gauge.marker);
		gauge.color = UI_NitroBlend(MakeColor(30, 222, 76), MakeColor(225, 224, 52), warm);
	}
	return gauge;
}

// A kart may exit the slide on the same tick as an award. Remember only
// the visual cue at the time it was earned, before the meter resets. No
// references to the driver pool survive a race. Spectator views use the
// watched kart's slot, even when two racers boost on the same frame.
struct NitroBurst
{
	u32 startMS;
	u32 reserveUntilMS;
	int fill;
	int durationMS;
	int chain;
	bool launch;
};

static struct NitroBurst s_nitroBursts[len(((struct GameTracker *)0)->drivers)];

void UI_NitroGauge_Reset(void)
{
	for (int i = 0; i < (int)len(s_nitroBursts); i++)
	{
		s_nitroBursts[i] = (struct NitroBurst){0};
	}
}

static struct NitroBurst *UI_NitroFeedbackFor(const struct Driver *driver)
{
	const int id = driver->driverID;
	if (!g_config.nitroKartGauge || id >= (int)len(s_nitroBursts) || GAME_TRACKER->drivers[id] != driver ||
	    (driver->actionsFlagSet & ACTION_RACE_FINISHED))
	{
		return NULL;
	}
	return &s_nitroBursts[id];
}

// A pad, item or landing can add fire during a slide. Flash the lower bar
// independently without restarting a number or claiming a timed success.
void UI_NitroGauge_PulseReserves(const struct Driver *driver)
{
	struct NitroBurst *burst = UI_NitroFeedbackFor(driver);
	if (burst)
	{
		burst->reserveUntilMS = (u32)GAME_TRACKER->msInThisLEV + NITRO_FLASH_MS;
	}
}

void UI_NitroGauge_Boost(const struct Driver *driver)
{
	struct NitroBurst *burst = UI_NitroFeedbackFor(driver);
	if (!burst)
	{
		return;
	}
	const int chain = driver->kartState == KS_DRIFTING ? driver->KartStates.Drifting.numBoostsSuccess : 0;
	const bool launch = driver->kartState == KS_ENGINE_REVVING && !driver->KartStates.RevEngine.boolMaskGrab;
	const u32 now = (u32)GAME_TRACKER->msInThisLEV;
	*burst = (struct NitroBurst){
	    .startMS = now,
	    .reserveUntilMS = now + NITRO_FLASH_MS,
	    .fill = UI_NitroTiming(driver).fill,
	    .durationMS = launch ? NITRO_LAUNCH_MS : chain == VEH_DRIFT_MAX_BOOSTS ? NITRO_TRIPLE_MS : NITRO_BURST_MS,
	    .chain = chain,
	    .launch = launch,
	};
}

struct NitroPoint
{
	float x, y;
};

struct NitroEdge
{
	struct NitroPoint inner, outer;
};

static void UI_NitroVertices(PolyF4 *quad, struct NitroPoint a, struct NitroPoint b, struct NitroPoint c, struct NitroPoint d)
{
	const struct NitroPoint points[] = {a, b, c, d};
	for (int i = 0; i < 4; i++)
	{
		const Point pixel = MakePoint((int)(points[i].x + .5f), (int)(points[i].y + .5f));
		quad->v[i].pos = pixel;
		if (NATIVE_PGXP_ACTIVE())
		{
			const NativePgxpVertex projected = {.x = points[i].x, .y = points[i].y,
			                                    .value = (u16)pixel.x | ((u32)(u16)pixel.y << 16)};
			NativePgxp_StoreProjected(&quad->v[i].pos, &projected);
		}
	}
}

static void UI_NitroQuad(struct NitroPoint a, struct NitroPoint b, struct NitroPoint c, struct NitroPoint d, Color color)
{
	PolyF4 *quad;
	GetPrimMem(quad);
	if (!quad)
	{
		return;
	}
	const PrimCode code = {.kind.poly = {.quad = 1, .renderCode = RenderCode_Polygon}};
	quad->colorCode = MakeColorCode(color.r, color.g, color.b, code);
	UI_NitroVertices(quad, a, b, c, d);
	AddPrimitive(quad, sdata->gGT->pushBuffer_UI.ptrOT);
}

// Set the same half-black blend as the speedometer explicitly. Otherwise the
// preceding icon or track primitive can leave additive blending selected.
struct NitroBackdrop
{
	TPage page;
	PolyF4 quad;
};

static void UI_NitroShade(struct NitroEdge top, struct NitroEdge bottom)
{
	struct NitroBackdrop *shade;
	GetPrimMem(shade);
	if (!shade)
	{
		return;
	}
	shade->page.texpage = (Texpage){.bits = {.code = 0xE1, .semiTransparency = 0, .drawDisplayArea = 1,
	                                         .dither = 1, .y_VRAM_EXP = 1}};
	shade->quad.tag.self = 0;
	const PrimCode code = {.kind.poly = {.quad = 1, .renderCode = RenderCode_Polygon, .semiTransparency = 1}};
	shade->quad.colorCode = MakeColorCode(0, 0, 0, code);
	UI_NitroVertices(&shade->quad, top.inner, top.outer, bottom.inner, bottom.outer);
	AddPrimitive(shade, sdata->gGT->pushBuffer_UI.ptrOT);
}

static struct NitroPoint UI_NitroBetween(struct NitroPoint a, struct NitroPoint b, int part)
{
	const float t = part / (float)NITRO_SCALE;
	return (struct NitroPoint){a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}

static struct NitroEdge UI_NitroEdge(const RECT *view, int position)
{
	// Paired Bezier curves taper at the foot and curl back towards the kart.
	// Keep both edges in sub-pixels until they reach the GPU. Evaluating the
	// fill and the timing tick at the same parameter aligns every engine type.
	const float t = position / (float)NITRO_SCALE;
	const float s = 1.f - t;
	const float a = s * s * s, b = 3.f * s * s * t, c = 3.f * s * t * t, d = t * t * t;
	const bool split = view->h < SCREEN_HEIGHT;
	const float scale = view->h / (float)SCREEN_HEIGHT;
	// Keep the shorter meter legible at half height without moving its centre.
	const float size = scale * (split ? 1.16f : 1.f);
	const float wide = Widescreen_GetFactor() * .001f;
	const float margin = view->h >= SCREEN_HEIGHT ? 12.f : (view->w > SCREEN_WIDTH / 2 ? 24.f : 8.f);
	const float x = view->x + view->w * .5f + wide * (margin + 50.f * scale);
	const float y = view->y + 151.f * scale;
	return (struct NitroEdge){
	    {x + wide * size * (14 * b + 24 * c + 12 * d), y + size * (15 * a + 9 * b - 3 * c - 13 * d)},
	    {x + wide * size * (6 * a + 33 * b + 42 * c + 30 * d), y + size * (18 * a + 9 * b - 5 * c - 17 * d)},
	};
}

static void UI_NitroBand(struct NitroEdge top, struct NitroEdge bottom, int start, int end, Color shade)
{
	UI_NitroQuad(UI_NitroBetween(top.inner, top.outer, start), UI_NitroBetween(top.inner, top.outer, end),
	             UI_NitroBetween(bottom.inner, bottom.outer, start), UI_NitroBetween(bottom.inner, bottom.outer, end), shade);
}

// The fixed black divider is the timing window. The bright outside line
// tracks the leading edge of the fill, even as the engine revs back down.
static void UI_NitroLine(const RECT *view, struct NitroEdge edge, struct NitroGauge gauge, Color ink)
{
	const bool split = view->h < SCREEN_HEIGHT;
	const float wide = Widescreen_GetFactor() * .001f;
	const float x = edge.outer.x;
	const float y = edge.outer.y;
	// Extend briefly when the charge first becomes usable. Keep the line
	// attached to the edge and the timing divider stationary.
	const int snap = gauge.ready ? NITRO_SCALE - UI_NitroRatio(gauge.fill - gauge.marker, NITRO_SCALE / 6) : 0;
	const float length = wide * (split ? 5.5f : 8.f) * (1.f + .34f * snap / NITRO_SCALE);
	const Color color = UI_NitroBlend(gauge.color, MakeColor(255, 255, 221), 440 + snap / 3);
	// Continue the fill edge in viewport coordinates, including the snap and outline.
	const float slope = (edge.outer.y - edge.inner.y) / (edge.outer.x - edge.inner.x);
	for (int layer = 0; layer < 2; layer++)
	{
		const float border = layer ? (split ? .8f : 1.f) : 0.f;
		const float h = (split ? .55f : .68f) + .60f * border;
		const float inset = wide * border;
		const float startY = y - inset * slope;
		const float endY = y + (length + inset) * slope;
		UI_NitroQuad((struct NitroPoint){x - inset, startY - h}, (struct NitroPoint){x + length + inset, endY - h},
		             (struct NitroPoint){x - inset, startY + h}, (struct NitroPoint){x + length + inset, endY + h},
		             layer ? ink : color);
	}
}

static int UI_NitroPosition(int ratio)
{
	return NITRO_CAP + ratio * (NITRO_SCALE - 2 * NITRO_CAP) / NITRO_SCALE;
}

// The burst travels away from the impact point while the next charge
// starts immediately. The final burst takes the place of the spent arc.
static void UI_NitroImpact(const RECT *view, const struct NitroBurst *burst, int age)
{
	const bool split = view->h < SCREEN_HEIGHT;
	const bool triple = burst->chain == VEH_DRIFT_MAX_BOOSTS;
	const bool launch = burst->launch;
	// Leave room for the position number in the right-hand quarter views.
	const bool compactLaunch = launch && view->w <= SCREEN_WIDTH / 2;
	const float t = age / (float)burst->durationMS;
	const float ease = t * (2.f - t);
	const float wide = Widescreen_GetFactor() * .001f;
	const float size = compactLaunch ? .61f : (split ? .67f : 1.f) * (triple ? 1.24f : 1.f);
	const float aspect = wide * (16.f / 9.f) * (launch ? 2.05f : 1.f);
	const struct NitroPoint hit = UI_NitroEdge(view, UI_NitroPosition(burst->fill)).outer;
	const float offset = launch ? 4.f + 11.f * ease : (triple ? -5.f : 16.f) + 7.f * ease;
	const float x = hit.x + wide * size * offset;
	const float y = hit.y - size * (2.f + (launch ? 14.f : 10.f) * ease) - (compactLaunch ? 4.f : 0.f);
	const Color gold = MakeColor(255, 210, 56);
	const Color flame = triple || launch ? MakeColor(252, 60, 25) : MakeColor(250, 115, 17);
	const Color light = MakeColor(255, 255, 220);

	// Keep the launch and mask set-down text-free. Only a slide earns a number.
	if (burst->chain > 0)
	{
		const float pop = t < .14f ? .82f + t * 3.5f : t < .42f ? 1.31f - (t - .14f) * 1.1f : 1.f;
		const float tail = t > .70f ? 1.f - .8f * (t - .70f) / .30f : 1.f;
		const float scale = size * pop * tail;
		char digit[2] = {(char)('0' + burst->chain), 0};
		DecalFont_DrawLineScaledOT(digit, (s16)(x + .5f), (s16)(y - 6.f * scale + .5f), FONT_BIG,
		                           JUSTIFY_CENTER | (age < 56 ? WHITE : ORANGE), (s32)(FP(1.0) * scale),
		                           GAME_TRACKER->pushBuffer_UI.ptrOT);
	}

	// A small fan of tapered sparks. Use HUD quads throughout so these
	// never consume the particle pool used by exhaust or track hazards.
	static const struct NitroPoint rays[] = {
	    {.94f, -.34f}, {-.94f, .34f}, {.34f, .94f}, {-.34f, -.94f},
	    {.42f, -.91f}, {-.42f, .91f}, {.91f, .42f}, {-.91f, -.42f},
	};
	const float travel = launch || burst->chain ? t * 1.30f : t;
	if (travel >= 1.f)
	{
		return;
	}
	const float falloff = 1.f - travel;
	const float inner = launch ? 4.f + 19.f * travel * (2.f - travel) : burst->chain ? 2.f + 14.f * travel : 0.f;
	const float reach = falloff * (launch ? 1.35f : 1.f);
	const float thickness = falloff * (launch ? 1.3f : 1.f);
	for (int i = 0; i < (int)len(rays); i++)
	{
		const float dx = rays[i].x, dy = rays[i].y;
		const float length = (i < 4 ? 13.f : 9.f) * reach;
		const float width = (i < 4 ? 2.5f : 1.8f) * thickness;
		for (int layer = 0; layer < 2; layer++)
		{
			const float tip = inner + length * (layer ? 1.f : .74f);
			const float w = width * (layer ? 1.f : .64f);
			const float sx = x + size * aspect * dx * inner;
			const float sy = y + size * dy * inner;
			const float tx = x + size * aspect * dx * tip;
			const float ty = y + size * dy * tip;
			const float ox = size * aspect * dy * w;
			const float oy = -size * dx * w;
			UI_NitroQuad((struct NitroPoint){sx - ox, sy - oy}, (struct NitroPoint){sx + ox, sy + oy},
			             (struct NitroPoint){tx - ox * .04f, ty - oy * .04f}, (struct NitroPoint){tx + ox * .04f, ty + oy * .04f},
			             layer ? flame : (age < 92 ? light : gold));
		}
	}
}

static void UI_NitroCurve(const RECT *view, struct NitroGauge gauge, int flash)
{
	const Color ink = MakeColor(18, 12, 22);
	const int cut = view->h < SCREEN_HEIGHT ? 24 : 15;
	const int divider = UI_NitroPosition(gauge.marker);
	const int filled = UI_NitroPosition(gauge.fill);
	const Color rim = UI_NitroBlend(ink, MakeColor(255, 198, 46), flash);
	const struct NitroEdge fillEdge = UI_NitroEdge(view, filled);

	// The ordering table draws the first submission on top.
	UI_NitroLine(view, fillEdge, gauge, ink);
	if (gauge.marker > 0 && gauge.marker < NITRO_SCALE)
	{
		UI_NitroBand(UI_NitroEdge(view, divider + cut), UI_NitroEdge(view, divider - cut), 0, NITRO_SCALE, ink);
	}

	const Color light = UI_NitroBlend(gauge.color, MakeColor(255, 255, 222), 370);
	struct NitroEdge unfilled[NITRO_FACETS];
	int count = 0;
	struct NitroEdge bottom = UI_NitroEdge(view, NITRO_CAP);
	UI_NitroBand(bottom, UI_NitroEdge(view, 0), 0, NITRO_SCALE, rim);
	int start = NITRO_CAP;
	for (int i = 1; i <= NITRO_FACETS; i++)
	{
		const int end = i == NITRO_FACETS ? NITRO_SCALE - NITRO_CAP : i * NITRO_STEP;
		const struct NitroEdge top = UI_NitroEdge(view, end);
		const struct NitroEdge tip = filled <= start ? bottom : filled >= end ? top : fillEdge;
		if (filled > start)
		{
			UI_NitroBand(tip, bottom, NITRO_RIM, NITRO_SHINE, light);
			UI_NitroBand(tip, bottom, NITRO_RIM, NITRO_SCALE - NITRO_RIM, gauge.color);
			UI_NitroBand(tip, bottom, 0, NITRO_SCALE, rim);
		}
		if (filled < end)
		{
			unfilled[count++] = top;
			UI_NitroBand(top, tip, 0, NITRO_RIM, rim);
			UI_NitroBand(top, tip, NITRO_SCALE - NITRO_RIM, NITRO_SCALE, rim);
		}
		bottom = top;
		start = end;
	}
	UI_NitroBand(UI_NitroEdge(view, NITRO_SCALE), bottom, 0, NITRO_SCALE, rim);

	// Submit the translucent facets together behind the rim, sharing edges
	// exactly so no part of the road gets shaded twice.
	bottom = fillEdge;
	for (int i = 0; i < count; i++)
	{
		UI_NitroShade(unfilled[i], bottom);
		bottom = unfilled[i];
	}
}

static void UI_NitroRect(int left, int top, int right, int bottom, Color color)
{
	if (right > left && bottom > top)
	{
		UI_NitroQuad((struct NitroPoint){left, top}, (struct NitroPoint){right, top},
		             (struct NitroPoint){left, bottom}, (struct NitroPoint){right, bottom}, color);
	}
}

// The team meters share the reserve bar's highlight, transparent trough
// and outline. All dimensions use the existing logical HUD coordinates.
static void UI_NitroRail(int left, int top, int width, int height, int fill, Color color, Color rim, int flash, int lip)
{
	const int right = left + width, y = top + height;
	const int end = left + (fill * width + NITRO_SCALE - 1) / NITRO_SCALE;
	UI_NitroRect(left, top, end, top + 1, UI_NitroBlend(color, MakeColor(255, 251, 208), 350));
	UI_NitroRect(left, top, end, y, UI_NitroBlend(color, MakeColor(255, 255, 219), flash));
	if (end < right)
	{
		UI_NitroShade((struct NitroEdge){{end, top}, {right, top}}, (struct NitroEdge){{end, y}, {right, y}});
	}
	UI_NitroRect(left - lip, top - 1, right + lip, top, rim);
	UI_NitroRect(left - lip, top, left, y, rim);
	UI_NitroRect(right, top, right + lip, y, rim);
	UI_NitroRect(left - lip, y, right + lip, y + 1, rim);
}

static void UI_NitroReserves(const RECT *view, int y, int reserves, int flash)
{
	const int fill = UI_NitroRatio(reserves, NITRO_RESERVES_MAX);
	const Color color = reserves < 1600 ? MakeColor(244, 42, 32) : reserves < 3840 ? MakeColor(255, 209, 32)
	                    : reserves < NITRO_RESERVES_MAX ? MakeColor(37, 221, 66) : MakeColor(49, 142, 255);
	const int width = Widescreen_ScaleWidth(view->w > SCREEN_WIDTH / 2 ? NITRO_BAR_WIDTH : NITRO_BAR_WIDTH_SMALL);
	const int height = view->h < SCREEN_HEIGHT ? 3 : 4;
	const int left = view->x + (view->w - width) / 2;
	// The central rank strip begins at the top players' meter anchor.
	if (view->y == 0 && view->h < SCREEN_HEIGHT)
	{
		y -= 2;
	}
	const Color rim = UI_NitroBlend(MakeColor(18, 12, 22), MakeColor(255, 175, 27), flash);
	UI_NitroRail(left, y-height, width, height, fill, color, rim, flash, 2);
}

static void UI_DrawNitroGauge(const struct Driver *driver, const RECT *view, int y)
{
	int flash = 0;
	int reservePulse = 0;
	const struct NitroBurst *burst = UI_NitroFeedbackFor(driver);
	if (burst)
	{
		const u32 now = (u32)GAME_TRACKER->msInThisLEV;
		const u32 left = burst->reserveUntilMS - now;
		if (left <= NITRO_FLASH_MS)
		{
			reservePulse = (int)left * (NITRO_SCALE * 2 / 3) / NITRO_FLASH_MS;
		}
		const u32 age = now - burst->startMS;
		if (age < (u32)burst->durationMS)
		{
			UI_NitroImpact(view, burst, (int)age);
			const int decay = UI_NitroRatio(NITRO_FLASH_MS - (int)age, NITRO_FLASH_MS);
			flash = decay * decay / NITRO_SCALE;
		}
	}
	if (driver->kartState == KS_ENGINE_REVVING ||
	    (driver->kartState == KS_DRIFTING && VehDrift_HasAttempts(driver)))
	{
		UI_NitroCurve(view, UI_NitroTiming(driver), flash);
	}
	if (g_config.showReservesMeter)
	{
		UI_NitroReserves(view, y, driver->reserves, flash > reservePulse ? flash : reservePulse);
	}
}
