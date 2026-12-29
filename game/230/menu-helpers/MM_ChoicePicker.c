#include <common.h>

#ifndef CTR_NATIVE_MM_CHOICE_PICKER_C
#define CTR_NATIVE_MM_CHOICE_PICKER_C

#include <text/content_text.h>
#include "MM_FullScreenMenu.c"

enum ChoicePickerResult
{
	CHOICE_PICKER_NONE,
	CHOICE_PICKER_CANCEL,
	CHOICE_PICKER_CONFIRM,
};

enum
{
	CHOICE_PICKER_ROW_INSET = 1,
	CHOICE_PICKER_TITLE_GAP = 2,
	CHOICE_PICKER_MARGIN = 4,
	CHOICE_PICKER_PADDING_X = 2 * CHOICE_PICKER_MARGIN,
	CHOICE_PICKER_PADDING_Y = 4,
	CHOICE_PICKER_BORDERLESS = 2,
	CHOICE_PICKER_LABEL_BYTES = 256,
	CHOICE_PICKER_MAX_WIDTH = 0x1a0,
	CHOICE_PICKER_CENTER_Y = 0x7e,
};

// Callbacks return display-ready DecalFont text, possibly in a reused buffer.
typedef const char *(*ChoicePickerLabel)(const void *context, int index);
typedef bool (*ChoicePickerApply)(const void *context, int selected);

static enum ChoicePickerResult ChoicePicker_Update(int *selected, int count, u32 tapped)
{
	if (count > 0 && (tapped & BTN_UP) != 0)
	{
		*selected = (*selected > 0) ? *selected - 1 : count - 1;
		OtherFX_Play(0, 1);
	}
	else if (count > 0 && (tapped & BTN_DOWN) != 0)
	{
		*selected = (*selected < count - 1) ? *selected + 1 : 0;
		OtherFX_Play(0, 1);
	}
	if ((tapped & (BTN_CIRCLE | BTN_TRIANGLE | BTN_START)) != 0)
	{
		return CHOICE_PICKER_CANCEL;
	}
	if (count > 0 && (tapped & BTN_CROSS) != 0)
	{
		return CHOICE_PICKER_CONFIRM;
	}
	return CHOICE_PICKER_NONE;
}

static enum ChoicePickerResult ChoicePicker_UpdateAndApply(bool *open, int *selected, int count, u32 tapped,
                                                            ChoicePickerApply apply, const void *context)
{
	enum ChoicePickerResult result = ChoicePicker_Update(selected, count, tapped);
	if (result != CHOICE_PICKER_NONE)
	{
		bool applied = result == CHOICE_PICKER_CONFIRM && apply(context, *selected);
		*open = false;
		OtherFX_Play(applied ? 1 : 2, 1);
	}
	return result;
}

struct ChoicePickerLayout
{
	int centerX, centerY;
	int width, scale;
	int maxHeight;
	bool scrollLabels;
	ChoicePickerLabel value;
};

