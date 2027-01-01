// Shared full-screen League layout. The original UI surface is 512 by 216.
// Submit foreground first, then its background on the same ordering table.
static const Color kLeagueBase = {.r=7,.g=12,.b=28};
static const Color kLeagueTile = {.r=16,.g=26,.b=49};
static const Color kLeagueRule = {.r=39,.g=55,.b=86};
static const Color kLeagueAccent = {.r=97,.g=218,.b=218};
static const Color kLeagueMuted = {.r=159,.g=183,.b=219};
static const Color kLeagueWhite = {.r=240,.g=245,.b=255};
static const Color kLeagueUp = {.r=107,.g=238,.b=170};
static const Color kLeagueDown = {.r=255,.g=138,.b=128};

static Color LeagueMenu_RankInk(int division)
{
	static const Color ink[SEASON_DIVISIONS]={
		{.r=208,.g=144,.b=255}, {.r=94,.g=170,.b=255}, {.r=79,.g=234,.b=212},
		{.r=255,.g=211,.b=76}, {.r=214,.g=223,.b=239}, {.r=232,.g=155,.b=98}
	};
	return (unsigned)division<SEASON_DIVISIONS ? ink[division] : kLeagueMuted;
}

static Color LeagueMenu_Readable(uint32_t rgb)
{
	// Preserve hue. Lift dark kart paints just enough for the midnight panels.
	Color c = Character_RgbToColor(rgb);
	int light = (3*c.r + 6*c.g + c.b) / 10;
	if (light < 163)
	{
		const int amount = 163-light;
		c.r += (255-c.r)*amount/(255-light);
		c.g += (255-c.g)*amount/(255-light);
		c.b += (255-c.b)*amount/(255-light);
	}
	return c;
}

static Color LeagueMenu_Ink(int member)
{
	return LeagueMenu_Readable(LeagueSession_Color(member));
}

static void LeagueMenu_Label(const char *text, int x, int y, int width, int align, Color ink, int font)
{
	const int w = DecalFont_GetLineWidth((char *)text,font);
	int scale = w > width ? FP(1.0)*width / w : FP(1.0);
	DecalFont_DrawTintedOT((char *)text,x,y,font,align,scale,FP(1.0),ink,GAME_TRACKER->backBuffer->otMem.uiOT);
}

enum { LEAGUE_ARROW_ICON = 0x38 };

// Retail map pips, the Cup results star, and the menu's rotating arrow.
static void LeagueMenu_Icon(int code,int x,int y,int scale,Color top,Color bottom,int angle)
{
	const struct IconGroup *group=GAME_TRACKER->iconGroup[MM_CUP_SELECT_STAR_ICON_GROUP];
	if (!group || (unsigned)code>=(unsigned)group->numIcons) { return; }
	struct Icon *icon=(ICONGROUP_GETICONS(group))[code];
	if (!icon) { return; }
	struct DB *db=GAME_TRACKER->backBuffer;
	if (angle)
	{
		DecalHUD_Arrow2D(icon,x,y,&db->primMem,db->otMem.uiOT,top,top,bottom,bottom,0,scale,angle);
		return;
	}
	int w=(icon->texLayout.u1-icon->texLayout.u0)*scale>>12;
	int h=(icon->texLayout.v2-icon->texLayout.v0)*scale>>12;
	DecalHUD_DrawPolyGT4(icon,x-w/2,y-h/2,&db->primMem,db->otMem.uiOT,top,top,bottom,bottom,0,scale);
}

static void LeagueMenu_Name(int id, int x, int y, int width, int align)
{
	LeagueMenu_Label(LeagueSession_Name(id),x,y,width,align,LeagueMenu_Ink(id),FONT_SMALL);
}

static void LeagueMenu_Footer(const char *hint)
{
	if (RacerSession_Unavailable()) { hint = "SAVE UNREADABLE   -   GUEST ONLY"; }
	else if (RacerSession_Unsaved()) { hint = "SAVE FAILED   -   CHECK DISK OR OTHER GAME"; }
	int w = DecalFont_GetLineWidth((char *)hint,FONT_SMALL);
	DecalFont_DrawLineScaledOT((char *)hint,256,201,FONT_SMALL,JUSTIFY_CENTER | WHITE,
	                          w > 480 ? FP(1.0)*480/w : FP(1.0), GAME_TRACKER->backBuffer->otMem.uiOT);
	RacerMenu_Box(0,194,512,1,&kLeagueRule);
	RacerMenu_Box(0,195,512,21,&kLeagueTile);
}

