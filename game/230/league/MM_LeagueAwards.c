#include <game/LOAD/PodiumPreview.h>
#include <platform/native_audio.h>
#include <game/custom-characters/character_policy.h>

// One presentation for every local pad and for spectators. Resolve the
// whole field at the boundary, including racers from the simulated heats.
enum AwardPage { AW_PODIUM, AW_TABLE, AW_FINALISTS, AW_CHAMPION };
enum AwardFilter { AW_ALL, AW_RISING, AW_FALLING, AW_LOCAL, AW_FILTERS };
enum { AW_ROWS=8, AW_MEDALS=SEASON_MEDALS, AW_REWARD_FX=0x67, AW_DIVISION_TIME=2090, AW_LANDING=375, AW_PODIUM_TIME=5010, AW_CUT_TIME=2580, AW_TITLE_TIME=2950 };
typedef struct
{
	int id, oldRank, oldDivision, division, score;
} AwardRow;

static struct
{
	int cup, count, page, elapsed, start, duration, filter, first, matches;
	int promoted, relegated, local, biggest, finalists, featured;
	bool replay, history, finals;
	struct PodiumPreview *actors[AW_MEDALS+1];
	int featuredActor;
	SeasonStanding medals[AW_MEDALS];
	int podiumCount;
	const SeasonHonour *archive;
	AwardRow rows[SEASON_CAP];
	int order[SEASON_CAP];
	struct CharacterReference podium[AW_MEDALS], cut[SEASON_FINALISTS], portrait;
} s_awards;

static const Color kAwardGold={255,219,85}, kAwardIce={174,228,255}, kAwardBronze={255,157,91};
static const Color kAwardBright={255,250,178}, kAwardNight={10,12,43};

static struct CharacterReference Awards_Character(const LeagueState *state,int id)
{
	const SeasonLineup *l=&state->season->lineup;
	for (unsigned i=0;i<l->count;i++)
	{
		if (l->seats[i].member==id) { return LeagueSession_Character(&l->seats[i]); }
	}
	if ((unsigned)id>=state->data.count) { return (struct CharacterReference){.baseID=-1}; }
	SeasonSeat seat={.family=id};
	snprintf(seat.key,sizeof(seat.key),"%s",state->opponents[id].key);
	struct CharacterReference ref=LeagueSession_Character(&seat);
	if (ref.identity) { ref.identity=state->opponents[id].key; }
	return ref;
}

static int Awards_Move(int rank)
{
	const AwardRow *r=&s_awards.rows[rank];
	if (!r->oldRank) { return 0; }
	return s_awards.finals ? r->oldRank-rank-1 : r->oldDivision-r->division;
}

static void Awards_Filter(int filter)
{
	s_awards.filter=filter;
	s_awards.matches=s_awards.first=0;
	for (int i=0;i<s_awards.count;i++)
	{
		int move=Awards_Move(i);
		if ((filter==AW_RISING && move<=0) || (filter==AW_FALLING && move>=0) ||
		    (filter==AW_LOCAL && s_awards.rows[i].id>=0)) { continue; }
		s_awards.order[s_awards.matches++]=i;
	}
}

static const int kStepStart[AW_MEDALS]={3480,2180,935};
// Only the line started by this screen belongs to the ceremony. Visiting
// standings, skipping or leaving must not silence an unrelated XA stream.
static int s_awardLine=-1;
static void Awards_Quiet(void)
{
	NativeAudio_FadeCrowd();
	if (s_awardLine>=0 && sdata->XA_Playing_Category==CDSYS_XA_TYPE_GAME &&
	    sdata->XA_Playing_Index==s_awardLine && NativeAudio_IsXAPlaying())
	{
		CDSYS_XAPauseForce();
	}
	s_awardLine=-1;
}

enum AwardReaction { AW_WIN, AW_SECOND, AW_THIRD, AW_PROMOTION, AW_DEMOTION, AW_TITLE };
static void Awards_Speak(struct CharacterReference racer,int reaction)
{
	if ((unsigned)racer.baseID>=GAME_CHARACTER_COUNT || !sdata->vol_Voice) { return; }
	const struct NativeCharacterMetadata *entry=racer.identity?NativeCharacterLibrary_Find(racer.identity):NULL;
	if (racer.identity && (!entry || entry->voices==NATIVE_CHARACTER_SOURCE_OFF)) { return; }
	// The original cast has first/second/third place clips after the race
	// events. Imported racers use their own boost, jump or setback reactions.
	const int finish=NATIVE_CHARACTER_XA_VOICES;
	int role[]={finish,finish+1,finish+2,0,4,1};
	if (entry && entry->voices==NATIVE_CHARACTER_SOURCE_CUSTOM)
	{
		const int choices[][3]={{0,1,6},{6,7,8},{4,5,2},{1,6,0},{5,4,3},{7,1,0}};
		for (int i=0;i<3;i++)
		{
			int clip=choices[reaction][i];
			if (NativeCharacterLibrary_VoicePath(entry,clip,true)) { role[reaction]=clip; break; }
			if (i==2 && entry->muteMissingVoices) { return; }
		}
	}
	int xa=CustomCharacter_XAVoiceID(racer.baseID,role[reaction]);
	if (xa<0) { return; }
	if (NativeAudio_IsXAPlaying())
	{
		if (reaction!=AW_WIN || s_awardLine<0 || sdata->XA_Playing_Category!=CDSYS_XA_TYPE_GAME ||
		    sdata->XA_Playing_Index!=s_awardLine) { return; }
		CDSYS_XAPauseForce();
	}
	const struct NativeCharacterMetadata *prior=sdata->customCharacterVoicePreview;
	sdata->customCharacterVoicePreview=entry;
	if (!CustomCharacter_XAVoiceMuted(CDSYS_XA_TYPE_GAME,xa) && CDSYS_XAPlay(CDSYS_XA_TYPE_GAME,xa))
	{
		s_awardLine=xa;
	}
	sdata->customCharacterVoicePreview=prior;
}

static void Awards_Sound(int last)
{
	const int t=s_awards.elapsed;
	if (s_awards.page==AW_PODIUM)
	{
		// One cue per entrance. A stall crossing more than one cue gives
		// priority to the highest step that's visible now.
		for (int rank=0;rank<s_awards.podiumCount;rank++)
		{
			int at=kStepStart[rank]+AW_LANDING;
			if (last<at && t>=at)
			{
				OtherFX_Play(rank?0:AW_REWARD_FX,1);
				Awards_Speak(s_awards.podium[rank],rank);
				break;
			}
		}
	}
	else if (s_awards.page==AW_TABLE && s_awards.duration)
	{
		if (last<740 && t>=740)
		{
			bool up=Awards_Move(s_awards.featured)>0;
			OtherFX_Play(up?AW_REWARD_FX:0,1);
			Awards_Speak(s_awards.portrait,up?AW_PROMOTION:AW_DEMOTION);
		}
		if (last<s_awards.duration && t>=s_awards.duration) { NativeAudio_FadeCrowd(); }
	}
	else if (s_awards.page==AW_FINALISTS && last<2050 && t>=2050)
	{
		OtherFX_Play(AW_REWARD_FX,1);
		NativeAudio_PlayCrowd(1,sdata->vol_FX/2);
	}
	else if (s_awards.page==AW_CHAMPION && last<1100 && t>=1100)
	{
		OtherFX_Play(AW_REWARD_FX,1);
		Awards_Speak(s_awards.podium[0],AW_TITLE);
	}
}

