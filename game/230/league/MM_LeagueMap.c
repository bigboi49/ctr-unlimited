#include <math.h>

// The draw owns both the venue and the result at each stop. Browsing the
// route never changes currLEV, consumes the random stream or advances a race.
static struct
{
	int stop, level;
	char names[SEASON_LEGS][sizeof(((LeagueCircuit *)0)->title)];
	float yaw, tilt;
	bool inspect;
} s_map;

static void MM_TrackSelect_PrepareStill(int level);
static void MM_TrackSelect_DrawStill(int level,int x,int y);

static int LeagueMap_Current(const LeagueSeason *s)
{
	return s->info.completed<SEASON_ROUNDS ? (int)s->info.completed : SEASON_ROUNDS-1;
}

static void LeagueMap_Select(const LeagueSeason *s,int stop)
{
	s_map.stop=(stop+SEASON_ROUNDS)%SEASON_ROUNDS;
	// Resolve names when moving the cursor, including packages renamed
	// since the draw. Keep the saved label for unavailable courses.
	int start=(s_map.stop/SEASON_LEGS)*SEASON_LEGS;
	for (int j=0;j<SEASON_LEGS;j++)
	{
		const LeagueCircuit *event=&s->info.schedule[start+j];
		const int level=LeagueMenu_SeasonLevel(event);
		if (start+j==s_map.stop) { s_map.level=level; }
		const struct LevelInfo info=LevelInfo_Lookup(level);
		const char *title=LevelInfo_Title(&info,GAME_LANGUAGE_STRINGS);
		ContentText_Copy(s_map.names[j],sizeof(s_map.names[j]),title && *title ? title : event->title);
	}
	s_leagueMenu.error=false;
	MM_TrackSelect_PrepareStill(s_map.level);
}

static void LeagueMap_Open(const LeagueSeason *s)
{
	s_map.inspect=false;
	s_leagueMenu.row=LEAGUE_NEXT;
	s_leagueMenu.table=true;
	LeagueMap_Select(s,LeagueMap_Current(s));
}

static void LeagueMap_Input(u32 tapped)
{
	RacerBook *book=RacerSession_LeagueBook();
	const LeagueSeason *s=book->league->season;
	const int next=LeagueMap_Current(s);
	if (tapped & (BTN_L2|BTN_R2))
	{
		s_map.inspect=!s_map.inspect;
		s_map.yaw=0;
		s_map.tilt=.60f;
		OtherFX_Play(0,1);
		return;
	}
	if (tapped & (BTN_L1|BTN_R1))
	{
		int cup=(s_map.stop/SEASON_LEGS+SEASON_CUPS+(tapped&BTN_L1?-1:1))%SEASON_CUPS;
		LeagueMap_Select(s,cup==next/SEASON_LEGS ? next : cup*SEASON_LEGS);
		OtherFX_Play(0,1);
		return;
	}
	if (s_map.inspect)
	{
		u32 held=SharedMenu_Pad()->buttonsHeldCurrFrame|tapped;
		if (held & BTN_LEFT) { s_map.yaw+=.055f; }
		if (held & BTN_RIGHT) { s_map.yaw-=.055f; }
		if (held & BTN_UP) { s_map.tilt=fminf(.79f,s_map.tilt+.025f); }
		if (held & BTN_DOWN) { s_map.tilt=fmaxf(.18f,s_map.tilt-.025f); }
	}
	else if (tapped & (BTN_LEFT|BTN_RIGHT|BTN_UP|BTN_DOWN))
	{
		int delta=tapped & (BTN_LEFT|BTN_UP) ? -1:1;
		LeagueMap_Select(s,s_map.stop+delta);
		OtherFX_Play(0,1);
		return;
	}
	if ((tapped&BTN_SQUARE) && s->lineup.count && s->info.completed<SEASON_ROUNDS)
	{
		LeagueMap_Select(s,next);
		if (s_map.level>=0) { LeagueMenu_Attendance(s); }
		return;
	}
	if (!FullScreenMenu_Confirm(tapped)) { return; }
	if (s->info.completed>=SEASON_ROUNDS)
	{
		s_leagueMenu.table=false;
		s_leagueMenu.row=LEAGUE_NEXT;
		return;
	}
	if (s_map.stop!=next)
	{
		s_map.inspect=false;
		LeagueMap_Select(s,next);
		return;
	}
	if (s_map.level<0)
	{
		if (LeagueMenu_ReplaceTrack(book)) { LeagueMap_Select(s,next); }
		else { s_leagueMenu.error=true; }
		return;
	}
	LeagueMenu_EnterRace(s,false);
}

