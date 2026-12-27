#include <custom-tracks/track_import_view.h>
#include "MM_ModelPreview.c"
#include "MM_TrackPreviewImage.c"

static struct NativeTrackPreviewImage s_windowPreview;
static int s_windowPreviewLoaded;

void MM_TrackPreview_LoadWindow(const struct NativeTrackMetadata *track)
{
	s_windowPreviewLoaded = NativeTrackPreview_Load(track, &s_windowPreview);
}

void MM_TrackPreview_DrawWindow(const RECT *window)
{
	// The stored image keeps its proportions when scaled to the window height.
	const int height = window->h - 4;
	const int width = Widescreen_ScaleWidth(height * MM_TRACK_VIDEO_FRAME_WIDTH / MM_TRACK_VIDEO_FRAME_HEIGHT);
	const int centerX = window->x + window->w / 2;
	if (s_windowPreviewLoaded)
	{
		RECT target = {(s16)(centerX - width / 2), (s16)(window->y + (window->h - height) / 2), (s16)width, (s16)height};
		TrackPreviewImage_DrawCustom(target, &s_windowPreview);
	}
	else
	{
		DecalFont_DrawLineOT((char *)LANG_GetString(LNG_EXPANDED_NO_PREVIEW), centerX, window->y + window->h / 2, FONT_SMALL,
		                     JUSTIFY_CENTER | WHITE, sdata->gGT->backBuffer->otMem.uiOT);
	}
	// Within one OT slot the first primitive added ends up in front, so the
	// black backing follows everything it must sit behind.
	RECT frame = *window;
	Widescreen_CompressRect(&frame);
	Color color = MM_CHARACTER_SELECT_OUTLINE_COLOR;
	MenuModelPreview_DrawFrame(&frame, &color);
	const Color black = MakeColor(0, 0, 0);
	CTR_Box_DrawSolidBox(&frame, &black, sdata->gGT->backBuffer->otMem.uiOT, &sdata->gGT->backBuffer->primMem);
}