static void Awards_Page(int page,bool animate)
{
	Awards_Quiet();
	s_awards.page=page;
	s_awards.elapsed=0;
	s_awards.start=GAME_TRACKER->msInThisLEV;
	s_awards.duration=page==AW_PODIUM?AW_PODIUM_TIME:page==AW_FINALISTS?AW_CUT_TIME:page==AW_CHAMPION?AW_TITLE_TIME:0;
	if (page==AW_TABLE)
	{
		Awards_Filter(AW_ALL);
		if (s_awards.featured>=0) { s_awards.duration=AW_DIVISION_TIME; }
	}
	if (!animate) { return; }
	if (page==AW_PODIUM) { NativeAudio_PlayCrowd(s_awards.cup%2,sdata->vol_FX); }
	else if (page==AW_CHAMPION) { NativeAudio_PlayCrowd(2,sdata->vol_FX); }
	else if (page==AW_TABLE && s_awards.duration && Awards_Move(s_awards.featured)>0)
	{
		NativeAudio_PlayCrowd(0,sdata->vol_FX*2/3);
	}
}

static void Awards_ReleaseActors(void)
{
	if (s_leagueMenu.awards) { Awards_Quiet(); }
	s_awards.archive=NULL;
	for (int i=0;i<(int)len(s_awards.actors);i++)
	{
		PodiumPreview_Free(s_awards.actors[i]);
		s_awards.actors[i]=NULL;
	}
}

static void Awards_Open(const LeagueState *state,bool replay)
{
	const LeagueSeason *s=state->season;
	if (!Season_AtAwards(s)) { return; }
	Awards_ReleaseActors();
	LeagueMenu_SeasonReset(s);
	s_awards.cup=s->info.completed/SEASON_LEGS-1;
	s_awards.finals=s->info.completed==SEASON_ROUNDS;
	s_awards.history=s_awards.finals || s->awardRound==s->info.completed;
	s_awards.replay=replay;
	s_awards.count=s_champCount;
	s_awards.local=s_awards.biggest=-1;
	s_awards.finalists=s_awards.promoted=s_awards.relegated=0;
	int gain=0;
	for (int i=0;i<s_champCount;i++)
	{
		const SeasonStanding *p=&s_champOrder[i];
		int from=Season_CupSeed(s,p->id);
		s_awards.rows[i]=(AwardRow){p->id,from,Season_DivisionOfSeed(from),
		                           Season_DivisionOfSeed(i+1),p->score};
		if (p->id<0 && (s_awards.local<0 || p->id==LeagueMenu_Player())) { s_awards.local=i; }
		int move=Awards_Move(i);
		s_awards.promoted+=move>0;
		s_awards.relegated+=move<0;
		if (from-i-1>gain) { s_awards.biggest=i; gain=from-i-1; }
		if (Season_Finalist(s,p->id) && s_awards.finalists<SEASON_FINALISTS)
		{
			s_awards.cut[s_awards.finalists++]=Awards_Character(state,p->id);
		}
	}
	// Spotlight the first local division change, or the biggest climber
	// when no profile is entered. All local players share the full table.
	s_awards.featured=-1;
	if (!s_awards.finals && s_awards.history)
	{
		int rank=s_awards.local>=0?s_awards.local:s_awards.biggest;
		if (rank>=0 && Awards_Move(rank)) { s_awards.featured=rank; }
		for (int i=0;i<s_awards.count && s_awards.featured<0;i++)
		{
			if (s_awards.rows[i].id<0 && Awards_Move(i)) { s_awards.featured=i; }
		}
		if (s_awards.featured>=0)
		{
			s_awards.portrait=Awards_Character(state,s_awards.rows[s_awards.featured].id);
		}
	}
	// Celebrate the current leaders at each review. Only the Finals
	// crown a winner, using the locked title field's four race results.
	int n=s_champCount;
	if (s_awards.finals && n>s_awards.finalists) { n=s_awards.finalists; }
	s_awards.podiumCount=n<AW_MEDALS?n:AW_MEDALS;
	for (int i=0;i<s_awards.podiumCount;i++)
	{
		s_awards.medals[i]=s_champOrder[i];
		s_awards.podium[i]=Awards_Character(state,s_champOrder[i].id);
		s_awards.actors[i]=PodiumPreview_Load(s_awards.podium[i],i==0);
	}
	if (s_awards.featured>=0)
	{
		// A promotion merits a win dance even if this racer placed second.
		// Share the actor when both the racer and the performance match.
		const bool up=Awards_Move(s_awards.featured)>0;
		s_awards.featuredActor=AW_MEDALS;
		for (int i=0;i<s_awards.podiumCount;i++)
		{
			if (s_awards.medals[i].id==s_awards.rows[s_awards.featured].id && (i==0)==up)
			{
				s_awards.featuredActor=i;
			}
		}
		if (s_awards.featuredActor==AW_MEDALS)
		{
			s_awards.actors[AW_MEDALS]=PodiumPreview_Load(s_awards.portrait,up);
		}
	}
	if (!s_awards.podiumCount) { return; }
	Trophy_Build();
	s_leagueMenu.recap=false;
	s_leagueMenu.awards=true;
	Awards_Page(AW_PODIUM,true);
}

static const char *Hall_Name(const SeasonMedal *m)
{
	return m->name[0]?m->name:LeagueSession_Name(m->seat.member);
}

static Color Hall_Ink(const SeasonMedal *m)
{
	return m->paint?LeagueMenu_Readable(m->paint):LeagueMenu_Ink(m->seat.member);
}

static SeasonRow Hall_Totals(const SeasonHonour *r)
{
	SeasonRow total={.seed=r->podium[0].seed,.titles=r->titles};
	for (int i=0;i<SEASON_ROUNDS;i++)
	{
		if (i>=SEASON_CUT) { total.points+=Season_Points(r->places[i]); }
		total.wins+=r->places[i]==1;
	}
	return total;
}

// A replay uses only the frozen identities and results. The currently
// active lineup, championship cache and scoring path are never entered.
static void Awards_Encore(const SeasonHonour *r)
{
	if (!r->count) { return; }
	Awards_ReleaseActors();
	memset(&s_awards,0,sizeof(s_awards));
	s_awards.archive=r;
	s_awards.finals=s_awards.replay=true;
	s_awards.cup=SEASON_CUPS-1;
	s_awards.local=s_awards.featured=-1;
	s_awards.podiumCount=(int)r->count;
	for (int i=0;i<s_awards.podiumCount;i++)
	{
		const SeasonMedal *m=&r->podium[i];
		s_awards.medals[i]=(SeasonStanding){m->seat.member,m->points,m->wins,1,m->seed};
		s_awards.podium[i]=LeagueSession_Character(&m->seat);
		s_awards.actors[i]=PodiumPreview_Load(s_awards.podium[i],i==0);
	}
	Trophy_Build();
	s_leagueMenu.awards=true;
	Awards_Page(AW_PODIUM,true);
}

