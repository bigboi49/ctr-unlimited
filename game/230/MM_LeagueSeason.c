// League calendars retain identities, never registry positions or borrowed pointers.
#include <level_info.h>
#include <platform/custom-tracks/native_track_library.h>

static bool LeagueMenu_RetailOpen(struct MainMenu_LevelRow *row)
{
	return MM_TrackSelect_boolTrackOpen(row) &&
	       (row->unlock!=MM_TRACK_UNLOCK_1P_ONLY || g_config.allowOxideStationMultiplayer);
}

static int LeagueMenu_SeasonLevel(const LeagueCircuit *race)
{
	if (race->key[0]=='#')
	{
		for (int i=0;i<(int)len(MM_ARCADE_TRACKS);i++)
		{
			char key[24];
			snprintf(key,sizeof(key),"#%d",MM_ARCADE_TRACKS[i].levID);
			if (!strcmp(key,race->key))
			{
				return LeagueMenu_RetailOpen(&MM_ARCADE_TRACKS[i]) ? MM_ARCADE_TRACKS[i].levID : -1;
			}
		}
	}
	const struct NativeTrackRegistry *registry = NativeTrackLibrary_Current();
	int level;
	if (!NativeTrackRegistry_Find(registry,race->key,&level)) { return -1; }
	const struct NativeTrackMetadata *custom=NativeTrackRegistry_Get(registry,level);
	return NativeTrackLibrary_IsEnabled(custom) && NativeTrackLibrary_AllowsDetectedMode(custom,NATIVE_TRACK_DETECTED_ARCADE) ? level : -1;
}

static int LeagueMenu_TrackPool(LeagueCircuit **out)
{
	const struct NativeTrackRegistry *registry=NativeTrackLibrary_Current();
	const int retail=(int)len(MM_ARCADE_TRACKS);
	int custom=(int)NativeTrackRegistry_Count(registry),count=0;
	LeagueCircuit *pool=calloc(retail+custom,sizeof(*pool));
	*out=pool;
	if (!pool) { return 0; }
	for (int i=0;i<retail+custom;i++)
	{
		int id;
		if (i<retail)
		{
			struct MainMenu_LevelRow *row=&MM_ARCADE_TRACKS[i];
			if (!LeagueMenu_RetailOpen(row)) { continue; }
			id=row->levID;
			snprintf(pool[count].key,sizeof(pool[count].key),"#%d",id);
		}
		else
		{
			id=NATIVE_TRACK_CUSTOM_ID_BASE+i-retail;
			const struct NativeTrackMetadata *t=NativeTrackRegistry_Get(registry,id);
			if (!t || !NativeTrackLibrary_IsEnabled(t) || !NativeTrackLibrary_AllowsDetectedMode(t,NATIVE_TRACK_DETECTED_ARCADE) ||
			    !t->identity || !t->identity[0] || strlen(t->identity)>=sizeof(pool[count].key)) { continue; }
			strcpy(pool[count].key,t->identity);
		}
		const struct LevelInfo info=LevelInfo_Lookup(id);
		const char *title=LevelInfo_Title(&info,GAME_LANGUAGE_STRINGS);
		ContentText_Copy(pool[count].title,sizeof(pool[count].title),title && title[0] ? title : pool[count].key);
		++count;
	}
	return count;
}

static int LeagueMenu_Player(void)
{
	return League_Human(RacerSession_Player(0));
}

static void LeagueMenu_SeasonRefresh(const LeagueSeason *s)
{
	int total=Season_Standings(s,-1,-1,s_champOrder);
	memset(s_globalPosition,0,sizeof(s_globalPosition));
	s_champCount=0;
	for (int i=0;i<total;i++)
	{
		s_globalPosition[RACER_MAX_PROFILES+s_champOrder[i].id]=i+1;
		if (s_leagueMenu.division<0 || Season_DivisionOfSeed(i+1)==s_leagueMenu.division)
		{
			s_champOrder[s_champCount++]=s_champOrder[i];
		}
	}
	s_leagueMenu.selected=0;
}

static void LeagueMenu_SeasonReset(const LeagueSeason *s)
{
	// The four qualifying islands share one continuous rating table.
	s_leagueMenu.division=-1;
	s_leagueMenu.level=s && s->info.completed<SEASON_ROUNDS ? LeagueMenu_SeasonLevel(&s->info.schedule[s->info.completed]) : -1;
	LeagueMenu_SeasonRefresh(s);
}

