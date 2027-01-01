// Hall of Fame. The archive grows oldest first, the selector presents
// newest first. Resolve only one dance model at a time, outside drawing.
enum { HALL_ROWS=7 };
static struct
{
	bool active,detail;
	int row,stamp;
	struct PodiumPreview *actor;
} s_hall;

static void Hall_Close(void)
{
	PodiumPreview_Free(s_hall.actor);
	memset(&s_hall,0,sizeof(s_hall));
}

static void Hall_Select(const SeasonHall *hall,int row)
{
	PodiumPreview_Free(s_hall.actor);
	s_hall.actor=NULL;
	s_hall.row=row;
	s_hall.stamp=GAME_TRACKER->msInThisLEV;
	if (!hall->count) { return; }
	const SeasonHonour *record=&hall->entries[hall->count-1-row];
	if (record->podium[0].seat.family>=0)
	{
		s_hall.actor=PodiumPreview_Load(LeagueSession_Character(&record->podium[0].seat),true);
	}
	if (!record->count) { s_hall.detail=false; }
}

static void Hall_Open(const SeasonHall *hall)
{
	s_hall.active=true;
	s_hall.detail=false;
	Trophy_Build();
	Hall_Select(hall,0);
}

static void Hall_Input(const SeasonHall *hall,u32 tapped)
{
	if (FullScreenMenu_Back(tapped))
	{
		if (s_hall.detail) { s_hall.detail=false; }
		else { Hall_Close(); }
		return;
	}
	int n=(int)hall->count;
	if (!n) { return; }
	const SeasonHonour *r=&hall->entries[n-1-s_hall.row];
	if (tapped&(BTN_UP|BTN_DOWN|BTN_LEFT|BTN_RIGHT))
	{
		int step=tapped&(BTN_UP|BTN_DOWN)?1:HALL_ROWS;
		int pos=s_hall.row+(tapped&(BTN_UP|BTN_LEFT)?-step:step);
		if (pos<0) { pos=s_hall.row?0:n-1; }
		if (pos>=n) { pos=s_hall.row==n-1?0:n-1; }
		if (pos!=s_hall.row) { Hall_Select(hall,pos); OtherFX_Play(0,1); }
	}
	else if (r->count && (tapped&BTN_SQUARE)) { Awards_Encore(r); }
	else if (r->count && FullScreenMenu_Confirm(tapped))
	{
		s_hall.detail=!s_hall.detail;
		OtherFX_Play(0,1);
	}
}

