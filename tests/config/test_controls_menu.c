#include <shared/ctr_test.h>
#include <common.h>
#include <platform/config/native_controls.h>

struct sData sdata_static;
struct Data data;
static struct GameTracker s_tracker;
static struct DB s_buffer;
static struct RectMenu s_menu;
static int s_devices[PLATFORM_INPUT_PAD_COUNT];
static bool s_rumble[PLATFORM_INPUT_PAD_COUNT];
static bool s_vibration[PLATFORM_INPUT_PAD_COUNT];
static bool s_capturing;
static bool s_confirming;
static char s_lastLabel[128], s_lastValue[128];
static bool s_drawingVibration;
static int s_vibrationColor;
static char s_vibrationValue[2 * NATIVE_CONTROLS_NAME_LENGTH];
static int s_restores;
static int s_preferenceChanges;
static int s_previewCount;
static int s_previewPlayer;
static const char *s_gamepadName = "Gamepad";

const char *LANG_GetString(s32 index)
{
	if (index == LNG_EXPANDED_CONTROLS_PLAYER_TITLE) { return "CONTROLS P{player}"; }
	static char values[LNG_EXPANDED_STRING_COUNT][24];
	if (index < LNG_EXPANDED_STRING_BASE || index >= LNG_EXPANDED_STRING_END)
	{
		return "";
	}
	char *value = values[index - LNG_EXPANDED_STRING_BASE];
	snprintf(value, sizeof(values[0]), "TEXT ID %d", (int)index);
	return value;
}

#include <game/230/menu-helpers/MM_FullScreenMenu.c>
#include <game/230/config/MM_ControlsConfig.c>
NativeConfig g_config;
#include <game/RaceConfig.c>

enum { TEST_KEYBOARD_DEVICE = PLATFORM_INPUT_PAD_COUNT };