// Build a candidate so backing out or a failed save leaves the previous
// championship (including a v5 calendar already in progress) intact.
static bool LeagueMenu_Lock(RacerBook *book, const SeasonLineup *lineup)
{
	LeagueSeason *old=book->league->season;
	LeagueSeason *s;
	if (old && old->info.completed<SEASON_ROUNDS)
	{
		if (old->lineup.locked) { return false; }
		s=malloc(sizeof(*s));
		if (!s) { return false; }
		*s=*old;
	}
	else
	{
		LeagueCircuit *pool;
		int count=LeagueMenu_TrackPool(&pool);
		int field[SEASON_CAP],n=LeagueSession_Total();
		for (int i=0;i<n;i++) { field[i]=LeagueSession_Member(i); }
		s=Season_Create(book,pool,count,field,n);
		free(pool);
		if (!s) { return false; }
	}
	s->lineup=*lineup;
	if (!s->info.completed)
	{
		// Rank the entered profiles and the remaining AI families together.
		// An untouched v5 season may have been drawn with other players.
		s->info.rows=RACER_MAX_PROFILES+book->league->data.count;
		for (unsigned i=0;i<s->info.rows;i++) { s->rows[i].seed=0; }
		int seed=0;
		for (int i=0;i<LeagueSession_Total();i++)
		{
			int id=LeagueSession_Member(i);
			if (!Season_Entered(s,id)) { continue; }
			unsigned index=RACER_MAX_PROFILES+id;
			s->rows[index].seed=++seed;
			if (!s->ladder[index].rating) { s->ladder[index].rating=SEASON_BASE; }
		}
		Season_Seed(book,s);
	}
	book->league->season=s;
	if (!Season_Valid(book) || !LeagueSession_SaveBaseline(s_leagueLevels[s_leagueMenu.difficulty].level))
	{
		book->league->season=old;
		free(s);
		return false;
	}
	free(book->league->results);
	book->league->results=NULL;
	free(old);
	return true;
}

// If a package went away, leave the stored calendar intact until the player
// explicitly requests a replacement. Prefer an unused venue.
static bool LeagueMenu_ReplaceTrack(RacerBook *book)
{
	LeagueSeason *s=book->league->season;
	LeagueCircuit *pool;
	int n=LeagueMenu_TrackPool(&pool);
	int slot=s->info.completed, best=-1, least=SEASON_ROUNDS+1;
	for (int i=0;i<n;i++)
	{
		int used=0;
		for (int j=0;j<SEASON_ROUNDS;j++) { used+=!strcmp(pool[i].key,s->info.schedule[j].key); }
		if (used<least) { best=i; least=used; }
	}
	bool saved=false;
	if (best>=0)
	{
		LeagueCircuit old=s->info.schedule[slot];
		s->info.schedule[slot]=pool[best];
		saved=RacerSession_SaveLeague(false);
		if (!saved) { s->info.schedule[slot]=old; }
	}
	free(pool);
	LeagueMenu_SeasonReset(s);
	return saved;
}


static int LeagueMenu_Rows(const LeagueState *state)
{
	return LEAGUE_LAST+(state->data.lastCount!=0)+(League_HeatCount(state)>0);
}

static void LeagueMenu_SeasonInput(u32 tapped)
{
	const LeagueSeason *s=RacerSession_LeagueBook()->league->season;
	do
	{
		const int choices=SEASON_DIVISIONS+1;
		s_leagueMenu.division=(s_leagueMenu.division+1+choices+(tapped&BTN_L1?-1:1))%choices-1;
		LeagueMenu_SeasonRefresh(s);
	} while (!s_champCount && s_leagueMenu.division>=0);
	OtherFX_Play(0,1);
}

