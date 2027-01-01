#include <shared/ctr_test.h>
#include <SDL3/SDL.h>
#include <common.h>
#include <platform/native_memtrack.h>

// Compile the dispatcher in its owning source, without extracting production code.
#include <platform/native_gpu.c>

int g_dbg_texturelessMode;
static const uint16_t *s_testCoverage;
void Platform_SceneryCheckpoint(void) {}
static NativeSceneryTriangle batch[3];
static NativeMeshData testMesh;
const NativeMeshData *NativeScenery_Mesh(void) { return &testMesh; }
bool NativeScenery_StreamFace(const NativeSceneryTriangle *face, u32 *mesh, u32 *points)
{ (void)face; (void)mesh; (void)points; return false; }
const NativeSceneryTriangle *NativeScenery_GetTriangle(u32 index) { return index<3 ? &batch[index] : NULL; }
struct sData sdata_static;
void NativeRenderer_BeginPresentation(void) {}
void NativeRenderer_SetPresentationAlpha(float value) { (void)value; }
u32 NativeRenderer_UploadPresentation(const GrVertex *vertices,int count)
{ (void)vertices; (void)count; CtrTest_Bail("unexpected presentation capture"); return 0; }
static int s_replayBindings, s_paletteBindings;
static int s_fillOrder;
void NativeRenderer_Clear(int x, int y, int w, int h, u8 r, u8 g, u8 b)
{
	CTR_TEST_CHECK(x == 0 && y == 296 && w == 512 && h == 120 && r == 12 && g == 34 && b == 56,
	               "presentation preserves the draw-page fill rectangle and colour");
	s_fillOrder = 10 * s_fillOrder + s_replayBindings + 1;
}
void NativeRenderer_BindPresentation(u32 stream) { (void)stream; s_replayBindings++; }
NativeConfig g_config;
uint32_t NativeModelTextures_Find(uint16_t page, uint16_t clut) { return page == 0x8033 && clut == 42 ? 99 : 0; }
struct NativeModelPage NativeModelTextures_Page(uint16_t page,uint16_t clut)
{ return (struct NativeModelPage){NativeModelTextures_Find(page,clut),0,0,256,256,s_testCoverage}; }
int g_cfg_bilinearFiltering;

static const void *missingCorner;
// Synthetic precision data isolates polygon fallback from GTE projection tests.
int NativePgxp_Lookup(const void *addr, u32 value, NativePgxpVertex *out)
{
	if (addr == missingCorner) { return 0; }
	*out = (NativePgxpVertex){.x=10.5f, .y=20.5f, .w=400.0f, .sceneryDepth=100.0f, .value=value};
	return 1;
}
const struct PlatformMempackArena *Platform_GetMempackArena(void)
{
	CtrTest_Bail("unexpected memory lookup"); return NULL;
}
int NativeGpuLinks_IsRegisteredHostRange(const void *pointer, size_t size)
{
	(void)pointer; (void)size; CtrTest_Bail("unexpected OT lookup"); return 0;
}
int NativeGpuLinks_IsRegisteredHostPointer(const void *pointer)
{
	(void)pointer; CtrTest_Bail("unexpected OT lookup"); return 0;
}
int NativeGpuLinks_IsTerminator(u32 token) { (void)token; CtrTest_Bail("unexpected OT traversal"); return 0; }
void *NativeGpuLinks_ToHostPointer(u32 token) { (void)token; CtrTest_Bail("unexpected OT traversal"); return NULL; }
int NativeRenderer_GetVRAMStateSize(void) { CtrTest_Bail("unexpected VRAM snapshot"); return 0; }
int NativeRenderer_CaptureVRAMState(void *dst, int size)
{
	(void)dst; (void)size; CtrTest_Bail("unexpected VRAM snapshot"); return 0;
}
int NativeRenderer_RestoreVRAMState(const void *src, int size)
{
	(void)src; (void)size; CtrTest_Bail("unexpected VRAM restore"); return 0;
}
b32 NativeTextVertices_Set(const void *primitive, float left, float right)
{
	(void)primitive; (void)left; (void)right; CtrTest_Bail("unexpected text emission"); return 0;
}
b32 NativeTextVertices_Get(const void *primitive, float *left, float *right)
{
	(void)primitive; (void)left; (void)right; CtrTest_Bail("unexpected text parsing"); return 0;
}
void NativeRenderer_UpdateVRAM(void) { CtrTest_Bail("unexpected batch submission"); }
void NativeRenderer_UpdateVertexBuffer(const GrVertex *vertices, int count)
{
	(void)vertices; (void)count; CtrTest_Bail("unexpected vertex upload");
}
TextureID NativeRenderer_GetVRAMTexture(void) { return 2; }
#include <platform/graphics/native_indexed_palette.h>
static u16 s_testVram[VRAM_WIDTH * VRAM_HEIGHT];
static u32 s_gpuNewer[NATIVE_VRAM_TILE_WORDS];
static bool s_texelBlend;
bool NativeRenderer_HasTexelBlend(void) { return s_texelBlend; }
bool NativeRenderer_PaletteNoBlend(TexFormat format, u16 clut)
{
	return NativePalette_NoBlend(s_testVram, s_gpuNewer, format, clut);
}
TextureID NativeRenderer_GetWhiteTexture(void) { return 1; }
TextureID NativeRenderer_GetSmokeTexture(void) { return 88; }
void NativeRenderer_StoreFrameBuffer(int x, int y, int w, int h)
{
	(void)x; (void)y; (void)w; (void)h; CtrTest_Bail("unexpected framebuffer copy");
}
int LoadImage(RECT16 *rect, void *src) { (void)rect; (void)src; CtrTest_Bail("unexpected VRAM upload"); return 0; }
int ClearImage(RECT16 *rect, u8 r, u8 g, u8 b)
{
	(void)rect; (void)r; (void)g; (void)b; CtrTest_Bail("unexpected VRAM clear"); return 0;
}
int MoveImage(RECT16 *rect, int x, int y)
{
	(void)rect; (void)x; (void)y; CtrTest_Bail("unexpected VRAM move"); return 0;
}
void Platform_LogError(const char *format, ...) { (void)format; CtrTest_Bail("unexpected GPU error"); }
void NativeRenderer_ApplyTimeStopPalette(void) { s_paletteBindings = s_replayBindings; }