#include <widescreen.h>
#include <platform/graphics/native_scenery.h>

typedef struct { const NativeFlatFace *faces; u32 count; } LeagueIsland;
#include "LeagueIslands.inc"

enum
{
	MAP_WIDTH=324, MAP_TOP=26, MAP_BOTTOM=194,
	MAP_DOT=0x31, MAP_DOT_BIG=0x32,
	MAP_SKY_STEPS=54, MAP_ZOOM_Y=123
};
typedef struct { int x,y; } LeagueMapPoint;
static const LeagueMapPoint s_islandCentre[]={{60,163},{60,70},{162,115},{264,163},{264,70}};
// These are Cup stops, never track IDs. Each row belongs to a single island.
static const LeagueMapPoint s_stops[]={
	{91,174},{49,178},{21,158},{32,137},
	{27,81},{17,57},{62,76},{96,64},
	{122,110},{146,128},{184,127},{202,109},
	{226,158},{249,176},{288,174},{306,153},
	{305,68},{279,85},{236,80},{261,62}
};
static const LeagueMapPoint s_bends[]={
	{70,169},{20,176},{15,146},{65,107},
	{10,73},{34,65},{81,74},{91,94},
	{123,130},{164,119},{204,126},{198,142},
	{228,175},{270,183},{309,169},{278,111},
	{304,88},{257,90},{222,61}
};
_Static_assert(len(s_islands)==SEASON_CUPS && len(s_islandCentre)==SEASON_CUPS &&
               len(s_stops)==SEASON_ROUNDS && len(s_bends)+1==SEASON_ROUNDS,"Update the tour when changing Cup sizes");

static void LeagueMap_Island(int cup, bool close)
{
	const LeagueIsland *mesh=&s_islands[cup];
	const LeagueMapPoint centre=s_islandCentre[cup];
	const float yaw=close?s_map.yaw:0.0f;
	const float tilt=close?s_map.tilt:0.60f;
	const float sn=sinf(yaw), cs=cosf(yaw), up=cosf(tilt), down=sinf(tilt);
	const float scale=close ? 0.326f : 0.120f;
	const float aspect=Widescreen_GetFactor()/1000.0f;
	const float width=close ? scale*(16.0f/9.0f)*aspect : .205f*(.5f+.5f*aspect);
	const float depth=1.0f/512.0f;
	const NativeFlatView view={
		.x=close ? MAP_WIDTH/2 : centre.x, .y=close ? MAP_ZOOM_Y : centre.y,
		.right={cs*width,0,-sn*width},
		.down={sn*down*scale,-up*scale,cs*down*scale},
		.toward={sn*up*depth,down*depth,cs*up*depth}
	};
	struct DB *db=GAME_TRACKER->backBuffer;
	NativeScenery_DrawFlat(mesh->faces,mesh->count,&view,&db->primMem,db->otMem.uiOT);
}