static void LeagueMenu_PointsBoard(const LeagueSeason *s)
{
	char meta[64],line[64];
	const int start=(s_leagueMenu.selected/8)*8;
	bool finals=s->info.completed>=SEASON_CUT;
	snprintf(meta,sizeof(meta),"%s   %d/%d",Season_DivisionName(s_leagueMenu.division),start/8+1,(s_champCount+7)/8);
	LeagueMenu_Label("POS",18,32,35,0,kLeagueMuted,FONT_SMALL);
	LeagueMenu_Label("RACER",61,32,82,0,kLeagueMuted,FONT_SMALL);
	LeagueMenu_Label("RANK",214,32,85,0,kLeagueMuted,FONT_SMALL);
	LeagueMenu_Label("WINS",334,32,40,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
	LeagueMenu_Label("RATING",410,32,61,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
	if (finals) { LeagueMenu_Label("FINAL PTS",490,32,75,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL); }
	for (int j=0;j<8 && start+j<s_champCount;j++)
	{
		const int i=start+j,y=48+j*15,id=s_champOrder[i].id;
		const SeasonRow *r=Season_Row(s,id);
		int pos=LeagueMenu_ChampRank(id);
		snprintf(line,sizeof(line),"%d",pos);
		LeagueMenu_Label(line,48,y,34,JUSTIFY_RIGHT,pos<=3?kRacerGold:kLeagueMuted,FONT_SMALL);
		LeagueMenu_Name(id,61,y,145,0);
		LeagueMenu_Rank(pos,214,y,80,0);
		RacerMenu_Number(r->wins,334,y);
		RacerMenu_Number(Season_Rating(s,id),410,y);
		if (Season_Finalist(s,id)) { RacerMenu_Number(r->points,490,y); }
		if (i==s_leagueMenu.selected) { RacerMenu_Highlight(9,y-3,492,14); }
		else if (!(j%2)) { RacerMenu_Box(9,y-3,492,14,&kLeagueTile); }
	}
	const char *hint=finals ? "FINALS POINTS DECIDE THE TITLE    RATING DECIDES 17TH AND BELOW" :
	                           "TOP 16 BY RATING AFTER RACE 16 ADVANCE TO THE FINALS";
	LeagueMenu_Label(hint,256,177,473,JUSTIFY_CENTER,kLeagueAccent,FONT_SMALL);
	LeagueMenu_Panel("STANDINGS",meta,"L1 R1 RANK    * CARD    [ ME    ^ HQ");
}

static void LeagueMenu_Recap(const LeagueState *state)
{
	const LeagueSeason *s=state->season;
	const int completed=s->info.completed, leg=completed-1;
	// The first active pad may have belonged to a different profile before
	// a split-screen sit-out. Use the actual local finisher for this recap.
	int id=LEAGUE_GUEST;
	for (unsigned i=0;i<state->data.lastCount;i++)
	{
		const int finisher=state->data.lastOrder[i];
		if (finisher>=0 || finisher==LEAGUE_GUEST) { continue; }
		if (id==LEAGUE_GUEST || finisher==LeagueMenu_Player()) { id=finisher; }
	}
	const SeasonRow *r=Season_Row(s,id);
	char meta[46],line[128];
	snprintf(meta,sizeof(meta),"S%u    R%d/%d",s->info.number,completed,SEASON_ROUNDS);
	LeagueMenu_Label(s->info.schedule[leg].title,19,34,340,0,kLeagueWhite,FONT_BIG);
	LeagueMenu_Label("WINNER",22,63,90,0,kLeagueMuted,FONT_SMALL);
	LeagueMenu_Name(s->info.winners[leg],486,63,355,JUSTIFY_RIGHT);
	RacerMenu_Box(12,57,488,22,&kLeagueTile);
	if (r && r->places[leg])
	{
		LeagueMenu_Name(id,20,91,171,0);
		int change=s->ladder[RACER_MAX_PROFILES+id].changes[leg];
		if (leg>=SEASON_CUT && Season_Finalist(s,id))
		{
			snprintf(line,sizeof(line),"P%d    +%d PTS    FINALS %u",r->places[leg],Season_Points(r->places[leg]),r->points);
		}
		else if (change==SEASON_UNKNOWN_CHANGE) { snprintf(line,sizeof(line),"P%d",r->places[leg]); }
		else { snprintf(line,sizeof(line),"P%d    RATING %+d",r->places[leg],change); }
		LeagueMenu_Label(line,490,91,293,JUSTIFY_RIGHT,kLeagueWhite,FONT_SMALL);
		snprintf(line,sizeof(line),"GLOBAL %d    %s    RATING %d",LeagueMenu_ChampRank(id),Season_DivisionName(Season_DivisionOfSeed(LeagueMenu_ChampRank(id))),League_Rating(RacerSession_LeagueBook(),id));
	}
	else
	{
		for (int k=1;k<=2 && k<(int)state->data.lastCount;k++)
		{
			int x=20+241*(k-1);
			LeagueMenu_Label(k==1?"2ND":"3RD",x,90,38,0,kLeagueMuted,FONT_SMALL);
			LeagueMenu_Name(state->data.lastOrder[k],x+43,90,182,0);
		}
		snprintf(line,sizeof(line),"%u KARTS    %d HEATS CLASSIFIED",state->data.lastCount,1+League_HeatCount(state));
	}
	LeagueMenu_Label(line,256,112,466,JUSTIFY_CENTER,kLeagueMuted,FONT_SMALL);
	RacerMenu_Box(13,129,485,1,&kLeagueRule);
	if (completed==SEASON_ROUNDS)
	{
		LeagueMenu_Label("GLOBAL CHAMPION",20,146,177,0,kRacerGold,FONT_SMALL);
		LeagueMenu_Label(LeagueSession_Name(s->info.champion),489,141,269,JUSTIFY_RIGHT,LeagueMenu_Ink(s->info.champion),FONT_BIG);
	}
	else
	{
		if (completed==SEASON_CUT)
		{
			snprintf(line,sizeof(line),"%s",!r?"FINALS GRID LOCKED":Season_Finalist(s,id)?"QUALIFIED FOR THE FINALS":"PLACEMENT RACES   BEST FINISH 17TH");
		}
		else if (completed%SEASON_LEGS==0)
		{
			LeagueMenu_Label("LEAGUE LEADER",20,142,167,0,kRacerGold,FONT_SMALL);
			LeagueMenu_Name(s_champOrder[0].id,198,142,197,0);
			snprintf(line,sizeof(line),"%d RATING",s_champOrder[0].score);
			LeagueMenu_Label(line,490,142,84,JUSTIFY_RIGHT,kLeagueWhite,FONT_SMALL);
		}
		else { snprintf(line,sizeof(line),"%s    IN PROGRESS",Season_CupName(leg/SEASON_LEGS)); }
		if (completed==SEASON_CUT || completed%SEASON_LEGS)
		{
			LeagueMenu_Label(line,256,142,458,JUSTIFY_CENTER,kRacerGold,FONT_SMALL);
		}
		snprintf(line,sizeof(line),"NEXT   %s",s->info.schedule[completed].title);
		LeagueMenu_Label(line,256,164,466,JUSTIFY_CENTER,kLeagueWhite,FONT_SMALL);
	}
	const char *hint=s_leagueMenu.table && s_leagueMenu.row==LEAGUE_NEXT ? "* WORLD MAP   [ TABLE    ^ HQ" : "* LEAGUE HQ       [ TABLE";
	if (LeagueSession_HasResults(state)) { hint=s_leagueMenu.table ? "R2 RESULTS    * WORLD MAP   [ TABLE    ^ HQ" : "R2 RESULTS    * LEAGUE HQ    [ TABLE"; }
	if (Season_AtAwards(s)) { hint=LeagueSession_HasResults(state) ? "R2 RESULTS    * AWARDS    [ TABLE    ^ HQ" : "* AWARDS    [ TABLE    ^ HQ"; }
	LeagueMenu_Panel(completed==SEASON_ROUNDS?"SEASON RESULTS":"RACE RECAP",meta,hint);
}

static void LeagueMenu_Briefing(bool blocked)
{
	const LeagueSeason *s=RacerSession_LeagueBook()->league->season;
	const int i=s->info.completed;
	char line[80];
	int humans=GAME_TRACKER->spectatorRace ? 0 : GAME_TRACKER->numPlyrNextGame;
	snprintf(line,sizeof(line),"SEASON %u     RACE %d/%d",s->info.number,i+1,SEASON_ROUNDS);
	LeagueMenu_Label(line,24,29,234,0,kLeagueAccent,FONT_SMALL);
	LeagueMenu_Label(Season_CupName(i/SEASON_LEGS),24,50,239,0,kRacerGold,FONT_BIG);
	LeagueMenu_Label(s->info.schedule[i].title,24,80,250,0,kLeagueWhite,FONT_BIG);
	const char *draw=i>=SEASON_CUT ? LeagueMenu_DifficultyName() : Season_RivalRound(s) ? "RIVAL DRAW" : "MIXED DRAW";
	snprintf(line,sizeof(line),"RACE %d OF %d    %s",i+1,SEASON_ROUNDS,draw);
	LeagueMenu_Label(line,24,111,245,0,kLeagueMuted,FONT_SMALL);
	const char *goal = i<SEASON_CUT ? "TOP 16 ADVANCE AFTER R16" :
	                  LeagueSession_IsFinal(humans) ? "RACING FOR THE TITLE" : "RACING FOR 17TH AND BELOW";
	LeagueMenu_Label(blocked?"SEPARATE FINALS GRIDS":goal,24,135,249,0,blocked?kLeagueDown:kLeagueAccent,FONT_SMALL);
	RacerMenu_Text(blocked?"^ CHANGE PLAYERS":"* START RACE    ^ BACK",24,165,WHITE);
	RacerMenu_Box(12,16,270,176,&kLeagueTile);
}