int NativeControls_GetPlayerDevice(int player) { return s_devices[player]; }
int NativeControls_GetPlayerPref(int player) { return s_devices[player] < 0 ? NATIVE_CONTROLS_PREF_DISABLED : NATIVE_CONTROLS_PREF_PINNED; }
int NativeControls_GetDeviceKind(int device)
{
	return device < 0 ? NATIVE_CONTROLS_DEVICE_NONE :
	       device == TEST_KEYBOARD_DEVICE ? NATIVE_CONTROLS_DEVICE_KEYBOARD : NATIVE_CONTROLS_DEVICE_GAMEPAD;
}
bool NativeControls_CanVibrate(int device)
{
	return device >= 0 && device < PLATFORM_INPUT_PAD_COUNT && s_rumble[device];
}
bool NativeControls_GetPlayerVibration(int player) { return s_vibration[player]; }
void NativeControls_SetPlayerVibration(int player, bool enabled) { s_vibration[player] = enabled; }
void Platform_InputPreviewVibration(int player) { s_previewCount++; s_previewPlayer = player; }
const char *NativeControls_GetDeviceName(int device) { return device == TEST_KEYBOARD_DEVICE ? "Keyboard" : s_gamepadName; }
int NativeControls_GetAvailableDevices(int player, int *dst, int max)
{
	int count = 0;
	for (int device = 0; device <= TEST_KEYBOARD_DEVICE && count < max; device++)
	{
		bool owned = false;
		for (int other = 0; other < PLATFORM_INPUT_PAD_COUNT; other++)
		{
			owned |= other != player && s_devices[other] == device;
		}
		if (!owned)
		{
			dst[count++] = device;
		}
	}
	return count;
}
int NativeControls_SetPlayerPref(int player, int pref, int device)
{
	s_devices[player] = pref == NATIVE_CONTROLS_PREF_DISABLED ? NATIVE_CONTROLS_NO_DEVICE : device;
	s_preferenceChanges++;
	return 1;
}
void NativeControls_GetBindingLabel(int device, int binding, char *dst, size_t size)
{
	(void)device; (void)binding;
	snprintf(dst, size, "A");
}
static int s_sensitivity = NATIVE_CONTROLS_SENSITIVITY_DEFAULT;
s32 NativeControls_GetSensitivity(int device) { (void)device; return s_sensitivity; }
void NativeControls_SetSensitivity(int device, s32 value) { (void)device; s_sensitivity = value; }
s32 NativeControls_GetDeadzone(int device) { (void)device; return 0; }
void NativeControls_SetDeadzone(int device, s32 value) { (void)device; (void)value; }
void NativeControls_RestoreDeviceDefaults(int device) { (void)device; s_restores++; }
void NativeControls_BeginCapture(int device, int binding) { (void)device; (void)binding; s_capturing = true; }
int NativeControls_IsCapturing(void) { return s_capturing; }
int NativeControls_IsConfirming(void) { return s_confirming; }
int NativeControls_PollCapture(void) { return 0; }
void NativeControls_CancelCapture(void) { s_capturing = false; }
s32 howl_VolumeGet(s32 type) { (void)type; return 255; }
void howl_VolumeSet(s32 type, u8 volume) { (void)type; (void)volume; }
s32 howl_ModeGet(void) { return 1; }
void howl_ModeSet(s32 mode) { (void)mode; }
int OtherFX_Play(u32 id, int flags) { (void)id; (void)flags; return 0; }
s32 DecalFont_GetLineWidth(char *text, s16 font) { (void)font; return (int)strlen(text) * 8; }
void DecalFont_DrawLineOT(char *text, s16 x, s16 y, s16 font, s16 flags, u32 *ot)
{
	(void)y; (void)font; (void)ot;
	if (x == FULLSCREEN_MENU_LABEL_X)
	{
		snprintf(s_lastLabel, sizeof(s_lastLabel), "%.*s", (int)sizeof(s_lastLabel) - 1, text);
		s_drawingVibration = strcmp(text, LANG_GetString(LNG_EXPANDED_VIBRATION)) == 0;
	}
	else if (x == FULLSCREEN_MENU_VALUE_X)
	{
		snprintf(s_lastValue, sizeof(s_lastValue), "%.*s", (int)sizeof(s_lastValue) - 1, text);
		if (s_drawingVibration)
		{
			s_vibrationColor = flags;
			snprintf(s_vibrationValue, sizeof(s_vibrationValue), "%.*s", (int)sizeof(s_vibrationValue) - 1, text);
		}
	}
}
static int s_pickerTextY[4], s_pickerLines, s_pickerLayers;
static int s_pickerValues, s_pickerRight, s_pickerValueLeft;
static int s_pickerLabelWidth;
static char s_pickerValueFirst, s_pickerLabelFirst;
static RECT s_pickerHighlight, s_pickerBox;

void DecalFont_DrawLineScaledOT(char *text, s16 x, s16 y, s16 font, s16 flags, s32 scale, u32 *ot)
{
	if (flags & JUSTIFY_RIGHT)
	{
		s_pickerValues++;
		s_pickerRight = x;
		s_pickerValueLeft = x - FP_MULT(DecalFont_GetLineWidth(text, font), scale);
		s_pickerValueFirst = text[0];
	}
	else if (!(flags & JUSTIFY_CENTER))
	{
		s_pickerLabelWidth = FP_MULT(DecalFont_GetLineWidth(text, font), scale);
		s_pickerLabelFirst = text[0];
	}
	if (s_pickerLines < (int)len(s_pickerTextY)) { s_pickerTextY[s_pickerLines++] = y; }
	DecalFont_DrawLineOT(text, x, y, font, flags, ot);
}

