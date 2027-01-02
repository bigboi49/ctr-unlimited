#include <platform.h>
#include <platform/custom-tracks/native_track_hazards.h>
#include <platform/graphics/native_scenery.h>

#include <macros.h>

#include "platform/native_audio.h"
#include "platform/native_glad.h"
#include "platform/native_gpu.h"
#include "platform/native_input.h"
#include "platform/config/native_config.h"
#include "platform/native_log.h"
#include "platform/native_perf.h"
#include "platform/native_renderer.h"
#include "platform/graphics/native_render_scale.h"
#include "platform/native_replay_scheduler.h"
#include "platform/native_savestate.h"

#include <SDL3/SDL.h>
#include <platform/native_folder_dialog.h>
#include <platform/custom-content/native_content_patch.h>
#include <SDL3/SDL_main.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

SDL_Window *g_window = NULL;

int NativeTextEdit_BeginForGame(const char *initial, size_t maxBytes)
{
	return NativeTextEdit_Begin(g_window, initial, maxBytes);
}
int g_dbg_polygonSelected = 0;

static char s_folderDialogPath[1024];
static SDL_AtomicInt s_folderDialogResult;

static void SDLCALL NativeFolderDialog_Callback(void *userdata, const char *const *files, int filter)
{
	(void)userdata;
	(void)filter;
	int result = NATIVE_FOLDER_DIALOG_ERROR;
	if (files != NULL)
	{
		if (files[0] == NULL)
		{
			result = NATIVE_FOLDER_DIALOG_CANCELLED;
		}
		else if (strlen(files[0]) < sizeof(s_folderDialogPath))
		{
			strcpy(s_folderDialogPath, files[0]);
			result = NATIVE_FOLDER_DIALOG_SELECTED;
		}
	}
	SDL_SetAtomicInt(&s_folderDialogResult, result);
}

int NativeFolderDialog_Open(void)
{
	if (g_window == NULL)
	{
		return 0;
	}
	s_folderDialogPath[0] = '\0';
	SDL_SetAtomicInt(&s_folderDialogResult, NATIVE_FOLDER_DIALOG_PENDING);
	SDL_ShowOpenFolderDialog(NativeFolderDialog_Callback, NULL, g_window, NULL, false);
	return 1;
}

enum NativeFolderDialogResult NativeFolderDialog_Result(void)
{
	return (enum NativeFolderDialogResult)SDL_GetAtomicInt(&s_folderDialogResult);
}

int NativeFileDialog_OpenPatch(void)
{
	static const SDL_DialogFileFilter filters[] = {{"Xdelta patch", "xdelta"}};
	if (g_window == NULL)
	{
		return 0;
	}
	s_folderDialogPath[0] = '\0';
	SDL_SetAtomicInt(&s_folderDialogResult, NATIVE_FOLDER_DIALOG_PENDING);
	SDL_ShowOpenFileDialog(NativeFolderDialog_Callback, NULL, g_window, filters, 1, NULL, false);
	return 1;
}

const char *NativeFolderDialog_Path(void)
{
	return s_folderDialogPath;
}

extern int g_cfg_bilinearFiltering;
extern int g_dbg_emulatorPaused;
extern int g_dbg_texturelessMode;
extern int g_dbg_wireframeMode;
extern int g_windowHeight;
extern int g_windowWidth;

#define HOST_ALT_LEFT  (1 << 0)
#define HOST_ALT_RIGHT (1 << 1)
global_variable int s_hostAltKeyState = 0;
global_variable int s_platformInitialized = 0;
global_variable int s_platformBeginScene = 0;
static int s_platformPresentationPhase;
global_variable int s_pinnedVramDisplayFrames = 0;
global_variable int s_pinnedVramDisplayCustomRect = 0;
global_variable int s_pinnedVramDisplayX = 0;
global_variable int s_pinnedVramDisplayY = 0;
global_variable int s_pinnedVramDisplayW = 0;
global_variable int s_pinnedVramDisplayH = 0;
#define NATIVE_FPS_REPORT_FRAME_WINDOW 2000
global_variable int s_fpsFrameCount = 0;
global_variable u64 s_fpsLastCounter = 0;

internal void Platform_CalcFPS(void)
{
#if defined(CTR_INTERNAL)
	const u64 freq = SDL_GetPerformanceFrequency();
	const u64 now = SDL_GetPerformanceCounter();

	if (freq == 0)
	{
		return;
	}

	if (s_fpsLastCounter == 0)
	{
		s_fpsLastCounter = now;
		s_fpsFrameCount = 0;
		return;
	}

	s_fpsFrameCount++;
	if (s_fpsFrameCount < NATIVE_FPS_REPORT_FRAME_WINDOW)
	{
		return;
	}

	if (now > s_fpsLastCounter)
	{
		const f64 elapsedSeconds = (f64)(now - s_fpsLastCounter) / (f64)freq;
		const f64 fps = (f64)s_fpsFrameCount / elapsedSeconds;

		Platform_Log(NATIVE_LOG_PREFIX "FPS: %.2f (last %d frames)\n", fps, s_fpsFrameCount);
	}

	s_fpsFrameCount = 0;
	s_fpsLastCounter = now;
#endif
}