static int Awards_Next(void)
{
	if (s_awards.page==AW_PODIUM) { return s_awards.archive?AW_CHAMPION:AW_TABLE; }
	if (s_awards.page==AW_TABLE)
	{
		if (s_awards.finals) { return AW_CHAMPION; }
		if ((s_awards.cup+1)*SEASON_LEGS==SEASON_CUT) { return AW_FINALISTS; }
	}
	return -1;
}

static void Awards_Input(u32 tapped)
{
	int last=s_awards.elapsed;
	s_awards.elapsed=GAME_TRACKER->msInThisLEV-s_awards.start;
	if (FullScreenMenu_Back(tapped))
	{
		Awards_ReleaseActors();
		s_leagueMenu.awards=s_leagueMenu.table=false;
		return;
	}
	if (FullScreenMenu_Confirm(tapped))
	{
		if (s_awards.elapsed<s_awards.duration)
		{
			Awards_Quiet();
			s_awards.elapsed=s_awards.duration;
			s_awards.start=GAME_TRACKER->msInThisLEV-s_awards.duration;
			return;
		}
		int next=Awards_Next();
		if (next>=0) { Awards_Page(next,true); }
		else
		{
			Awards_ReleaseActors();
			s_leagueMenu.awards=false;
			if (s_awards.replay || s_awards.finals) { s_leagueMenu.table=false; }
			else { LeagueMap_Open(RacerSession_LeagueBook()->league->season); }
		}
		return;
	}
	if ((tapped&BTN_L1) && s_awards.page!=AW_PODIUM)
	{
		Awards_Page(s_awards.archive || s_awards.page==AW_TABLE ? AW_PODIUM:AW_TABLE,false);
		s_awards.elapsed=s_awards.duration;
		s_awards.start=GAME_TRACKER->msInThisLEV-s_awards.duration;
		OtherFX_Play(0,1);
		return;
	}
	Awards_Sound(last);
	if (s_awards.page==AW_TABLE)
	{
		if ((tapped&BTN_SQUARE) && s_awards.local>=0)
		{
			Awards_Filter(AW_ALL);
			s_awards.first=s_awards.local/AW_ROWS*AW_ROWS;
		}
		else if (tapped&(BTN_UP|BTN_DOWN))
		{
			int step=tapped&BTN_UP?-1:1;
			do { Awards_Filter((s_awards.filter+step+AW_FILTERS)%AW_FILTERS); } while (!s_awards.matches);
		}
		else if (tapped&(BTN_LEFT|BTN_RIGHT))
		{
			int pages=(s_awards.matches+AW_ROWS-1)/AW_ROWS;
			s_awards.first=(s_awards.first/AW_ROWS+pages+(tapped&BTN_LEFT?-1:1))%pages*AW_ROWS;
		}
		else { return; }
		// Paging directly should always show the settled values.
		if (s_awards.elapsed<s_awards.duration+1100)
		{
			if (s_awards.elapsed<s_awards.duration) { Awards_Quiet(); }
			s_awards.elapsed=s_awards.duration+1100;
			s_awards.start=GAME_TRACKER->msInThisLEV-s_awards.elapsed;
		}
		OtherFX_Play(0,1);
		return;
	}

}

static void Awards_Band(int left,int top,int w,int h,Color a,Color b)
{
	LeagueMap_Quad(left,top,left+w,top,left,top+h,left+w,top+h,a,b);
}

static void Awards_Title(const char *text,int x,int y,int width,float size,Color colour)
{
	int w=DecalFont_GetLineWidth((char *)text,FONT_BIG);
	if (w<=0) { return; }
	int sy=(int)(size*FP(1.0));
	int sx=sy*w>width*FP(1.0) ? width*FP(1.0)/w : sy;
	u32 *ot=GAME_TRACKER->backBuffer->otMem.uiOT;
	DecalFont_DrawTintedOT((char *)text,x,y,FONT_BIG,JUSTIFY_CENTER,sx,sy,colour,ot);
	DecalFont_DrawTintedOT((char *)text,x+1,y+2,FONT_BIG,JUSTIFY_CENTER,sx,sy,kLeagueBase,ot);
}

static void Awards_Portrait(struct CharacterReference ref,int x,int y,float size)
{
	const Color tint=MM_CHARACTER_SELECT_NEUTRAL_COLOR;
	struct Icon *icon=LOAD_GetCharacterIcon(ref);
	if (!icon) { LeagueMenu_Icon(MM_CUP_SELECT_STAR_ICON_ID,x,y,FP(1.4),kAwardGold,kRacerGold,0); return; }
	int scale=(int)(size*FP(1.0));
	int w=(icon->texLayout.u1-icon->texLayout.u0)*scale>>12;
	int h=(icon->texLayout.v2-icon->texLayout.v0)*scale>>12;
	struct DB *db=GAME_TRACKER->backBuffer;
	RECTMENU_DrawPolyGT4(icon,x-w/2,y-h/2,&db->primMem,db->otMem.uiOT,tint,tint,tint,tint,TRANS_50_DECAL,scale);
}


// Draw the stage back to front in reverse submission order. The beams
// and confetti are deterministic so skipping a ceremony never alters a draw.
static void Awards_Checks(int x,int y,int cols,int side,Color tint)
{
	for (int i=0;i<cols;i++) { RacerMenu_Box(x+i*side,y+(i&1)*side,side,side,&tint); }
}

// Grandstand rows bend around the wings of the stage. The small groups
// start their waves a beat apart, then individually jump and pump their arms.
static int Awards_Rail(int x)
{
	int d=abs(x-256);
	return 151-d*d/2240;
}

static void Awards_Flag(int x,int y,int t,int dir,Color color)
{
	int lean=(MATH_Sin(t&4095)>>10);
	for (int i=0;i<5;i++)
	{
		int xa=x+dir*i*5,xb=xa+dir*5;
		int ya=y+(MATH_Sin((t+i*585)&4095)>>11),yb=y+(MATH_Sin((t+i*585+585)&4095)>>11);
		for (int j=0;j<3;j++)
		{
			const Color c=(i+j)&1?kLeagueBase:color;
			LeagueMap_Quad(xa,ya+4*j,xb,yb+4*j,xa,ya+4*j+4,xb,yb+4*j+4,c,c);
		}
	}
	LeagueMap_Quad(x-1,y-2,x+1,y-2,x+lean-1,y+25,x+lean+1,y+25,kAwardIce,kLeagueRule);
}