void RECTMENU_DrawInnerRect(RECT *rect, int inset, u32 *ot)
{
	(void)ot;
	s_pickerBox = *rect;
	if (inset == FULLSCREEN_MENU_DRAW_STYLE_FLAT || inset == (FULLSCREEN_MENU_DRAW_STYLE_FLAT | CHOICE_PICKER_BORDERLESS))
	{
		s_pickerLayers++;
	}
}
void RECTMENU_DrawOuterRect_Edge(RECT *rect, const Color *color, u32 flags, u32 *ot)
{
	(void)rect; (void)color; (void)flags; (void)ot;
}
void RECTMENU_DrawFullRect(struct RectMenu *menu, RECT *rect) { (void)menu; (void)rect; }
void CTR_Box_DrawGradientBox(RECT *rect, const Color *top, const Color *bottom, u32 *ot, struct PrimMem *prims)
{
	(void)rect; (void)top; (void)bottom; (void)ot; (void)prims;
}

void CTR_Box_DrawSolidBox(RECT *rect, const Color *color, u32 *ot, struct PrimMem *prims)
{
	(void)rect; (void)color; (void)ot; (void)prims;
}

void CTR_Box_DrawClearBox(const RECT *rect, const Color *color, s32 transparency, u32 *ot, struct PrimMem *prims)
{
	(void)transparency; (void)ot; (void)prims;
	if (color == &sdata->menuRowHighlight_Normal) { s_pickerHighlight = *rect; }
}

static void Press(int buttons)
{
	for (int player = 0; player < PLATFORM_INPUT_PAD_COUNT; player++)
	{
		sdata->gGamepads->gamepad[player].buttonsTapped = player == 0 ? buttons : 0;
		sdata->gGamepads->gamepad[player].buttonsHeldCurrFrame = 0;
	}
	MM_MenuProc_Controls(&s_menu);
}

static void TestPlayers(int mode)
{
	s_player = 0; // No public reset of the persistent selected player.
	s_menu.rowSelected = 0;
	s_scroll.offset = 0;
	s_tracker.gameMode1 = mode | P2_VIBRATE | P4_VIBRATE;
	for (int player = 0; player < PLATFORM_INPUT_PAD_COUNT; player++)
	{
		s_devices[player] = player;
		s_rumble[player] = true;
		s_vibration[player] = player % 2 == 0;
	}
	for (int player = 0; player < PLATFORM_INPUT_PAD_COUNT; player++)
	{
		if (player != 0)
		{
			Press(BTN_R1);
		}
		Press(BTN_DOWN);
		CTR_TEST_CHECK(s_rows[s_menu.rowSelected].kind == CONTROLS_ROW_VIBRATION,
		               "Vibration is directly below Device for each selected player");
		const int before = s_tracker.gameMode1;
		const bool enabled = s_vibration[player];
		const int previews = s_previewCount;
		CTR_TEST_CHECK(strcmp(s_vibrationValue, LANG_GetString(enabled ? LNG_EXPANDED_ON : LNG_EXPANDED_OFF)) == 0,
		               "the displayed value follows the player's Controls preference");
		CTR_TEST_CHECK(s_vibrationColor == (JUSTIFY_RIGHT | WHITE), "rumble-capable devices can edit Vibration");
		Press(BTN_CROSS);
		CTR_TEST_CHECK(s_previewCount == previews + !enabled && (enabled || s_previewPlayer == player),
		               "only enabling vibration previews on the selected player");
		for (int other = 0; other < PLATFORM_INPUT_PAD_COUNT; other++)
		{
			CTR_TEST_CHECK(s_vibration[other] == (other == player ? !enabled : other % 2 == 0),
			               "confirm changes only the selected player's Controls preference");
		}
		CTR_TEST_CHECK(s_tracker.gameMode1 == before, "vibration editing is independent of legacy game-mode bits");
		CTR_TEST_CHECK(strcmp(s_vibrationValue, LANG_GetString(enabled ? LNG_EXPANDED_OFF : LNG_EXPANDED_ON)) == 0,
		               "the displayed value updates immediately after toggling");
		Press(BTN_CROSS);
		CTR_TEST_CHECK(s_previewCount == previews + 1 && s_previewPlayer == player,
		               "toggling twice previews exactly once on the selected player");
		CTR_TEST_CHECK(s_vibration[player] == enabled, "toggling back restores the initial Controls preference");
	}
}