internal void Platform_GetWindowName(const char *appName, char *buffer, size_t bufferSize)
{
#if defined(CTR_INTERNAL) && !defined(CTR_PORTABLE_RELEASE)
	snprintf(buffer, bufferSize, "%s | Internal", appName);
#else
	snprintf(buffer, bufferSize, "%s", appName);
#endif
}

internal void Platform_HandleWindowResize(int width, int height)
{
	g_windowWidth = width;
	g_windowHeight = height;
	NativeRenderer_ResetDevice();
}

internal void Platform_UpdateCursorVisibility(void)
{
	if (g_window == NULL)
	{
		return;
	}

	if ((SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN) != 0)
	{
		SDL_HideCursor();
	}
	else
	{
		SDL_ShowCursor();
	}
}

internal void Platform_HandleFullscreenToggle(void)
{
	bool fullscreen = (SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN) != 0;

	g_config.fullscreen = !fullscreen;
	SDL_SetWindowFullscreen(g_window, g_config.fullscreen);
	SDL_GetWindowSize(g_window, &g_windowWidth, &g_windowHeight);
	Platform_UpdateCursorVisibility();
	NativeRenderer_ResetDevice();
	NativeConfig_Save();
}

internal void Platform_UpdateHostAltKeyState(const s32 key, const s8 down)
{
	s32 altKeyBit = 0;

	if (key == SDL_SCANCODE_LALT)
	{
		altKeyBit = HOST_ALT_LEFT;
	}
	else if (key == SDL_SCANCODE_RALT)
	{
		altKeyBit = HOST_ALT_RIGHT;
	}

	if (altKeyBit == 0)
	{
		return;
	}

	if (down != 0)
	{
		s_hostAltKeyState |= altKeyBit;
	}
	else
	{
		s_hostAltKeyState &= ~altKeyBit;
	}
}

#if defined(CTR_INTERNAL)
static void Platform_SaveView(int index)
{
	char name[600];
	const struct NativeLaunchOptions *launch = NativeLaunch_Get();
	const char *prefix = launch->twinProof[0] ? launch->twinProof :
        launch->validationSplit ? launch->validationPrefix : launch->benchmarkPrefix;
	snprintf(name, sizeof(name), "%s-%02d.bmp", prefix, index);
	int w = g_windowWidth, h = g_windowHeight;
	if (w < 1 || h < 1 || w > 8192 || h > 8192) { return; }
	// Scenery shots use a centre crop. HUD inspection needs both screen edges.
	const bool hud = launch->captureHud || launch->twinProof[0];
	int viewHeight = hud || h < w * 9 / 16 ? h : w * 9 / 16;
	int viewWidth = hud ? w : viewHeight * 4 / 3;
	SDL_Surface *frame = SDL_CreateSurface(viewWidth,viewHeight,SDL_PIXELFORMAT_BGRA32);
	if (!frame) { return; }
	glReadPixels((w-viewWidth)/2,(h-viewHeight)/2,viewWidth,viewHeight,GL_BGRA,GL_UNSIGNED_BYTE,frame->pixels);
	for (int y = 0; y < viewHeight; ++y)
		for (int x = 0; x < viewWidth; ++x)
			((u8 *)frame->pixels)[y*frame->pitch+x*4+3]=255;
	SDL_FlipSurface(frame,SDL_FLIP_VERTICAL);
	SDL_SaveBMP(frame,name);
	SDL_DestroySurface(frame);
}

internal void Platform_TakeScreenshot(void)
{
	u8 *pixels = (u8 *)malloc(g_windowWidth * g_windowHeight * 4);

	glReadPixels(0, 0, g_windowWidth, g_windowHeight, GL_BGRA, GL_UNSIGNED_BYTE, pixels);

	SDL_Surface *surface = SDL_CreateSurfaceFrom(g_windowWidth, g_windowHeight, SDL_PIXELFORMAT_BGRA8888, pixels, g_windowWidth * 4);

	SDL_SaveBMP(surface, "SCREENSHOT.BMP");
	SDL_DestroySurface(surface);

	free(pixels);
}
#endif