static void Awards_Grandstand(int t,bool final)
{
	const Color shirts[]={{227,78,75},{72,159,210},{254,180,51},{70,203,159},{226,130,202},{124,109,200}};
	const Color skin[]={{185,113,65},{234,176,103},{147,156,182},{164,90,78},{108,103,171}};
	const Color trim=final?(Color){242,156,71}:(Color){71,178,246};
	const Color navy={17,20,49},edge={74,76,121};
	// Supporters hold signs in the winner's colours at the rail.
	for (int side=-1;side<=1;side+=2)
	{
		int x=256+side*230+(MATH_Sin((t*2+side*410)&4095)>>10);
		int y=Awards_Rail(x)-16+(MATH_Sin((t*3+side*718)&4095)>>10);
		const bool change=s_awards.page==AW_TABLE && s_awards.featured>=0;
		Color paint=s_awards.archive?Hall_Ink(s_awards.archive->podium):LeagueMenu_Ink(change?s_awards.rows[s_awards.featured].id:s_awards.medals[0].id);
		Awards_Portrait(change?s_awards.portrait:s_awards.podium[0],x,y,.55f);
		Awards_Band(x-13,y-9,26,18,kLeagueBase,kLeagueTile);
		Awards_Band(x-15,y-10,30,20,kAwardBright,paint);
		RacerMenu_Box(x-1,y+9,2,12,&kLeagueRule);
	}
	// Front wall with running lights, then a lower and an upper deck.
	for (int i=0;i<16;i++)
	{
		int x=i*32,ya=Awards_Rail(x),yb=Awards_Rail(x+32);
		int wave=(t/95+i)&15;
		Color light=wave<2?kAwardBright:trim;
		LeagueMap_Quad(x,ya,x+32,yb,x,ya+2,x+32,yb+2,light,trim);
		LeagueMap_Quad(x,ya+2,x+32,yb+2,x,ya+13,x+32,yb+13,edge,navy);
		LeagueMap_Quad(x,ya+13,x+32,yb+13,x,191,x+32,191,navy,kLeagueBase);
	}
	for (int row=0;row<5;row++)
	{
		int pitch=15-2*row;
		int radius=row<2?4:row<4?3:2;
		int height=row*10+(row>=3?4:0);
		if (row==3)
		{
			for (int x=0;x<512;x+=32)
			{
				int ya=Awards_Rail(x)-32,yb=Awards_Rail(x+32)-32;
				LeagueMap_Quad(x,ya,x+32,yb,x,ya+4,x+32,yb+4,trim,navy);
			}
		}
		for (int j=0;j*pitch<512;j++)
		{
			int x=j*pitch+((row&1)?0:pitch/2);
			unsigned seed=(j+row*73+19)*2654435761u;
			int phase=(t*3+row*710+j*190)&4095;
			int jump=(MATH_Sin(phase)>2700?(MATH_Sin(phase)-2700)/430:0);
			int beat=(t*(3+(int)(seed%3))+(seed>>16))&4095;
			int y=Awards_Rail(x)-height-radius-4-jump+(MATH_Sin(beat)>>11);
			Color shirt=shirts[(seed>>10)%len(shirts)],face=skin[(seed>>7)%len(skin)];
			// Darken the upper tiers and the area directly behind the dancers.
			int shade=6-row/2;
			if (abs(x-256)<64 || abs(x-107)<55 || abs(x-405)<55) { shade-=2; }
			shirt=(Color){shirt.r*shade/8,shirt.g*shade/8,shirt.b*shade/8};
			face=(Color){face.r*shade/8,face.g*shade/8,face.b*shade/8};
			if ((seed%7)==1 && (t+(seed>>15))%2600<73)
			{
				RacerMenu_Box(x-6,y+1,13,1,&kAwardIce);
				RacerMenu_Box(x,y-3,1,9,&kAwardIce);
				RacerMenu_Box(x-2,y,5,3,&kLeagueWhite);
			}
			if (row<3)
			{
				for (int side=-1;side<=1;side+=2)
				{
					int raise=y-1+(MATH_Sin((beat+side*433)&4095)>>10);
					int hand=x+side*(radius+2)+(MATH_Sin((phase+j*370)&4095)>>11);
					RacerMenu_Box(hand-1,raise-1,3,3,&face);
					LeagueMap_Quad(hand-1,raise,hand+1,raise,x+side*radius-1,y+6,x+side*radius+1,y+6,shirt,shirt);
				}
			}
			if (row<2 && (seed&2)) { RacerMenu_Box(x-radius,y-radius,2*radius+1,2,&shirt); }
			if (row<2)
			{
				Color eyes={160,174,190};
				RacerMenu_Box(x-2,y,1,1,&eyes);
				RacerMenu_Box(x+1,y,1,1,&eyes);
			}
			Awards_Band(x-radius+1,y-radius+1,2*radius-1,2*radius-1,face,navy);
			LeagueMap_Quad(x-radius,y+2,x+radius,y+2,x-radius-2,y+10,x+radius+2,y+10,shirt,navy);
		}
	}
	const int poles[]={12,57,152,204,305,353,451,499};
	for (int i=0;i<(int)len(poles);i++)
	{
		int x=poles[i],y=Awards_Rail(x)-71+(i%3)*4;
		Awards_Flag(x,y,t*3+401*i,x>256?-1:1,(i&1)?trim:kAwardBright);
	}
	for (int x=0;x<512;x+=32)
	{
		int ya=Awards_Rail(x)-47,yb=Awards_Rail(x+32)-47;
		LeagueMap_Quad(x,ya-2,x+32,yb-2,x,ya+1,x+32,yb+1,edge,navy);
		LeagueMap_Quad(x,ya,x+32,yb,x,ya+52,x+32,yb+52,navy,kLeagueBase);
	}
}

static void Awards_Stadium(int t,bool final)
{
	const Color sky=final?(Color){53,14,85}:(Color){12,34,91};
	const Color horizon=final?(Color){175,65,65}:(Color){38,105,168};
	const Color beam=final?(Color){99,43,116}:(Color){30,64,131};
	const Color floor={20,22,54};
	Awards_Grandstand(t,final);
	for (int i=0;i<54;i++)
	{
		int v=(MATH_Sin((t+i*327)&4095)+4096)>>7;
		Color tint={(u8)(80+v),(u8)(98+v),(u8)(165+v)};
		RacerMenu_Box((i*137+39)%510,31+(i*43)%97,2,1,&tint);
	}
	for (int j=0;j<2;j++)
	{
		int dir=j?1:-1;
		// Render the banks of stadium lights in front of the moving beams.
		for (int i=0;i<8;i++)
		{
			int x=254+dir*(214+i*5), y=53+(7-i)*2;
			RacerMenu_Box(x,y,4,3,&kAwardBright);
			RacerMenu_Box(x,y+5,4,3,&kLeagueWhite);
			RacerMenu_Box(x-1,y-2,6,12,&kLeagueBase);
		}
		for (int i=0;i<2;i++) { RacerMenu_Box(255+dir*(221+i*25),68-i*10,3,65+i*10,&kLeagueRule); }
		int near=256+dir*216;
		for (int i=0;i<3;i++)
		{
			int far=256+dir*(188-i*97+(MATH_Sin((t/2+j*192+i*512)&4095)>>6));
			LeagueMap_Quad(far-23,0,far+23,0,near-4,145,near+4,145,beam,horizon);
		}
	}
	Awards_Band(0,133,512,62,floor,kLeagueBase);
	Awards_Band(0,0,512,134,sky,horizon);
}