static void TestLocalizedLabels(void)
{
	struct ControlsChoice choice = {.pref = NATIVE_CONTROLS_PREF_PINNED, .device = TEST_KEYBOARD_DEVICE};
	CTR_TEST_CHECK(strcmp(Controls_ChoiceName(&choice), LANG_GetString(LNG_EXPANDED_CONTROLS_KEYBOARD)) == 0,
	               "the keyboard choice uses its localized name");
	choice.device = 0;
	CTR_TEST_CHECK(strcmp(Controls_ChoiceName(&choice), "Gamepad") == 0, "controller names remain device-provided");
	int device = TEST_KEYBOARD_DEVICE;
	s_rows[0] = (struct ControlsRow){.kind = CONTROLS_ROW_DEVICE, .binding = -1};
	Controls_DrawRow(&device, 0, 0, false, NULL);
	CTR_TEST_CHECK(strcmp(s_lastValue, LANG_GetString(LNG_EXPANDED_CONTROLS_KEYBOARD)) == 0,
	               "the selected keyboard uses its localized name");
	for (int binding = 0; binding < NATIVE_CONTROLS_BIND_COUNT; binding++)
	{
		s_rows[0] = (struct ControlsRow){.kind = CONTROLS_ROW_BINDING, .binding = binding};
		Controls_DrawRow(&device, 0, 0, false, NULL);
		if (s_bindingGlyphs[binding] == NULL)
		{
			CTR_TEST_CHECK(s_bindingLabels[binding] >= LNG_EXPANDED_STRING_BASE &&
			               strcmp(s_lastLabel, LANG_GetString(s_bindingLabels[binding])) == 0,
			               "each non-glyph binding uses a localized label");
		}
		else
		{
			CTR_TEST_CHECK(strcmp(s_lastLabel, s_bindingGlyphs[binding]) == 0, "face buttons retain their glyphs");
		}
	}
	s_capturing = true;
	s_confirming = true;
	Controls_DrawRow(&device, 0, 0, true, NULL);
	CTR_TEST_CHECK(strcmp(s_lastValue, LANG_GetString(LNG_EXPANDED_CONTROLS_CONFIRM_BINDING)) == 0,
	               "binding confirmation uses the localized prompt");
	s_capturing = false;
	s_confirming = false;
}

static void TestDeviceNameScroll(void)
{
	int device = 0;
	s_rows[0] = (struct ControlsRow){.kind = CONTROLS_ROW_DEVICE, .binding = -1};
	s_gamepadName = "1234567890123";
	s_tracker.timer = 100;
	Controls_DrawRow(&device, 0, 0, false, NULL);
	CTR_TEST_CHECK(strcmp(s_lastValue, s_gamepadName) == 0, "a thirteen-character device name stays unchanged");
	s_gamepadName = "1234567890123456";
	s_tracker.timer = 0;
	Controls_DrawRow(&device, 0, 0, false, NULL);
	CTR_TEST_CHECK(strcmp(s_lastValue, "1234567890123") == 0, "a long device name starts with at most thirteen characters");
	s_tracker.timer = CONTENT_TEXT_SCROLL_PAUSE_FRAMES + 3 * CONTENT_TEXT_SCROLL_STEP_FRAMES;
	Controls_DrawRow(&device, 0, 0, false, NULL);
	CTR_TEST_CHECK(strcmp(s_lastValue, "4567890123456") == 0, "scrolling reveals the end of the device name");
	s_gamepadName = "Gamepad";
	s_tracker.timer = 0;
}