internal void Platform_HandleKey(int key, char down)
{
	if (down == 0)
	{
		SubmitName_UseKeyboard(0);
	}
	else
	{
		SubmitName_UseKeyboard(key);
	}

#ifdef CTR_INTERNAL
	if (!down)
	{
		switch (key)
		{
		case SDL_SCANCODE_F1:
			g_dbg_wireframeMode ^= 1;
			Platform_LogWarn(NATIVE_LOG_PREFIX "wireframe mode: %d\n", g_dbg_wireframeMode);
			break;

		case SDL_SCANCODE_UP:
		case SDL_SCANCODE_DOWN:
			if (g_dbg_emulatorPaused)
			{
				g_dbg_polygonSelected += (key == SDL_SCANCODE_UP) ? 3 : -3;
			}
			break;
		case SDL_SCANCODE_F9:
			if (NativeReplayScheduler_RequestStart() != 0)
			{
				break;
			}
			break;
		case SDL_SCANCODE_F10:
			NativeReplayScheduler_RequestStop();
			break;
		case SDL_SCANCODE_F7:
			Platform_LogWarn(NATIVE_LOG_PREFIX "saving VRAM.TGA\n");
			NativeRenderer_SaveVRAM("VRAM.TGA", 0, 0, VRAM_WIDTH, VRAM_HEIGHT, 1);
			break;
		case SDL_SCANCODE_F12:
			Platform_LogWarn(NATIVE_LOG_PREFIX "Saving screenshot...\n");
			Platform_TakeScreenshot();
			break;
		case SDL_SCANCODE_F3:
			// Debug toggle for the same option the menu edits; the per-frame
			// sync in Platform_BeginFrame pushes it into the renderer.
			g_config.textureFiltering = !g_config.textureFiltering;
			Platform_LogWarn(NATIVE_LOG_PREFIX "filtering mode: %d\n", g_config.textureFiltering ? 1 : 0);
			break;
		case SDL_SCANCODE_F5:
			NativeSaveState_RequestSave();
			break;
		case SDL_SCANCODE_F8:
			NativeSaveState_RequestLoad();
			break;
		}
	}
#endif
}

void Platform_Init(const char *title, int width, int height)
{
	char windowName[128];

	Platform_LogInit(title);
	Platform_GetWindowName(title, windowName, sizeof(windowName));

	Platform_Log(NATIVE_LOG_PREFIX "Initialising platform\n");

	if (SDL_Init(SDL_INIT_VIDEO) == 0)
	{
		Platform_LogError(NATIVE_LOG_PREFIX "Failed to initialise SDL\n");
		Platform_LogShutdown();
		return;
	}

	s_platformInitialized = 1;

	if (!NativeRenderer_InitialiseRender(windowName, width, height, g_config.fullscreen))
	{
		Platform_LogError(NATIVE_LOG_PREFIX "Failed to initialise window\n");
		Platform_Shutdown();
		return;
	}

	if (!NativeRenderer_InitialisePSX())
	{
		Platform_LogError(NATIVE_LOG_PREFIX "Failed to initialise PSX renderer state\n");
		Platform_Shutdown();
		return;
	}

	atexit(Platform_Shutdown);
	Platform_UpdateCursorVisibility();
	Platform_InputInit();
}

static void Platform_FinishEndpoint(void);

void Platform_Shutdown(void)
{
	if (s_platformInitialized == 0)
	{
		return;
	}

	Platform_FinishEndpoint();
	s_platformInitialized = 0;
#if defined(CTR_INTERNAL)
	NativeRenderer_FinishGpuMeasurements();
	NativePerf_Shutdown();
	NativeContentPatch_Shutdown();
	NativeReplayScheduler_Shutdown();
#endif
	Platform_InputShutdown();
	NativeAudio_Shutdown();
	NativeRenderer_Shutdown();

	if (g_window != NULL)
	{
		SDL_DestroyWindow(g_window);
		g_window = NULL;
	}

	SDL_Quit();

	Platform_LogShutdown();
}

// The completed endpoint stays in the GL back buffer. Work on the next
// tick's CPU scenery can overlap the display interval. No timer or game
// callbacks run here, and no framebuffer is retained across another blit.
static u64 s_endpointDue, s_pacingOffset, s_midpointStamp;
static void Platform_PaceScenery(void);

static void Platform_FinishEndpoint(void)
{
	if (s_endpointDue)
	{
		s_endpointDue = 0;
		NativeRenderer_SwapWindow();
		Platform_CalcFPS();
		NativePresentation_Presented(2);
	}
}

void Platform_SceneryCheckpoint(void)
{
	if (s_endpointDue && SDL_GetPerformanceCounter() >= s_endpointDue)
	{
		Platform_FinishEndpoint();
	}
}

void Platform_BeginFrame(void)
{
	Platform_SceneryCheckpoint();
	NativePresentation_BeginFrame(sdata->gGT);
	NativeScenery_SetClock(sdata->gGT->elapsedEventTime, TrackHazards_Stage(sdata->gGT));
	NativeGpu_BeginPresentation();
	if (!NativePresentation_Active() || g_config.fullscreen != ((SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN) != 0))
	{
		Platform_FinishEndpoint();
		s_pacingOffset = 0;
	}
	// Keep the renderer's live filtering flag synchronized with the persisted option.
	g_cfg_bilinearFiltering = g_config.textureFiltering ? 1 : 0;

	// Sync g_config.fullscreen with actual window state.
	bool isFullscreen = (SDL_GetWindowFlags(g_window) & SDL_WINDOW_FULLSCREEN) != 0;
	if (g_config.fullscreen != isFullscreen)
	{
		SDL_SetWindowFullscreen(g_window, g_config.fullscreen);
		SDL_GetWindowSize(g_window, &g_windowWidth, &g_windowHeight);
		Platform_UpdateCursorVisibility();
		NativeRenderer_ResetDevice();
	}
}