static void LeagueMap_Quad(int ax,int ay,int bx,int by,int cx,int cy,int dx,int dy,Color top,Color bottom)
{
	struct DB *db=GAME_TRACKER->backBuffer;
	POLY_G4 *p=(POLY_G4 *)db->primMem.cursor;
	if ((char *)(p+1)>=(char *)db->primMem.guardEnd) { return; }
	*p=(POLY_G4){0};
	setPolyG4(p);
	setXY4(p,ax,ay,bx,by,cx,cy,dx,dy);
	setRGB0(p,top.r,top.g,top.b);
	setRGB1(p,top.r,top.g,top.b);
	setRGB2(p,bottom.r,bottom.g,bottom.b);
	setRGB3(p,bottom.r,bottom.g,bottom.b);
	AddPrim(db->otMem.uiOT,p);
	db->primMem.cursor=p+1;
}

static void LeagueMap_Sea(void)
{
	const Color navy={.r=11,.g=44,.b=120}, blue={.r=4,.g=146,.b=205};
	const int mid=(MAP_TOP+MAP_BOTTOM)/2;
	const int clock=GAME_TRACKER->timer;
	for (int i=0;i<MAP_SKY_STEPS;i++)
	{
		int x=4+(i*71+i*i*13)%(MAP_WIDTH-16);
		int y=MAP_TOP+4+(i*31+i*i*3)%(MAP_BOTTOM-MAP_TOP-8);
		int light=(MATH_Sin(i*369+(clock&255)*16)+4096)>>8;
		Color tint={.r=33+light,.g=125+light,.b=195+light};
		RacerMenu_Box(x,y,2+light/6,1,&tint);
		if (light>=27)
		{
			Color sparkle={.r=119,.g=217,.b=246};
			RacerMenu_Box(x+3,y-2,3,1,&sparkle);
		}
	}
	LeagueMap_Quad(0,MAP_TOP,MAP_WIDTH,MAP_TOP,0,mid,MAP_WIDTH,mid,navy,blue);
	LeagueMap_Quad(0,mid,MAP_WIDTH,mid,0,MAP_BOTTOM,MAP_WIDTH,MAP_BOTTOM,blue,navy);
}

static void LeagueMap_Medallion(int x,int y,int radius,Color top,Color bottom)
{
	int r=radius, w=Widescreen_ScaleWidth(r*2);
	int dx=w/2,dy=r/2;
	LeagueMap_Quad(x-dx,y-r,x+dx,y-r,x-w,y-dy,x+w,y-dy,top,top);
	LeagueMap_Quad(x-w,y-dy,x+w,y-dy,x-w,y+dy,x+w,y+dy,top,bottom);
	LeagueMap_Quad(x-w,y+dy,x+w,y+dy,x-dx,y+r,x+dx,y+r,bottom,bottom);
}

static void LeagueMap_Stop(int index,int completed)
{
	const LeagueMapPoint pos=s_stops[index];
	const bool chosen=index==s_map.stop;
	const bool next=index==completed;
	const bool done=index<completed;
	const int x=pos.x,y=pos.y,r=chosen?8:index>=9?7:6;
	const Color amber={.r=255,.g=135,.b=10}, yellow={.r=255,.g=244,.b=92};
	const Color blue={.r=51,.g=97,.b=178}, deep={.r=12,.g=25,.b=60};
	if (chosen)
	{
		int bob=MATH_Sin((GAME_TRACKER->timer&63)*64)>>11;
		LeagueMenu_Icon(LEAGUE_ARROW_ICON,x,y-r-6+bob,FP(1.15),yellow,amber,ANG(90));
	}
	if (done)
	{
		LeagueMenu_Icon(MM_CUP_SELECT_STAR_ICON_ID,x,y,chosen?FP(1.36):FP(1.05),yellow,amber,0);
	}
	else
	{
		char text[8];
		snprintf(text,sizeof(text),"%d",index+1);
		DecalFont_DrawLineScaledOT(text,x,y-(chosen?4:3),FONT_SMALL,JUSTIFY_CENTER|(chosen||next?ORANGE:WHITE),
		                           chosen?FP(1.12):FP(0.91),GAME_TRACKER->backBuffer->otMem.uiOT);
	}
	LeagueMap_Medallion(x,y,r-1,done?kLeagueUp:blue,deep);
	LeagueMap_Medallion(x,y,r,chosen||next?yellow:done?kLeagueUp:kLeagueWhite,chosen||next?amber:kLeagueMuted);
	LeagueMap_Medallion(x,y+1,r+1,kLeagueBase,kLeagueBase);
}

