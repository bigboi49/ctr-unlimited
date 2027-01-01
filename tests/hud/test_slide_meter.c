#include <shared/ctr_test.h>
#include <common.h>

struct sData sdata_static;
struct Data data;
NativeConfig g_config;
static struct GameTracker s_tracker;
static struct DB s_buffer;
static PolyF4 s_quads[96];
static int s_drawnDigit, s_digitSize;
static Point s_digitPosition;
static int s_quadCount;
static RECT s_outline;
static int s_boostCount, s_boostReserves, s_fireLevel;
static u32 s_boostType;

#include <game/widescreen.c>
#include <game/UI/UI_Meter.c>

static int s_subpixelVertices;
static struct NitroBackdrop s_shade;
static struct NitroPoint s_tick[2][4];
void NativePgxp_StoreProjected(const void *addr, const NativePgxpVertex *vertex)
{
	const Point *pixel = addr;
	CTR_TEST_CHECK(vertex->value == ((u16)pixel->x | ((u32)(u16)pixel->y << 16)), "sub-pixel HUD vertex matches the packet");
	if (vertex->x != pixel->x || vertex->y != pixel->y)
	{
		s_subpixelVertices++;
	}
	if (s_quadCount == 1 || s_quadCount == 2)
	{
		const int q = s_quadCount - 1;
		for (int v = 0; v < 4; v++)
		{
			if (addr == &s_quads[q].v[v].pos)
			{
				s_tick[q][v] = (struct NitroPoint){vertex->x, vertex->y};
			}
		}
	}
}

void DecalFont_DrawLineScaledOT(char *str, s16 x, s16 y, s16 font, s16 flags, s32 scale, u32 *ot)
{
	CTR_TEST_CHECK(font == FONT_BIG && (flags & JUSTIFY_CENTER) && ot == s_tracker.pushBuffer_UI.ptrOT,
	               "impact number uses the regular HUD font and ordering table");
	CTR_TEST_CHECK(str[1] == 0 && str[0] >= '1' && str[0] <= '3' && scale > 0, "one valid slide number");
	s_drawnDigit = str[0] - '0';
	s_digitSize = scale;
	s_digitPosition = MakePoint(x, y);
}

void RB_Player_ModifyWumpa(struct Driver *driver, int amount) { driver->numWumpas += amount; }

void GetPrimitiveMem(void **primitive, u32 size)
{
	*primitive = s_quadCount < (int)len(s_quads) ? &s_quads[s_quadCount++] : NULL;
	if (*primitive && size == sizeof(s_shade))
	{
		*primitive = &s_shade;
	}
}

void AddPrimitive(void *primitive, void *ot)
{
	(void)ot;
	if (primitive == &s_shade)
	{
		const Color color = s_shade.quad.colorCode;
		CTR_TEST_CHECK(s_shade.page.texpage.bits.code == 0xE1 && !s_shade.page.texpage.bits.semiTransparency &&
		               color.code.kind.poly.semiTransparency && !(color.r | color.g | color.b),
		               "the backing explicitly averages black with the road");
		s_quads[s_quadCount - 1] = s_shade.quad;
	}
}

void CTR_Box_DrawWireBox(RECT *rect, const Color *color, void *ot, struct PrimMem *memory)
{
	(void)color;
	(void)ot;
	(void)memory;
	s_outline = *rect;
}

void DebugFont_DrawNumbers(int index, int x, int y)
{
	(void)index;
	(void)x;
	(void)y;
}

void VehFire_Increment(struct Driver *driver, int reserves, u32 type, int fireLevel)
{
	(void)driver;
	s_boostCount++;
	s_boostReserves = reserves;
	s_boostType = type;
	s_fireLevel = fireLevel;
}

void Voiceline_RequestPlayOwned(u32 voiceID, u32 characterID, u32 characterID2, const struct Driver *speaker)
{
	(void)speaker;
	(void)voiceID;
	(void)characterID;
	(void)characterID2;
}

