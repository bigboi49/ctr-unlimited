#include <SDL3/SDL.h>
#include <shared/ctr_test.h>
#include <common.h>
#include "platform/graphics/native_presentation.c"
#include "platform/graphics/native_frame_check.h"
NativeConfig g_config;
void NativePerf_FrameCheckPresent(void) {}
struct sData sdata_static;
int Platform_GetVBlankCount(void)
{
	return 100;
}
const struct NativeLaunchOptions *NativeLaunch_Get(void)
{
	static struct NativeLaunchOptions launch;
	return &launch;
}
void NativePgxp_GetTransform(const void *key, const s16 *r, const s32 *t, double *rotation, double *translation)
{
	(void)key;
	for (int i = 0; i < 9; i++)
	{
		rotation[i] = r[i];
	}
	for (int i = 0; i < 3; i++)
	{
		translation[i] = t[i];
	}
}
int main(void)
{
	{
		static struct NativeFrameCheck frames;
		for (int i = 0; i < 120; ++i) { FrameCheck_Add(&frames,16.0); }
		CTR_TEST_CHECK(frames.worst == 1920 && frames.count == 120, "first presentation window");
		FrameCheck_Add(&frames,56);
		for (int i = 0; i < 120; ++i) { FrameCheck_Add(&frames,16.0); }
		CTR_TEST_CHECK(frames.worst == 1960 && frames.rolling == 1920 && frames.over25 == 1 && frames.over50 == 1,
		               "retain the slowest window and count individual hitches");
		CTR_TEST_CHECK(FrameCheck_Percentile(frames.interval, frames.count, 99) == 16 && frames.peak == 56,
		               "a single hitch stays visible even when P99 looks smooth");
	}
	s_presentActive = true;
	s_presentFrame = 10;
	GrVertex v = {0};
	v.x = 10;
	v.y = 20;
	v.w = 100;
	v.sceneryDepth = 100;
	NativePresentation_ApplyVertex(&v, 123);
	NativePresentation_Midpoint(&v);
	CTR_TEST_CHECK(v.x == 10 && v.w == 100, "first sighting never interpolates from stale memory");
	s_presentFrame++;
	v.x = 30;
	v.y = 40;
	v.w = 300;
	v.sceneryDepth = 300;
	NativePresentation_ApplyVertex(&v, 123);
	GrVertex duplicate = v;
	NativePresentation_ApplyVertex(&duplicate, 123);
	CTR_TEST_CHECK(duplicate.previousX == 10, "shared corners retain the previous tick on repeated use");
	NativePresentation_Midpoint(&v);
	CTR_TEST_CHECK(v.x == 25 && v.y == 35 && v.w == 200 && v.sceneryDepth == 200, "interpolation uses view space and matching depth");
	s_presentFrame += 2;
	v.x = 50;
	v.w = 300;
	NativePresentation_ApplyVertex(&v, 123);
	CTR_TEST_CHECK(v.previousX == 50, "missing frames and camera-cut generations invalidate motion");
	s_presentFrame++;
	v.x = 400;
	NativePresentation_ApplyVertex(&v, 123);
	CTR_TEST_CHECK(v.previousX == 400, "teleports never smear between distant positions");
	NativePresentation_BeginObject((void *)1, (void *)2);
	u64 a = NativePresentation_VertexKey(), b = NativePresentation_VertexKey();
	NativePresentation_BeginObject((void *)1, (void *)2);
	CTR_TEST_CHECK(a == NativePresentation_VertexKey() && a != b, "object-local projection identities are deterministic");
	NativePresentation_EndObject();
	CTR_TEST_CHECK(NativePresentation_VertexKey() == 0, "HUD and unscoped geometry cannot reuse world history");
	struct GameTracker game = {0};
	struct Level level = {0};
	struct Driver driver = {0};
	game.level1 = &level;
	game.drivers[0] = &driver;
	game.numPlyrCurrGame = 1;
	game.levelID = NATIVE_TRACK_CUSTOM_ID_BASE;
	game.elapsedTimeMS = 32;
	game.elapsedEventTime = 7000;
	game.timer = 40;
	g_config.race60fps = true;
	g_config.pgxpMode = PGXP_MODE_PERSPECTIVE;
	sdata->Loading.stage = LOAD_IDLE;
	NativePresentation_BeginFrame(&game);
	CTR_TEST_CHECK(NativePresentation_Active() && NativePresentation_VBlankTarget(1) == 101 && NativePresentation_VBlankTarget(2) == 102,
	               "two display deadlines retain the original two-VBlank simulation cadence");
	CTR_TEST_CHECK(game.elapsedTimeMS == 32 && game.elapsedEventTime == 7000 && game.timer == 40, "presentation cannot advance game clocks");
	game.levelID = 3;
	NativePresentation_BeginFrame(&game);
	CTR_TEST_CHECK(NativePresentation_Active(), "original tracks use the same two presentations per simulation tick");
	struct PushBuffer pb = {0};
	pb.rect.w = 512;
	pb.rect.h = 216;
	pb.distanceToScreen_PREV = 256;
	pb.matrix_ViewProj.m[0][0] = 8192;
	pb.matrix_ViewProj.m[1][1] = pb.matrix_ViewProj.m[2][2] = 4096;
	NativePresentation_BeginStatic(&pb, false);
	s_presentFrame++;
	pb.matrix_ViewProj.t[0] = -20;
	pb.matrix_ViewProj.t[2] = -40;
	NativePresentation_BeginStatic(&pb, false);
	v = (GrVertex){.x = 256, .y = 108, .w = 100};
	NativePresentation_ApplyVertex(&v, NativePresentation_VertexKey());
	CTR_TEST_CHECK(fabsf(v.previousX - (256 + 20 * 256.0f / 140)) < .001f && fabsf(v.previousW - 140) < .001f,
	               "new or subdivided ground vertices reproject through the previous camera including aspect scale");
	CTR_TEST_SECTION("screen-edge culling follows both presentation positions");
	const float leavingLeft[][3] = {{-2, 90, 100}, {-8, 110, 100}, {-4, 120, 100}};
	const float farLeft[][3] = {{-800, 90, 100}, {-808, 110, 100}, {-804, 120, 100}};
	const unsigned matches = s_presentMatched;
	CTR_TEST_CHECK(NativePresentation_KeepStaticPolygon(leavingLeft, 3, 512, 216),
	               "a ground triangle still visible in the intermediate camera position is retained");
	CTR_TEST_CHECK(!NativePresentation_KeepStaticPolygon(farLeft, 3, 512, 216), "ground outside both camera projections remains culled");
	{
		struct BoundingBox block = {.min = {-600, -30, 480}, .max = {-500, 30, 500}};
		CTR_TEST_CHECK(NativePresentation_LevelBoxOutside(&pb, &block), "distant ground misses both left edges");
		block.max.x = -250;
		CTR_TEST_CHECK(!NativePresentation_LevelBoxOutside(&pb, &block), "keep the edge swept by the previous camera");
		block.max.x = 300;
		CTR_TEST_CHECK(!NativePresentation_LevelBoxOutside(&pb, &block), "both corners outside on opposite sides still span the view");
		block.min.y = 400;
		block.max.y = 520;
		CTR_TEST_CHECK(NativePresentation_LevelBoxOutside(&pb, &block), "reject wholly offscreen ground vertically");
	}
	CTR_TEST_CHECK(s_presentMatched == matches, "visibility queries do not change presentation history or statistics");
	const u32 nearby[] = {CTR_PackS16Pair(-10, 50), CTR_PackS16Pair(-20, 70), CTR_PackS16Pair(-12, 60)};
	const u32 distant[] = {CTR_PackS16Pair(-200, 50), CTR_PackS16Pair(-220, 70), CTR_PackS16Pair(-212, 60)};
	CTR_TEST_CHECK(NativePresentation_KeepPackedPolygon(nearby, 3, 512, 216), "model triangles just beyond the edge retain their bounded interpolation guard");
	CTR_TEST_CHECK(!NativePresentation_KeepPackedPolygon(distant, 3, 512, 216), "model guards do not disable offscreen culling");
	s_presentActive = false;
	CTR_TEST_CHECK(!NativePresentation_KeepPackedPolygon(nearby, 3, 512, 216), "ordinary presentation keeps the original screen bounds");
	s_presentActive = true;
	NativePresentation_CaptureCullingView(&pb);
	CTR_TEST_CHECK(!NativePresentation_PreviousCullingView(&pb), "the first culling view has no stale previous camera");
	s_presentFrame++;
	pb.bbox.max.x = 100;
	NativePresentation_CaptureCullingView(&pb);
	CTR_TEST_CHECK(NativePresentation_PreviousCullingView(&pb) && NativePresentation_PreviousCullingView(&pb)->bbox.max.x == 0,
	               "BSP selection can retain the previous camera's visible area");
	NativePresentation_CaptureCullingView(&pb);
	CTR_TEST_CHECK(NativePresentation_PreviousCullingView(&pb)->bbox.max.x == 0, "repeated preparation does not advance camera history twice");
	NativePresentation_Invalidate();
	NativePresentation_CaptureCullingView(&pb);
	CTR_TEST_CHECK(!NativePresentation_PreviousCullingView(&pb), "camera cuts invalidate the previous culling view");
	NativePresentation_BeginStatic(&pb, true);
	s_presentFrame++;
	pb.matrix_ViewProj.t[0] = -500;
	NativePresentation_BeginStatic(&pb, true);
	v = (GrVertex){.x = 280, .y = 108, .w = 100};
	NativePresentation_ApplyVertex(&v, NativePresentation_VertexKey());
	CTR_TEST_CHECK(fabsf(v.previousX - v.x) < .001f, "sky camera history excludes translation");
	NativePresentation_Invalidate();
	NativePresentation_BeginStatic(&pb, false);
	NativePresentation_ApplyVertex(&v, NativePresentation_VertexKey());
	CTR_TEST_CHECK(v.previousX == v.x, "camera cuts cannot reuse old ground projections");
	game.numPlyrCurrGame = 2;
	NativePresentation_BeginFrame(&game);
	CTR_TEST_CHECK(!NativePresentation_Active(), "two cameras require two loaded drivers");
	game.drivers[1] = &driver;
	NativePresentation_BeginFrame(&game);
	CTR_TEST_CHECK(NativePresentation_Active(), "two-player races present twice without advancing gameplay");
	pb.rect.h = 108;
	pb.matrix_ViewProj.t[0] = pb.matrix_ViewProj.t[2] = 0;
	struct PushBuffer other = pb;
	other.cameraID = 1;
	other.bbox.max.x = 300;
	NativePresentation_BeginStatic(&pb, false);
	const u64 first = NativePresentation_VertexKey();
	NativePresentation_BeginStatic(&other, false);
	const u64 second = NativePresentation_VertexKey();
	CTR_TEST_CHECK(first && second && first != second, "deferred triangles identify the correct viewport");
	NativePresentation_CaptureCullingView(&pb);
	NativePresentation_CaptureCullingView(&other);
	NativePresentation_BeginFrame(&game);
	pb.matrix_ViewProj.t[0] = -10;
	other.matrix_ViewProj.t[0] = 10;
	NativePresentation_BeginStatic(&pb, false);
	NativePresentation_BeginStatic(&other, false);
	NativePresentation_BeginStatic(&pb, false);
	v = (GrVertex){.x = 256, .y = 54, .w = 100};
	NativePresentation_ApplyVertex(&v, second);
	CTR_TEST_CHECK(fabsf(v.previousX - 230.4f) < .001f, "second camera reprojects independently of the active bucket");
	NativePresentation_ApplyVertex(&v, first);
	CTR_TEST_CHECK(fabsf(v.previousX - 281.6f) < .001f, "first camera keeps its history across repeated buckets");
	NativePresentation_CaptureCullingView(&other);
	NativePresentation_CaptureCullingView(&pb);
	const struct PushBuffer *top = NativePresentation_PreviousCullingView(&pb);
	const struct PushBuffer *bottom = NativePresentation_PreviousCullingView(&other);
	CTR_TEST_CHECK(top && bottom && top->bbox.max.x == 100 && bottom->bbox.max.x == 300, "each camera culls against its own last view");
	game.pushBuffer[1].pos.x = 4096;
	NativePresentation_BeginFrame(&game);
	NativePresentation_CaptureCullingView(&other);
	CTR_TEST_CHECK(!NativePresentation_PreviousCullingView(&other), "the second camera can trigger a cut");
	game.numPlyrCurrGame = 3;
	NativePresentation_BeginFrame(&game);
	CTR_TEST_CHECK(!NativePresentation_Active(), "larger split layouts retain their original cadence");
	game.numPlyrCurrGame = 1;
	game.gameMode1 = LOADING;
	NativePresentation_BeginFrame(&game);
	CTR_TEST_CHECK(!NativePresentation_Active(), "loading and mode transitions keep their existing presentation");
	return CtrTest_Summary();
}