static void Awards_Party(int time,bool final)
{
	if (time<0) { return; }
	const Color colours[]={kAwardGold,kLeagueAccent,kLeagueDown,kAwardBright,kLeagueUp,kLeagueWhite};
	int count=final?146:104;
	for (int i=0;i<count;i++)
	{
		int t=(time+i*149)%2300;
		int x=(i*151+13)%512+(MATH_Sin((t*3+i*127)&4095)>>8);
		int y=(t*(160+i%74))/2200;
		if (y<28 || y>189 || x<3 || x>505) { continue; }
		int twist=((i+t/92)%5)-2;
		Color c=colours[i%len(colours)];
		LeagueMap_Quad(x,y,x+3,y,x+twist,y+2,x+3+twist,y+2,c,c);
	}
	for (int j=0;j<(final?5:3);j++)
	{
		int t=(time+4200-j*390)%2100;
		if (t>770) { continue; }
		float p=t/770.0f;
		int cx=(int[]){54,452,352,145,230}[j];
		int cy=42+(j*29)%45;
		for (int i=0;i<14;i++)
		{
			int angle=i*4096/14+j*821;
			float r=(i%2?37:26)*p*(2-p);
			int x=cx+(int)(MATH_Sin(angle&4095)*r/2450.0f);
			int y=cy+(int)(MATH_Cos(angle&4095)*r/4096.0f+17*p*p);
			if (y<22 || x<1 || x>506) { continue; }
			RacerMenu_Box(x,y,p<.7f?4:2,p<.6f?2:1,&colours[(i+j)%len(colours)]);
			if (p<.78f)
			{
				RacerMenu_Box(x+(cx-x)/6,y+(cy-y)/6,2,1,&kAwardBright);
				RacerMenu_Box(x+(cx-x)/3,y+(cy-y)/3,2,1,&kAwardGold);
			}
		}
	}
}

// Crossed jets launch as each step locks. The leaders stay unobscured
// while the flecks rise, separate and fall back into the stands.
static void Awards_Jets(int t,int x,int y,int radius,bool gold)
{
	if (t<0 || t>=1520) { return; }
	const Color colors[]={kLeagueWhite,kAwardGold,kLeagueAccent,kLeagueDown,kAwardIce,kLeagueUp};
	for (int side=-1;side<=1;side+=2)
	{
		for (int i=0;i<(gold?34:19);i++)
		{
			int tick=t-((i*17)%245);
			if (tick<0) { continue; }
			float p=tick/(float)(940+i%6*55);
			if (p>1.f) { continue; }
			int spread=(int)((30+(37*i)%125)*p);
			int a=x+side*(radius+spread)+(MATH_Sin((tick*3+i*472)&4095)>>9);
			int b=y-(int)(p*(1.f-p)*4.f*((gold?50:31)+(17*i)%36))+tick/46;
			if (a<0 || a>=508 || b<28) { continue; }
			Color c=gold && (i&1)?kAwardGold:colors[i%len(colors)];
			int lean=(MATH_Sin((tick*4+i*158)&4095)>>11);
			int h=tick<186?5:2;
			LeagueMap_Quad(a,b,a+2,b,a+lean,b+h,a+lean+2,b+h,c,c);
		}
	}
}

static void Awards_Glint(int x,int y,float scale,int t)
{
	int age=t%1460;
	if (age>=510 || scale<.2f) { return; }
	int d=1+(int)(MATH_Sin(age*2048/510)*scale/850);
	x-=(int)(16*scale);
	y-=(int)(33*scale);
	RacerMenu_Box(x-1,y-1,3,3,&kLeagueWhite);
	RacerMenu_Box(x-d,y,d*2+1,1,&kAwardBright);
	RacerMenu_Box(x,y-d,1,d*2+1,&kAwardBright);
}

static void Awards_Marquee(const char *title)
{
	char line[32];
	snprintf(line,sizeof(line),"SEASON %u",s_awards.archive?s_awards.archive->number:RacerSession_LeagueBook()->league->season->info.number);
	LeagueMenu_Label(line,13,10,66,0,kAwardIce,FONT_SMALL);
	if (s_awards.finals) { snprintf(line,sizeof(line),"FINALS"); }
	else { snprintf(line,sizeof(line),"RACE %d/16",(s_awards.cup+1)*SEASON_LEGS); }
	LeagueMenu_Label(line,499,10,68,JUSTIFY_RIGHT,kAwardIce,FONT_SMALL);
	RacerMenu_Title(title,256,4,258,JUSTIFY_CENTER|ORANGE);
	Awards_Checks(87,9,6,4,kAwardGold);
	Awards_Checks(401,9,6,4,kAwardGold);
	LeagueMap_Quad(115,0,397,0,132,27,380,27,kLeagueTile,kLeagueBase);
	LeagueMap_Quad(111,0,401,0,130,29,382,29,kAwardBright,kRacerGold);
	Awards_Band(0,0,512,24,kLeagueBase,kLeagueTile);
}

