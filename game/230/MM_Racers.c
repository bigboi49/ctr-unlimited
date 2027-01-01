#include <common.h>
#include <game/players/RacerProfiles.h>
#include <game/league/LeagueSession.h>
#include <platform/config/native_controls.h>
#include <platform/text/native_text_edit.h>
#include <text/content_text.h>
#include "menu-helpers/MM_FullScreenMenu.c"
#include <stdio.h>
#include <string.h>

enum RacerPage { RACER_PICK, RACER_CAREER, RACER_DRIVERS, RACER_TRACKS, RACER_NAME };
enum { RACER_ROWS = 6, RACER_DETAIL_ROWS = 7, RACER_GRID_WIDTH = 10, RACER_GRID_COUNT = 40 };
static struct
{
	enum RacerPage page;
	int seat, seats, row, offset, nameIndex, key;
	bool required, typing;
	char name[RACER_NAME_LIMIT + 1];
	const char *error;
	struct RectMenu *next;
	struct RectMenu *parent;
	void (*continueSetup)(struct RectMenu *parent);
} s_picker;
static bool s_racerPrompted;

static void RacerMenu_Update(struct RectMenu *menu);
static struct RectMenu s_racerMenu = {
	.stringIndexTitle = RECTMENU_STRING_NONE,
	.state = EXECUTE_FUNCPTR | DISABLE_INPUT_ALLOW_FUNCPTRS,
	.funcPtr = RacerMenu_Update,
};

static const Color kRacerGold = {.r=249, .g=156, .b=22};
static const Color kRacerBlue = {.r=32, .g=57, .b=114};
static const Color kRacerInk = {.r=21, .g=28, .b=61};
static const Color kRacerPanel = {.r=8, .g=13, .b=36};
static const Color kRacerTrim = {.r=100, .g=125, .b=195};

static void RacerMenu_Box(int x, int y, int w, int h, const Color *colour)
{
	RECT box = {x, y, w, h};
	struct DB *buffer = GAME_TRACKER->backBuffer;
	CTR_Box_DrawSolidBox(&box, colour, buffer->otMem.uiOT, &buffer->primMem);
}

static void RacerMenu_Text(const char *label, int x, int y, int style)
{
	DecalFont_DrawLineOT((char *)label, x, y, FONT_SMALL, style, GAME_TRACKER->backBuffer->otMem.uiOT);
}

static void RacerMenu_Fit(const char *text, int x, int y, int width, int style)
{
	char safe[64];
	ContentText_Fit(safe, sizeof(safe), text, width * 4 / 3, FONT_SMALL);
	int pixels = DecalFont_GetLineWidth(safe, FONT_SMALL);
	int scale = pixels > width ? FP(1.0) * width / pixels : FP(1.0);
	DecalFont_DrawLineScaledOT(safe, x, y + (pixels > width), FONT_SMALL, style, scale, GAME_TRACKER->backBuffer->otMem.uiOT);
}

static void RacerMenu_Number(unsigned n, int x, int y)
{
	char value[16];
	snprintf(value, sizeof(value), "%u", n);
	RacerMenu_Text(value, x, y, JUSTIFY_RIGHT | WHITE);
}

static void RacerMenu_Title(const char *label, int x, int y, int width, int style)
{
	int pixels = DecalFont_GetLineWidth((char *)label, FONT_BIG);
	int scale = pixels > width ? FP(1.0) * width / pixels : FP(1.0);
	DecalFont_DrawLineScaledOT((char *)label, x, y, FONT_BIG, style, scale, GAME_TRACKER->backBuffer->otMem.uiOT);
}

static void RacerMenu_Checker(int x, int y)
{
	for (int i = 0; i < 8; i++)
	{
		RacerMenu_Box(x + i*6, y + (i%2)*5, 6, 5, &kRacerGold);
	}
}