enum { WHITE_TEXTURE = 1, VRAM_TEXTURE = 2 };
static TextureID s_boundTexture;
static TextureID s_expectedTexture;
static int s_targetW;
static int s_targetH;
static int s_draws;
static int s_resizes;
static int s_semiTransPass;
static int s_debugDepth;
static int s_offscreen;
static bool s_depthEnabled, s_depthWrite;

void NativeRenderer_SetStencilMode(int mode) { (void)mode; }
void NativeRenderer_SetupClipMode(const RECT16 *clip, const DISPENV *display, int enable)
{
	(void)clip; (void)display; (void)enable;
}
void NativeRenderer_SetOffscreenState(const RECT16 *rect, int enable)
{
	s_offscreen = enable;
	if (enable && (s_targetW != rect->w || s_targetH != rect->h))
	{
		// Model EnsureRenderTarget's glBindTexture/glTexImage2D/unbind and
		// binding-cache invalidation, followed by LoadRenderTargetFromVRAM.
		s_boundTexture = 0;
		s_targetW = rect->w;
		s_targetH = rect->h;
		s_resizes++;
	}
}
void NativeRenderer_SetTexture(TextureID texture, TexFormat format, int allowAnisotropic)
{
	(void)format; (void)allowAnisotropic;
	s_boundTexture = texture;
}
void NativeRenderer_SetOverrideTextureSize(int width, int height)
{
	CTR_TEST_CHECK(width == 128 && height == 64 && s_boundTexture == s_expectedTexture,
	               "native override uniforms follow target selection and texture binding");
}
void NativeRenderer_SetPSXDrawMaskSet(int enabled) { (void)enabled; }
void NativeRenderer_SetPSXTextureOutputSTP(int enabled) { (void)enabled; }
void NativeRenderer_SetProjection(const RECT16 *rect, const DISPENV *display, int offscreen)
{
	(void)rect; (void)display;
	CTR_TEST_CHECK_EQ(offscreen, s_offscreen, "projection uses the selected render target");
}
void NativeRenderer_SetSceneryDepth(bool enabled, bool write) { s_depthEnabled = enabled; s_depthWrite = enabled && write; }