int Platform_BeginScene(void)
{
	if (s_platformBeginScene)
	{
		return 0;
	}

	NativePerf_BeginScope(NATIVE_PERF_BUCKET_PLATFORM_BEGIN_SCENE);
	// Retail VSync/draw-sync still paces gameplay; this option synchronizes
	// presentation to the host display independently.
	// No swap occurs during validation without presentation. Asking the
	// driver to reset its interval every tick can still block on the display.
	if (!NativeLaunch_Get()->validationNoPresent)
	{
		NativeRenderer_UpdateSwapIntervalState(g_config.vsync ? 1 : 0);
	}

	NativeRenderer_BeginScene();

	if (activeDrawEnv.isbg)
	{
		const RECT16 clipenv = activeDrawEnv.clip;
		const u8 r = activeDrawEnv.r0;
		const u8 g = activeDrawEnv.g0;
		const u8 b = activeDrawEnv.b0;

		NativeRenderer_Clear(clipenv.x, clipenv.y, clipenv.w, clipenv.h, r, g, b);
	}

	s_platformBeginScene = 1;

	Platform_LogFlush();

	NativePerf_EndScope(NATIVE_PERF_BUCKET_PLATFORM_BEGIN_SCENE);
	return 1;
}

#include "native_twin_check.c"

void Platform_EndScene(void)
{
	if (!s_platformBeginScene)
	{
		return;
	}

	NativePerf_BeginScope(NATIVE_PERF_BUCKET_PLATFORM_END_SCENE);
	s_platformBeginScene = 0;

	Platform_FinishEndpoint();
	NativeRenderer_EndScene();

	if (s_pinnedVramDisplayFrames > 0)
	{
		if (s_pinnedVramDisplayCustomRect)
		{
			NativeRenderer_PresentVRAMRect4x3(s_pinnedVramDisplayX, s_pinnedVramDisplayY, s_pinnedVramDisplayW, s_pinnedVramDisplayH);
		}
		else
		{
			NativeRenderer_PresentVRAMDisplay();
		}
		NativeRenderer_EndGpuFrame();
		NativeRenderer_SwapWindow();
		s_pinnedVramDisplayFrames--;
		if (s_pinnedVramDisplayFrames <= 0)
		{
			s_pinnedVramDisplayCustomRect = 0;
		}
		NativePerf_EndScope(NATIVE_PERF_BUCKET_PLATFORM_END_SCENE);
		return;
	}

	// Only the game tick's endpoint belongs in the next VRAM seed. Publishing
	// the interpolated picture as well double-blends reflective surfaces.
	// Original resolution still needs its intermediate VRAM scanout.
	if (s_platformPresentationPhase != 1 || !NativePresentation_Active() || !NativeRenderer_UsesDirectPresent())
		NativeRenderer_StoreFrameBuffer(activeDispEnv.disp.x, activeDispEnv.disp.y, activeDispEnv.disp.w, activeDispEnv.disp.h);
	if (NativeRenderer_UsesDirectPresent())
	{
		// Render-scale modes other than Original: the PSX-sized VRAM copy above
		// keeps every feedback effect fed, but the presented image comes
		// straight from the scaled main target instead of the 15-bit VRAM
		// roundtrip. The pinned VRAM-display paths earlier in this function
		// deliberately keep presenting VRAM: their content exists only there.
		NativeRenderer_PresentMainRenderTarget();
	}
	else
	{
		NativeRenderer_PresentVRAMRect(activeDispEnv.disp.x, activeDispEnv.disp.y, activeDispEnv.disp.w, activeDispEnv.disp.h);
	}
	// Optional paired captures for comparing the two presentations of
	// the same game tick. Never read pixels during normal play.
    if (NativeLaunch_Get()->twinCheck && s_platformPresentationPhase==1)
    {
        Platform_TwinCheck();
    }
    else if (NativeLaunch_Get()->twinProof[0] && s_platformPresentationPhase==1)
    {
        static int frames,waiting;
        ++waiting;
        if (waiting==470 && !g_twin.garage && !g_twin.racing)
        {
            Platform_SaveView(0);
            Platform_LogWarn("[Twin Turbo] Awaiting preview, crew=%d, stage=%d, mode=%x\n",g_twin.crew,sdata->Loading.stage,GAME_TRACKER->gameMode1);
        }
        // Bound the load wait independently of the requested camera tour.
        const int tourLength=NativeLaunch_Get()->twinTour ? 25+TWIN_BODIES*60 : 0;
        if (waiting>1000+tourLength) { Platform_LogWarn("[Twin Turbo] Camera timeout\n"); exit(1); }
        if (g_twin.garage || g_twin.racing)
        {
            ++frames;
            if (NativeLaunch_Get()->twinTour && g_twin.garage)
            {
                if (frames>25)
                {
                    g_twin.proofFrame=frames-25;
                    if ((frames-25)%10==0) { Platform_SaveView(frames-25); }
                    if (frames>=tourLength) { exit(0); }
                }
            }
            else if (g_twin.garage)
            {
                if (frames==38 || frames==102 || frames==192 || frames==297) { Platform_SaveView(frames); }
                if (frames==300) { exit(0); }
            }
            else
            {
                if (frames==82 || frames==146 || frames==207) { Platform_SaveView(frames); }
                if (frames==211) { exit(0); }
            }
        }
    }
	static int endpointView = -1;
	if (s_captureRouteView >= 0)
	{
		Platform_SaveView(s_captureRouteView);
		if (s_platformPresentationPhase == 1 && NativePresentation_Active() && SDL_getenv("CTR_CAPTURE_ENDPOINTS"))
			endpointView = s_captureRouteView;
		s_captureRouteView = -1;
	}
	else if (endpointView >= 0 && s_platformPresentationPhase == 2)
	{
		Platform_SaveView(100 + endpointView);
		endpointView = -1;
	}
	NativeRenderer_EndGpuFrame();
	if (s_platformPresentationPhase && NativePresentation_Active())
	{
		// Submit GPU work before waiting; otherwise the driver may defer it
		// until SwapWindow and miss the display deadline despite a fast CPU.
		NativeRenderer_FlushPresentation();
		Platform_WaitUntilVBlank(NativePresentation_VBlankTarget(s_platformPresentationPhase));
		Platform_PaceScenery();
		if (s_endpointDue)
		{
			NativePerf_EndScope(NATIVE_PERF_BUCKET_PLATFORM_END_SCENE);
			return;
		}
	}
	NativeRenderer_SwapWindow();
	NativePerf_EndScope(NATIVE_PERF_BUCKET_PLATFORM_END_SCENE);
}