static void Awards_Step(int position,int t)
{
	if (position>=s_awards.podiumCount || t<0) { return; }
	const SeasonStanding *m=&s_awards.medals[position];
	int x=(int[]){256,107,405}[position];
	int w=position?69:77;
	const int top=(int[]){111,128,133}[position];
	int lift=LeagueResults_Tween(130,0,t,385);
	if (t>=385 && t<620) { lift-=MATH_Sin((t-385)*2048/235)>>10; }
	int y=top+lift;
	Color medal=position==0?kAwardGold:position==1?kAwardIce:kAwardBronze;
	Color shade=position==0?(Color){163,76,8}:position==1?(Color){56,87,134}:(Color){121,47,19};
	char text[48];
	snprintf(text,sizeof(text),"%d",position+1);
	Awards_Title(text,x-w+17,y-9,24,1.0f,kAwardBright);
	LeagueMap_Medallion(x-w+17,y,11,shade,kLeagueBase);
	LeagueMap_Medallion(x-w+17,y,12,medal,shade);
	if (t>80 && s_awards.actors[position])
	{
		const float entrance=1.f-LeagueResults_Ease(t-80,485);
		const float turn=(position==1?.22f:position==2?-.22f:0.f)+
		                 .13f*sinf(t*.0025f)+(position==1?-1.4f:1.4f)*entrance;
		PodiumPreview_Draw(s_awards.actors[position],x,y-5,position?112:131,position?69:76,turn,t-80);
		// Contact shadow and raised, bevelled podium lids.
		LeagueMap_Quad(x-25,y-9,x+25,y-9,x-34,y-5,x+34,y-5,kLeagueBase,kLeagueTile);
		LeagueMap_Quad(x-w+14,y-11,x+w-14,y-11,x-w+6,y-4,x+w-6,y-4,shade,medal);
	}
	else if (t>80)
	{
		float size=position?1.55f:2.15f;
		int cy=y-(position?27:36);
		if (t>480) { cy+=MATH_Sin(((t-480)*3)&4095)>>11; }
		Awards_Portrait(s_awards.podium[position],x,cy,size);
		LeagueMap_Medallion(x,cy,position?23:31,kLeagueTile,kLeagueBase);
		LeagueMap_Medallion(x,cy,position?25:33,medal,shade);
	}
	if (y>175) { return; }
	const SeasonMedal *saved=s_awards.archive?&s_awards.archive->podium[position]:NULL;
	Awards_Title(saved?Hall_Name(saved):LeagueSession_Name(m->id),x,y+12,2*w-13,position?.78f:1.04f,
	             saved?Hall_Ink(saved):LeagueMenu_Ink(m->id));
	int score=LeagueResults_Tween(0,m->score,t-290,560);
	snprintf(text,sizeof(text),s_awards.finals?"%d PTS":"%d RATING",score);
	LeagueMenu_Label(text,x,y+(position?29:35),105,JUSTIFY_CENTER,medal,FONT_SMALL);
	if (!position)
	{
		snprintf(text,sizeof(text),"%d WIN%s",m->wins,m->wins==1?"":"S");
		LeagueMenu_Label(text,x,y+49,122,JUSTIFY_CENTER,kLeagueWhite,FONT_SMALL);
	}
	LeagueMap_Quad(x-w+8,y-4,x+w-8,y-4,x-w,y+3,x+w,y+3,medal,shade);
	if (y<145)
	{
		for (int side=-1;side<=1;side+=2)
		{
			Awards_Checks(x+side*(w-23)-14,168,8,3,shade);
			Awards_Band(x+side*(w-7)-1,y+10,2,164-y,medal,shade);
		}
	}
	Awards_Band(x-w+3,y+3,2*w-6,176-y,kLeagueTile,kLeagueBase);
	Awards_Band(x-w,y+2,2*w,180-y,shade,medal);
}

static void Awards_Podium(void)
{
	const int t=s_awards.elapsed;
	Awards_Marquee(Season_CupName(s_awards.cup));
	char line[80];
	if (t<1100 && s_awards.archive) { snprintf(line,sizeof(line),"HALL OF FAME"); }
	else if (!s_awards.finals) { snprintf(line,sizeof(line),"LEAGUE LEADERS    RACE %d OF 16",(s_awards.cup+1)*SEASON_LEGS); }
	else if (t<1100) { snprintf(line,sizeof(line),"%d RACES     %d FINALISTS",SEASON_LEGS,s_awards.finalists); }
	else if (t<kStepStart[0]+AW_LANDING) { snprintf(line,sizeof(line),"FINALS PODIUM"); }
	else if (s_awards.podiumCount>=2)
	{
		const SeasonStanding *a=&s_awards.medals[0],*b=&s_awards.medals[1];
		int gap=a->score-b->score;
		if (gap) { snprintf(line,sizeof(line),"WON BY %d POINT%s",gap,gap==1?"":"S"); }
		else { snprintf(line,sizeof(line),"%d PTS EACH    WON ON %s",a->score,a->wins!=b->wins?"WINS":"SEED"); }
	}
	else { snprintf(line,sizeof(line),"CUP WINNER"); }
	LeagueMenu_Label(line,256,182,380,JUSTIFY_CENTER,kAwardBright,FONT_SMALL);
	RacerMenu_Box(0,178,512,17,&kLeagueBase);
	float p=LeagueResults_Ease(t-820,700);
	float size=(1.30f-.93f*p)*LeagueResults_Ease(t,510);
	float yaw=(1-p)*(t*.0049f)+.46f*sinf(t*.0021f);
	int tx=256+(int)(76*p),ty=100-(int)(46*p);
	Awards_Glint(tx,ty,size,t);
	if (s_awards.finals) { Trophy_Draw(tx,ty,size,yaw); }
	LeagueMenu_Icon(MM_CUP_SELECT_STAR_ICON_ID,tx-(int)(34*size),ty-(int)(35*size),
	               (int)((FP(1.1)+(MATH_Sin((t*5)&4095)>>1))*size),kAwardBright,kRacerGold,0);
	for (int i=0;i<AW_MEDALS;i++) { Awards_Step(i,t-kStepStart[i]); }
	Awards_Jets(t-kStepStart[0]-345,256,104,65,true);
	Awards_Jets(t-kStepStart[1]-355,107,122,52,false);
	Awards_Jets(t-kStepStart[2]-345,405,129,52,false);
	Awards_Party(t-kStepStart[0]-265,s_awards.finals);
	Awards_Stadium(t,s_awards.finals);
}

static void Awards_Crown(const LeagueSeason *s)
{
	const SeasonStanding *leader=&s_awards.medals[0];
	const SeasonMedal *saved=s_awards.archive?s_awards.archive->podium:NULL;
	SeasonRow totals=saved?Hall_Totals(s_awards.archive):*Season_Row(s,leader->id);
	const SeasonRow *winner=&totals;
	const int t=s_awards.elapsed;
	const float p=LeagueResults_Ease(t-400,720);
	char line[72];
	Awards_Marquee("SEASON CHAMPION");
	if (p>0)
	{
		int x=340+(int)((1-p)*271);
		Awards_Title(saved?Hall_Name(saved):LeagueSession_Name(leader->id),x,133,257,1.09f,
		             saved?Hall_Ink(saved):LeagueMenu_Ink(leader->id));
		snprintf(line,sizeof(line),"%u TITLE%s    %d FINALS PTS",winner->titles,winner->titles==1?"":"S",
		         LeagueResults_Tween(0,leader->score,t-1080,840));
		LeagueMenu_Label(line,x,157,256,JUSTIFY_CENTER,kAwardBright,FONT_SMALL);
		Awards_Band(x-134,131,268,39,kLeagueTile,kLeagueBase);
		if (s_awards.actors[0])
		{
			PodiumPreview_Draw(s_awards.actors[0],x,125,161,94,.32f*sinf(t*.002f),t-400);
			LeagueMap_Quad(x-56,121,x+56,121,x-80,131,x+80,131,kRacerGold,kAwardBright);
		}
		else
		{
			Awards_Portrait(s_awards.podium[0],x,77,2.95f);
			LeagueMap_Medallion(x,77,39,kLeagueTile,kLeagueBase);
			LeagueMap_Medallion(x,77,42,kAwardBright,kRacerGold);
		}
		for (int i=-1;i<=1;i+=2)
		{
			LeagueMenu_Icon(MM_CUP_SELECT_STAR_ICON_ID,x+i*102,69,FP(1.9),kAwardBright,kRacerGold,0);
			Awards_Checks(x+i*106-17,86,8,4,kAwardGold);
		}
	}
	int x=256-(int)(142*p), y=97+(MATH_Sin((t*2)&4095)>>11);
	float size=1.54f*LeagueResults_Ease(t,440);
	Awards_Glint(x,y,size,t);
	Trophy_Draw(x,y,size,t*.0012f+.35f);
	if (t>1180)
	{
		snprintf(line,sizeof(line),"SEED %d    %d SEASON WIN%s    %u FINALS PTS",winner->seed,
		         winner->wins,winner->wins==1?"":"S",winner->points);
		LeagueMenu_Label(line,256,177,435,JUSTIFY_CENTER,kLeagueWhite,FONT_SMALL);
		RacerMenu_Box(0,170,512,23,&kLeagueBase);
	}
	Awards_Jets(t-1060,340,124,72,true);
	Awards_Party(t-995,true);
	Awards_Stadium(t,true);
}