static void LeagueMenu_Panel(const char *title, const char *meta, const char *hint)
{
	RacerMenu_Checker(13,8);
	RacerMenu_Title(title,71,4,252,ORANGE);
	LeagueMenu_Label(meta,498,9,165,JUSTIFY_RIGHT,kLeagueWhite,FONT_SMALL);
	LeagueMenu_Footer(hint);
	RacerMenu_Box(0,0,512,25,&kLeagueTile);
	RacerMenu_Box(0,25,512,1,&kRacerGold);
	RacerMenu_Box(0,0,512,216,&kLeagueBase);
}

static void LeagueMenu_Rank(int pos,int x,int y,int width,int align)
{
	const int rank=Season_DivisionOfSeed(pos);
	LeagueMenu_Label(pos ? Season_DivisionName(rank) : "UNRANKED",x,y,width,align,LeagueMenu_RankInk(rank),FONT_SMALL);
}

static void LeagueMenu_Change(const LeagueStats *stats, int x, int y)
{
	if (!stats || !stats->starts) { return; }
	char label[16];
	snprintf(label,sizeof(label),"%+d",stats->change);
	Color ink = !stats->change ? kLeagueMuted : stats->change > 0 ? kLeagueUp : kLeagueDown;
	LeagueMenu_Label(label,x,y,36,JUSTIFY_RIGHT,ink,FONT_SMALL);
}