static void RacerMenu_Panel(const char *player, const char *title, const char *hint)
{
	RacerMenu_Text(player, 40, 23, WHITE);
	RacerMenu_Title(title, 274, 19, 244, JUSTIFY_CENTER | ORANGE);
	RacerMenu_Checker(425, 22);
	RacerMenu_Box(36, 41, 440, 2, &kRacerGold);
	if (RacerSession_Unavailable()) { hint = "SAVE UNREADABLE   -   GUEST ONLY"; }
	else if (RacerSession_Unsaved()) { hint = "SAVE FAILED   -   CHECK DISK OR OTHER GAME"; }
	int width = DecalFont_GetLineWidth((char *)hint, FONT_SMALL);
	DecalFont_DrawLineScaledOT((char *)hint, 256, 193, FONT_SMALL, JUSTIFY_CENTER | ORANGE,
	                          width > 428 ? FP(1.0) * 428 / width : FP(1.0), GAME_TRACKER->backBuffer->otMem.uiOT);
	RacerMenu_Box(36, 185, 440, 1, &kRacerTrim);
	RacerMenu_Box(29, 13, 454, 28, &kRacerInk);
	RacerMenu_Box(29, 186, 454, 21, &kRacerInk);
	RacerMenu_Box(29, 13, 454, 194, &kRacerPanel);
	RECT frame = {26, 11, 460, 198};
	RECTMENU_DrawInnerRect(&frame, FULLSCREEN_MENU_DRAW_STYLE_SHADED, GAME_TRACKER->backBuffer->otMem.uiOT);
}

static void RacerMenu_Frame(const char *title, const char *hint)
{
	char player[16];
	snprintf(player, sizeof(player), "PLAYER %d", s_picker.seat + 1);
	RacerMenu_Panel(player, title, s_picker.error ? s_picker.error : hint);
}

static void RacerMenu_Highlight(int x, int y, int width, int height)
{
	RacerMenu_Box(x, y, 3, height, &kRacerGold);
	RacerMenu_Box(x+3, y, width-3, height, &kRacerBlue);
}

static int RacerMenu_Owner(int row)
{
	for (int i = 0; i < s_picker.seat; ++i)
	{
		if (RacerSession_Player(i) == row) { return i; }
	}
	return -1;
}

static int RacerMenu_CreateRow(void)
{
	return RacerSession_Count() < RACER_MAX_PROFILES && !RacerSession_Unavailable() ? RacerSession_Count() : -1;
}

static int RacerMenu_GuestRow(void)
{
	return RacerSession_Count() + (RacerMenu_CreateRow() >= 0);
}

static void RacerMenu_Favourite(const RacerHistory *history, int y)
{
	RacerMenu_Fit(history->count ? history->rows[0].title : "NONE YET", 249, y, 220, WHITE);
}

static void RacerMenu_Card(const RacerProfile *profile)
{
	const RacerStats *s = &profile->stats;
	char rating[24] = "UNRANKED";
	const RacerBook *book=RacerSession_LeagueBook();
	if (book && book->league && book->league->season)
	{
		int current=League_Rating(book,League_Human(s_picker.row));
		if (current>=0) { snprintf(rating,sizeof(rating),"%d",current); }
	}
	RacerMenu_Title(s->name, 247, 52, 224, ORANGE);
	RacerMenu_Text("RACES", 248, 77, PERIWINKLE);
	RacerMenu_Number(s->races, 341, 77);
	RacerMenu_Text("WINS", 366, 77, PERIWINKLE);
	RacerMenu_Number(s->wins, 468, 77);
	RacerMenu_Text("FAVOURITE TRACK", 248, 96, ORANGE);
	RacerMenu_Favourite(&profile->tracks, 109);
	RacerMenu_Text("TOP DRIVER", 248, 127, ORANGE);
	RacerMenu_Favourite(&profile->characters, 140);
	RacerMenu_Text("LEAGUE", 248, 163, PERIWINKLE);
	RacerMenu_Text(rating, 468, 163, JUSTIFY_RIGHT | WHITE);
	RacerMenu_Box(248, 155, 220, 1, &kRacerTrim);
}