// This brief reveal continues automatically into the full breakdown.
static void Awards_Division(void)
{
	const int rank=s_awards.featured;
	const AwardRow *r=&s_awards.rows[rank];
	const int t=s_awards.elapsed;
	const bool up=Awards_Move(rank)>0;
	const Color ink=up?kLeagueUp:kLeagueDown;
	Awards_Marquee(up?"PROMOTED":"RELEGATED");
	int offset=LeagueResults_Tween(up?112:-112,0,t,440);
	int y=98+offset;
	struct PodiumPreview *actor=s_awards.actors[s_awards.featuredActor];
	if (actor)
	{
		PodiumPreview_Draw(actor,102,y+31,138,94,.22f*sinf(t*.003f),t);
		LeagueMap_Quad(53,y+26,151,y+26,35,y+36,169,y+36,ink,kLeagueRule);
		Awards_Band(35,y+36,134,5,kLeagueTile,ink);
	}
	else
	{
		Awards_Portrait(s_awards.portrait,102,y,2.7f);
		LeagueMap_Medallion(102,y,37,kLeagueTile,kLeagueBase);
		LeagueMap_Medallion(102,y,40,ink,kLeagueBase);
	}
	Awards_Title(LeagueSession_Name(r->id),102,y+44,154,.81f,LeagueMenu_Ink(r->id));
	LeagueMenu_Label(Season_DivisionName(r->oldDivision),339,50,172,JUSTIFY_CENTER,LeagueMenu_RankInk(r->oldDivision),FONT_SMALL);
	for (int i=0;i<=2;i+=2)
	{
		int d=(MATH_Sin(((t-i*170)*4)&4095)>>11);
		int cy=89+(up?-d:d);
		int h=up?8:-8;
		int x=221+i*118;
		LeagueMap_Quad(x-13,cy,x,cy-h,x-13,cy+h,x,cy,ink,ink);
		LeagueMap_Quad(x,cy-h,x+13,cy,x,cy,x+13,cy+h,ink,ink);
	}
	if (t>305)
	{
		const float f=LeagueResults_Ease(t-305,435);
		const int bounce=t>740 && t<1000 ? MATH_Sin((t-740)*2048/260)>>10 : 0;
		Awards_Title(Season_DivisionName(r->division),339,79+(up?-1:1)*bounce,192,1.38f*f,LeagueMenu_RankInk(r->division));
	}
	char line[56];
	int now=LeagueResults_Tween(r->oldRank,rank+1,t-180,730);
	snprintf(line,sizeof(line),"POS %d    TO    %d",r->oldRank,now);
	LeagueMenu_Label(line,339,132,226,JUSTIFY_CENTER,kAwardBright,FONT_SMALL);
	Awards_Band(191,41,295,110,kLeagueTile,kLeagueBase);
	Awards_Band(191,39,295,114,ink,kLeagueBase);
	if (up) { Awards_Party(t-630,false); }
	Awards_Stadium(t,false);
}