static void Hall_Results(const SeasonHonour *r)
{
	const SeasonMedal *winner=r->podium;
	SeasonRow totals=Hall_Totals(r);
	char line[96];
	LeagueMenu_Label(Hall_Name(winner),16,32,142,0,Hall_Ink(winner),FONT_SMALL);
	snprintf(line,sizeof(line),"SEED %u    %u WINS    %u FINALS PTS",winner->seed,totals.wins,totals.points);
	LeagueMenu_Label(line,495,32,319,JUSTIFY_RIGHT,kAwardGold,FONT_SMALL);
	// Two columns in calendar order. Zero means that the driver sat out.
	for (int col=0;col<2;col++)
	{
		int x=10+col*250;
		LeagueMenu_Label("RD",x+4,47,19,0,kLeagueMuted,FONT_SMALL);
		LeagueMenu_Label("TRACK",x+29,47,90,0,kLeagueMuted,FONT_SMALL);
		LeagueMenu_Label("POS",x+196,47,29,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
		if (col) { LeagueMenu_Label("PTS",x+235,47,31,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL); }
		for (int row=0;row<SEASON_ROUNDS/2;row++)
		{
			int i=col*(SEASON_ROUNDS/2)+row,y=60+row*12;
			int pos=r->places[i];
			Color ink=pos==1?kAwardGold:pos==2?kAwardIce:pos==3?kAwardBronze:kLeagueWhite;
			snprintf(line,sizeof(line),"%d",i+1);
			LeagueMenu_Label(line,x+22,y,20,JUSTIFY_RIGHT,i>=SEASON_CUT?kAwardGold:kLeagueAccent,FONT_SMALL);
			LeagueMenu_Label(r->tracks[i],x+29,y,132,0,kLeagueWhite,FONT_SMALL);
			if (pos) { snprintf(line,sizeof(line),"%d",pos); }
			else { snprintf(line,sizeof(line),"OUT"); }
			LeagueMenu_Label(line,x+196,y,29,JUSTIFY_RIGHT,pos?ink:kLeagueMuted,FONT_SMALL);
			if (i>=SEASON_CUT)
			{
				snprintf(line,sizeof(line),"%d",Season_Points(pos));
				LeagueMenu_Label(line,x+235,y,29,JUSTIFY_RIGHT,pos?ink:kLeagueMuted,FONT_SMALL);
			}
			if (i>=SEASON_CUT) { RacerMenu_Box(x,y-2,2,12,&kAwardGold); }
			if (!(row&1)) { RacerMenu_Box(x,y-2,241,12,&kLeagueTile); }
		}
	}
	snprintf(line,sizeof(line),"FINALS CUP    %u WINS    %u POINTS",winner->wins,winner->points);
	LeagueMenu_Label(line,256,182,474,JUSTIFY_CENTER,kAwardBright,FONT_SMALL);
}

static void Hall_Champion(const SeasonHonour *r,int time)
{
	const SeasonMedal *gold=r->podium;

	char line[96];
	// Backlit alcove with a rotating cup on the left and the saved winning
	// character on the right. A retired package still has a readable result.
	const Color high={68,34,104},low={29,26,69},beam={114,68,131};
	if (r->count) { snprintf(line,sizeof(line),"%u TITLE%s",r->titles,r->titles==1?"":"S"); }
	else { snprintf(line,sizeof(line),"CHAMPION"); }
	LeagueMenu_Label(line,256,36,95,JUSTIFY_CENTER,kAwardBright,FONT_SMALL);
	int x=s_hall.actor?256:349;
	float size=s_hall.actor?.66f:.79f;
	Awards_Glint(x,81,size,time);
	Trophy_Draw(x,81,size,.35f+time*.0012f);
	if (s_hall.actor)
	{
		int rise=LeagueResults_Tween(12,0,time,260);
		PodiumPreview_Draw(s_hall.actor,391,105+rise,145,72,.29f*sinf(time*.002f),time);
		LeagueMap_Quad(333,102+rise,449,102+rise,319,111+rise,463,111+rise,kRacerGold,kAwardBright);
	}
	Awards_Title(Hall_Name(gold),350,112,266,.92f,Hall_Ink(gold));
	Awards_Band(201,110,300,23,kLeagueTile,kLeagueBase);
	for (int i=0;i<3;i++)
	{
		int a=225+i*100+(MATH_Sin((time+i*510)&4095)>>7);
		LeagueMap_Quad(a-12,31,a+12,31,323+i*25,110,340+i*25,110,beam,low);
	}
	Awards_Band(201,31,300,81,high,low);
	RacerMenu_Box(200,30,302,104,&kRacerGold);
	if (!r->count)
	{
		LeagueMenu_Label("CHAMPION RECORDED",350,146,285,JUSTIFY_CENTER,kAwardGold,FONT_SMALL);
		LeagueMenu_Label("OLDER SAVE    NO RACE DATA",350,165,285,JUSTIFY_CENTER,kLeagueMuted,FONT_SMALL);
		return;
	}
	for (uint32_t i=0;i<r->count;i++)
	{
		const SeasonMedal *m=r->podium+i;
		int top=138+i*13;
		const Color medal=i==0?kAwardGold:i==1?kAwardIce:kAwardBronze;
		snprintf(line,sizeof(line),"%u",i+1);
		LeagueMenu_Label(line,219,top,16,JUSTIFY_RIGHT,medal,FONT_SMALL);
		LeagueMenu_Label(Hall_Name(m),232,top,141,0,Hall_Ink(m),FONT_SMALL);
		snprintf(line,sizeof(line),"%u FINALS PTS",m->points);
		LeagueMenu_Label(line,495,top,111,JUSTIFY_RIGHT,medal,FONT_SMALL);
		if (!(i&1)) { RacerMenu_Box(201,top-2,300,12,&kLeagueTile); }
	}
	if (r->count>=2)
	{
		const SeasonMedal *second=gold+1;
		int margin=gold->points-second->points;
		if (margin) { snprintf(line,sizeof(line),"WON BY %d POINT%s",margin,margin==1?"":"S"); }
		else { snprintf(line,sizeof(line),"TIED    WON ON %s",gold->wins>second->wins?"WINS":"SEED"); }
		LeagueMenu_Label(line,350,181,284,JUSTIFY_CENTER,kAwardGold,FONT_SMALL);
	}
}

static void Hall_Draw(const SeasonHall *hall)
{
	const int time=GAME_TRACKER->msInThisLEV-s_hall.stamp;
	if (!hall->count)
	{
		Trophy_Draw(256,80,1.02f,.38f+time*.001f);
		LeagueMenu_Label("THE FIRST TITLE IS STILL OPEN",256,139,463,JUSTIFY_CENTER,kAwardGold,FONT_SMALL);
		LeagueMenu_Label("FINISH A SEASON TO RECORD ITS CHAMPION",256,160,467,JUSTIFY_CENTER,kLeagueWhite,FONT_SMALL);
		LeagueMenu_Panel("HALL OF FAME","0 CHAMPIONS","^ LEAGUE HQ");
		return;
	}
	const SeasonHonour *record=&hall->entries[hall->count-1-s_hall.row];
	char line[64];
	snprintf(line,sizeof(line),"SEASON %u",record->number);
	if (s_hall.detail)
	{
		Hall_Results(record);
		LeagueMenu_Panel("TITLE RUN",line,"UP DOWN SEASON    [ REPLAY    ^ HALL");
		return;
	}
	Hall_Champion(record,time);
	LeagueMenu_Label("SEASON",15,35,57,0,kLeagueMuted,FONT_SMALL);
	LeagueMenu_Label("CHAMPION",80,35,108,0,kLeagueMuted,FONT_SMALL);
	int start=s_hall.row/HALL_ROWS*HALL_ROWS;
	for (int j=0;j<HALL_ROWS && start+j<(int)hall->count;j++)
	{
		const SeasonHonour *r=&hall->entries[hall->count-1-start-j];
		int top=52+j*18;
		char n[16];
		snprintf(n,sizeof(n),"%u",r->number);
		LeagueMenu_Label(n,53,top,38,JUSTIFY_RIGHT,kAwardGold,FONT_SMALL);
		LeagueMenu_Label(Hall_Name(r->podium),67,top,120,0,Hall_Ink(r->podium),FONT_SMALL);
		if (start+j==s_hall.row) { RacerMenu_Highlight(10,top-4,182,16); }
		else { RacerMenu_Box(10,top-4,182,16,&kLeagueTile); }
	}
	char page[40];
	snprintf(page,sizeof(page),"PAGE %d/%u",1+start/HALL_ROWS,(hall->count+HALL_ROWS-1)/HALL_ROWS);
	LeagueMenu_Label(page,100,181,176,JUSTIFY_CENTER,kLeagueMuted,FONT_SMALL);
	LeagueMenu_Panel("HALL OF FAME",line,record->count?"UP DOWN SEASON   <> PAGE   * TITLE RUN   [ REPLAY   ^ HQ":"UP DOWN SEASON   <> PAGE   ^ HQ");
}