static void RacerMenu_Picker(void)
{
	const int count = RacerSession_Count();
	const int create = RacerMenu_CreateRow(), guest = RacerMenu_GuestRow();
	const RacerProfile *selected = RacerSession_Get(s_picker.row);
	char total[24];
	snprintf(total, sizeof(total), "PROFILES   %d/%d", count, RACER_MAX_PROFILES);
	RacerMenu_Text(total, 43, 53, ORANGE);
	if (!count) { RacerMenu_Text("NO SAVES YET", 48, 77, PERIWINKLE); }
	int top = s_picker.offset;
	if (count > RACER_ROWS)
	{
		RacerMenu_Box(225, 67 + top * 76/count, 3, 76 * RACER_ROWS/count, &kRacerGold);
		RacerMenu_Box(225, 67, 3, 76, &kRacerInk);
	}
	for (int i = top; i < count && i < top + RACER_ROWS; ++i)
	{
		int y = 69 + (i-top)*13;
		int owner = RacerMenu_Owner(i);
		RacerMenu_Text(RacerSession_Get(i)->stats.name, 49, y, owner >= 0 ? GRAY : i == s_picker.row ? ORANGE : WHITE);
		if (owner >= 0 || RacerSession_Player(s_picker.seat) == i)
		{
			char seat[12];
			snprintf(seat, sizeof(seat), "P%d", 1 + (owner < 0 ? s_picker.seat : owner));
			RacerMenu_Text(seat, 218, y, JUSTIFY_RIGHT | PERIWINKLE);
		}
		if (i == s_picker.row) { RacerMenu_Highlight(40, y-2, 184, 12); }
	}
	const int actionsY = 82 + (count < RACER_ROWS ? count : RACER_ROWS) * 11 + (count ? 0 : 18);
	if (create >= 0)
	{
		RacerMenu_Text("NEW PROFILE", 49, actionsY, s_picker.row == create ? ORANGE : WHITE);
		if (s_picker.row == create) { RacerMenu_Highlight(40, actionsY-3, 184, 14); }
	}
	RacerMenu_Text("GUEST", 49, actionsY+18, s_picker.row == guest ? ORANGE : WHITE);
	if (s_picker.row == guest) { RacerMenu_Highlight(40, actionsY+15, 184, 14); }
	RacerMenu_Box(40, actionsY-6, 184, 1, &kRacerTrim);
	RacerMenu_Box(231, 50, 2, 128, &kRacerTrim);
	if (selected) { RacerMenu_Card(selected); }
	else
	{
		bool newName = s_picker.row == create;
		RacerMenu_Title(newName ? "NEW PROFILE" : "GUEST", 357, 66, 216, JUSTIFY_CENTER | ORANGE);
		RacerMenu_Text(newName ? "SAVE YOUR RESULTS" : "PLAY WITHOUT SAVING", 357, 102, JUSTIFY_CENTER | WHITE);
		RacerMenu_Text(newName ? "TRACK YOUR WINS" : "NO PROFILE NEEDED", 357, 121, JUSTIFY_CENTER | PERIWINKLE);
		RacerMenu_Text(newName ? "AND PERSONAL BESTS" : "STATS WILL NOT COUNT", 357, 135, JUSTIFY_CENTER | PERIWINKLE);
		RacerMenu_Checker(333, 157);
	}
	const char *hint = selected ? "* PLAY   LEFT RIGHT STATS   [ RENAME   ^ BACK" :
	                   s_picker.row == guest ? "* PLAY AS GUEST" : "* CREATE PROFILE";
	if (s_picker.required)
	{
		hint = selected ? "* PLAY   LEFT RIGHT STATS   [ RENAME   ^ GUEST" :
		       s_picker.row == guest ? "* PLAY AS GUEST" : "* CREATE     ^ GUEST";
	}
	if (RacerMenu_Owner(s_picker.row) >= 0) { hint = "ALREADY IN USE   -   CHOOSE ANOTHER"; }
	RacerMenu_Frame("SELECT PROFILE", hint);
}

static void RacerMenu_Stat(const char *label, int x, int y, uint32_t value)
{
	RacerMenu_Text(label, x, y, PERIWINKLE);
	RacerMenu_Number(value, x + 194, y);
}