static void LeagueMenu_Table(const RacerBook *book)
{
	const bool standings = s_leagueMenu.row == LEAGUE_STANDINGS;
	const bool heat = s_leagueMenu.row == LEAGUE_OTHERS;
	const int count = LeagueMenu_Count(), start = s_leagueMenu.selected / LEAGUE_ROWS * LEAGUE_ROWS;
	char meta[48], line[96];
	if (heat && !s_leagueMenu.heat && book->league->season && book->league->season->info.otherFinal)
	{
		snprintf(meta,sizeof(meta),"FINALS   1/%d",League_HeatCount(book->league));
	}
	else if (heat) { snprintf(meta,sizeof(meta),"HEAT %d/%d",s_leagueMenu.heat+1,League_HeatCount(book->league)); }
	else { snprintf(meta,sizeof(meta),"%d RACERS   %d/%d",count,start / LEAGUE_ROWS + 1,(count+LEAGUE_ROWS-1)/LEAGUE_ROWS); }
	for (int column=0; column<2; column++)
	{
		if (column && start+8>=count) { break; }
		int x = 10 + 249*column;
		LeagueMenu_Label(standings?"":"POS",x+30,32,28,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
		LeagueMenu_Label("RACER",x+39,32,90,0,kLeagueMuted,FONT_SMALL);
		LeagueMenu_Label(standings?"STARTS":"RATING",x+194,32,53,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
		LeagueMenu_Label(standings?"WINS":"LAST",x+236,32,36,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
		for (int j=0; j<8; j++)
		{
			const int i=start + column*8 + j;
			if (i>=count) { break; }
			const int id=LeagueMenu_Entry(i);
			const LeagueSeason *s=book->league->season;
			int rating=s ? League_Rating(book,id) : RACER_UNRANKED;
			if (!standings && s && !s->info.completed)
			{
				// Last Race still refers to the previous season until the first start.
				const LeagueCareer *career=League_Career(book->league,id);
				rating=career && career->samples ? (int)career->trend[0].rating : RACER_UNRANKED;
			}
			const int y=48 + j*15;
			const LeagueStats *stats=League_Stats(book,id);
			if (!standings)
			{
				snprintf(line,sizeof(line),"%d",i+1);
				LeagueMenu_Label(line,x+30,y,25,JUSTIFY_RIGHT,i<3?kRacerGold:kLeagueMuted,FONT_SMALL);
			}
			LeagueMenu_Name(id,x+39,y,108,0);
			if (standings && stats) { snprintf(line,sizeof(line),"%u",stats->starts); }
			else if (rating>=0) { snprintf(line,sizeof(line),"%d",rating); }
			else { snprintf(line,sizeof(line),"-"); }
			LeagueMenu_Label(line,x+194,y,40,JUSTIFY_RIGHT,kLeagueWhite,FONT_SMALL);
			if (standings && stats) { RacerMenu_Number(stats->wins,x+236,y); }
			else if (rating>=0) { LeagueMenu_Change(stats,x+236,y); }
			if (i==s_leagueMenu.selected) { RacerMenu_Highlight(x,y-3,242,14); }
			else if (!(j%2)) { RacerMenu_Box(x,y-3,242,14,&kLeagueTile); }
		}
	}
	RacerMenu_Box(255,31,1,132,&kLeagueRule);
	if (start+8>=count)
	{
		const int member=LeagueMenu_Entry(s_leagueMenu.selected);
		const LeagueCareer *career=League_Career(book->league,member);
		LeagueMenu_Label(LeagueSession_Name(member),277,53,203,0,LeagueMenu_Ink(member),FONT_BIG);
		LeagueMenu_Rank(LeagueMenu_ChampRank(member),277,80,203,0);
		if (career)
		{
			LeagueMenu_Label("PEAK",277,110,107,0,kLeagueMuted,FONT_SMALL);
			RacerMenu_Number(career->peak,479,110);
			LeagueMenu_Label("PODIUMS",277,131,107,0,kLeagueMuted,FONT_SMALL);
			RacerMenu_Number(career->podiums,479,131);
		}
		RacerMenu_Box(266,40,228,116,&kLeagueTile);
	}
	const int selected=LeagueMenu_Entry(s_leagueMenu.selected);
	const LeagueStats *stats=League_Stats(book,selected);
	LeagueMenu_Name(selected,18,177,151,0);
	LeagueMenu_Label(LeagueSession_EngineName(selected),180,177,111,0,kLeagueMuted,FONT_SMALL);
	if (stats) { snprintf(line,sizeof(line),"%u STARTS   %u WINS",stats->starts,stats->wins); }
	else { snprintf(line,sizeof(line),"UNRANKED"); }
	LeagueMenu_Label(line,493,177,193,JUSTIFY_RIGHT,kLeagueWhite,FONT_SMALL);
	RacerMenu_Box(10,170,3,21,&kRacerGold);
	RacerMenu_Box(13,170,488,21,&kLeagueTile);
	LeagueMenu_Panel(heat?"OTHER RACES":standings?"RACERS":"LAST RACE",meta,
		heat ? "LEFT RIGHT HEAT   UP DOWN ROW   * CARD   ^ BACK" :
		standings ? "LEFT RIGHT PAGE   UP DOWN ROW   * CARD   [ ME   ^ BACK" :
		LeagueSession_HasResults(book->league) ? "UP DOWN ROW   * CARD   [ ME   R2 RESULTS   ^ BACK" : "UP DOWN ROW    * CARD    [ ME    ^ BACK");
}

static const char *LeagueMenu_Form(int id, const LeagueCareer *c)
{
	return id < 0 ? "PLAYER" : !c || !c->morale ? "STEADY" : c->morale > 0 ? "CONFIDENT" : "SHAKEN";
}

static void LeagueMenu_Banner(int member, const LeagueCareer *c)
{
	char subtitle[64];
	snprintf(subtitle,sizeof(subtitle),"%s   %s",LeagueSession_EngineName(member),member>=0?LeagueMenu_Form(member,c):"");
	LeagueMenu_Label(LeagueSession_Name(member),17,33,237,0,LeagueMenu_Ink(member),FONT_BIG);
	LeagueMenu_Label(subtitle,493,38,225,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
	for (int i=0;i<4;++i) { RacerMenu_Box(12+123*i,55,119,2,i==s_leagueMenu.tab?&kRacerGold:&kLeagueRule); }
}

static void LeagueMenu_Metric(const char *title, const char *value, int col)
{
	int x = 12+164*col;
	LeagueMenu_Label(title,x+8,72,75,0,kLeagueMuted,FONT_SMALL);
	LeagueMenu_Label(value,x+149,67,62,JUSTIFY_RIGHT,kLeagueWhite,FONT_BIG);
	RacerMenu_Box(x,62,158,27,&kLeagueTile);
}