static void TestUnavailableDevices(void)
{
	s_player = 0;
	s_menu.rowSelected = 1;
	const int unavailable[] = {NATIVE_CONTROLS_NO_DEVICE, TEST_KEYBOARD_DEVICE, 0};
	s_rumble[0] = false;
	for (int i = 0; i < (int)len(unavailable); i++)
	{
		s_devices[0] = unavailable[i];
		Press(0);
		const bool before = s_vibration[0];
		CTR_TEST_CHECK(s_rows[s_menu.rowSelected].kind == CONTROLS_ROW_VIBRATION,
		               "Vibration stays visible for missing, keyboard and non-rumble devices");
		CTR_TEST_CHECK(s_vibrationColor == (JUSTIFY_RIGHT | GRAY), "unavailable vibration values are gray");
		Press(BTN_CROSS);
		CTR_TEST_CHECK(s_vibration[0] == before, "unsupported devices cannot change the player's vibration preference");
	}
}

static const char *PickerLabel(const void *context, int index)
{
	(void)context; (void)index;
	return "OPTION";
}

static const char *PickerValue(const void *context, int index)
{
	(void)context;
	return index == 0 ? "A VERY LONG CUSTOM CHARACTER AUTHOR NAME" : NULL;
}

static const char *EncodedPickerText(const void *context, int index)
{
	(void)context; (void)index;
	return "\x03" "N";
}

static void TestPickerGeometry(void)
{
	const int scales[] = {FP_ONE, FP(0.625), FP(0.5)};
	for (int i = 0; i < (int)len(scales); i++)
	{
		struct ChoicePickerLayout layout = {
			.centerX = 120, .centerY = 60, .width = 152, .scale = scales[i], .maxHeight = 60,
		};
		s_pickerLines = s_pickerLayers = 0;
		ChoicePicker_DrawList(&layout, "TITLE", 3, 1, PickerLabel, NULL, &s_tracker, s_buffer.otMem.uiOT);
		const int textHeight = FP_MULT(data.font_charPixHeight[FONT_SMALL], layout.scale);
		const int spacing = s_pickerTextY[2] - s_pickerTextY[1];
		CTR_TEST_CHECK(s_pickerLines == 4 && spacing == textHeight + 2 && s_pickerTextY[3] - s_pickerTextY[2] == spacing,
		               "picker rows follow the scaled font with two pixels between labels");
		CTR_TEST_CHECK(s_pickerHighlight.h == spacing && s_pickerTextY[2] - s_pickerHighlight.y == 1,
		               "selected label is vertically centered in its highlight");
		CTR_TEST_CHECK(s_pickerLayers == 2 && s_pickerBox.y + s_pickerBox.h / 2 == layout.centerY,
		               "both background layers fit the centered picker");
		layout.value = PickerValue;
		s_pickerValues = 0;
		ChoicePicker_DrawList(&layout, "TITLE", 2, 0, PickerLabel, NULL, &s_tracker, s_buffer.otMem.uiOT);
		CTR_TEST_CHECK(s_pickerValues == 1 && s_pickerRight == s_pickerBox.x + s_pickerBox.w - 2 * CHOICE_PICKER_MARGIN,
		               "only rows with a value draw a right-aligned column");
		CTR_TEST_CHECK(s_pickerValueLeft > s_pickerBox.x + 2 * CHOICE_PICKER_MARGIN +
		               FP_MULT(DecalFont_GetLineWidth("OPTION", FONT_SMALL), layout.scale),
		               "long values leave space for the label");
		s_tracker.timer = 0;
		ChoicePicker_DrawList(&layout, "TITLE", 1, 0, PickerValue, NULL, &s_tracker, s_buffer.otMem.uiOT);
		const int columns = layout.width - 5 * CHOICE_PICKER_MARGIN;
		const int valueWidth = s_pickerRight - s_pickerValueLeft;
		CTR_TEST_CHECK(valueWidth <= columns / 3 && valueWidth > columns / 3 - 8 &&
		               s_pickerLabelWidth <= columns - columns / 3 && s_pickerLabelWidth > columns - columns / 3 - 8,
		               "long labels and values fill their two-thirds and one-third columns");
		CTR_TEST_CHECK(s_pickerValueFirst == 'A', "author starts at the beginning during the pause");
		s_tracker.timer = CONTENT_TEXT_SCROLL_PAUSE_FRAMES + 2 * CONTENT_TEXT_SCROLL_STEP_FRAMES;
		ChoicePicker_DrawList(&layout, "TITLE", 1, 0, PickerValue, NULL, &s_tracker, s_buffer.otMem.uiOT);
		CTR_TEST_CHECK(s_pickerValueFirst == 'V' && s_pickerLabelFirst == 'A', "author scrolls independently of its label");
		layout.value = NULL;
		layout.scrollLabels = true;
		ChoicePicker_DrawList(&layout, "TITLE", 1, 0, PickerValue, NULL, &s_tracker, s_buffer.otMem.uiOT);
		CTR_TEST_CHECK(s_pickerLabelFirst == 'V', "long author also scrolls in the full-width list");
		s_tracker.timer = 0;
		layout.value = EncodedPickerText;
		ChoicePicker_DrawList(&layout, "TITLE", 1, 0, EncodedPickerText, NULL, &s_tracker, s_buffer.otMem.uiOT);
		CTR_TEST_CHECK(s_pickerLabelFirst == 3 && s_pickerValueFirst == 3,
		               "picker labels and values preserve encoded accent glyphs");
		layout.value = NULL;
		ChoicePicker_DrawList(&layout, "TITLE", 20, 19, PickerLabel, NULL, &s_tracker, s_buffer.otMem.uiOT);
		CTR_TEST_CHECK(s_pickerBox.h <= layout.maxHeight && s_pickerBox.h + spacing > layout.maxHeight &&
		               s_pickerHighlight.y + spacing == s_pickerBox.y + s_pickerBox.h - CHOICE_PICKER_PADDING_Y,
		               "long lists use the available height and scroll the last choice into view");
	}
}