// NOTE(aalhendi): Frame timing is handled by VSync() in the platform layer,
// matching PS1 hardware behavior. Platform_EndFrame only does buffer swap + FPS.
void Platform_EndFrame(void)
{
	NativePerf_BeginScope(NATIVE_PERF_BUCKET_PLATFORM_END_FRAME);
	s_platformPresentationPhase=1;
	Platform_EndScene();
	Platform_CalcFPS();
	NativePresentation_Presented(NativePresentation_Active() ? 1 : 0);
	if (NativePresentation_Active())
	{
		// One more host VBlank, with no extra game/menu/audio update. HOWL and
		// input still receive their normal two VBlank callbacks per game tick.
		s_platformPresentationPhase=2;
		Platform_BeginScene();
		NativeGpu_ReplayPresentation();
		NativePresentation_QueueEndpoint();
		Platform_EndScene();
		if (!s_endpointDue)
		{
			Platform_CalcFPS();
			NativePresentation_Presented(2);
		}
		// RenderSubmit ran before the two presentation waits. Preserve the
		// retail next-frame animation clock, sampled after both VBlanks.
		GAME_TRACKER->frameTimer_notPaused = GAME_TRACKER->frameTimer_VsyncCallback;
	}
	s_platformPresentationPhase=0;
	NativePerf_EndScope(NATIVE_PERF_BUCKET_PLATFORM_END_FRAME);
}

void Platform_PresentVRAMDisplay(void)
{
	Platform_PinVRAMDisplayFrames(1);
	Platform_BeginScene();
	Platform_EndFrame();
}

void Platform_PinVRAMDisplayFrames(int frameCount)
{
	if (frameCount > s_pinnedVramDisplayFrames)
	{
		s_pinnedVramDisplayFrames = frameCount;
		s_pinnedVramDisplayCustomRect = 0;
	}
}

void Platform_PinVRAMDisplayRect4x3(int x, int y, int w, int h, int frameCount)
{
	if ((frameCount <= 0) || (w <= 0) || (h <= 0))
	{
		return;
	}

	s_pinnedVramDisplayX = x;
	s_pinnedVramDisplayY = y;
	s_pinnedVramDisplayW = w;
	s_pinnedVramDisplayH = h;
	s_pinnedVramDisplayFrames = frameCount;
	s_pinnedVramDisplayCustomRect = 1;
}