// A continuous dark ribbon makes the original HUD dots readable over ice
// and light sand. Sample both edges from the tangent of the same curve.
static void LeagueMap_Link(int index,int steps,Color ink)
{
	const LeagueMapPoint a=s_stops[index],b=s_bends[index],c=s_stops[index+1];
	LeagueMapPoint left={0},right={0};
	for (int j=0;j<=steps;j++)
	{
		int t=steps-j;
		int x=(t*t*a.x+2*t*j*b.x+j*j*c.x)/(steps*steps);
		int y=(t*t*a.y+2*t*j*b.y+j*j*c.y)/(steps*steps);
		float dx=(b.x-a.x)*t+(c.x-b.x)*j;
		float dy=((b.y-a.y)*t+(c.y-b.y)*j)*1.78f;
		float scale=3.4f/sqrtf(dx*dx+dy*dy+1);
		int u=(int)roundf(dy*scale),v=(int)roundf(-dx*scale*.56f);
		LeagueMapPoint first={x-u,y-v}, second={x+u,y+v};
		if (j)
		{
			LeagueMap_Quad(left.x,left.y,right.x,right.y,first.x,first.y,second.x,second.y,ink,ink);
		}
		left=first;
		right=second;
	}
}

static void LeagueMap_Trail(const LeagueSeason *s)
{
	const int completed=s->info.completed;
	for (int i=0;i<SEASON_ROUNDS;i++) { LeagueMap_Stop(i,completed); }
	const Color gold={.r=255,.g=184,.b=26}, mint={.r=65,.g=242,.b=146};
	for (int i=0;i<SEASON_ROUNDS-1;i++)
	{
		const LeagueMapPoint a=s_stops[i],b=s_bends[i],c=s_stops[i+1];
		const int link=(i+1)%SEASON_LEGS==0;
		const int steps=link?11:5;
		const bool selected=!link && i/SEASON_LEGS==s_map.stop/SEASON_LEGS;
		for (int j=1;j<steps;j++)
		{
			int t=steps-j;
			int x=(t*t*a.x+2*t*j*b.x+j*j*c.x)/(steps*steps);
			int y=(t*t*a.y+2*t*j*b.y+j*j*c.y)/(steps*steps);
			Color tint=i<completed ? mint : selected?gold:kLeagueWhite;
			int dot=selected && ((GAME_TRACKER->timer>>2)%steps)==j ? MAP_DOT_BIG:MAP_DOT;
			LeagueMenu_Icon(dot,x,y,FP(.83),tint,tint,0);
		}
		const Color path={.r=8,.g=27,.b=59};
		LeagueMap_Link(i,steps,path);
	}
}