u32 NativeGpuLinks_FromHostPointerAt(const void *pointer, const char *file, int line, const char *function)
{
	(void)pointer;
	(void)file;
	(void)line;
	(void)function;
	return 1;
}

static void TestHiddenDriverRewards(void)
{
	CTR_TEST_SECTION("off-camera drivers retain real airtime and collected fruit rewards");
	struct Driver driver = {0};
	driver.driverID = 15;
	driver.PickupWumpaHUD.numCollected = 2;
	UI_UpdateHiddenDriver(&driver);
	CTR_TEST_CHECK(driver.numWumpas == 1 && driver.PickupWumpaHUD.numCollected == 1,
	               "a collected fruit reaches an AI slot beyond the human HUD array");
	for (int tick = 0; tick < 5; tick++) { UI_UpdateHiddenDriver(&driver); }
	CTR_TEST_CHECK(driver.numWumpas == 1, "queued fruit respects the ordinary collection delay");
	UI_UpdateHiddenDriver(&driver);
	CTR_TEST_CHECK(driver.numWumpas == 2 && driver.PickupWumpaHUD.numCollected == 0,
	               "queued fruit is awarded once when its delay expires");
	driver.actionsFlagSet = ACTION_AIRBORNE;
	driver.jump_LandingBoost = 1000;
	UI_UpdateHiddenDriver(&driver);
	CTR_TEST_CHECK(s_boostCount == 0 && driver.jumpMeter == 1000, "airborne time alone does not award a landing boost");
	driver.actionsFlagSetPrevFrame = ACTION_AIRBORNE;
	driver.actionsFlagSet = 0;
	UI_UpdateHiddenDriver(&driver);
	CTR_TEST_CHECK(s_boostCount == 1 && s_boostReserves == 960 && s_boostType == POWER_SLIDE_HANG_TIME && s_fireLevel == 0x80,
	               "landing earns the same reserves and fire level as a visible player");
	driver.actionsFlagSetPrevFrame = 0;
	UI_UpdateHiddenDriver(&driver);
	CTR_TEST_CHECK(s_boostCount == 1, "remaining on the ground does not repeat the landing reward");
}

static void TestNitroTiming(void)
{
	CTR_TEST_SECTION("Curved gauge reflects the vehicle boost window");
	struct Driver driver = {.kartState = KS_DRIFTING, .const_turboMaxRoom = 30, .const_turboLowRoomWarning = 15};
	for (int remaining = 30; remaining >= 0; remaining--)
	{
		driver.turbo_MeterRoomLeft = remaining * ELAPSED_MS;
		const struct NitroGauge gauge = UI_NitroTiming(&driver);
		CTR_TEST_CHECK(gauge.ready == (remaining < 15 && remaining > 0), "strict window and exhausted meter");
		CTR_TEST_CHECK((gauge.fill >= gauge.marker) == gauge.ready, "divider marks the first legal tap");
		if (remaining == 14)
		{
			CTR_TEST_CHECK(gauge.fill == gauge.marker && gauge.color.r == 255 && gauge.color.g == 173 && gauge.color.b == 70,
			               "first playable frame at the notch is light orange");
		}
		if (remaining == 1)
		{
			CTR_TEST_CHECK(gauge.color.r > 230 && gauge.color.g < 40, "last playable tick is red");
		}
		if (remaining == 25)
		{
			CTR_TEST_CHECK(gauge.color.g > 200 && gauge.color.r < 50, "early charge is green");
		}
	}
	for (int step = 1; step <= 2 * ELAPSED_MS; step++)
	{
		s_tracker.elapsedTimeMS = step;
		driver.turbo_MeterRoomLeft = 15 * ELAPSED_MS - step;
		const struct NitroGauge crossed = UI_NitroTiming(&driver);
		CTR_TEST_CHECK(crossed.ready && crossed.fill >= crossed.marker && crossed.color.g == 173,
		               "short or long ticks make the notch orange on crossing");
	}
	s_tracker.elapsedTimeMS = ELAPSED_MS;
	driver.const_turboMaxRoom = 40;
	driver.const_turboLowRoomWarning = 10;
	driver.turbo_MeterRoomLeft = 9 * ELAPSED_MS;
	const struct NitroGauge custom = UI_NitroTiming(&driver);
	CTR_TEST_CHECK(custom.ready && custom.marker == custom.fill && custom.marker > 3 * NITRO_SCALE / 4,
	               "a nonstandard vehicle window moves the marker");
	driver.kartState = KS_ENGINE_REVVING;
	driver.const_AccelSpeed_ClassStat = 100;
	driver.KartStates.RevEngine.fireLevel = 101;
	CTR_TEST_CHECK(UI_NitroTiming(&driver).ready, "rev readout follows engine charge");
	driver.KartStates.RevEngine.lockoutFlags = REV_ENGINE_LOCKOUT_ALL;
	CTR_TEST_CHECK(!UI_NitroTiming(&driver).ready, "over-revving cannot show a start boost");
}