void Platform_PollHostEvents(void)
{
	SDL_Event event;

	while (SDL_PollEvent(&event))
	{
		if (NativeTextEdit_HandleEvent(&event))
		{
			if (event.type == SDL_EVENT_KEY_UP) { Platform_HandleKey(event.key.scancode, 0); }
			continue;
		}
		switch (event.type)
		{
		case SDL_EVENT_GAMEPAD_ADDED:
			Platform_InputControllerAdded(event.gdevice.which);
			break;
		case SDL_EVENT_GAMEPAD_REMOVED:
			Platform_InputControllerRemoved(event.gdevice.which);
			break;
		case SDL_EVENT_QUIT:
			exit(0);
			break;
		case SDL_EVENT_WINDOW_RESIZED:
			Platform_HandleWindowResize(event.window.data1, event.window.data2);
			break;
		case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
		case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
			Platform_UpdateCursorVisibility();
			break;
		case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
			exit(0);
			break;
		case SDL_EVENT_KEY_DOWN:
		case SDL_EVENT_KEY_UP:
		{
			int key = event.key.scancode;
			char down = (event.type == SDL_EVENT_KEY_UP) ? 0 : 1;

			Platform_UpdateHostAltKeyState(key, down);

#ifdef CTR_INTERNAL
			// Require a deliberate chord. A bare key release can arrive when
			// the preview window gains focus from the track editor.
			if (key == SDL_SCANCODE_F2 && down && !event.key.repeat && (event.key.mod & SDL_KMOD_CTRL))
			{
				g_dbg_texturelessMode ^= 1;
				Platform_LogWarn(NATIVE_LOG_PREFIX "textureless mode: %d (Ctrl+F2)\n", g_dbg_texturelessMode);
				break;
			}
#endif

			if (key == SDL_SCANCODE_F11)
			{
				if ((down != 0) && (event.key.repeat == 0))
				{
					Platform_HandleFullscreenToggle();
				}
				break;
			}

			if (key == SDL_SCANCODE_RETURN)
			{
				if ((s_hostAltKeyState != 0) && (down != 0) && (event.key.repeat == 0))
				{
					Platform_HandleFullscreenToggle();
				}
				break;
			}

			if (key == SDL_SCANCODE_RSHIFT)
			{
				key = SDL_SCANCODE_LSHIFT;
			}
			else if (key == SDL_SCANCODE_RCTRL)
			{
				key = SDL_SCANCODE_LCTRL;
			}
			else if (key == SDL_SCANCODE_RALT)
			{
				key = SDL_SCANCODE_LALT;
			}

			if ((key == SDL_SCANCODE_F4 || key == SDL_SCANCODE_F6) && (down == 0))
			{
#ifdef CTR_INTERNAL
				// Assignment is owned by the controls module and editable in the
				// options menu, so these only report what it resolved.
				Platform_InputLogAssignment();
#endif
				break;
			}

			if (down && !event.key.repeat &&
			    (key == SDL_SCANCODE_TAB || key == SDL_SCANCODE_PAGEUP || key == SDL_SCANCODE_PAGEDOWN || key == SDL_SCANCODE_HOME ||
			     key == SDL_SCANCODE_LEFTBRACKET || key == SDL_SCANCODE_RIGHTBRACKET || key == SDL_SCANCODE_BACKSLASH || key == SDL_SCANCODE_INSERT))
			{
				enum SpectatorCommand command = key == SDL_SCANCODE_INSERT                                        ? SPECTATOR_VIEW
				                                : key == SDL_SCANCODE_TAB                                       ? SPECTATOR_TOGGLE
				                                : (key == SDL_SCANCODE_HOME || key == SDL_SCANCODE_BACKSLASH)     ? SPECTATOR_AUTO
				                                : (key == SDL_SCANCODE_PAGEUP || key == SDL_SCANCODE_LEFTBRACKET) ? SPECTATOR_PREVIOUS
				                                                                                                  : SPECTATOR_NEXT;
				if (CAM_Spectator_Command(command))
				{
					break;
				}
			}
			Platform_HandleKey(key, down);
			break;
		}
		}
	}
}

int Platform_PollInput(void)
{
	Platform_PollHostEvents();
	Platform_InputUpdate();
	return 1;
}

int NikoGetEnterKey(void)
{
	const bool *kb = SDL_GetKeyboardState(NULL);
	return (kb && kb[SDL_SCANCODE_RETURN]) ? 1 : 0;
}

// NOTE(aalhendi): VSyncCallback uses the PSX facade, but native owns the VBlank
// clock that emits the registered callback.
// NOTE(aalhendi): Native paces VBlank from PS1 NTSC video timing instead of
// rounded 60Hz. PSX-SPX lists NTSC as 263 scanlines/frame and about 3413 video
// cycles/scanline. With the NTSC GPU clock used here, this is ~59.817Hz, making
// VSync(2) roughly 29.909 FPS. This affects host wall pacing; game state still
// advances from emitted VBlank counts and retail RCNT1 ticks.
#define NATIVE_VBLANK_GPU_CYCLES 897619ull // 3413 * 263
#define NATIVE_GPU_CLOCK_HZ      53693175ull
#define NATIVE_VSYNC_CATCHUP_MAX 8
// NOTE(aalhendi): SDL_DelayPrecise handles most of the wait; the final window
// spins against SDL's performance counter so pacing follows the VBlank target.
#define NATIVE_VSYNC_SPIN_US     200