static void LeagueMap_Details(const LeagueSeason *s)
{
	int i=s_map.stop, cup=i/SEASON_LEGS;
	const int completed=s->info.completed;
	const SeasonRow *me=Season_Row(s,LeagueMenu_Player());
	char line[96];
	LeagueMenu_Label(s_map.names[i%SEASON_LEGS],418,31,178,JUSTIFY_CENTER,kLeagueWhite,FONT_SMALL);
	if (s_map.level>=0) { MM_TrackSelect_DrawStill(s_map.level,330,42); }
	else
	{
		LeagueMenu_Label("UNAVAILABLE",418,72,163,JUSTIFY_CENTER,kLeagueDown,FONT_SMALL);
		RacerMenu_Box(330,42,176,75,&kLeagueBase);
	}
	if (i<completed)
	{
		if (me && me->places[i])
		{
			int place=me->places[i];
			int id=LeagueMenu_Player();
			int change=s->ladder[RACER_MAX_PROFILES+id].changes[i];
			if (i>=SEASON_CUT && Season_Finalist(s,id))
			{
				snprintf(line,sizeof(line),"FINISH  %d    +%d PTS",place,Season_Points(place));
			}
			else if (change==SEASON_UNKNOWN_CHANGE) { snprintf(line,sizeof(line),"FINISH  %d",place); }
			else { snprintf(line,sizeof(line),"FINISH  %d    RATING %+d",place,change); }
			LeagueMenu_Label(line,418,122,171,JUSTIFY_CENTER,change<0 && change!=SEASON_UNKNOWN_CHANGE && i<SEASON_CUT?kLeagueDown:kLeagueWhite,FONT_SMALL);
		}
		else
		{
			LeagueMenu_Label("1ST",332,122,33,0,kRacerGold,FONT_SMALL);
			LeagueMenu_Name(s->info.winners[i],368,122,135,0);
		}
	}
	else
	{
		const char *format=i>=SEASON_CUT ? "FINALS" : Season_RivalEvent(i) ? "RIVAL DRAW":"MIXED DRAW";
		LeagueMenu_Label(format,334,122,98,0,kLeagueAccent,FONT_SMALL);
		LeagueMenu_Label(i==completed ? "NEXT":"LATER",502,122,62,JUSTIFY_RIGHT,i==completed?kRacerGold:kLeagueMuted,FONT_SMALL);
	}
	for (int j=0;j<SEASON_LEGS;j++)
	{
		int k=cup*SEASON_LEGS+j,y=139+j*14;
		snprintf(line,sizeof(line),"%02d",k+1);
		LeagueMenu_Label(line,332,y,20,0,k==completed?kRacerGold:kLeagueMuted,FONT_SMALL);
		LeagueMenu_Label(s_map.names[j],357,y,146,0,k==i?kRacerGold:kLeagueWhite,FONT_SMALL);
		if (k==i) { RacerMenu_Highlight(328,y-3,180,13); }
		else if (j%2==0) { RacerMenu_Box(328,y-3,180,13,&kLeagueRule); }
	}
	RacerMenu_Box(MAP_WIDTH,MAP_TOP,512-MAP_WIDTH,MAP_BOTTOM-MAP_TOP,&kLeagueTile);
}

static void LeagueMap_Draw(const LeagueSeason *s)
{
	const int cup=s_map.stop/SEASON_LEGS;
	char meta[48],hint[112];
	const bool selected=s_map.stop==(int)s->info.completed;
	const bool finished=s->info.completed==SEASON_ROUNDS;
	const char *action=finished ? "* HQ" : !selected ? "* FIND NEXT" : s_map.level<0 ? "* REPLACE TRACK" :
	                   "* HEAT";
	snprintf(meta,sizeof(meta),"S%u   RACE %d/%d",s->info.number,s_map.stop+1,SEASON_ROUNDS);
	if (s_map.inspect)
	{
		snprintf(hint,sizeof(hint),"ARROWS ROTATE   L1 R1 STAGE    %s%s   ^ MAP",action,s->lineup.count?"   [ LINEUP":"");
		LeagueMap_Island(cup,true);
	}
	else
	{
		snprintf(hint,sizeof(hint),"<> RACE   L1 R1 STAGE   R2 ZOOM   %s%s   ^ HQ",action,s->lineup.count?"   [ LINEUP":"");
		LeagueMap_Trail(s);
		for (int k=0;k<SEASON_CUPS;k++) { LeagueMap_Island(k,false); }
	}
	LeagueMap_Sea();
	LeagueMap_Details(s);
	LeagueMenu_Label(Season_CupName(cup),267,9,141,JUSTIFY_CENTER,kRacerGold,FONT_SMALL);
	LeagueMenu_Panel("WORLD MAP",meta,s_leagueMenu.error?"COULD NOT REPLACE TRACK    ^ HQ":hint);
}