static void CheckMeterViewport(RECT view)
{
	const int x = view.x, y = view.y, w = view.w, h = view.h;
	for (int q = 0; q < s_quadCount; q++)
	{
		for (int v = 0; v < 4; v++)
		{
			const Point pos = s_quads[q].v[v].pos;
			CTR_TEST_CHECK(pos.x >= x && pos.x < x + w && pos.y >= y && pos.y < y + h, "HUD fits its own viewport");
		}
	}
}

// Probe well inside the meter. The first submitted packet is the visible one.
static const PolyF4 *MeterPacketAt(float x, float y)
{
	for (int q = 0; q < s_quadCount; q++)
	{
		Point lo = s_quads[q].v[0].pos, hi = lo;
		for (int v = 1; v < 4; v++)
		{
			const Point p = s_quads[q].v[v].pos;
			lo.x = p.x < lo.x ? p.x : lo.x;
			lo.y = p.y < lo.y ? p.y : lo.y;
			hi.x = p.x > hi.x ? p.x : hi.x;
			hi.y = p.y > hi.y ? p.y : hi.y;
		}
		if (x >= lo.x && x < hi.x && y >= lo.y && y < hi.y)
		{
			return &s_quads[q];
		}
	}
	return NULL;
}

static bool MeterShadedAt(float x, float y)
{
	const PolyF4 *packet = MeterPacketAt(x, y);
	return packet && packet->colorCode.code.kind.poly.semiTransparency;
}

static void TestNitroTickAngle(void)
{
	CTR_TEST_SECTION("The tick continues the fill edge throughout the sweep and ready snap");
	const RECT views[] = {{0, 0, SCREEN_WIDTH, SCREEN_HEIGHT}, {0, 110, SCREEN_WIDTH, 106}, {258, 0, 254, 106}};
	g_config.pgxpMode = PGXP_MODE_PERSPECTIVE;
	for (int aspect = 0; aspect < 4; aspect++)
	{
		g_config.aspectRatio = aspect;
		for (int i = 0; i < (int)len(views); i++)
		{
			for (int fill = 0; fill <= NITRO_SCALE; fill += NITRO_STEP)
			{
				const struct NitroGauge gauge = {.fill = fill, .marker = NITRO_SCALE / 2, .ready = fill >= NITRO_SCALE / 2};
				const struct NitroEdge edge = UI_NitroEdge(&views[i], UI_NitroPosition(fill));
				s_quadCount = 0;
				UI_NitroLine(&views[i], edge, gauge, MakeColor(18, 12, 22));
				for (int q = 0; q < 2; q++)
				{
					for (int side = 0; side < 2; side++)
					{
						const struct NitroPoint mid = UI_NitroBetween(s_tick[q][side], s_tick[q][side + 2], NITRO_SCALE / 2);
						const float dx = mid.x - edge.outer.x, dy = mid.y - edge.outer.y;
						const float cross = dx * (edge.outer.y - edge.inner.y) - dy * (edge.outer.x - edge.inner.x);
						CTR_TEST_CHECK(cross > -.002f && cross < .002f, "tick and outline follow the actual fill angle");
					}
				}
			}
		}
	}
}

