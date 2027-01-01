// The game clock advances at 960 units per second. Read it once per menu
// update so neither the race simulation nor the render rate controls the tween.
enum { RESULT_REVEAL=2180, RESULT_HOLD=4080, RESULT_STAGGER=22 };
static struct
{
	LeagueResultHeat heat;
	struct CharacterReference icons[SEASON_FINALISTS];
	int index, story, focus, climb, count;
	int start, elapsed, changed;
	bool manual, summary, ready, titleHeat;
} s_post;

static void LeagueResults_Open(const RacerBook *book, int index, bool animate)
{
	s_post.ready=LeagueSession_Results(book,index,&s_post.heat);
	if (!s_post.ready) { return; }
	const LeaguePreview *field=&s_post.heat.field;
	int gain=0;
	s_post.index=index;
	s_post.climb=s_post.focus=-1;
	for (int i=0;i<field->count;i++)
	{
		s_post.icons[i]=LeagueSession_Character(&field->seats[i]);
		const LeagueResultRow *r=&s_post.heat.rows[i];
		if (r->rank && r->previous-r->rank>gain) { gain=r->previous-r->rank; s_post.climb=i; }
	}
	const LeagueSeason *s=book->league->season;
	s_post.titleHeat=s->info.completed>SEASON_CUT && Season_Finalist(s,field->seats[0].member);
	s_post.count=1+field->duelCount+(s_post.climb>=0);
	s_post.story=field->duelCount && (index || s->info.completed%SEASON_LEGS) ? 1 : 0;
	s_post.manual=s_post.summary=false;
	s_post.elapsed=animate?0:RESULT_REVEAL;
	s_post.start=GAME_TRACKER->msInThisLEV-s_post.elapsed;
	s_post.changed=RESULT_REVEAL;
}

static void LeagueResults_Settle(int now)
{
	s_post.elapsed=RESULT_REVEAL;
	s_post.start=now-RESULT_REVEAL;
	s_post.changed=RESULT_REVEAL;
}

static void LeagueResults_Input(const RacerBook *book, u32 tapped)
{
	const int now=GAME_TRACKER->msInThisLEV;
	const int old=s_post.elapsed;
	s_post.elapsed=now-s_post.start;
	if (s_post.ready && !tapped)
	{
		if ((old<400 && s_post.elapsed>=400) || (old<980 && s_post.elapsed>=980)) { OtherFX_Play(0,1); }
		if (old<1740 && s_post.elapsed>=1740) { OtherFX_Play(1,1); }
		if (!s_post.manual && !s_post.summary && s_post.count>1 && s_post.elapsed-s_post.changed>=RESULT_HOLD)
		{
			s_post.story=(s_post.story+1)%s_post.count;
			s_post.changed=s_post.elapsed;
		}
		return;
	}
	if (FullScreenMenu_Back(tapped))
	{
		s_leagueMenu.table=s_leagueMenu.recap=false;
		return;
	}
	if (tapped&BTN_SQUARE)
	{
		s_leagueMenu.recap=false;
		s_leagueMenu.row=LEAGUE_POINTS;
		s_leagueMenu.table=true;
		return;
	}
	if (FullScreenMenu_Confirm(tapped))
	{
		if (s_post.ready && s_post.elapsed<RESULT_REVEAL) { LeagueResults_Settle(now); }
		else if (Season_AtAwards(book->league->season)) { Awards_Open(book->league,false); }
		else { s_leagueMenu.recap=false; }
		return;
	}
	if (!s_post.ready) { return; }
	if (tapped&BTN_R2)
	{
		s_post.summary=!s_post.summary;
		LeagueResults_Settle(now);
		OtherFX_Play(0,1);
		return;
	}
	if (s_post.summary) { return; }
	if (tapped&(BTN_L1|BTN_R1))
	{
		int n=1+League_HeatCount(book->league);
		LeagueResults_Open(book,(s_post.index+n+(tapped&BTN_L1?-1:1))%n,false);
		OtherFX_Play(0,1);
		return;
	}
	if (!(tapped&(BTN_LEFT|BTN_RIGHT|BTN_UP|BTN_DOWN))) { return; }
	if (s_post.elapsed<RESULT_REVEAL) { LeagueResults_Settle(now); }
	s_post.manual=true;
	s_post.changed=s_post.elapsed;
	if (tapped&(BTN_LEFT|BTN_RIGHT))
	{
		s_post.story=(s_post.story+s_post.count+(tapped&BTN_LEFT?-1:1))%s_post.count;
		s_post.focus=-1;
	}
	else
	{
		int n=s_post.heat.field.count;
		if (s_post.focus<0) { s_post.focus=(tapped&BTN_UP)?n-1:0; }
		else { s_post.focus=(s_post.focus+n+(tapped&BTN_UP?-1:1))%n; }
	}
	OtherFX_Play(0,1);
}