global_variable u64 s_nextVBlankCounter = 0;
global_variable u64 s_vblankRemainder = 0;
global_variable int s_nativeVBlankCount = 0;

static void Platform_PaceScenery(void)
{
	// Keep both swaps spaced on native levels and scenery-heavy imports.
	// A late endpoint can swap during CPU work on the next tick.
	// Never wait for it on the game clock or issue an extra VBlank.
	if (g_config.vsync || NativeLaunch_Get()->validationFast)
	{
		s_pacingOffset = 0;
		return;
	}
	const u64 freq = SDL_GetPerformanceFrequency();
	const u64 period = freq * NATIVE_VBLANK_GPU_CYCLES / NATIVE_GPU_CLOCK_HZ;
	const u64 target = s_nextVBlankCounter - period;
	const u64 now = SDL_GetPerformanceCounter();
	if (s_platformPresentationPhase == 1)
	{
		s_midpointStamp = now;
		if (s_nativeVBlankCount != NativePresentation_VBlankTarget(1))
		{
			// Both callbacks may have run during a long scene submission.
			// Keep the ordinary endpoint handoff in that case. Swapping
			// it now would show the midpoint for only the replay time,
			// followed by a whole CPU frame with no new image.
			s_pacingOffset = period * 3 / 4;
			return;
		}
		const u64 late = now > target ? now - target : 0;
		// Pick up demand quickly, then decay without introducing oscillation.
		s_pacingOffset = s_pacingOffset * 15 / 16;
		if (late > s_pacingOffset) { s_pacingOffset = late; }
		if (s_pacingOffset > period * 3 / 4) { s_pacingOffset = period * 3 / 4; }
		if (s_pacingOffset < freq / 500) { s_pacingOffset = 0; }
		if (target + s_pacingOffset > now)
		{
			SDL_DelayPrecise((target + s_pacingOffset - now) * 1000000000ull / freq);
			s_midpointStamp = SDL_GetPerformanceCounter();
		}
	}
	// Short delays fit inside early game logic, before the next safe
	// swap opportunity. Stay on the VBlank schedule for those frames.
	else if (s_pacingOffset && s_midpointStamp + period > now + freq / 4000)
	{
		s_endpointDue = s_midpointStamp + period;
	}
}

internal u64 Native_CounterFromMicroseconds(u64 freq, u64 microseconds)
{
	return (freq * microseconds) / 1000000;
}

internal void Native_AdvanceVBlankTarget(void)
{
	const u64 freq = SDL_GetPerformanceFrequency();
	// counter ticks per vblank = freq * (897619 / 53693175) sec, kept exact with a
	// running remainder. freq*897619 fits u64 for any realistic QPC frequency.
	const u64 numer = freq * NATIVE_VBLANK_GPU_CYCLES;

	s_nextVBlankCounter += numer / NATIVE_GPU_CLOCK_HZ;
	s_vblankRemainder += numer % NATIVE_GPU_CLOCK_HZ;
	if (s_vblankRemainder >= NATIVE_GPU_CLOCK_HZ)
	{
		s_nextVBlankCounter++;
		s_vblankRemainder -= NATIVE_GPU_CLOCK_HZ;
	}
}

internal void Native_EnsureVBlankTarget(void)
{
	const u64 now = SDL_GetPerformanceCounter();

	if (s_nextVBlankCounter == 0)
	{
		s_nextVBlankCounter = now;
		s_vblankRemainder = 0;
		Native_AdvanceVBlankTarget();
	}
}

internal void Native_WaitUntilVBlankTarget(void)
{
	if (NativeLaunch_Get()->validationFast) { return; }
	const u64 freq = SDL_GetPerformanceFrequency();
	const u64 spinWindow = Native_CounterFromMicroseconds(freq, NATIVE_VSYNC_SPIN_US);

	NativePerf_BeginScope(NATIVE_PERF_BUCKET_VSYNC_WAIT);
	while (1)
	{
		const u64 now = SDL_GetPerformanceCounter();

		if (now >= s_nextVBlankCounter)
		{
			NativePerf_EndScope(NATIVE_PERF_BUCKET_VSYNC_WAIT);
			return;
		}

		u64 remaining = s_nextVBlankCounter - now;
		if (remaining <= spinWindow)
		{
			// NOTE(penta3): OS sleeps can wake late. Sleep while safely far from
			// the VBlank target (high-res waitable timer), then spin only this
			// final small window so the native VBlank emitter is paced by our
			// clock, not the OS scheduler.
			while (SDL_GetPerformanceCounter() < s_nextVBlankCounter)
			{
			}

			NativePerf_EndScope(NATIVE_PERF_BUCKET_VSYNC_WAIT);
			return;
		}

		u64 sleepUs = ((remaining - spinWindow) * 1000000) / freq;
		if (sleepUs > 0)
		{
			// Cross-platform precise sleep: SDL_DelayPrecise uses the best per-OS
			// primitive (Win32 high-res waitable timer, Linux clock_nanosleep) and
			// yields the CPU instead of busy-waiting. Waking slightly late is safe:
			// the vblank schedule is absolute, so no drift accumulates and the loop
			// re-checks against the target.
			SDL_DelayPrecise(sleepUs * 1000ull);
		}
	}
}