static void TestDeviceChanges(void)
{
	s_player = 0;
	s_menu.rowSelected = 0;
	for (int player = 0; player < PLATFORM_INPUT_PAD_COUNT; player++)
	{
		s_devices[player] = player == 0 ? 0 : NATIVE_CONTROLS_NO_DEVICE;
		s_rumble[player] = true;
	}
	s_vibration[0] = false;
	Press(BTN_CROSS);
	Press(BTN_DOWN);
	Press(BTN_CROSS);
	CTR_TEST_CHECK(s_preferenceChanges == 1 && s_devices[0] == 1, "the picker changes player 1 to another available device");
	Press(BTN_DOWN);
	CTR_TEST_CHECK(!s_vibration[0] && strcmp(s_vibrationValue, LANG_GetString(LNG_EXPANDED_OFF)) == 0,
	               "changing devices retains the player's disabled vibration preference");
	s_menu.rowSelected = (s16)(s_rowCount - 2);
	CTR_TEST_CHECK_EQ(s_rows[s_menu.rowSelected].kind, CONTROLS_ROW_SENSITIVITY, "gamepads expose sensitivity before restore");
	Press(BTN_RIGHT);
	CTR_TEST_CHECK_EQ(s_sensitivity, 134, "Right increases sensitivity by one percent");
	Press(BTN_LEFT);
	CTR_TEST_CHECK_EQ(s_sensitivity, 133, "Left decreases sensitivity by one percent");
	for (int row = 0; row < s_rowCount; row++)
	{
		if (s_rows[row].kind == CONTROLS_ROW_RESTORE)
		{
			s_menu.rowSelected = (s16)row;
			break;
		}
	}
	Press(BTN_CROSS);
	CTR_TEST_CHECK(s_restores == 1 && !s_vibration[0],
	               "Restore Defaults resets device bindings without changing player vibration");
	s_menu.rowSelected = 1;
	s_devices[0] = TEST_KEYBOARD_DEVICE;
	Press(0);
	for (int row = 0; row < s_rowCount; row++)
	{
		CTR_TEST_CHECK(s_rows[row].kind != CONTROLS_ROW_SENSITIVITY, "the keyboard hides stick sensitivity");
	}
	s_devices[0] = 1;
	Press(0);
	CTR_TEST_CHECK(s_vibrationColor == (JUSTIFY_RIGHT | WHITE) && strcmp(s_vibrationValue, LANG_GetString(LNG_EXPANDED_OFF)) == 0,
	               "hotplug restores editability without resetting the vibration preference");
}

