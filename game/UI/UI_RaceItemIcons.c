// Compact sprites in the HUD's logical pixel grid. Coalesce runs of the
// same colour and keep the icon in the original turbo's rotated bounds.
enum { BOX_ICON_W = 24, BOX_ICON_H = 22 };
static const char s_screenIcon[BOX_ICON_H][BOX_ICON_W + 1] = {
	"            #####       ",
	"           #WWWWL##     ",
	"        ###WWLLLLLL#    ",
	"       #WWLLLMMMMML#    ",
	"      #WLLLMMMMMMML##   ",
	"      #LLMMMMMMMMMMMM#  ",
	"   ###LMM#MMMMMMM#MMML# ",
	"  #WWLLMM##MMMMM##MMML# ",
	" #WLLMMMM#Y#MMM#Y#MMML# ",
	" #LLMMVMM#YY###YY#MMM#  ",
	" #LMMVVVMM###V###MMMV## ",
	"  #MMMMMMMMVVVVVMMMMVVL#",
	"  #VVVMMMMMMMMMMMMMVVVL#",
	"##LVVVVMMVVMMMVVVVVVVV# ",
	"#LLVVVVVVVVVVVVVVKVVV#  ",
	"#VVVVVVKKVVVVVKKK####   ",
	" #KKKK#VVKKKKKVV#       ",
	"  #### ##VVVVV##   ##   ",
	"    ##   #####    #LM#  ",
	"   #LL#     ##     ##   ",
	"    ##     #MV#         ",
	"            ##          ",
};

static const char s_dripIcon[BOX_ICON_H][BOX_ICON_W + 1] = {
	"             #      ##  ",
	"     ####   #B#  ###g#  ",
	"     #ghh## #B###ghg#   ",
	"      #gghg##B#ghgg#    ",
	"       ##ggg#Bgggg#     ",
	"      ######rR####      ",
	"    ##RrrRRRRRRRrr##    ",
	"   #rRRWWRRRRRRRRRRr#   ",
	"  #rRRWWROOOOORRRRRr#   ",
	"  #rRWWOOOYOOOOOORRRr#  ",
	"  #RRROOYYYYYYOOOORRr#  ",
	"  #rROOYYYyyyyYYOOORr#  ",
	"  #rROOYYyyyyyyYYOORr#  ",
	"   #rOOYYyyyyyyYYOOr#   ",
	"    #rOOYYYYYYYYOOor#   ",
	"    ##roOOOOOOOOoo##    ",
	"    #C##roooooor## #    ",
	"   #CWc####rr###  #C#   ",
	"    ##    #C#    #CWc#  ",
	"         #CWC#    ###   ",
	"         #Cwc#          ",
	"          ###           ",
};

// Packed BGR, matching ColorCode_SetPacked.
static const u32 s_boxPalette[128] = {
	['#'] = 0x160a09, ['W'] = 0xffffff, ['L'] = 0xffe6d9, ['M'] = 0xcdac9f,
	['V'] = 0x8e615f, ['K'] = 0x462135, ['Y'] = 0x00ddff, ['y'] = 0x65fcff,
	['g'] = 0x1a8909, ['h'] = 0x39ff85, ['r'] = 0x071ba6, ['R'] = 0x072dfa,
	['o'] = 0x0772c8, ['O'] = 0x008eff, ['C'] = 0xffe34b, ['c'] = 0xd76603,
	['w'] = 0xfffaff, ['B'] = 0x07469c,
};

static void UI_BoxRun(int x, int y, int w, int h, u32 bgr)
{
	if (w > 0 && h > 0)
	{
		RECT rect = {x, y, w, h};
		Color color;
		ColorCode_SetPacked(&color, bgr);
		CTR_Box_DrawSolidBox(&rect, &color, GAME_TRACKER->pushBuffer_UI.ptrOT, &GAME_TRACKER->backBuffer->primMem);
	}
}

static void UI_BoxSprite(const char rows[][BOX_ICON_W + 1], int x, int y, int w, int h)
{
	for (int row = 0; row < BOX_ICON_H; row++)
	{
		int top = row * h / BOX_ICON_H;
		for (int i = 0; i < BOX_ICON_W;)
		{
			int start = i;
			u8 key = (u8)rows[row][i++];
			while (i < BOX_ICON_W && rows[row][i] == key)
			{
				i++;
			}
			if (key != ' ')
			{
				int left = start * w / BOX_ICON_W;
				UI_BoxRun(x + left, y + top, i * w / BOX_ICON_W - left,
				          (row + 1) * h / BOX_ICON_H - top, s_boxPalette[key]);
			}
		}
	}
}

static void UI_BoxDrawExtra(int item, int x, int y, int scale, const struct Driver *driver)
{
	struct GameTracker *g = GAME_TRACKER;
	struct Icon *turbo = g->ptrIcons[UI_WEAPON_ICON_BASE + HELD_ITEM_TURBO];
	if (!turbo)
	{
		return;
	}
	const int w = (turbo->texLayout.v2 - turbo->texLayout.v0) * scale >> 12;
	const int h = (turbo->texLayout.u1 - turbo->texLayout.u0) * scale >> 12;
	const int width = Widescreen_ScaleWidth(w);
	const int left = x + Widescreen_CenteredEdgeShift(w);

	if (driver->raceItems.drops && !(g->gameMode1 & (BATTLE_MODE | CRYSTAL_CHALLENGE)))
	{
		for (int k = 0; k < driver->raceItems.drops; k++)
		{
			const int px = left + k * width / VEH_DRIP_FRUIT;
			UI_BoxRun(px + 1, y + h + 1, width / VEH_DRIP_FRUIT - 2, 2, 0xffe34b);
			UI_BoxRun(px, y + h, width / VEH_DRIP_FRUIT, 4, 0x281408);
		}
	}
	if (item == HELD_ITEM_SMOKE || item == HELD_ITEM_WUMPA_DRIP)
	{
		// Use the native 47 by 31 weapon footprint, including the rounding
		// of both rotated edges at each viewport scale and aspect ratio.
		const int visibleW = w - 2 * Widescreen_CenteredEdgeShift(w);
		const int borderX = (2 * scale + 0x800) >> 12;
		const int insetY = (scale + 0x800) >> 12;
		RECT frame = {left + borderX, y + insetY, visibleW - 2 * borderX, h - ((5 * scale + 0x800) >> 12)};
		const Color black = MakeColor(0, 0, 0);
		UI_BoxSprite(item == HELD_ITEM_SMOKE ? s_screenIcon : s_dripIcon, left, y, visibleW, h - insetY);
		CTR_Box_DrawWireBox(&frame, &black, g->pushBuffer_UI.ptrOT, &g->backBuffer->primMem);
		CTR_Box_DrawClearBox(&frame, &black, 0, g->pushBuffer_UI.ptrOT, &g->backBuffer->primMem);
	}
}