static void TestNitroViewports(void)
{
	CTR_TEST_SECTION("Per-viewport reserve bars and curved drift indicators");
	g_config.nitroKartGauge = true;
	g_config.showReservesMeter = true;
	for (int players = 1; players <= 4; players++)
	{
		s_tracker.numPlyrCurrGame = players;
		for (int slot = 0; slot < players; slot++)
		{
			struct Driver driver = {.driverID = slot, .kartState = KS_DRIFTING, .const_turboMaxRoom = 30,
			                        .const_turboLowRoomWarning = 15, .turbo_MeterRoomLeft = 14 * ELAPSED_MS, .reserves = 4200};
			const struct Driver before = driver;
			const int w = players > 2 ? 254 : SCREEN_WIDTH;
			const int h = players > 1 ? 106 : SCREEN_HEIGHT;
			const int x = players > 2 && (slot & 1) ? 258 : 0;
			const int y = (players == 2 && slot == 1) || slot >= 2 ? 110 : 0;
			const int anchor = players == 1 ? 206 : y + 102;
			const RECT view = {x, y, w, h};
			s_tracker.pushBuffer[slot].rect = view;
			for (int aspect = 0; aspect < 4; aspect++)
			{
				g_config.aspectRatio = aspect;
				g_config.pgxpMode = aspect & 1 ? PGXP_MODE_PERSPECTIVE : PGXP_MODE_OFF;
				s_subpixelVertices = 0;
				s_quadCount = 0;
				UI_DrawSlideMeter(490, anchor, &driver);
				CTR_TEST_CHECK((s_subpixelVertices > 0) == !!(aspect & 1), "curve uses the selected precision mode");
				CTR_TEST_CHECK(s_quadCount > 10 && s_quadCount < (int)len(s_quads), "bar and arc are emitted within budget");
				CheckMeterViewport(view);
				const PolyF4 *topRim = &s_quads[s_quadCount - 4];
				const PolyF4 *outline = &s_quads[s_quadCount - 1];
				CTR_TEST_CHECK(outline->v[1].pos.x - outline->v[0].pos.x <= 56 &&
				               outline->v[2].pos.y - topRim->v[0].pos.y == (players == 1 ? 6 : 5), "compact reserve meter");
				const int center2 = outline->v[0].pos.x + outline->v[1].pos.x;
				const int bottom = anchor + (players > 1 && y == 0 ? -1 : 1);
				CTR_TEST_CHECK(center2 >= 2 * x + w - 1 && center2 <= 2 * x + w + 1 && outline->v[2].pos.y == bottom,
				               "bar centred at the HUD anchor clear of the rank strip");
				CTR_TEST_CHECK(!MeterShadedAt(x + w / 2 - 5, bottom - 2) && MeterShadedAt(x + w / 2 + 5, bottom - 2),
				               "only the unfilled half of the reserve bar is translucent");
				CTR_TEST_CHECK(memcmp(&driver, &before, sizeof(driver)) == 0, "drawing never changes kart state");

				s_tracker.drivers[slot] = &driver;
				driver.KartStates.Drifting.numBoostsSuccess = 1;
				UI_NitroGauge_Boost(&driver);
				driver.KartStates.Drifting.numBoostsAttempted = 1;
				driver.turbo_MeterRoomLeft = 0;
				s_quadCount = 0;
				s_drawnDigit = 0;
				UI_DrawSlideMeter(490, anchor, &driver);
				CTR_TEST_CHECK(s_drawnDigit == 1 && s_digitPosition.x >= x + 12 && s_digitPosition.x < x + w - 12 &&
				               s_digitPosition.y >= y && s_digitPosition.y < y + h - 16, "impact number stays in the owner's viewport");
				CTR_TEST_CHECK(s_quadCount < (int)len(s_quads), "burst fits the packet budget");
				CheckMeterViewport(view);
				driver = before;
				driver.kartState = KS_ENGINE_REVVING;
				driver.KartStates.RevEngine.boolMaskGrab = false;
				s_tracker.msInThisLEV = 0;
				UI_NitroGauge_Boost(&driver);
				driver.kartState = KS_NORMAL;
				for (int age = 0; age < NITRO_LAUNCH_MS; age += ELAPSED_MS)
				{
					s_tracker.msInThisLEV = age;
					s_quadCount = 0;
					s_drawnDigit = 0;
					UI_DrawSlideMeter(490, anchor, &driver);
					CTR_TEST_CHECK(!s_drawnDigit, "the start boost stays text-free");
					CheckMeterViewport(view);
				}
				UI_NitroGauge_Reset();
				s_tracker.drivers[slot] = NULL;
				driver = before;
			}
		}
	}
	struct Driver driver = {.kartState = KS_NORMAL, .reserves = 4200};
	s_tracker.numPlyrCurrGame = 1;
	s_tracker.pushBuffer[0].rect = (RECT){0, 0, SCREEN_WIDTH, SCREEN_HEIGHT};
	g_config.aspectRatio = 0;
	s_quadCount = 0;
	UI_DrawSlideMeter(490, 206, &driver);
	CTR_TEST_CHECK(s_quadCount == 7 && s_quads[1].v[1].pos.x == SCREEN_WIDTH / 2, "half reserves reach the centre without a drift");
	driver.reserves = 0;
	s_quadCount = 0;
	UI_DrawSlideMeter(490, 206, &driver);
	CTR_TEST_CHECK(s_quadCount == 5 && MeterShadedAt(SCREEN_WIDTH / 2, 204), "zero reserves show a shaded interior");
	driver.reserves = NITRO_RESERVES_MAX;
	s_quadCount = 0;
	UI_DrawSlideMeter(490, 206, &driver);
	CTR_TEST_CHECK(s_quadCount == 6 && !MeterShadedAt(SCREEN_WIDTH / 2, 204), "full reserves need no backing");
	g_config.showReservesMeter = false;
	s_quadCount = 0;
	UI_DrawSlideMeter(490, 206, &driver);
	CTR_TEST_CHECK(s_quadCount == 0, "the reserve display can be hidden independently");
	driver.kartState = KS_ENGINE_REVVING;
	driver.const_turboMaxRoom = 30;
	driver.const_turboLowRoomWarning = 15;
	driver.turbo_MeterRoomLeft = 16 * ELAPSED_MS;
	UI_DrawSlideMeter(490, 206, &driver);
	CTR_TEST_CHECK(s_quadCount > 32, "the grid uses the arc even when reserves are hidden");
	const int initialY = s_quads[1].v[0].pos.y;
	CTR_TEST_CHECK(s_quads[0].v[1].pos.x - s_quads[0].v[0].pos.x == 8 &&
	               s_quads[1].v[1].pos.x - s_quads[1].v[0].pos.x == 10 && s_quads[1].v[2].pos.y - initialY <= 3,
	               "the moving tick stays short and thin");
	const struct NitroEdge upper = UI_NitroEdge(&s_tracker.pushBuffer[0].rect, 3 * NITRO_SCALE / 4);
	const struct NitroPoint sample = UI_NitroBetween(upper.inner, upper.outer, NITRO_SCALE / 2);
	CTR_TEST_CHECK(MeterShadedAt(sample.x, sample.y), "the uncharged arc darkens the road");
	const PolyF4 divider = s_quads[2];
	driver.KartStates.RevEngine.boolMaskGrab = true;
	driver.const_AccelSpeed_ClassStat = 100;
	driver.KartStates.RevEngine.fireLevel = 120;
	driver.turbo_MeterRoomLeft = 3 * ELAPSED_MS;
	s_quadCount = 0;
	UI_DrawSlideMeter(490, 206, &driver);
	CTR_TEST_CHECK(s_quadCount > 32 && s_quads[1].v[0].pos.y < initialY - 8,
	               "the line rises with the actual rescue charge");
	CTR_TEST_CHECK(MeterPacketAt(sample.x, sample.y) && !MeterShadedAt(sample.x, sample.y), "the same point fills as charge rises");
	CTR_TEST_CHECK(!memcmp(s_quads[2].v, divider.v, sizeof(divider.v)), "rev divider stays fixed as the line moves");
	driver.turbo_MeterRoomLeft = 26 * ELAPSED_MS;
	driver.KartStates.RevEngine.fireLevel = 0;
	s_quadCount = 0;
	UI_DrawSlideMeter(490, 206, &driver);
	CTR_TEST_CHECK(s_quads[1].v[0].pos.y > initialY, "the line also follows charge back down");
	driver.kartState = KS_DRIFTING;
	g_config.showReservesMeter = true;
	driver.turbo_MeterRoomLeft = ELAPSED_MS;
	s_quadCount = 0;
	UI_DrawSlideMeter(490, 206, &driver);
	CTR_TEST_CHECK(s_quadCount < (int)len(s_quads) && s_quads[1].v[0].pos.y < initialY - 10,
	               "a late slide keeps a moving line and the separate reserve bar");
	const struct NitroEdge foot = UI_NitroEdge(&s_tracker.pushBuffer[0].rect, 0);
	const struct NitroEdge head = UI_NitroEdge(&s_tracker.pushBuffer[0].rect, NITRO_SCALE);
	CTR_TEST_CHECK(foot.outer.y - head.outer.y <= 37.f && head.outer.x - head.inner.x > 2.f * (foot.outer.x - foot.inner.x),
	               "the compact arc tapers to a narrow foot");
	g_config.nitroKartGauge = false;
}