static float LeagueResults_Ease(int age, int duration)
{
	if (age<=0) { return 0; }
	if (age>=duration) { return 1; }
	float t=(float)age/duration;
	return t*t*(3.0f-2.0f*t);
}

static int LeagueResults_Tween(int a,int b,int age,int duration)
{
	return a+(int)roundf((b-a)*LeagueResults_Ease(age,duration));
}

static void LeagueResults_Number(int n,int x,int y,int w,Color ink,bool sign,int pulse)
{
	char label[16];
	snprintf(label,sizeof(label),sign && n>0?"+%d":"%d",n);
	int width=DecalFont_GetLineWidth(label,FONT_SMALL);
	int scale=w<width ? FP(1.0)*w/width : FP(1.0);
	// A short pop as each counter lands. Right alignment keeps the columns fixed.
	int bounce=pulse>0 && pulse<230 ? MATH_Sin(pulse*2048/230) : 0;
	DecalFont_DrawTintedOT(label,x,y-(bounce>>11),FONT_SMALL,JUSTIFY_RIGHT,
	                      scale,FP(1.0)+bounce/4,ink,GAME_TRACKER->backBuffer->otMem.uiOT);
}

static void LeagueResults_Arrow(int x,int y,int gain)
{
	if (!gain) { return; }
	const Color *ink=gain>0?&kLeagueUp:&kLeagueDown;
	for (int i=0;i<4;i++) { RacerMenu_Box(x-i,y+(gain>0?i:3-i),1+i*2,1,ink); }
}