static void ChoicePicker_DrawList(const struct ChoicePickerLayout *layout, const char *title, int count, int selected,
                                  ChoicePickerLabel label, const void *context, struct GameTracker *gGT, u32 *ot)
{
	const int scale = layout->scale;
	const int textHeight = FP_MULT(data.font_charPixHeight[FONT_SMALL], scale);
	const int rowHeight = textHeight + 2 * CHOICE_PICKER_ROW_INSET;
	const int overhead = 2 * CHOICE_PICKER_PADDING_Y + rowHeight + CHOICE_PICKER_TITLE_GAP;
	const int capacity = (layout->maxHeight - overhead) / rowHeight;
	if (capacity < 1 || count < 1) { return; }
	const struct FullScreenMenu_Scroll scroll = {.visibleRows = capacity, .offset = selected - capacity / 2};
	const int first = FullScreenMenu_ScrollOffsetFor(&scroll, selected, count);
	const int visible = FullScreenMenu_ScrollRows(&scroll, count);
	const int height = overhead + visible * rowHeight;
	RECT box = {layout->centerX - layout->width / 2, layout->centerY - height / 2, layout->width, height};
	const int titleY = box.y + CHOICE_PICKER_PADDING_Y + CHOICE_PICKER_ROW_INSET;
	DecalFont_DrawLineScaledOT((char *)title, layout->centerX, titleY, FONT_SMALL, JUSTIFY_CENTER | ORANGE, scale, ot);

	const int rowsY = titleY + rowHeight + CHOICE_PICKER_TITLE_GAP - CHOICE_PICKER_ROW_INSET;
	const int right = box.x + box.w - CHOICE_PICKER_MARGIN;
	RECT track = {right - FULLSCREEN_MENU_SCROLLBAR_WIDTH, rowsY, FULLSCREEN_MENU_SCROLLBAR_WIDTH, visible * rowHeight};
	FullScreenMenu_DrawScrollbarInRect(&track, first, visible, count, ot);
	const int rowRight = visible < count ? track.x - CHOICE_PICKER_MARGIN : right;
	RECT row = {box.x + CHOICE_PICKER_MARGIN, rowsY, rowRight - box.x - CHOICE_PICKER_MARGIN, rowHeight};
	const int width = row.w - 2 * CHOICE_PICKER_MARGIN;
	const int columns = width - CHOICE_PICKER_MARGIN;
	const int valueWidth = columns / 3;
	const int labelWidth = columns - valueWidth;
	for (int i = first; i < first + visible; i++, row.y += rowHeight)
	{
		char text[CHOICE_PICKER_LABEL_BYTES];
		const int y = row.y + (row.h - textHeight) / 2;
		snprintf(text, sizeof(text), "%s", label(context, i));
		const char *value = layout->value ? layout->value(context, i) : NULL;
		const int available = (value ? labelWidth : width) * FP_ONE / scale;
		if (layout->scrollLabels) { ContentText_Scroll(text, available, FONT_SMALL, gGT->timer); }
		else { ContentText_Trim(text, available, FONT_SMALL); }
		if (value)
		{
			char rightText[CHOICE_PICKER_LABEL_BYTES];
			snprintf(rightText, sizeof(rightText), "%s", value);
			ContentText_Scroll(rightText, valueWidth * FP_ONE / scale, FONT_SMALL, gGT->timer);
			DecalFont_DrawLineScaledOT(rightText, rowRight - CHOICE_PICKER_MARGIN, y, FONT_SMALL, JUSTIFY_RIGHT | WHITE, scale, ot);
		}
		DecalFont_DrawLineScaledOT(text, row.x + CHOICE_PICKER_MARGIN, y, FONT_SMALL, ORANGE, scale, ot);
		if (i == selected) { FullScreenMenu_DrawHighlightRect(gGT, ot, &row); }
	}

	// The second half-blend sits behind the frame and leaves a quarter of the scene visible.
	RECTMENU_DrawInnerRect(&box, FULLSCREEN_MENU_DRAW_STYLE_FLAT, ot);
	RECTMENU_DrawInnerRect(&box, FULLSCREEN_MENU_DRAW_STYLE_FLAT | CHOICE_PICKER_BORDERLESS, ot);
}

static void ChoicePicker_Draw(const char *title, int count, int selected, ChoicePickerLabel label, const void *context,
                              struct GameTracker *gGT, u32 *ot)
{
	int contentWidth = DecalFont_GetLineWidth((char *)title, FONT_SMALL);
	for (int i = 0; i < count; i++)
	{
		int width = DecalFont_GetLineWidth((char *)label(context, i), FONT_SMALL);
		if (width > contentWidth)
		{
			contentWidth = width;
		}
	}
	const int maxContent = CHOICE_PICKER_MAX_WIDTH - 2 * CHOICE_PICKER_PADDING_X;
	if (contentWidth > maxContent)
	{
		contentWidth = maxContent;
	}
	const struct ChoicePickerLayout layout = {
		.centerX = FULLSCREEN_MENU_TITLE_X, .centerY = CHOICE_PICKER_CENTER_Y,
		.width = contentWidth + 2 * CHOICE_PICKER_PADDING_X, .scale = FP_ONE,
		.maxHeight = 2 * (SCREEN_HEIGHT - CHOICE_PICKER_CENTER_Y),
	};
	ChoicePicker_DrawList(&layout, title, count, selected, label, context, gGT, ot);
}

#endif