static int DrawNitroFrame(struct Driver *driver, int now)
{
	s_tracker.msInThisLEV = now;
	s_quadCount = 0;
	s_drawnDigit = 0;
	const RECT view = s_tracker.pushBuffer[driver->driverID].rect;
	const int anchor = view.y + (view.h == SCREEN_HEIGHT ? 206 : 102);
	UI_DrawSlideMeter(490, anchor, driver);
	CTR_TEST_CHECK(s_quadCount < (int)len(s_quads), "bounded impact packet count");
	return s_quadCount;
}

static void TestNitroFeedback(void)
{
	CTR_TEST_SECTION("A boost confirms once and only the spent arc disappears");
	g_config.nitroKartGauge = true;
	g_config.showReservesMeter = true;
	g_config.pgxpMode = PGXP_MODE_PERSPECTIVE;
	s_tracker.numPlyrCurrGame = 2;
	s_tracker.pushBuffer[0].rect = (RECT){0, 0, SCREEN_WIDTH, 106};
	s_tracker.pushBuffer[1].rect = (RECT){0, 110, SCREEN_WIDTH, 106};
	struct Driver racer = {.kartState = KS_DRIFTING, .const_turboMaxRoom = 30,
	                       .const_turboLowRoomWarning = 15, .turbo_MeterRoomLeft = 6 * ELAPSED_MS, .reserves = 1300};
	struct Driver other = racer;
	other.driverID = 1;
	s_tracker.drivers[0] = &racer;
	s_tracker.drivers[1] = &other;
	UI_NitroGauge_Reset();
	for (int i = 1; i <= VEH_DRIFT_MAX_BOOSTS; ++i)
	{
		const int start = i * 1000;
		racer.turbo_MeterRoomLeft = 4 * ELAPSED_MS;
		CTR_TEST_CHECK(DrawNitroFrame(&racer, start) > 32 && !s_drawnDigit, "ready does not mean awarded");
		racer.KartStates.Drifting.numBoostsSuccess = i;
		const struct Driver before = racer;
		UI_NitroGauge_Boost(&racer);
		CTR_TEST_CHECK(!memcmp(&before, &racer, sizeof(racer)), "cue never touches the driver");
		racer.KartStates.Drifting.numBoostsAttempted = i;
		racer.turbo_MeterRoomLeft = 0;
		const int onHit = DrawNitroFrame(&racer, start);
		CTR_TEST_CHECK(s_drawnDigit == i && onHit > 7, "celebrate the earned stage immediately");
		const int initialSize = s_digitSize;
		CTR_TEST_CHECK((onHit > 32) == (i < 3), "no empty fourth charge even at the instant of the triple");
		CTR_TEST_CHECK(DrawNitroFrame(&racer, start + 32) == onHit && s_digitSize > initialSize,
		               "reward pops out from the hit");
		const int size = s_digitSize;
		CTR_TEST_CHECK(DrawNitroFrame(&racer, start + 32) == onHit && s_digitSize == size,
		               "drawing again at the same time cannot tick the effect");
		CTR_TEST_CHECK(DrawNitroFrame(&other, start + 32) > 32 && !s_drawnDigit, "other player's gauge is independent");
		if (i < 3)
		{
			racer.turbo_MeterRoomLeft = 28 * ELAPSED_MS;
		}
		const int settled = DrawNitroFrame(&racer, start + 420);
		CTR_TEST_CHECK(!s_drawnDigit && settled < onHit && (i == 3 ? settled == 7 : settled > 32),
		               "reward clears to the next charge or reserves alone");
	}
	g_config.showReservesMeter = false;
	CTR_TEST_CHECK(DrawNitroFrame(&racer, 3500) == 0, "spent drift with reserves hidden draws nothing");
	racer.KartStates.Drifting.numBoostsAttempted = 0;
	racer.KartStates.Drifting.numBoostsSuccess = 0;
	racer.turbo_MeterRoomLeft = 30 * ELAPSED_MS;
	CTR_TEST_CHECK(DrawNitroFrame(&racer, 3600) > 32 && !s_drawnDigit, "the next drift starts fresh");
	racer.KartStates.Drifting.numBoostsAttempted = 4;
	racer.turbo_MeterRoomLeft = 0;
	racer.actionsFlagSet = ACTION_NEW_BOOST;
	s_tracker.msInThisLEV = 3700;
	UI_NitroGauge_PulseReserves(&racer);
	CTR_TEST_CHECK(DrawNitroFrame(&racer, 3700) == 0, "a timeout or pad cannot fake a confirmed boost");
	g_config.showReservesMeter = true;
	CTR_TEST_CHECK(DrawNitroFrame(&racer, 3700) == 7 && !s_drawnDigit, "pad entry lights only the reserve bar");
	const ColorCode pulse = s_quads[s_quadCount - 1].colorCode;
	racer.actionsFlagSetPrevFrame = ACTION_NEW_BOOST;
	DrawNitroFrame(&racer, 3700 + NITRO_FLASH_MS);
	const ColorCode expired = s_quads[s_quadCount - 1].colorCode;
	CTR_TEST_CHECK(memcmp(&pulse, &expired, sizeof(pulse)) != 0, "a continuous pad cannot keep the bar flashing");
	racer.actionsFlagSet = 0;
	racer.actionsFlagSetPrevFrame = 0;
	DrawNitroFrame(&racer, 4000);
	CTR_TEST_CHECK(!memcmp(&expired, &s_quads[s_quadCount - 1].colorCode, sizeof(expired)), "the bar fully settles during a long pad");
	UI_NitroGauge_Reset();
	g_config.showReservesMeter = false;

	for (int rescue = 0; rescue < 2; ++rescue)
	{
		s_tracker.msInThisLEV = 4200;
		racer.kartState = KS_ENGINE_REVVING;
		racer.KartStates.RevEngine.boolMaskGrab = rescue != 0;
		racer.KartStates.RevEngine.fireLevel = 500;
		racer.turbo_MeterRoomLeft = 8 * ELAPSED_MS;
		CTR_TEST_CHECK(DrawNitroFrame(&racer, 4200) > 0 && !s_drawnDigit, "revving alone cannot trigger a launch");
		const struct Driver before = racer;
		UI_NitroGauge_Boost(&racer);
		CTR_TEST_CHECK(!memcmp(&before, &racer, sizeof(racer)), "a launch cue cannot change engine state");
		racer.kartState = KS_NORMAL;
		racer.turbo_MeterRoomLeft = 0;
		CTR_TEST_CHECK(DrawNitroFrame(&racer, 4200) > 0 && !s_drawnDigit, "start and rescue get sparks without a slide count");
		CTR_TEST_CHECK(s_nitroBursts[0].launch == !rescue, "only the start gets the wide burst");
		if (!rescue)
		{
			const int initial = s_quads[0].v[0].pos.x - s_quads[2].v[0].pos.x;
			CTR_TEST_CHECK(DrawNitroFrame(&racer, 4328) > 0 && s_quads[0].v[0].pos.x - s_quads[2].v[0].pos.x > initial,
			               "the start sparks spread out from the gauge");
			other.kartState = KS_NORMAL;
			CTR_TEST_CHECK(DrawNitroFrame(&other, 4328) == 0, "the other viewport gets no launch cue");
			CTR_TEST_CHECK(DrawNitroFrame(&racer, 4200 + NITRO_LAUNCH_MS) == 0, "launch expires cleanly");
		}
		UI_NitroGauge_Reset();
		CTR_TEST_CHECK(DrawNitroFrame(&racer, 4200) == 0, "no stale awards on a restart");
	}
	s_tracker.drivers[0] = NULL;
	s_tracker.drivers[1] = NULL;
	g_config.nitroKartGauge = false;
}