static void RacerMenu_Career(const RacerStats *s)
{
	char rate[20], clock[24];
	if (s->races) { snprintf(rate, sizeof(rate), "%u%%", (unsigned)((uint64_t)s->wins * 100 / s->races)); }
	else { snprintf(rate, sizeof(rate), "--"); }
	snprintf(clock, sizeof(clock), "%u:%02u:%02u", s->seconds/3600, s->seconds/60%60, s->seconds%60);
	RacerMenu_Stat("RACES", 44, 76, s->races);
	RacerMenu_Stat("WINS", 44, 92, s->wins);
	RacerMenu_Text("WIN RATE", 44, 108, PERIWINKLE);
	RacerMenu_Text(rate, 238, 108, JUSTIFY_RIGHT | WHITE);
	RacerMenu_Stat("PODIUMS", 44, 124, s->podiums);
	RacerMenu_Stat("STREAK", 44, 140, s->currentStreak);
	RacerMenu_Stat("BEST STREAK", 44, 156, s->bestStreak);
	RacerMenu_Stat("EVENTS", 274, 76, s->events);
	RacerMenu_Stat("LAPS", 274, 92, s->laps);
	RacerMenu_Stat("TIME TRIALS", 274, 108, s->trials);
	RacerMenu_Stat("BATTLES", 274, 124, s->battles);
	RacerMenu_Stat("ITEM BOXES", 274, 140, s->boxes);
	RacerMenu_Stat("HITS LANDED", 274, 156, s->attacks);
	RacerMenu_Box(255, 72, 2, 93, &kRacerTrim);
	RacerMenu_Text("DRIFT SEC", 44, 172, ORANGE);
	RacerMenu_Number(s->driftSeconds, 238, 172);
	RacerMenu_Text("TIME", 274, 172, ORANGE);
	RacerMenu_Text(clock, 468, 172, JUSTIFY_RIGHT | WHITE);
}

static const RacerHistory *RacerMenu_List(void)
{
	const RacerProfile *p = RacerSession_Get(s_picker.row);
	return s_picker.page == RACER_DRIVERS ? &p->characters : &p->tracks;
}

static void RacerMenu_History(const RacerStats *stats)
{
	const RacerHistory *list = RacerMenu_List();
	const bool tracks = s_picker.page == RACER_TRACKS;
	RacerMenu_Text(tracks ? "COURSE" : "DRIVER", 44, 73, ORANGE);
	RacerMenu_Text("PLAYS", 291, 73, JUSTIFY_RIGHT | ORANGE);
	RacerMenu_Text("WINS", 352, 73, JUSTIFY_RIGHT | ORANGE);
	RacerMenu_Text(tracks ? "3L TRIAL" : "USAGE", 469, 73, JUSTIFY_RIGHT | ORANGE);
	if (!list->count)
	{
		RacerMenu_Text("FINISH AN EVENT TO SET YOUR FIRST RECORD", 256, 123, JUSTIFY_CENTER | WHITE);
	}
	for (int i = s_picker.offset; i < (int)list->count && i < s_picker.offset + RACER_DETAIL_ROWS; i++)
	{
		const RacerUsage *u = &list->rows[i];
		const int y = 88 + (i-s_picker.offset)*13;
		char value[32];
		RacerMenu_Fit(u->title, 44, y, 181, i == 0 ? ORANGE : WHITE);
		RacerMenu_Number(u->plays, 291, y);
		RacerMenu_Number(u->wins, 352, y);
		if (!tracks)
		{
			snprintf(value, sizeof(value), "%u%%", (unsigned)((uint64_t)u->plays * 100 / stats->events));
		}
		else if (u->bestTrial)
		{
			unsigned time = (unsigned)((uint64_t)u->bestTrial * 100 / 960);
			snprintf(value, sizeof(value), "%u:%02u.%02u", time/6000, time/100%60, time%100);
		}
		else { snprintf(value, sizeof(value), "--"); }
		RacerMenu_Text(value, 469, y, JUSTIFY_RIGHT | PERIWINKLE);
		if ((i-s_picker.offset)%2 == 0) { RacerMenu_Box(39, y-2, 434, 12, &kRacerInk); }
	}
}

static void RacerMenu_Details(void)
{
	const RacerProfile *profile = RacerSession_Get(s_picker.row);
	static const char *tabs[] = {"CAREER", "DRIVERS", "TRACKS"};
	for (int i = 0; i < 3; ++i)
	{
		bool active = i+1 == s_picker.page;
		RacerMenu_Text(tabs[i], 111+i*145, 53, JUSTIFY_CENTER | (active ? ORANGE : PERIWINKLE));
		if (active) { RacerMenu_Highlight(40+i*145, 50, 142, 14); }
	}
	if (s_picker.page == RACER_CAREER) { RacerMenu_Career(&profile->stats); }
	else { RacerMenu_History(&profile->stats); }
	const bool scroll = s_picker.page != RACER_CAREER && RacerMenu_List()->count > RACER_DETAIL_ROWS;
	RacerMenu_Frame(profile->stats.name, scroll ? "LEFT RIGHT PAGE   UP DOWN SCROLL   ^ BACK" : "LEFT RIGHT PAGE   * PLAY   ^ BACK");
}