static void LeagueResults_Row(int i,int base,int y,bool featured)
{
	const LeagueResultRow *r=&s_post.heat.rows[i];
	const SeasonSeat *seat=&s_post.heat.field.seats[i];
	const int age=s_post.elapsed-i*RESULT_STAGGER;
	if (age<0) { return; }
	const float rest=1.0f-LeagueResults_Ease(age,286);
	// Enter from the nearest edge, then settle a few pixels back.
	int offset=(int)roundf(250*rest*rest-18*rest*(1-rest));
	if (offset>242) { return; }
	const int x=base+(base<256?-offset:offset);
	const Color gold={.r=255,.g=215,.b=78}, silver={.r=211,.g=228,.b=255}, bronze={.r=247,.g=159,.b=101};
	const Color place=i==0?gold:i==1?silver:i==2?bronze:kLeagueMuted;
	LeagueResults_Number(i+1,x+16,y,15,place,false,age-245);
	Color tint=MM_CHARACTER_SELECT_NEUTRAL_COLOR;
	RECTMENU_DrawPolyGT4(LOAD_GetCharacterIcon(s_post.icons[i]),x+19,y-2,&GAME_TRACKER->backBuffer->primMem,
	                     GAME_TRACKER->backBuffer->otMem.uiOT,tint,tint,tint,tint,TRANS_50_DECAL,FP(0.44));
	LeagueMenu_Name(seat->member==LEAGUE_GUEST?seat->family:seat->member,x+38,y,r->pad?38:56,0);
	if (r->pad)
	{
		char pad[12];
		snprintf(pad,sizeof(pad),"P%d",r->pad);
		LeagueMenu_Label(pad,x+94,y,16,JUSTIFY_RIGHT,gold,FONT_SMALL);
	}
	if (seat->member==LEAGUE_GUEST)
	{
		LeagueMenu_Label("GUEST",x+153,y,47,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
		LeagueMenu_Label("-",x+191,y,20,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
		LeagueMenu_Label("-",x+214,y,18,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
	}
	else
	{
		int gain=LeagueResults_Tween(0,r->delta,age-323,650);
		int award=LeagueResults_Tween(0,r->earned,age-675,555);
		LeagueResults_Number(r->rating-r->delta+gain,x+126,y,30,kLeagueWhite,false,age-973);
		LeagueResults_Number(gain,x+152,y,24,gain>0?kLeagueUp:gain<0?kLeagueDown:kLeagueMuted,true,age-973);
		if (s_post.titleHeat) { LeagueResults_Number(award,x+191,y,23,award?gold:kLeagueMuted,true,age-1230); }
		else { LeagueMenu_Rank(r->rank,x+192,y,37,JUSTIFY_RIGHT); }
		int rank=r->previous ? LeagueResults_Tween(r->previous,r->rank,age-985,620) : r->rank;
		LeagueResults_Number(rank,x+216,y,21,kLeagueWhite,false,age-1605);
		int move=r->previous-rank;
		if (!r->previous) { LeagueMenu_Label("NEW",x+245,y,27,JUSTIFY_RIGHT,kLeagueAccent,FONT_SMALL); }
		else if (!move) { LeagueMenu_Label("-",x+240,y,14,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL); }
		else
		{
			LeagueResults_Arrow(x+221,y+2,move);
			LeagueResults_Number(abs(move),x+246,y,20,move>0?kLeagueUp:kLeagueDown,false,age-1605);
		}
	}
	if (r->pad || featured || !i) { RacerMenu_Box(x,y-3,2,14,r->pad?&kRacerGold:featured?&kLeagueAccent:&gold); }
	const Color winner={.r=64,.g=44,.b=24}, local={.r=24,.g=53,.b=94};
	const Color *fill=featured?&kRacerBlue:r->pad?&local:!i?&winner:i%2?&kLeagueBase:&kLeagueTile;
	if (age>=240 && age<900)
	{
		// A brief light sweep follows the row as it settles.
		int edge=LeagueResults_Tween(0,228,age-240,660);
		const Color glow={.r=fill->r+18,.g=fill->g+22,.b=fill->b+32};
		RacerMenu_Box(x+edge+2,y-3,18,14,&glow);
	}
	RacerMenu_Box(x+2,y-3,246,14,fill);
}

static void LeagueResults_Focus(int index,int x)
{
	const SeasonSeat *seat=&s_post.heat.field.seats[index];
	int id=seat->member;
	const LeagueResultRow *r=&s_post.heat.rows[index];
	char text[96];
	LeagueMenu_Name(id==LEAGUE_GUEST?seat->family:id,x+16,169,144,0);
	if (r->pad) { snprintf(text,sizeof(text),"P%d    FINISHED %d",r->pad,index+1); }
	else { snprintf(text,sizeof(text),"FINISHED %d",index+1); }
	LeagueMenu_Label(text,x+16,181,144,0,kLeagueMuted,FONT_SMALL);
	if (id==LEAGUE_GUEST)
	{
		LeagueMenu_Label("GUEST     UNRANKED",x+180,174,270,0,kLeagueWhite,FONT_SMALL);
		return;
	}
	snprintf(text,sizeof(text),"RATING %d   %+d",r->rating,r->delta);
	LeagueMenu_Label(text,x+179,168,185,0,kLeagueWhite,FONT_SMALL);
	LeagueMenu_Rank(r->rank,x+480,168,102,JUSTIFY_RIGHT);
	if (s_post.titleHeat) { snprintf(text,sizeof(text),"GLOBAL %d     +%d PTS    %d FINALS PTS",r->rank,r->earned,r->points); }
	else if (r->previous) { snprintf(text,sizeof(text),"GLOBAL %d     MOVE %+d",r->rank,r->previous-r->rank); }
	else { snprintf(text,sizeof(text),"ENTERED AT %d",r->rank); }
	LeagueMenu_Label(text,x+179,181,303,0,kLeagueAccent,FONT_SMALL);
}

static void LeagueResults_Duel(const LeaguePreviewDuel *d,int x)
{
	const LeaguePreview *f=&s_post.heat.field;
	const char *stage=!d->previousHeat?"NEW RIVALRY":d->ahead==d->behind?"ALL SQUARE":
	    d->ahead==d->behind+1?"TAKES LEAD":d->heat>d->previousHeat?"HEATING UP":
	    d->heat<d->previousHeat?"COOLING OFF":"REMATCH";
	char line[88];
	LeagueMenu_Label(stage,x+17,168,113,0,kLeagueDown,FONT_SMALL);
	snprintf(line,sizeof(line),"DUEL  %d/%d",s_post.story,f->duelCount);
	LeagueMenu_Label(line,x+17,181,110,0,kLeagueMuted,FONT_SMALL);
	LeagueMenu_Name(f->seats[d->left].member,x+276,168,135,JUSTIFY_RIGHT);
	snprintf(line,sizeof(line),"%u - %u",d->ahead,d->behind);
	LeagueMenu_Label(line,x+314,168,66,JUSTIFY_CENTER,kRacerGold,FONT_SMALL);
	LeagueMenu_Name(f->seats[d->right].member,x+353,168,136,0);
	char margin[40];
	int a=s_post.heat.rows[d->left].clock, b=s_post.heat.rows[d->right].clock;
	if (a>0 && b>=a)
	{
		int gap=(int)(((int64_t)(b-a)*100+480)/960);
		if (gap) { snprintf(margin,sizeof(margin),"GAP  %d.%02d SEC",gap/100,gap%100); }
		else { snprintf(margin,sizeof(margin),"PHOTO FINISH"); }
	}
	else if (d->closeThisRace) { snprintf(margin,sizeof(margin),"CLOSE FINISH"); }
	else if (d->right==d->left+1) { snprintf(margin,sizeof(margin),"ONE PLACE APART"); }
	else { snprintf(margin,sizeof(margin),"%d PLACES APART",d->right-d->left); }
	snprintf(line,sizeof(line),"%s    %u HIT%s THIS RACE",margin,d->hitsThisRace,d->hitsThisRace==1?"":"S");
	LeagueMenu_Label(line,x+314,181,352,JUSTIFY_CENTER,kLeagueWhite,FONT_SMALL);
}

static void LeagueResults_Story(const LeagueState *state,const LeaguePreviewDuel *duel)
{
	const LeagueSeason *s=state->season;
	const LeaguePreview *f=&s_post.heat.field;
	int done=s->info.completed;
	int age=s_post.elapsed-s_post.changed;
	int x=age<0 ? 0 : LeagueResults_Tween(12,0,age,178);
	char line[96];
	if (s_post.focus>=0) { LeagueResults_Focus(s_post.focus,x); }
	else if (duel) { LeagueResults_Duel(duel,x); }
	else if (s_post.story>f->duelCount && age>=0)
	{
		const LeagueResultRow *r=&s_post.heat.rows[s_post.climb];
		LeagueMenu_Label("BIGGEST CLIMB",x+18,174,117,0,kLeagueUp,FONT_SMALL);
		LeagueMenu_Name(f->seats[s_post.climb].member,x+148,174,136,0);
		snprintf(line,sizeof(line),"%d TO %d    UP %d PLACE%s",r->previous,r->rank,r->previous-r->rank,r->previous-r->rank==1?"":"S");
		LeagueMenu_Label(line,x+488,174,193,JUSTIFY_RIGHT,kLeagueWhite,FONT_SMALL);
	}
	else
	{
		const SeasonSeat *winner=&f->seats[0];
		const bool crown=done==SEASON_ROUNDS && !s_post.index;
		int id=crown?s->info.champion:winner->member==LEAGUE_GUEST?winner->family:winner->member;
		LeagueMenu_Label(crown?"CHAMPION":"RACE WINNER",x+18,174,106,0,kRacerGold,FONT_SMALL);
		LeagueMenu_Label(LeagueSession_Name(id),x+132,169,164,0,LeagueMenu_Ink(id),FONT_BIG);
		if (done==SEASON_ROUNDS)
		{
			if (crown) { snprintf(line,sizeof(line),"%d FINALS POINTS",Season_Row(s,s->info.champion)->points); }
			else { snprintf(line,sizeof(line),"SEASON COMPLETE"); }
		}
		else if (done==SEASON_CUT)
		{
			int local=0;
			for (int i=0;i<f->count;i++)
			{
				if (s_post.heat.rows[i].pad && Season_Finalist(s,f->seats[i].member)) { ++local; }
			}
			if (f->humans) { snprintf(line,sizeof(line),"%d OF %d LOCAL RACERS QUALIFIED",local,f->humans); }
			else { snprintf(line,sizeof(line),"TOP 16 LOCKED FOR THE FINALS"); }
		}
		else { snprintf(line,sizeof(line),"NEXT  %s",s->info.schedule[done].title); }
		LeagueMenu_Label(line,x+487,174,177,JUSTIFY_RIGHT,kLeagueWhite,FONT_SMALL);
	}
	RacerMenu_Box(8,163,3,29,duel?&kLeagueDown:&kRacerGold);
	RacerMenu_Box(11,163,493,29,&kLeagueTile);
}

// Small bursts use the same Cup star and palette as the map. Their timing
// depends only on the UI clock, never on the sequence for the next race.
static void LeagueResults_Flourish(void)
{
	int age=s_post.elapsed-1420;
	if (age<0 || age>=720) { return; }
	const Color light={.r=254,.g=249,.b=148};
	for (int i=0;i<12;i++)
	{
		int t=age-(i%4)*32;
		if (t<=0 || t>=610) { continue; }
		float p=t/610.0f;
		int x=38+(int)((i*17%55-27)*p);
		int y=17+(int)(p*((i*13%17)-32)+36*p*p);
		if (y<3 || y>24) { continue; }
		if (i%4==0) { LeagueMenu_Icon(MM_CUP_SELECT_STAR_ICON_ID,x,y,(int)(FP(0.9)*(1-p)),light,kRacerGold,0); }
		else { RacerMenu_Box(x,y,2,2,i%2?&kLeagueAccent:&light); }
	}
}

static void LeagueResults_Draw(const LeagueState *state)
{
	if (!s_post.ready || s_post.summary) { LeagueMenu_Recap(state); return; }
	const LeagueSeason *s=state->season;
	const LeaguePreview *f=&s_post.heat.field;
	const bool settled=s_post.elapsed>=RESULT_REVEAL;
	const LeaguePreviewDuel *pair=settled && s_post.focus<0 && s_post.story>0 && s_post.story<=f->duelCount ?
	                             &f->duels[s_post.story-1] : NULL;
	const int per=(f->count+1)/2;
	for (int col=0;col<2;col++)
	{
		const int x=6+252*col;
		LeagueMenu_Label("FIN",x+1,30,20,0,kLeagueMuted,FONT_SMALL);
		LeagueMenu_Label("RACER",x+38,30,68,0,kLeagueMuted,FONT_SMALL);
		LeagueMenu_Label("RATING",x+125,30,54,JUSTIFY_CENTER,kLeagueMuted,FONT_SMALL);
		LeagueMenu_Label(s_post.titleHeat?"PTS":"RANK",x+192,30,38,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
		LeagueMenu_Label("POS",x+232,30,31,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
		for (int j=0;j<per && col*per+j<f->count;j++)
		{
			int i=col*per+j;
			bool lit=i==s_post.focus || (pair && (pair->left==i || pair->right==i)) ||
			         (settled && s_post.focus<0 && s_post.story>f->duelCount && i==s_post.climb);
			LeagueResults_Row(i,x,45+j*15,lit);
		}
	}
	RacerMenu_Box(255,30,1,129,&kLeagueRule);
	LeagueResults_Story(state,pair);
	LeagueResults_Flourish();
	char meta[48],hint[112];
	int done=s->info.completed;
	if (s_post.index)
	{
		snprintf(meta,sizeof(meta),"%s  %d/%d",s->info.otherFinal && s_post.index==1?"TITLE HEAT":"AI HEAT",
		         s_post.index,League_HeatCount(state));
	}
	else { snprintf(meta,sizeof(meta),"R%d/%d    %d KARTS",done,SEASON_ROUNDS,f->count); }
	LeagueMenu_Label(s->info.schedule[done-1].title,250,9,155,JUSTIFY_CENTER,kRacerGold,FONT_SMALL);
	const char *action=!settled?"SKIP":Season_AtAwards(s)?"AWARDS":s_leagueMenu.table?"MAP":"HQ";
	snprintf(hint,sizeof(hint),"<> STORY   UP DOWN RACER   %sR2 RECAP   [ TABLE   * %s   ^ HQ",
	         League_HeatCount(state)?"L1 R1 HEAT   ":"",action);
	LeagueMenu_Panel("RESULTS",meta,hint);
}