internal void Native_EmitVBlank(void)
{
	NativeRCnt_EmitVBlank();

	if (vsync_callback != NULL)
	{
		vsync_callback();
	}

	NativeAudio_StepVBlank();
	s_nativeVBlankCount++;
}

internal int Native_CatchUpDueVBlanks(void)
{
	if (NativeLaunch_Get()->validationFast) { return 0; }
	int emittedVBlanks = 0;

	Native_EnsureVBlankTarget();

	// NOTE(aalhendi): Native host stalls can be much longer than retail frame
	// stalls, for example during window dragging or a debugger break. Replay a few
	// late VBlanks normally, but rebase pathological stalls instead of bursting
	// many callbacks into one host frame.
	{
		const u64 now = SDL_GetPerformanceCounter();

		if (now >= s_nextVBlankCounter)
		{
			const u64 freq = SDL_GetPerformanceFrequency();
			const u64 step = (freq * NATIVE_VBLANK_GPU_CYCLES) / NATIVE_GPU_CLOCK_HZ;
			const u64 dueApprox = ((now - s_nextVBlankCounter) / step) + 1;

			if (dueApprox > NATIVE_VSYNC_CATCHUP_MAX)
			{
				s_nextVBlankCounter = now;
				s_vblankRemainder = 0;
				Native_AdvanceVBlankTarget();
				return 0;
			}
		}
	}

	while (SDL_GetPerformanceCounter() >= s_nextVBlankCounter)
	{
		const u64 now = SDL_GetPerformanceCounter();

		Native_EmitVBlank();
		emittedVBlanks++;

		if (emittedVBlanks >= NATIVE_VSYNC_CATCHUP_MAX)
		{
			// NOTE(aalhendi): Keep normal late frames faithful, but rebase if the
			// due count grew past the cap while we were replaying.
			s_nextVBlankCounter = now;
			s_vblankRemainder = 0;
			Native_AdvanceVBlankTarget();
			break;
		}

		Native_AdvanceVBlankTarget();
	}

	return emittedVBlanks;
}

internal void Native_WaitAndEmitVBlank(void)
{
	Native_EnsureVBlankTarget();
	Native_WaitUntilVBlankTarget();
	Native_EmitVBlank();
	Native_AdvanceVBlankTarget();
}

int VSync(int mode)
{
	int emittedVBlanks;

	if (mode < 0)
	{
		return s_nativeVBlankCount;
	}

	int requestedVBlanks = (mode == 0) ? 1 : mode;
	emittedVBlanks = 0;

#if defined(CTR_INTERNAL)
	if (NativeReplayScheduler_ConsumeVSyncPacket(requestedVBlanks, &emittedVBlanks))
	{
		for (s32 i = 0; i < emittedVBlanks; i++)
		{
			Native_WaitAndEmitVBlank();
		}

		return s_nativeVBlankCount;
	}
#endif

	emittedVBlanks += Native_CatchUpDueVBlanks();

	for (s32 i = 0; i < requestedVBlanks; i++)
	{
		Native_WaitAndEmitVBlank();
		emittedVBlanks++;
	}

#if defined(CTR_INTERNAL)
	NativeReplayScheduler_RecordVSyncPacket(emittedVBlanks);
#endif

	return s_nativeVBlankCount;
}

int Platform_GetVBlankCount(void)
{
	return s_nativeVBlankCount;
}

void Platform_WaitUntilVBlank(int targetVBlank)
{
	int emittedVBlanks = 0;
	int requestedVBlanks = targetVBlank - s_nativeVBlankCount;

	if (requestedVBlanks <= 0)
	{
		return;
	}

#if defined(CTR_INTERNAL)
	if (NativeReplayScheduler_ConsumeVSyncPacket(requestedVBlanks, &emittedVBlanks))
	{
		for (s32 i = 0; i < emittedVBlanks; i++)
		{
			Native_WaitAndEmitVBlank();
		}

		return;
	}
#endif

	emittedVBlanks += Native_CatchUpDueVBlanks();

	while (s_nativeVBlankCount < targetVBlank)
	{
		Native_WaitAndEmitVBlank();
		emittedVBlanks++;
	}

#if defined(CTR_INTERNAL)
	NativeReplayScheduler_RecordVSyncPacket(emittedVBlanks);
#endif
}