// Movement uses the global table, with round-16 seeds frozen in the Finals.
static void Awards_Movement(const LeagueSeason *s)
{
	const int rank=s_awards.local>=0?s_awards.local:s_awards.biggest;
	char line[96];
	if (rank>=0)
	{
		const AwardRow *r=&s_awards.rows[rank];
		int move=Awards_Move(rank);
		Color ink=move>0?kLeagueUp:move<0?kLeagueDown:kAwardGold;
		LeagueMenu_Name(r->id,18,32,138,0);
		if (s_awards.finals) { snprintf(line,sizeof(line),"FINISHED %d    SEED %d",rank+1,r->oldRank); }
		else if (s->info.completed==SEASON_CUT)
		{
			snprintf(line,sizeof(line),"%s   POS %d",Season_Finalist(s,r->id)?"QUALIFIED":"PLACEMENT",rank+1);
		}
		else { snprintf(line,sizeof(line),"%s   %s",move>0?"PROMOTED TO":move<0?"RELEGATED TO":"RANK",Season_DivisionName(r->division)); }
		LeagueMenu_Label(line,18,46,192,0,ink,FONT_SMALL);
		RacerMenu_Box(9,28,3,30,&ink);
	}
	else
	{
		LeagueMenu_Label(Season_CupName(s_awards.cup),18,39,183,0,kAwardGold,FONT_SMALL);
	}
	if (s_awards.history)
	{
		snprintf(line,sizeof(line),"%d %s",s_awards.promoted,s_awards.finals?"CLIMBED":"PROMOTED");
		LeagueMenu_Label(line,223,32,119,0,kLeagueUp,FONT_SMALL);
		snprintf(line,sizeof(line),"%d %s",s_awards.relegated,s_awards.finals?"DROPPED":"RELEGATED");
		LeagueMenu_Label(line,223,46,119,0,kLeagueDown,FONT_SMALL);
	}
	else { LeagueMenu_Label("STAGE COMPLETE",223,39,120,0,kAwardGold,FONT_SMALL); }
	const char *labels[]={"ALL RACERS",s_awards.finals?"CLIMBED":"PROMOTED",s_awards.finals?"DROPPED":"RELEGATED","LOCAL PLAYERS"};
	LeagueMenu_Label(labels[s_awards.filter],494,32,139,JUSTIFY_RIGHT,kLeagueAccent,FONT_SMALL);
	snprintf(line,sizeof(line),"PAGE %d/%d",1+s_awards.first/AW_ROWS,(s_awards.matches+AW_ROWS-1)/AW_ROWS);
	LeagueMenu_Label(line,494,46,120,JUSTIFY_RIGHT,kLeagueWhite,FONT_SMALL);
	RacerMenu_Box(9,28,493,30,&kLeagueTile);
	LeagueMenu_Label("POS",39,63,30,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
	LeagueMenu_Label("RACER",52,63,90,0,kLeagueMuted,FONT_SMALL);
	LeagueMenu_Label("RANK",211,63,83,0,kLeagueMuted,FONT_SMALL);
	LeagueMenu_Label("MOVE",350,63,43,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
	LeagueMenu_Label("RATING",418,63,56,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
	if (s_awards.finals) { LeagueMenu_Label("FINAL PTS",492,63,68,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL); }
	for (int j=0;j<AW_ROWS && s_awards.first+j<s_awards.matches;j++)
	{
		int i=s_awards.order[s_awards.first+j];
		const AwardRow *r=&s_awards.rows[i];
		int y=78+14*j;
		int delta=r->oldRank?r->oldRank-i-1:0;
		Color ink=delta>0?kLeagueUp:delta<0?kLeagueDown:kLeagueMuted;
		int t=s_awards.elapsed-s_awards.duration-j*30;
		int place=r->oldRank?LeagueResults_Tween(r->oldRank,i+1,t,760):i+1;
		LeagueResults_Number(place,39,y,28,i<3?kAwardGold:kLeagueWhite,false,t-760);
		LeagueMenu_Name(r->id,52,y,150,0);
		LeagueMenu_Rank(i+1,211,y,86,0);
		if (delta)
		{
			LeagueResults_Arrow(309,y+2,delta);
			LeagueResults_Number(abs(place-r->oldRank),350,y,34,ink,false,t-760);
		}
		else { LeagueMenu_Label("-",350,y,28,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL); }
		LeagueResults_Number(Season_Rating(s,r->id),418,y,52,kLeagueWhite,false,0);
		if (s_awards.finals && Season_Finalist(s,r->id))
		{
			LeagueResults_Number(r->score,492,y,43,kAwardGold,false,0);
		}
		if (r->id<0) { RacerMenu_Highlight(9,y-3,493,13); }
		else if (!(j&1)) { RacerMenu_Box(9,y-3,493,13,&kLeagueTile); }
	}
	LeagueMenu_Label(s_awards.finals?"TOP 16 BY FINALS POINTS    REMAINING PLACES BY RATING":
	                 s_awards.history?"MOVE SHOWS PLACES GAINED OR LOST OVER FOUR RACES":"STANDINGS BY SEASON RATING",256,186,478,JUSTIFY_CENTER,kLeagueMuted,FONT_SMALL);
}

static void Awards_Finalists(const LeagueSeason *s)
{
	char line[96];
	const int t=s_awards.elapsed, n=s_awards.finalists;
	const int local=s_awards.local;
	if (local>=0)
	{
		const AwardRow *me=&s_awards.rows[local];
		LeagueMenu_Name(me->id,19,31,132,0);
		snprintf(line,sizeof(line),"%s   POS %d",local<n?"QUALIFIED FOR THE TITLE":"PLACEMENT FIELD",local+1);
		LeagueMenu_Label(line,494,31,321,JUSTIFY_RIGHT,local<n?kLeagueUp:kAwardGold,FONT_SMALL);
	}
	else { LeagueMenu_Label("FOUR RACES TO DECIDE THE CHAMPION",256,31,466,JUSTIFY_CENTER,kAwardGold,FONT_SMALL); }
	for (int i=0;i<n;i++)
	{
		int col=i/8, y=48+15*(i%8), x=10+250*col;
		int age=t-112*i;
		if (age<0)
		{
			RacerMenu_Box(x,y-2,241,14,&kLeagueTile);
			continue;
		}
		x+=LeagueResults_Tween(col?230:-230,0,age,270);
		const AwardRow *r=&s_awards.rows[i];
		LeagueResults_Number(i+1,x+23,y,21,kAwardGold,false,age-270);
		Awards_Portrait(s_awards.cut[i],x+41,y+4,.49f);
		LeagueMenu_Name(r->id,x+57,y,109,0);
		snprintf(line,sizeof(line),"%d",r->score);
		LeagueMenu_Label(line,x+236,y,59,JUSTIFY_RIGHT,kLeagueWhite,FONT_SMALL);
		if (r->id<0) { RacerMenu_Highlight(x,y-3,241,14); }
		else { RacerMenu_Box(x,y-3,241,14,i&1?&kLeagueTile:&kLeagueRule); }
	}
	if (t>=2030 && n && n<s_awards.count)
	{
		const AwardRow *in=&s_awards.rows[n-1],*out=&s_awards.rows[n];
		LeagueMenu_Label("LAST IN",16,169,77,0,kLeagueUp,FONT_SMALL);
		LeagueMenu_Name(in->id,16,182,132,0);
		LeagueMenu_Label("FIRST OUT",494,169,91,JUSTIFY_RIGHT,kLeagueDown,FONT_SMALL);
		LeagueMenu_Name(out->id,494,182,132,JUSTIFY_RIGHT);
		int gap=in->score-out->score;
		if (gap>0) { snprintf(line,sizeof(line),"RATING GAP    %d",gap); }
		else if (gap<0) { snprintf(line,sizeof(line),"ORIGINAL CUT RETAINED"); }
		else
		{
			const bool wins=Season_Row(s,in->id)->wins!=Season_Row(s,out->id)->wins;
			snprintf(line,sizeof(line),"TIED    IN ON %s",wins?"WINS":"SEED");
		}
		LeagueMenu_Label(line,256,176,201,JUSTIFY_CENTER,kAwardBright,FONT_SMALL);
	}
	else if (t>=2030) { LeagueMenu_Label("FINALS FIELD LOCKED",256,176,410,JUSTIFY_CENTER,kAwardGold,FONT_SMALL); }
	RacerMenu_Box(9,165,493,27,&kLeagueTile);
}

static void Awards_Draw(const LeagueSeason *s)
{
	const bool skip=s_awards.elapsed<s_awards.duration;
	const bool table=s_awards.page==AW_TABLE, cut=s_awards.page==AW_FINALISTS;
	const int next=Awards_Next();
	const char *action=skip?"SKIP":next==AW_TABLE?"STANDINGS":next==AW_FINALISTS?"QUALIFIERS":
	                   next==AW_CHAMPION?"CHAMPION":s_awards.archive?"HALL":s_awards.finals || s_awards.replay?"HQ":"MAP";
	char hint[128],meta[56];
	if (table && skip)
	{
		LeagueMenu_Footer("L1 PODIUM      * SKIP      ^ HQ");
		Awards_Division();
		return;
	}
	if (table)
	{
		snprintf(hint,sizeof(hint),"<> PAGE   UP DOWN FILTER   %sL1 PODIUM   * %s   ^ HQ",
		         s_awards.local>=0?"[ ME   ":"",action);
	}
	else if (s_awards.archive) { snprintf(hint,sizeof(hint),"%s* %s      ^ HALL",s_awards.page==AW_PODIUM?"":"L1 PODIUM      ",action); }
	else { snprintf(hint,sizeof(hint),"%s* %s      ^ HQ",s_awards.page==AW_PODIUM?"":"L1 STANDINGS      ",action); }
	if (table || cut)
	{
		if (cut)
		{
			Awards_Finalists(s);
			snprintf(meta,sizeof(meta),"%d QUALIFIED",s_awards.finalists);
		}
		else
		{
			Awards_Movement(s);
			if (s_awards.finals) { snprintf(meta,sizeof(meta),"S%u   FINALS",s->info.number); }
			else { snprintf(meta,sizeof(meta),"S%u    RACE %u/16",s->info.number,s->info.completed); }
		}
		LeagueMenu_Panel(cut?"FINALS GRID":s_awards.finals?"FINAL STANDINGS":"GLOBAL STANDINGS",meta,hint);
	}
	else
	{
		LeagueMenu_Footer(hint);
		if (s_awards.page==AW_CHAMPION) { Awards_Crown(s); }
		else { Awards_Podium(); }
	}
}