// The pad grid works without an attached keyboard. On a keyboard start
// directly in the same native text editor used by the custom cup menu.
static const char *RacerMenu_Key(int key)
{
	static const char *keys[RACER_GRID_COUNT] = {
		"A","B","C","D","E","F","G","H","I","J",
		"K","L","M","N","O","P","Q","R","S","T",
		"U","V","W","X","Y","Z","-","_","SP","OK",
		"1","2","3","4","5","6","7","8","9","0",
	};
	return keys[key];
}

static void RacerMenu_DrawName(void)
{
	char preview[64];
	ContentText_Copy(preview, sizeof(preview), s_picker.typing ? NativeTextEdit_Value() : s_picker.name);
	RacerMenu_Title(preview[0] ? preview : "_", 256, 57, 296, JUSTIFY_CENTER | WHITE);
	RacerMenu_Box(100, 52, 312, 25, &kRacerInk);
	RacerMenu_Text("12 MAX   A-Z   0-9   SPACE   -   _", 256, 82, JUSTIFY_CENTER | PERIWINKLE);
	if (s_picker.typing)
	{
		RacerMenu_Text("TYPE YOUR NAME", 256, 118, JUSTIFY_CENTER | ORANGE);
		RacerMenu_Text("PRESS ENTER TO SAVE", 256, 139, JUSTIFY_CENTER | WHITE);
	}
	else
	{
		for (int i = 0; i < RACER_GRID_COUNT; ++i)
		{
			const int x = 76 + i % RACER_GRID_WIDTH * 40;
			const int y = 102 + i / RACER_GRID_WIDTH * 21;
			RacerMenu_Text(RacerMenu_Key(i), x, y, JUSTIFY_CENTER | (i == s_picker.key ? ORANGE : WHITE));
			if (i == s_picker.key) { RacerMenu_Highlight(x-16, y-3, 33, 15); }
		}
	}
	RacerMenu_Frame(s_picker.nameIndex == RacerSession_Count() ? "NEW PROFILE" : "RENAME",
	                s_picker.typing ? "BACKSPACE  ERASE    ESC  CANCEL" : "* TYPE   [ ERASE   START SAVE   ^ BACK");
}

static void RacerMenu_Focus(int row)
{
	s_picker.row = row;
	s_picker.page = RACER_PICK;
	s_picker.offset = row < RacerSession_Count() ? row - RACER_ROWS + 1 : 0;
	if (s_picker.offset < 0) { s_picker.offset = 0; }
	s_picker.error = NULL;
}

static void RacerMenu_FocusAvailable(void)
{
	int current = RacerSession_Player(s_picker.seat);
	int row = current >= 0 ? current : 0;
	while (row < RacerSession_Count() && RacerMenu_Owner(row) >= 0) { row++; }
	RacerMenu_Focus(row);
}

static void RacerMenu_Open(struct RectMenu *next, bool required, int seats, struct RectMenu *parent,
                           void (*continueSetup)(struct RectMenu *))
{
	s_picker.seats = seats;
	s_picker.seat = seats > 1 ? 1 : 0;
	s_picker.required = required;
	s_picker.next = next;
	s_picker.parent = parent;
	s_picker.continueSetup = continueSetup;
	RacerMenu_FocusAvailable();
	sdata->ptrDesiredMenu = &s_racerMenu;
	RECTMENU_ClearInputAndTaps();
}

static bool RacerMenu_Startup(struct RectMenu *mainMenu)
{
	if (s_racerPrompted || !RacerSession_Enabled()) { return false; }
	s_racerPrompted = true;
	RacerMenu_Open(mainMenu, true, 1, NULL, NULL);
	return true;
}