int main(void)
{
	sdata->gGT = &s_tracker;
	s_tracker.backBuffer = &s_buffer;
	s_tracker.elapsedTimeMS = ELAPSED_MS;
	TestHiddenDriverRewards();
	TestNitroTiming();
	TestNitroTickAngle();
	TestNitroViewports();
	TestNitroFeedback();
	CTR_TEST_SECTION("slide meter anchors in every aspect ratio and player layout");
	const int displayWidths[] = {49, 37, 41, 29};
	for (int aspect = 0; aspect < 4; aspect++)
	{
		g_config.aspectRatio = aspect;
		for (int players = 1; players <= 4; players++)
		{
			s_tracker.numPlyrCurrGame = players;
			for (int player = 0; player < players; player++)
			{
				struct Driver driver = {0};
				driver.driverID = player;
				driver.const_turboMaxRoom = 100;
				driver.const_turboLowRoomWarning = 25;
				const int x = players < 3 ? 498 : (player & 1) ? 315 : 244;
				const int y = player < 2 ? 102 : 212;
				const int width = displayWidths[aspect];
				const int right = players >= 3 && (player & 1) ? x - 49 + width : x;
				for (int room = 0; room <= 100; room += 50)
				{
					driver.turbo_MeterRoomLeft = room * ELAPSED_MS;
					s_quadCount = 0;
					UI_DrawSlideMeter(x, y, &driver);
					CTR_TEST_CHECK(s_quadCount == 2, "both fill and empty background are emitted");
					CTR_TEST_CHECK(s_outline.x == right - width && s_outline.w == width,
					               "right viewports retain the vanilla left edge; other layouts retain the right edge");
					CTR_TEST_CHECK(s_outline.y == y - (players >= 3 ? 3 : 7), "split layouts retain their meter height");
					CTR_TEST_CHECK(s_quads[1].v[0].pos.x == s_outline.x && s_quads[1].v[1].pos.x == right,
					               "the empty background matches the anchored outline");
					const int length = room == 0 ? 0 : 49 - room * 49 / 100;
					CTR_TEST_CHECK(s_quads[0].v[0].pos.x == right - length + Widescreen_FixedEdgeShift(length) &&
					                   s_quads[0].v[1].pos.x == right,
					               "the fill follows the same anchor at every boost level");
				}
			}
		}
	}
	return CtrTest_Summary();
}