static BlendMode s_blend;
void NativeRenderer_SetBlendMode(BlendMode blend) { s_blend = blend; }
void NativeRenderer_SetPSXTextureSemiTransPass(int pass) { s_semiTransPass = pass; }
void NativeRenderer_UseMesh(bool enabled) { (void)enabled; }
void NativeRenderer_DrawTriangles(int first, int triangles)
{
	CTR_TEST_CHECK(first == 6 && triangles == 2, "the split retains its vertex range");
	CTR_TEST_CHECK_EQ(s_boundTexture, s_expectedTexture,
	                  "target resizing cannot discard the sampler needed by the clear or model");
	s_draws++;
}
void NativeRenderer_PushDebugLabel(const char *label) { (void)label; s_debugDepth++; }
void NativeRenderer_PopDebugLabel(void) { s_debugDepth--; }

static GPUDrawSplit MakeSplit(int width, int height, TextureID texture)
{
	GPUDrawSplit split = {0};
	split.drawenv.clip = (RECT16){512, 256, width, height};
	split.dispenv.disp = (RECT16){0, 0, 512, 216};
	split.textureId = texture;
	split.texFormat = TF_16_BIT;
	split.blendMode = BM_NONE;
	split.startVertex = 6;
	split.numVerts = 6;
	return split;
}

static void DrawOffscreen(int width, int height)
{
	GPUDrawSplit clear = MakeSplit(width, height, WHITE_TEXTURE);
	s_expectedTexture = WHITE_TEXTURE;
	DrawSplit(&clear);
	GPUDrawSplit model = MakeSplit(width, height, VRAM_TEXTURE);
	s_expectedTexture = VRAM_TEXTURE;
	DrawSplit(&model);
}