bool MM_Racers_AdventureLoad(struct RectMenu *next, int count)
{
	if (count < 2 || count > PLATFORM_INPUT_PAD_COUNT || !RacerSession_Enabled()) { return false; }
	RacerMenu_Open(next, true, count, NULL, NULL);
	return true;
}

static void RacerMenu_Close(bool proceed)
{
	sdata->ptrDesiredMenu = s_picker.next;
	GAME_TRACKER->demoCountdownTimer = TITLE_DEMO_IDLE_FRAMES;
	RECTMENU_ClearInputAndTaps();
	if (proceed && s_picker.continueSetup) { s_picker.continueSetup(s_picker.parent); }
}

static void RacerMenu_Choose(int index)
{
	if (!RacerSession_Assign(s_picker.seat, index))
	{
		s_picker.error = "ALREADY IN USE   -   CHOOSE ANOTHER";
		return;
	}
	if (s_picker.seat + 1 < s_picker.seats)
	{
		s_picker.seat++;
		RacerMenu_FocusAvailable();
		RECTMENU_ClearInputAndTaps();
		return;
	}
	RacerMenu_Close(true);
}

static void RacerMenu_EditName(int index, bool keyboard)
{
	const RacerProfile *existing = RacerSession_Get(index);
	s_picker.nameIndex = index;
	s_picker.key = 0;
	s_picker.page = RACER_NAME;
	s_picker.error = NULL;
	snprintf(s_picker.name, sizeof(s_picker.name), "%s", existing ? existing->stats.name : "");
	s_picker.typing = keyboard && NativeTextEdit_BeginForGame(s_picker.name, sizeof(s_picker.name));
	RECTMENU_ClearInputAndTaps();
}

static void RacerMenu_SaveName(void)
{
	for (char *p = s_picker.name; *p; p++)
	{
		if (*p >= 'a' && *p <= 'z') { *p += 'A' - 'a'; }
	}
	const bool create = s_picker.nameIndex == RacerSession_Count();
	const enum RacerEdit result = RacerSession_Name(s_picker.nameIndex, s_picker.name);
	if (result == RACER_EDIT_OK)
	{
		RacerMenu_Focus(s_picker.nameIndex);
		if (create) { RacerMenu_Choose(s_picker.nameIndex); }
		return;
	}
	s_picker.error = result == RACER_EDIT_INVALID ? "USE A-Z  0-9   NO OUTER SPACES OR GUEST" :
	                 result == RACER_EDIT_TAKEN ? "NAME ALREADY TAKEN" : "SAVE FAILED   -   TRY AGAIN OR GO BACK";
	if (s_picker.typing) { s_picker.typing = NativeTextEdit_BeginForGame(s_picker.name, sizeof(s_picker.name)); }
}

static void RacerMenu_NameInput(u32 tapped)
{
	if (s_picker.typing)
	{
		enum NativeTextEditResult result = NativeTextEdit_Result();
		if (result == NATIVE_TEXT_EDIT_ACTIVE) { return; }
		snprintf(s_picker.name, sizeof(s_picker.name), "%s", NativeTextEdit_Value());
		NativeTextEdit_Close();
		RECTMENU_ClearInputAndTaps();
		if (result == NATIVE_TEXT_EDIT_ACCEPTED) { RacerMenu_SaveName(); }
		else { RacerMenu_Focus(s_picker.row); }
		return;
	}
	if (tapped) { s_picker.error = NULL; }
	int step = tapped & BTN_LEFT ? -1 : tapped & BTN_RIGHT ? 1 : tapped & BTN_UP ? -RACER_GRID_WIDTH :
	           tapped & BTN_DOWN ? RACER_GRID_WIDTH : 0;
	if (step)
	{
		s_picker.key = (s_picker.key + RACER_GRID_COUNT + step) % RACER_GRID_COUNT;
		OtherFX_Play(0, 1);
	}
	size_t used = strlen(s_picker.name);
	if (tapped & BTN_TRIANGLE) { RacerMenu_Focus(s_picker.row); }
	else if (tapped & BTN_SQUARE)
	{
		if (used) { s_picker.name[used-1] = 0; }
	}
	else if (tapped & BTN_START) { RacerMenu_SaveName(); }
	else if (FullScreenMenu_Confirm(tapped))
	{
		const char *key = RacerMenu_Key(s_picker.key);
		if (!strcmp(key, "OK")) { RacerMenu_SaveName(); }
		else if (used < RACER_NAME_LIMIT)
		{
			s_picker.name[used] = !strcmp(key, "SP") ? ' ' : key[0];
			s_picker.name[used+1] = 0;
		}
	}
}