static void TestLegacyGameOptions(void)
{
	GAME_SAVE.options.gameMode1_vibrationFlags = GAME_MODE_VIBRATION_MASK;
	sdata->boolHasLoadedOptions = 0;
	s_vibration[0] = true;
	s_vibration[1] = false;
	RaceConfig_LoadGameOptions();
	CTR_TEST_CHECK(s_vibration[0] && !s_vibration[1],
	               "loading memory-card options cannot overwrite Controls vibration preferences");
}

// The list must not scroll on the first steps: it only moves once the cursor leaves the
// visible window, so the highlight does not run away from the rows while browsing.
static void TestScroll(void)
{
	s_player = 0;
	s_menu.rowSelected = 0;
	s_scroll.offset = 0;
	for (int player = 0; player < PLATFORM_INPUT_PAD_COUNT; player++)
	{
		s_devices[player] = player == 0 ? 0 : NATIVE_CONTROLS_NO_DEVICE;
		s_rumble[player] = true;
	}
	Press(0);
	CTR_TEST_CHECK(s_scroll.offset == 0, "Controls opens with the list on the first row");
	Press(BTN_DOWN);
	CTR_TEST_CHECK(s_menu.rowSelected == 1 && s_scroll.offset == 0,
	               "the first step keeps the list still instead of scrolling it");
	for (int step = 1; step < FULLSCREEN_MENU_MAX_VISIBLE_ROWS - 1; step++)
	{
		Press(BTN_DOWN);
	}
	CTR_TEST_CHECK(s_menu.rowSelected == FULLSCREEN_MENU_MAX_VISIBLE_ROWS - 1 && s_scroll.offset == 0,
	               "the list stays put until the cursor reaches the last visible row");
	Press(BTN_DOWN);
	CTR_TEST_CHECK(s_menu.rowSelected == FULLSCREEN_MENU_MAX_VISIBLE_ROWS && s_scroll.offset == 1,
	               "one more step scrolls the list by a single row");

	s_menu.rowSelected = (s16)(s_rowCount - 1);
	Press(0);
	CTR_TEST_CHECK(s_scroll.offset == s_rowCount - FULLSCREEN_MENU_MAX_VISIBLE_ROWS,
	               "the last row clamps the scroll so the list stays full");
}

int main(void)
{
	static u32 scrollbarGradient[4];
	data.ptrColor[ORANGE] = scrollbarGradient;
	(void)FullScreenMenu_RowAdjust;
	(void)FullScreenMenu_DrawRowValue;
	(void)FullScreenMenu_DrawScreen;
	(void)FullScreenMenu_NavScroll;
	(void)FullScreenMenu_SetShadedFrame;
	sdata->gGT = &s_tracker;
	sdata->gGamepads = &sdata->gamepadSystem;
	s_tracker.backBuffer = &s_buffer;
	data.font_charPixHeight[FONT_SMALL] = 8;
	TestPickerGeometry();
	CTR_TEST_SECTION("Localized controls labels");
	TestLocalizedLabels();
	CTR_TEST_SECTION("Device name scrolling");
	TestDeviceNameScroll();
	CTR_TEST_SECTION("Per-player vibration in the main menu");
	TestPlayers(MAIN_MENU);
	CTR_TEST_SECTION("Per-player vibration while paused");
	TestPlayers(ARCADE_MODE | PAUSE_1);
	CTR_TEST_SECTION("Unavailable vibration devices");
	TestUnavailableDevices();
	CTR_TEST_SECTION("Device changes and restoring defaults");
	TestDeviceChanges();
	CTR_TEST_SECTION("Minimal list scrolling");
	TestScroll();
	TestLegacyGameOptions();
	return CtrTest_Summary();
}