int main(void)
{
	CTR_TEST_SECTION("Wumpa-to-kart resizing rebinds the sampler before clearing");
	for (int frame = 0; frame < 3; frame++)
	{
		DrawOffscreen(32, 24);
		DrawOffscreen(96, 64); // first refreshed kart in P1
		DrawOffscreen(96, 64); // later karts/viewports reuse the target size
	}
	CTR_TEST_CHECK_EQ(s_resizes, 6, "each Wumpa-to-kart frame exercises both target resizes");
	CTR_TEST_CHECK_EQ(s_draws, 18, "every clear and model is still drawn");

	CTR_TEST_SECTION("paused frames with no Wumpa resize preserve the same draw contract");
	DrawOffscreen(96, 64);
	CTR_TEST_CHECK_EQ(s_resizes, 6, "drawing more karts does not resize the target");

	CTR_TEST_SECTION("RGBA overrides and two-pass transparency keep their state");
	GPUDrawSplit override = MakeSplit(128, 64, 3);
	override.texFormat = TF_32_BIT_RGBA;
	override.drawenv.tw.w = 128;
	override.drawenv.tw.h = 64;
	override.debugText = "override";
	s_expectedTexture = 3;
	DrawSplit(&override);
	GPUDrawSplit transparent = MakeSplit(96, 64, VRAM_TEXTURE);
	transparent.psxTexturedSemiTrans = true;
	transparent.blendMode = BM_AVERAGE;
	s_expectedTexture = VRAM_TEXTURE;
	int before = s_draws;
	DrawSplit(&transparent);
	CTR_TEST_CHECK_EQ(s_draws - before, 2, "STP textures still draw both transparency passes");
	CTR_TEST_CHECK_EQ(s_semiTransPass, 0, "the transparency pass is reset after drawing");
	CTR_TEST_CHECK_EQ(s_debugDepth, 0, "debug labels stay balanced");

	CTR_TEST_SECTION("Indexed cutouts can share a draw only with a current, non-blending palette");
	{
		const u16 palette = 8 * 64 + 32;
		u16 *row = s_testVram + 8 * VRAM_WIDTH + 512;
		row[1] = 0x7fff;
		row[255] = 0x8000;
		CTR_TEST_CHECK(NativeRenderer_PaletteNoBlend(TF_4_BIT, palette), "zero is a cutout, not a blended colour");
		CTR_TEST_CHECK(!NativeRenderer_PaletteNoBlend(TF_8_BIT, palette), "check the last colour of an eight-bit palette");
		CTR_TEST_CHECK(!NativeRenderer_PaletteNoBlend(TF_16_BIT, palette), "direct-colour samples have no CLUT");
		CTR_TEST_CHECK(!NativeRenderer_PaletteNoBlend(TF_8_BIT, palette + 31), "reject wrapping palettes");
		CTR_TEST_CHECK(!NativeRenderer_PaletteNoBlend(TF_4_BIT, 0), "exclude the display page");
		CTR_TEST_CHECK(!NativeRenderer_PaletteNoBlend(TF_4_BIT, 0x8020), "reject invalid rows");
		const int lastTile = NATIVE_VRAM_TILE_COLS + 512 / NATIVE_VRAM_TILE_SIZE + 1;
		s_gpuNewer[lastTile >> 5] = 1u << (lastTile & 31);
		CTR_TEST_CHECK(!NativeRenderer_PaletteNoBlend(TF_4_BIT, palette), "stale CPU palette never suppresses a pass");
		s_gpuNewer[lastTile >> 5] = 0;
		GPUDrawSplit list[6];
		GrVertex verts[18] = {0};
		for (int i = 0; i < 6; ++i)
		{
			list[i] = transparent;
			list[i].psxTextureOutputSTP = list[i].allowAnisotropic = list[i].drawenv.dfe = true;
			list[i].texFormat = TF_4_BIT;
			list[i].startVertex = i * 3;
			list[i].numVerts = 3;
			for (int j = 0; j < 3; ++j) { verts[i*3+j].clut = palette; }
		}
		list[2].psxDrawMaskSet = true;
		list[3].texFormat = TF_8_BIT;
		list[4].drawenv.dfe = false;
		CTR_TEST_CHECK_EQ(NativeGpu_BatchIndexed(list,6,verts), 5, "only the first pair can join");
		CTR_TEST_CHECK(list[0].numVerts == 6 && !list[0].psxTexturedSemiTrans && list[0].blendMode == BM_NONE &&
		               list[0].psxTextureOutputSTP, "same colour and output mask with a single ordered draw");
		CTR_TEST_CHECK(list[1].psxDrawMaskSet && list[2].psxTexturedSemiTrans && !list[3].drawenv.dfe &&
		               list[4].psxTexturedSemiTrans && list[4].startVertex == 15, "mask, blended and feedback boundaries survive");
		row[15] = 0x8001;
		CTR_TEST_CHECK(!NativeRenderer_PaletteNoBlend(TF_4_BIT, palette), "a palette change immediately restores two passes");
	}

	CTR_TEST_SECTION("Indexed averaging preserves order, masks and incompatible draw boundaries");
	{
		memset(&s_gpu, 0, sizeof(s_gpu));
		activeDrawEnv = transparent.drawenv;
		activeDrawEnv.dfe = 1;
		activeDrawEnv.tpage = 0x88;
		s_gpu.vertexIndex = 6;
		s_texelBlend = true;
		AddSplit(true, true, false);
		s_gpu.vertexIndex += 3;
		activeDrawEnv.tpage = 0x89;
		AddSplit(true, true, false);
		s_gpu.vertexIndex += 3;
		CTR_TEST_CHECK_EQ(s_gpu.splitIndex,1,"two pages share one draw without allocating another split");
		s_gpu.psxDrawMaskSet = true;
		AddSplit(true, true, false);
		CTR_TEST_CHECK_EQ(s_gpu.splitIndex,2,"draw mask starts a fresh draw");
		const GPUDrawSplit *average = &s_gpu.splits[1];
		CTR_TEST_CHECK(!average->psxTexturedSemiTrans && average->psxTextureOutputSTP &&
		               average->blendMode == BM_TEXEL_AVERAGE, "preserve output STP independently of RGB");
		before=s_draws;
		DrawSplit(average);
		CTR_TEST_CHECK(s_draws==before+1 && s_semiTransPass==3 && s_blend==BM_TEXEL_AVERAGE,
		               "one ordered draw uses per-fragment averaging");
		activeDrawEnv.tpage = 0xc8;
		AddSplit(true, true, false);
		CTR_TEST_CHECK(s_gpu.splits[3].psxTexturedSemiTrans,"subtractive textures keep ordered passes");
		activeDrawEnv.tpage = 0x108;
		AddSplit(true, true, false);
		CTR_TEST_CHECK(s_gpu.splits[4].psxTexturedSemiTrans,"direct-colour material stays on the original path");
		activeDrawEnv.tpage = 8;
		activeDrawEnv.dfe = 0;
		AddSplit(true, true, false);
		CTR_TEST_CHECK(s_gpu.splits[5].psxTexturedSemiTrans,"keep offscreen writes unchanged");
		activeDrawEnv.dfe = 1;
		s_texelBlend = false;
		AddSplit(true, true, false);
		CTR_TEST_CHECK(s_gpu.splits[6].psxTexturedSemiTrans,"older GL drivers keep the original path");
	}

	CTR_TEST_SECTION("empty clips leave offscreen mode without drawing");
	transparent.drawenv.clip.w = 0;
	transparent.debugText = "empty";
	before = s_draws;
	DrawSplit(&transparent);
	CTR_TEST_CHECK_EQ(s_draws, before, "empty clips emit no geometry");
	CTR_TEST_CHECK_EQ(s_offscreen, 0, "empty clips drop stale offscreen mode");
	CTR_TEST_CHECK_EQ(s_debugDepth, 0, "empty-clip labels stay balanced");
	CTR_TEST_SECTION("smoke uses one alpha pass without changing ordinary texture blending");
	memset(&s_gpu, 0, sizeof(s_gpu));
	s_gpu.overrideTexture = NativeRenderer_GetSmokeTexture();
	AddSplit(true, true, false);
	CTR_TEST_CHECK(s_gpu.splits[s_gpu.splitIndex].blendMode == BM_ALPHA &&
	               !s_gpu.splits[s_gpu.splitIndex].psxTexturedSemiTrans,
	               "smoke skips the two STP draws");
	s_gpu.overrideTexture = 99;
	AddSplit(true, true, false);
	CTR_TEST_CHECK(s_gpu.splits[s_gpu.splitIndex].blendMode != BM_ALPHA &&
	               s_gpu.splits[s_gpu.splitIndex].psxTexturedSemiTrans,
	               "the next ordinary override uses PSX transparency");

	CTR_TEST_SECTION("only proven blend-only scenery can share one ordered draw");
	memset(&s_gpu, 0, sizeof(s_gpu));
	static uint16_t clean[MODEL_COVERAGE_STRIDE * MODEL_COVERAGE_STRIDE];
	s_testCoverage = clean;
	GrVertex face[3] = {0};
	activeDrawEnv.tpage = 0x8033;
	s_gpu.sceneryDepth = true;
	AddModelSplitForFace(true, 0x8033, 42, face);
	s_gpu.vertexIndex += 3;
	AddModelSplitForFace(true, 0x8033, 42, face);
	s_gpu.vertexIndex += 3;
	CTR_TEST_CHECK(s_gpu.splitIndex == 1 && s_gpu.splits[1].blendMode == BM_ADD &&
	               !s_gpu.splits[1].psxTexturedSemiTrans && s_gpu.splits[1].sceneryDepth,
	               "adjacent additive geometry batches without changing depth or blend");
	s_testCoverage = NULL;
	AddModelSplitForFace(true, 0x8033, 42, face);
	CTR_TEST_CHECK(s_gpu.splitIndex == 2 && s_gpu.splits[1].numVerts == 6 &&
	               s_gpu.splits[2].psxTexturedSemiTrans, "unknown material retains two passes");
	s_testCoverage = clean;
	face[0].tcx = 1;
	CTR_TEST_CHECK(!NativeGpu_BlendOnly(face, clean), "sprite offsets cannot use the scenery test");
	face[0].tcx = 0;
	g_dbg_texturelessMode = 1;
	CTR_TEST_CHECK(!NativeGpu_BlendOnly(face, clean), "textureless mode cannot trust the atlas");
	g_dbg_texturelessMode = 0;
	s_testCoverage = NULL;

	CTR_TEST_SECTION("native model material binding is local to one primitive");
	memset(&s_gpu, 0, sizeof(s_gpu));
	activeDrawEnv.tpage = 0x8033;
	AddModelSplit(false, 0x8033, 42);
	CTR_TEST_CHECK(s_gpu.splits[s_gpu.splitIndex].textureId == 99 &&
	               s_gpu.splits[s_gpu.splitIndex].texFormat == TF_32_BIT_RGBA &&
	               s_gpu.splits[s_gpu.splitIndex].drawenv.tw.w == 256,
	               "model texture uses RGBA with the native UV domain");
	CTR_TEST_CHECK(s_gpu.overrideTexture == 0, "model bind does not leak into the next primitive");
	activeDrawEnv.tpage = 0;
	AddSplit(false, true, false);
	CTR_TEST_CHECK(s_gpu.splits[s_gpu.splitIndex].textureId == VRAM_TEXTURE,
	               "retail track texture is restored after a model");
	CTR_TEST_SECTION("depth applies to world scenery and does not leak into overlays");
	GPUDrawSplit scenery = MakeSplit(512, 216, VRAM_TEXTURE);
	scenery.drawenv.dfe = 1;
	scenery.sceneryDepth = true;
	s_expectedTexture = VRAM_TEXTURE;
	DrawSplit(&scenery);
	CTR_TEST_CHECK(s_depthEnabled && s_depthWrite, "opaque scenery tests and writes depth");
	scenery.psxTexturedSemiTrans = true;
	scenery.blendMode = BM_AVERAGE;
	DrawSplit(&scenery);
	CTR_TEST_CHECK(s_depthEnabled && !s_depthWrite, "transparent texels test depth without hiding later surfaces");
	scenery.sceneryDepth = false;
	DrawSplit(&scenery);
	CTR_TEST_CHECK(!s_depthEnabled && !s_depthWrite, "ordinary HUD and retail draws preserve painter ordering");
	scenery.sceneryDepth = true;
	scenery.drawenv.dfe = 0;
	DrawSplit(&scenery);
	CTR_TEST_CHECK(!s_depthEnabled, "offscreen feedback preserves its existing ordering");
	CTR_TEST_SECTION("partial precision and geometry-only mode retain flat clip depth");
	VERTTYPE xy[3][2] = {{1,2},{3,4},{5,6}};
	VERTTYPE *points[3] = {xy[0],xy[1],xy[2]};
	GrVertex vertices[3] = {0};
	g_config.pgxpMode = PGXP_MODE_PERSPECTIVE;
	NativeGpu_ApplyPgxp(vertices, points, 3, 0, 0);
	CTR_TEST_CHECK(vertices[0].sceneryDepth == 100 && vertices[2].w == 400, "complete scenery receives perspective depth");
	missingCorner = xy[1];
	NativeGpu_ApplyPgxp(vertices, points, 3, 0, 0);
	CTR_TEST_CHECK(vertices[0].sceneryDepth == 0 && vertices[2].sceneryDepth == 0, "one missing corner disables depth for the whole polygon");
	CTR_TEST_CHECK(vertices[0].w==0 && vertices[1].w==0 && vertices[2].w==0 && vertices[0].previousW==0,
	               "one missing corner also disables perspective and interpolation for every corner");
	missingCorner = NULL;
	g_config.pgxpMode = PGXP_MODE_GEOMETRY;
	NativeGpu_ApplyPgxp(vertices, points, 3, 0, 0);
	CTR_TEST_CHECK(vertices[0].sceneryDepth == 0 && vertices[2].sceneryDepth == 0, "geometry-only mode retains legacy clip depth");
	CTR_TEST_SECTION("second presentation grades the world before the HUD");
	NativeGpu_BeginPresentation();
	s_presentBatchCount = 2;
	s_presentBatches[0].splitCount = s_presentBatches[1].splitCount = 0;
	s_presentPaletteAfterBatch = 1;
	s_presentFillCount = 2;
	s_presentFills[0] = (NativePresentationFill){0, {0,296,512,120}, 12,34,56};
	s_presentFills[1] = (NativePresentationFill){1, {0,296,512,120}, 12,34,56};
	NativeGpu_ReplayPresentation();
	CTR_TEST_CHECK_EQ(s_fillOrder, 12, "ice background fills are replayed in order before their batches");
	CTR_TEST_CHECK(s_replayBindings == 2 && s_paletteBindings == 1,
	               "time-stop palette is replayed between world and UI batches");
	NativeGpu_BeginPresentation();
	CTR_TEST_CHECK_EQ(s_presentFillCount, 0, "no stale background clears on the next frame");
	GPUDrawSplit large = {0};
	large.startVertex = 70000;
	large.numVerts = 72000;
	CTR_TEST_CHECK(large.startVertex == 70000 && large.numVerts == 72000, "large batches retain their full vertex ranges");
	CTR_TEST_CHECK(s_presentPaletteAfterBatch == -1, "palette state cannot leak into the next frame");
	CTR_TEST_SECTION("Stream growth across a dense section");
	const u32 limit=MAX_VERTEX_BUFFER_SIZE*sizeof(GrVertex);
	CTR_TEST_CHECK(NativeRenderer_StreamCapacity(128)==65536,"small UI buffers keep their original page size");
	CTR_TEST_CHECK(NativeRenderer_StreamCapacity(80000*3*sizeof(GrVertex))>=100000*3*sizeof(GrVertex),
	               "a continuous climb in visible triangles can use the same store");
	CTR_TEST_CHECK(NativeRenderer_StreamCapacity(limit-1)==limit && NativeRenderer_StreamCapacity(limit)==limit,
	               "reserve stays inside the maximum supported stream");
	CTR_TEST_SECTION("Dense depth-ordered scenery retains more than 4096 state changes");
	ClearSplits();
	enum { DENSE_SPLIT_COUNT=5100 };
	for (int i=0; i<DENSE_SPLIT_COUNT; ++i)
	{
		AddSplit(false,(i&1)!=0,false);
		s_gpu.vertexIndex+=3;
	}
	CTR_TEST_CHECK(s_gpu.splitIndex==DENSE_SPLIT_COUNT && s_gpu.vertexIndex==3*DENSE_SPLIT_COUNT,
	               "a large field keeps all runs pending together");
	CTR_TEST_CHECK(s_gpu.splits[4096].startVertex==3*4095 && s_gpu.splits[4096].numVerts==3,
	               "the previous split limit does not wrap or truncate a run");
	CTR_TEST_SECTION("Opaque scenery batches retain primitive order and material changes");
	ClearSplits();
	for (unsigned j=0;j<3;j++)
	{
		batch[j].tpage=0x8033; batch[j].clut=j==0 ? 43 : 42;
		batch[j].vertices[0].u=10+j;
		batch[j].nextInBatch=j;
	}
	NativeSceneryPacket packet={0x02000000,0xf0000000,2};
	CTR_TEST_CHECK(ParsePrimitive((P_TAG *)&packet)==2 && s_gpu.vertexIndex==9, "one packet submits all three triangles");
	CTR_TEST_CHECK(s_gpu.vertexBuffer[0].u==12 && s_gpu.vertexBuffer[3].u==11 && s_gpu.vertexBuffer[6].u==10,
	               "triangle order matches AddPrim");
	CTR_TEST_CHECK(s_gpu.splitIndex==2 && s_gpu.splits[1].numVerts==6,"texture boundary starts a new split");
	ClearSplits();
	packet.code=(u32)NATIVE_FLAT_PACKET<<24;
	for (unsigned j=0;j<3;j++) { batch[j].clut=batch[j].tpage=0; }
	CTR_TEST_CHECK(ParsePrimitive((P_TAG *)&packet)==2 && s_gpu.vertexIndex==9 &&
	               s_gpu.splitIndex==1 && s_gpu.splits[1].sceneryDepth &&
	               s_gpu.splits[1].textureId==NativeRenderer_GetWhiteTexture(),
	               "flat mesh batches have depth and never sample a VRAM page");
	AddSplit(false,false,false);
	CTR_TEST_CHECK(s_gpu.splitIndex==2 && !s_gpu.splits[2].sceneryDepth,
	               "menu overlays following a mesh return to ordinary UI depth");
	CTR_TEST_SECTION("Indexed terrain retains order wherever projected footprints can overlap");
	NativeMeshPoint pts[4]={0};
	NativeMeshCorner attrs[4]={0};
	for (int i=0;i<4;i++)
	{
		pts[i]=(NativeMeshPoint){.x=50.f*i,.px=50.f*i,.z=100,.pz=96,.fogLo=0x3322,.fogHi=0x5511};
		attrs[i]=(NativeMeshCorner){((u32)i<<16)|0x5824,0x38a179};
	}
	testMesh=(NativeMeshData){.corners=attrs,.points=pts};
	s_drawMesh=&testMesh;
	GPUDrawSplit seq[4];
	for (int i=0;i<4;i++)
	{
		seq[i]=MakeSplit(512,216,99);
		seq[i].drawenv.dfe=true;
		seq[i].texFormat=TF_32_BIT_RGBA;
		seq[i].sceneryDepth=seq[i].mesh=true;
		seq[i].blendMode=(i&1) ? BM_ADD : BM_NONE;
		seq[i].startVertex=i*3;
		seq[i].numVerts=3;
		for (int j=0;j<3;j++) { s_meshRefs[i*3+j]=(NativeMeshRef){(u32)i,1u<<24}; }
	}
	GPUDrawSplit copy[4];
	memcpy(copy,seq,sizeof(seq));
	s_gpu.vertexIndex=12;
	GrVertex *stream=NULL;
	CTR_TEST_CHECK(NativeGpu_PackPresentation(copy,4,&stream)==2 && stream &&
	               copy[0].numVerts==6 && copy[1].numVerts==6 && copy[2].joined && copy[3].joined,
	               "disjoint solid and blended ranges form two contiguous draws");
	const NativeMeshRef *refs=(const NativeMeshRef *)stream;
	CTR_TEST_CHECK(refs && refs[0].corner==0 && refs[3].corner==2 && refs[6].corner==1 && refs[9].corner==3,
	               "each material retains its original internal order");
	const GrVertex expanded=NativeGpu_ExpandMeshVertex(s_meshRefs[6]);
	CTR_TEST_CHECK(expanded.x==100 && expanded.previousW==96 && expanded.sceneryDepth==50 &&
	               expanded.u==0x24 && expanded.v==0x58 && expanded.r==0x79 && expanded.fogRGBA==0x55113322u,
	               "capture fallback expands all visual attributes");
	pts[2].px=49.f;
	memcpy(copy,seq,sizeof(seq));
	NativeGpu_BatchScenery(copy,4,s_meshRefs);
	CTR_TEST_CHECK(!copy[2].joined,"previous endpoint overlap blocks reordering");
	pts[2].px=100.f;
	memcpy(copy,seq,sizeof(seq));
	copy[1].psxTexturedSemiTrans=true;
	NativeGpu_BatchScenery(copy,4,s_meshRefs);
	CTR_TEST_CHECK(!copy[2].joined && !copy[3].joined,"a two-pass surface is a hard barrier");
	memcpy(copy,seq,sizeof(seq));
	copy[2].drawenv.clip.x++;
	NativeGpu_BatchScenery(copy,4,s_meshRefs);
	CTR_TEST_CHECK(!copy[2].joined,"different viewports never batch");
	CTR_TEST_SECTION("Textured PSX two-pass primitives combine only when both views are disjoint");
	GrVertex footprints[12]={0};
	for (int i=0;i<4;i++)
	{
		seq[i].mesh=false;
		seq[i].sceneryDepth=false;
		seq[i].psxTexturedSemiTrans=true;
		seq[i].blendMode=BM_ADD;
		seq[i].texFormat=TF_8_BIT;
		for (int j=0;j<3;j++)
		{
			GrVertex *p=&footprints[3*i+j];
			p->x=p->previousX=50.f*i+j;
			p->w=p->previousW=100.f;
		}
	}
	memcpy(copy,seq,sizeof(seq));
	NativeGpu_BatchTwoPass(copy,4,footprints);
	CTR_TEST_CHECK(copy[0].numVerts==12 && copy[1].joined && copy[2].joined && copy[3].joined,
	               "four disjoint two-pass ranges combine in the recorded stream");
	footprints[3].previousX=0;
	memcpy(copy,seq,sizeof(seq));
	NativeGpu_BatchTwoPass(copy,4,footprints);
	CTR_TEST_CHECK(copy[0].numVerts==3 && !copy[1].joined && copy[1].numVerts==9,
	               "motion crossing an earlier primitive starts a new group");
	footprints[3].previousX=50;
	memcpy(copy,seq,sizeof(seq));
	copy[1].drawenv.clip.y++;
	copy[2].blendMode=BM_NONE;
	NativeGpu_BatchTwoPass(copy,4,footprints);
	CTR_TEST_CHECK(!copy[1].joined && !copy[2].joined && !copy[3].joined,
	               "clip and blend changes split two-pass groups");
	memcpy(copy,seq,sizeof(seq));
	copy[1].drawenv.dfe=false;
	copy[3].textureId++;
	NativeGpu_BatchTwoPass(copy,4,footprints);
	CTR_TEST_CHECK(!copy[1].joined && !copy[2].joined && !copy[3].joined,
	               "offscreen writes and texture changes split two-pass groups");
	NativeGpu_ReleasePresentation();
	CTR_TEST_CHECK(!s_presentScratch && !s_presentScratchCapacity && !s_presentBatchCount,
	               "renderer shutdown releases retained CPU upload storage");
	return CtrTest_Summary();
}