static void RacerMenu_Input(u32 tapped)
{
	if (s_picker.page == RACER_NAME)
	{
		RacerMenu_NameInput(tapped);
		return;
	}
	if (!tapped) { return; }
	s_picker.error = NULL;
	if (FullScreenMenu_Back(tapped))
	{
		if (s_picker.page != RACER_PICK) { RacerMenu_Focus(s_picker.row); }
		else if (s_picker.seat > 1)
		{
			int prior = RacerSession_Player(--s_picker.seat);
			RacerMenu_Focus(prior < 0 ? RacerMenu_GuestRow() : prior);
		}
		else if (s_picker.required) { RacerMenu_Choose(RACER_GUEST); }
		else { RacerMenu_Close(false); }
		return;
	}
	if ((tapped & (BTN_LEFT | BTN_RIGHT | BTN_L1 | BTN_R1)) && RacerSession_Get(s_picker.row))
	{
		int delta = tapped & (BTN_LEFT | BTN_L1) ? -1 : 1;
		if (s_picker.page == RACER_PICK) { s_picker.page = delta > 0 ? RACER_CAREER : RACER_TRACKS; }
		else { s_picker.page = RACER_CAREER + (s_picker.page - RACER_CAREER + delta + 3)%3; }
		s_picker.offset = 0;
		OtherFX_Play(0, 1);
		return;
	}
	if (tapped & (BTN_UP | BTN_DOWN))
	{
		int delta = tapped & BTN_UP ? -1 : 1;
		if (s_picker.page == RACER_PICK)
		{
			int count = RacerMenu_GuestRow()+1;
			s_picker.row = (s_picker.row + delta + count)%count;
			if (s_picker.row < s_picker.offset) { s_picker.offset = s_picker.row; }
			if (s_picker.row < RacerSession_Count() && s_picker.row >= s_picker.offset + RACER_ROWS)
			{
				s_picker.offset = s_picker.row - RACER_ROWS + 1;
			}
		}
		else if (s_picker.page != RACER_CAREER)
		{
			int offset = s_picker.offset + delta;
			if (offset >= 0 && offset + RACER_DETAIL_ROWS <= (int)RacerMenu_List()->count) { s_picker.offset = offset; }
		}
		OtherFX_Play(0, 1);
		return;
	}
	bool edit = (tapped & BTN_SQUARE) && s_picker.page == RACER_PICK && RacerSession_Get(s_picker.row);
	if (!edit && !FullScreenMenu_Confirm(tapped)) { return; }
	if (RacerMenu_Owner(s_picker.row) >= 0) { s_picker.error = "PROFILE ALREADY IN USE"; }
	else if (edit || s_picker.row == RacerMenu_CreateRow())
	{
		int player = s_picker.seat == 0 ? SharedMenu_Seat() : (GAMEPADS->gamepad[s_picker.seat].buttonsTapped ? s_picker.seat : 0);
		int device = NativeControls_GetPlayerDevice(player);
		RacerMenu_EditName(s_picker.row, device != NATIVE_CONTROLS_NO_DEVICE &&
		                    NativeControls_GetDeviceKind(device) == NATIVE_CONTROLS_DEVICE_KEYBOARD);
	}
	else { RacerMenu_Choose(s_picker.row == RacerMenu_GuestRow() ? RACER_GUEST : s_picker.row); }
}

static void RacerMenu_Update(struct RectMenu *menu)
{
	(void)menu;
	// Keep an individual join prompt local to that seat and the host.
	u32 tapped = s_picker.seat == 0 ? SharedMenu_Pad()->buttonsTapped :
	             (GAMEPADS->gamepad[0].buttonsTapped | GAMEPADS->gamepad[s_picker.seat].buttonsTapped);
	RacerMenu_Input(tapped);
	if (s_picker.page == RACER_NAME) { RacerMenu_DrawName(); }
	else if (s_picker.page == RACER_PICK) { RacerMenu_Picker(); }
	else { RacerMenu_Details(); }
}
