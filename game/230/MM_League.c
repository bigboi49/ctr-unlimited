#include <game/league/LeagueSession.h>
#include <character_icon.h>
#include <platform/native_racer_profiles.h>

enum
{
	LEAGUE_NEXT, LEAGUE_POINTS, LEAGUE_STANDINGS, LEAGUE_HALL, LEAGUE_FEED,
	LEAGUE_DIFFICULTY, LEAGUE_LAST, LEAGUE_OTHERS, LEAGUE_ROWS = 16
};
static SeasonStanding s_champOrder[SEASON_CAP];
static int s_champCount;
static int s_globalPosition[SEASON_CAP];

static int LeagueMenu_ChampRank(int id)
{
	return id>=-RACER_MAX_PROFILES && id<LEAGUE_MAX_AI ? s_globalPosition[RACER_MAX_PROFILES+id] : 0;
}
static bool s_returnHQ, s_returnRecap;
static SeasonLineup s_proposed;
static int s_beforeRace[SEASON_LOCALS];
static bool s_restoreProfiles, s_selectionFailed;

static void LeagueMenu_RestoreProfiles(void)
{
	if (!s_restoreProfiles) { return; }
	for (int i=0;i<SEASON_LOCALS;i++) { RacerSession_Assign(i,s_beforeRace[i]); }
	s_restoreProfiles=false;
}

static void LeagueResults_Open(const RacerBook *book,int index,bool animate);
static void LeagueMenu_SeasonReset(const LeagueSeason *s);
static void LeagueMap_Open(const LeagueSeason *s);
static bool LeagueMenu_Preview(unsigned mask);
static struct
{
	int row, selected, heat, page, tab;
	int division, level, difficulty;
	bool editDifficulty;
	bool ready, table, card, error, recap, confirmSeason, fromMap, attendance, preview, awards;
	int seat;
	unsigned mask;
	const char *notice;
	struct CharacterReference portraits[SEASON_LOCALS];
} s_leagueMenu;

static int LeagueMenu_DifficultyIndex(void);
static void LeagueMenu_Update(struct RectMenu *menu);
static struct RectMenu s_leagueScreen = {
	.stringIndexTitle = RECTMENU_STRING_NONE,
	.state = EXECUTE_FUNCPTR | DISABLE_INPUT_ALLOW_FUNCPTRS,
	.funcPtr = LeagueMenu_Update,
};

static void Awards_ReleaseActors(void);
static void Hall_Close(void);

static void LeagueMenu_Open(void)
{
	Awards_ReleaseActors();
	Hall_Close();
	LeagueMenu_RestoreProfiles();
	const bool returnToMap=s_leagueMenu.fromMap;
	memset(&s_leagueMenu,0,sizeof(s_leagueMenu));
	GAME_TRACKER->leagueRace=LEAGUE_OFF;
	GAME_TRACKER->spectatorRace=false;
	GAME_TRACKER->numPlyrNextGame=1;
	s_leagueMenu.ready = LeagueSession_Open(NativeRacers_Seed());
	if (s_leagueMenu.ready)
	{
		const LeagueState *state=RacerSession_LeagueBook()->league;
		s_leagueMenu.difficulty = LeagueMenu_DifficultyIndex();
		LeagueMenu_SeasonReset(state->season);
		const SeasonLineup *locals=s_proposed.locked ? &s_proposed : state->season ? &state->season->lineup : NULL;
		for (unsigned i=0;locals && i<locals->count;i++)
		{
			s_leagueMenu.portraits[i]=LeagueSession_Character(&locals->seats[i]);
		}
		s_leagueMenu.recap=s_returnRecap && state->season && state->season->info.completed &&
		    state->season->info.lastRound==state->data.rounds;
		if (s_leagueMenu.recap) { LeagueResults_Open(RacerSession_LeagueBook(),0,true); }
		if (s_selectionFailed)
		{
			s_selectionFailed=false;
			s_leagueMenu.notice="CHOOSE A DIFFERENT CHARACTER FOR EACH PLAYER";
		}
		if (returnToMap && state->season && state->season->lineup.locked && state->season->info.completed<SEASON_ROUNDS)
		{
			LeagueMap_Open(state->season);
		}
	}
	s_returnHQ=s_returnRecap=false;
	MM_MENU_MAIN.state &= ~(ONLY_DRAW_TITLE | DRAW_NEXT_MENU_IN_HIERARCHY);
	sdata->ptrDesiredMenu = &s_leagueScreen;
	RECTMENU_ClearInputAndTaps();
}

static void LeagueMenu_Close(void)
{
	Awards_ReleaseActors();
	Hall_Close();
	sdata->ptrDesiredMenu = &MM_MENU_MAIN;
	GAME_TRACKER->demoCountdownTimer = TITLE_DEMO_IDLE_FRAMES;
	RECTMENU_ClearInputAndTaps();
}

// Negative opens season registration. Zero watches just this event.
static void LeagueMenu_Start(int humans)
{
	static const int coefficients[DIFFICULTY_COUNT] = {
		[DIFFICULTY_EASY] = ARCADE_DIFFICULTY_EASY, [DIFFICULTY_NORMAL] = ARCADE_DIFFICULTY_NORMAL,
		[DIFFICULTY_HARD] = ARCADE_DIFFICULTY_HARD, [DIFFICULTY_SUPER_HARD] = ARCADE_DIFFICULTY_SUPER_HARD,
		[DIFFICULTY_ULTRA_HARD] = ARCADE_DIFFICULTY_ULTRA_HARD,
	};
	LeagueMenu_Close();
	struct GameTracker *game = GAME_TRACKER;
	game->leagueRace = LEAGUE_SCHEDULED;
	s_leagueMenu.fromMap=humans>=0;
	game->gameMode1 &= ~(TIME_TRIAL|ADVENTURE_MODE|ADVENTURE_ARENA|BATTLE_MODE|RELIC_RACE|CRYSTAL_CHALLENGE|ADVENTURE_CUP);
	game->numLaps=MM_DEFAULT_LAP_COUNT;
	game->trialFieldSeed=0;
	CustomCupRace_Clear(&sdata->customCupRace);
	game->gameMode1 |= ARCADE_MODE;
	game->gameMode2 &= ~(CUP_ANY_KIND | TOKEN_RACE);
	game->arcadeDifficulty = coefficients[LeagueSession_Baseline()];
	sdata->chaosSettings.armed = false;
	MM_CHARACTER_SELECT_TRANSITION_STATE = IN_MENU;
	if (humans>=0)
	{
		game->spectatorRace=humans==0;
		game->numPlyrNextGame=humans ? humans : 1;
		MM_ChaosSession_Continue(&MM_MENU_MAIN,NULL);
		return;
	}
	MM_MENU_PLAYERS_1P2P.rowSelected = 0;
	MM_ToggleRows_PlayerCount();
	MM_Menu_Attach(&MM_MENU_MAIN, &MM_MENU_PLAYERS_1P2P);
}

static int LeagueMenu_Count(void)
{
	const LeagueState *state = RacerSession_LeagueBook()->league;
	if (s_leagueMenu.row==LEAGUE_POINTS) { return s_champCount; }
	if (s_leagueMenu.row == LEAGUE_OTHERS) { return League_HeatAt(state, s_leagueMenu.heat).count; }
	return s_leagueMenu.row == LEAGUE_LAST ? (int)state->data.lastCount : LeagueSession_Total();
}

static int LeagueMenu_Entry(int row)
{
	const LeagueState *state = RacerSession_LeagueBook()->league;
	if (s_leagueMenu.row==LEAGUE_POINTS) { return s_champOrder[row].id; }
	if (s_leagueMenu.row == LEAGUE_OTHERS)
	{
		const LeagueHeat heat = League_HeatAt(state, s_leagueMenu.heat);
		return state->otherOrder[heat.start + row];
	}
	return s_leagueMenu.row == LEAGUE_LAST ? state->data.lastOrder[row] : LeagueSession_Member(row);
}

#include "MM_LeagueBoard.c"
#include "MM_LeagueHistory.c"
#include "league/MM_LeagueDifficulty.c"
#include "MM_LeagueSeason.c"
#include "league/MM_LeagueEntry.c"
#include "league/MM_LeaguePreview.c"
#include "league/MM_LeagueMap.c"
static void Awards_Open(const LeagueState *state,bool replay);
#include "league/MM_LeagueResults.c"
#include "league/MM_LeagueTrophy.c"
#include "league/MM_LeagueAwards.c"
#include "league/MM_LeagueHall.c"

static void LeagueMenu_Input(u32 tapped)
{
	if (s_leagueMenu.editDifficulty) { LeagueMenu_DifficultyInput(tapped); return; }
	if (s_leagueMenu.awards)
	{
		Awards_Input(tapped);
		return;
	}
	if (s_hall.active) { Hall_Input(&RacerSession_LeagueBook()->league->hall,tapped); return; }
	if (s_leagueMenu.preview)
	{
		LeagueMenu_PreviewInput(tapped);
		return;
	}
	if (s_leagueMenu.ready && (s_proposed.locked || s_leagueMenu.attendance))
	{
		LeagueMenu_LineupInput(tapped);
		return;
	}
	if (s_leagueMenu.recap)
	{
		LeagueResults_Input(RacerSession_LeagueBook(),tapped);
		return;
	}
	if (s_leagueMenu.confirmSeason)
	{
		if (FullScreenMenu_Confirm(tapped) || FullScreenMenu_Back(tapped))
		{
			if (tapped&(BTN_CROSS|BTN_CIRCLE)) { LeagueMenu_Start(-1); }
			s_leagueMenu.confirmSeason=false;
		}
		return;
	}
	if (FullScreenMenu_Back(tapped))
	{
		if (s_leagueMenu.row==LEAGUE_NEXT && s_leagueMenu.table && s_map.inspect)
		{
			s_map.inspect=false;
			return;
		}
		if (s_leagueMenu.card) { s_leagueMenu.card = false; s_leagueMenu.tab = s_leagueMenu.page = 0; }
		else if (s_leagueMenu.table)
		{
			s_leagueMenu.table = false;
			LeagueMenu_SeasonReset(RacerSession_LeagueBook()->league->season);
		}
		else { LeagueMenu_Close(); }
		return;
	}
	if (!s_leagueMenu.ready) { return; }
	if (s_leagueMenu.table)
	{
		const LeagueState *state = RacerSession_LeagueBook()->league;
		if (s_leagueMenu.row==LEAGUE_NEXT)
		{
			LeagueMap_Input(tapped);
			return;
		}
		if (s_leagueMenu.row==LEAGUE_LAST && !s_leagueMenu.card && (tapped&BTN_R2) && LeagueSession_HasResults(state))
		{
			s_leagueMenu.row=LEAGUE_NEXT;
			s_leagueMenu.table=false;
			LeagueMenu_SeasonReset(state->season);
			if (state->season->info.completed<SEASON_ROUNDS) { LeagueMap_Open(state->season); }
			s_leagueMenu.recap=true;
			LeagueResults_Open(RacerSession_LeagueBook(),0,false);
			return;
		}
		if (s_leagueMenu.row==LEAGUE_POINTS && !s_leagueMenu.card && (tapped & (BTN_L1|BTN_R1)))
		{
			LeagueMenu_SeasonInput(tapped);
			return;
		}
		if (s_leagueMenu.row == LEAGUE_FEED)
		{
			const int pages = LeagueMenu_NewsPages(state);
			if (tapped & (BTN_LEFT | BTN_RIGHT | BTN_UP | BTN_DOWN))
			{
				const int delta = tapped & (BTN_LEFT | BTN_UP) ? -1 : 1;
				s_leagueMenu.page = (s_leagueMenu.page + delta + pages) % pages;
				OtherFX_Play(0,1);
			}
			return;
		}
		if (s_leagueMenu.card && (tapped & (BTN_UP | BTN_DOWN)))
		{
			s_leagueMenu.tab = (s_leagueMenu.tab + ((tapped & BTN_UP) ? 3 : 1)) % 4;
			s_leagueMenu.page = 0;
			OtherFX_Play(0,1);
			return;
		}
		if (s_leagueMenu.card && s_leagueMenu.tab == 3 && (tapped & (BTN_L1 | BTN_R1)))
		{
			const int pages = LeagueMenu_CoursePages(state,LeagueMenu_Entry(s_leagueMenu.selected));
			s_leagueMenu.page = (s_leagueMenu.page + ((tapped & BTN_L1) ? -1 : 1) + pages) % pages;
			OtherFX_Play(0,1);
			return;
		}
		const int count = LeagueMenu_Count();
		const int pos = s_leagueMenu.selected;
		const int step = (tapped & (BTN_LEFT | BTN_UP)) ? -1 : 1;
		if (s_leagueMenu.row == LEAGUE_OTHERS && !s_leagueMenu.card && (tapped & (BTN_LEFT | BTN_RIGHT)))
		{
			const int heats = League_HeatCount(RacerSession_LeagueBook()->league);
			s_leagueMenu.heat = (s_leagueMenu.heat + heats + step) % heats;
			s_leagueMenu.selected = 0;
			OtherFX_Play(0, 1);
			return;
		}
		if (tapped & BTN_SQUARE)
		{
			const int me = League_Human(RacerSession_Player(0));
			for (int i=0; me != LEAGUE_GUEST && i<count; i++)
			{
				if (LeagueMenu_Entry(i) == me) { s_leagueMenu.selected = i; break; }
			}
		}
		else if (!s_leagueMenu.card && (tapped & (BTN_LEFT | BTN_RIGHT)))
		{
			const int perPage = s_leagueMenu.row==LEAGUE_POINTS ? 8 : LEAGUE_ROWS;
			const int pages = (count+perPage-1)/perPage;
			s_leagueMenu.selected = (pos/perPage+pages+step)%pages*perPage;
		}
		else if (tapped & (BTN_LEFT | BTN_RIGHT | BTN_UP | BTN_DOWN))
		{
			s_leagueMenu.selected = (pos + count + step) % count;
		}
		else if (FullScreenMenu_Confirm(tapped)) { s_leagueMenu.card = !s_leagueMenu.card; s_leagueMenu.tab = 0; }
		if (pos != s_leagueMenu.selected || !s_leagueMenu.card) { s_leagueMenu.page = 0; }
		if (pos != s_leagueMenu.selected) { OtherFX_Play(0, 1); }
		return;
	}
	if (tapped & (BTN_UP | BTN_DOWN))
	{
		const LeagueState *state = RacerSession_LeagueBook()->league;
		int count = LeagueMenu_Rows(state);
		s_leagueMenu.error=false;
		s_leagueMenu.notice=NULL;
		s_leagueMenu.row = (s_leagueMenu.row + count + (tapped & BTN_UP ? -1 : 1)) % count;
		OtherFX_Play(0, 1);
		return;
	}

	if (s_leagueMenu.row==LEAGUE_POINTS && (tapped&BTN_SQUARE) && Season_AtAwards(RacerSession_LeagueBook()->league->season))
	{
		Awards_Open(RacerSession_LeagueBook()->league,true);
		return;
	}
	if (!FullScreenMenu_Confirm(tapped)) { return; }
	RacerBook *book=RacerSession_LeagueBook();
	LeagueSeason *season=book->league->season;
	if (s_leagueMenu.row==LEAGUE_NEXT)
	{
		if (season && season->info.completed==SEASON_ROUNDS) { s_leagueMenu.confirmSeason=true; }
		else if (!season || !season->lineup.locked) { LeagueMenu_Start(-1); }
		else { LeagueMap_Open(season); }
	}
	else if (s_leagueMenu.row==LEAGUE_DIFFICULTY)
	{
		s_leagueMenu.editDifficulty=true;
		s_leagueMenu.difficulty=LeagueMenu_DifficultyIndex();
		s_leagueMenu.notice=NULL;
	}
	else if (s_leagueMenu.row==LEAGUE_HALL) { Hall_Open(&book->league->hall); }
	else if (!season && s_leagueMenu.row==LEAGUE_POINTS) { s_leagueMenu.row=LEAGUE_NEXT; }
	else
	{
		s_leagueMenu.table = true;
		s_leagueMenu.selected = s_leagueMenu.heat = s_leagueMenu.tab = s_leagueMenu.page = 0;
	}
}

// Qualitative tendencies only. Which one stands out can change as the
// racer develops. The underlying numbers stay hidden from the player.
static const char *LeagueMenu_Tendency(const LeagueOpponent *ai)
{
	const int traits[] = {ai->aggression,ai->risk,ai->revenge,ai->patience,ai->adaptability,ai->flair,ai->rivalry};
	static const char *const text[][2] = {
		{"LEAVES ROOM IN TRAFFIC","FIGHTS FOR NARROW GAPS"},
		{"PREFERS THE MAIN ROAD","LOOKS FOR SHORTCUTS"},
		{"LETS A HIT GO","LIKES TO HIT BACK"},
		{"FIRES EARLY","WAITS FOR A CLOSE SHOT"},
		{"COMMITS TO ONE LINE","CHANGES LINE QUICKLY"},
		{"KEEPS TO THE GROUND","LOVES A JUMP"},
		{"TAKES THE NEAREST SHOT","HUNTS FAMILIAR RIVALS"},
	};
	int strongest = 0;
	for (int i = 1; i < LEAGUE_TRAIT_COUNT; ++i)
	{
		if (abs(traits[i]-50) > abs(traits[strongest]-50)) { strongest = i; }
	}
	return text[strongest][traits[strongest] > 50];
}

static void LeagueMenu_Card(const RacerBook *book)
{
	const int member=LeagueMenu_Entry(s_leagueMenu.selected);
	if (s_leagueMenu.tab) { LeagueMenu_History(book->league,member); return; }
	const int rating=book->league->season ? League_Rating(book,member) : RACER_UNRANKED;
	const LeagueStats *stats=League_Stats(book,member);
	char meta[64],value[32];
	LeagueMenu_Banner(member,League_Career(book->league,member));
	const int pos=LeagueMenu_ChampRank(member);
	if (pos) { snprintf(meta,sizeof(meta),"POS %d    %s",pos,Season_DivisionName(Season_DivisionOfSeed(pos))); }
	else { snprintf(meta,sizeof(meta),"UNRANKED"); }
	if (stats)
	{
		if (rating<0) { snprintf(value,sizeof(value),"-"); }
		else { snprintf(value,sizeof(value),"%d",rating); }
		LeagueMenu_Metric("RATING",value,0);
		snprintf(value,sizeof(value),"%u",stats->starts);
		LeagueMenu_Metric("STARTS",value,1);
		snprintf(value,sizeof(value),"%u",stats->wins);
		LeagueMenu_Metric("WINS",value,2);
	}
	if (member>=0)
	{
		const LeagueOpponent *ai = &book->league->opponents[member];
		static const char *const skills[LEAGUE_ATTRIBUTE_COUNT] = {
			"CORNERING", "DRIFTING", "BOOST TIMING", "SHORTCUTS", "JUMPS", "TRAFFIC", "ITEMS",
			"CONSISTENCY", "RACING LINE", "AWARENESS", "DEFENCE", "RECOVERY", "COMPOSURE",
		};
		const LeagueSpecialties scout = League_Scout(ai);
		if (scout.rounded) { RacerMenu_Text("ALL-ROUNDER",256,109,JUSTIFY_CENTER | WHITE); }
		else
		{
			LeagueMenu_Label("STRENGTH",24,107,82,0,kLeagueUp,FONT_SMALL);
			LeagueMenu_Label(skills[scout.best],242,107,123,JUSTIFY_RIGHT,kLeagueWhite,FONT_SMALL);
			LeagueMenu_Label("WEAKER",271,107,70,0,kLeagueDown,FONT_SMALL);
			LeagueMenu_Label(skills[scout.weakest],489,107,138,JUSTIFY_RIGHT,kLeagueWhite,FONT_SMALL);
		}
		RacerMenu_Box(12,98,240,26,&kLeagueTile);
		RacerMenu_Box(258,98,240,26,&kLeagueTile);
		LeagueMenu_Label("STYLE",23,136,94,0,kLeagueMuted,FONT_SMALL);
		RacerMenu_Fit(LeagueMenu_Tendency(ai),489,136,350,JUSTIFY_RIGHT | WHITE);
		LeagueMenu_Label("RIVAL",23,167,94,0,kLeagueMuted,FONT_SMALL);
		if (ai->rival!=LEAGUE_GUEST) { LeagueMenu_Name(ai->rival,489,167,350,JUSTIFY_RIGHT); }
		else { RacerMenu_Text("NONE YET",489,167,JUSTIFY_RIGHT | WHITE); }
		RacerMenu_Box(13,155,485,1,&kLeagueRule);
	}
	else { RacerMenu_Text(stats?"LOCAL PLAYER":"GUEST RACES ARE UNRANKED",256,131,JUSTIFY_CENTER | WHITE); }
	LeagueMenu_Panel("RACER CARD",meta,s_leagueMenu.row==LEAGUE_OTHERS?
	    "UP DOWN VIEW   LEFT RIGHT RACER   ^ BACK" : "UP DOWN VIEW   LEFT RIGHT RACER   [ ME   ^ BACK");
}

static void LeagueMenu_Hub(const RacerBook *book)
{
	const LeagueSeason *s=book->league->season;
	const bool done=s && s->info.completed==SEASON_ROUNDS;
	const char *choices[] = {
		!s?"START SEASON":done?"NEW SEASON":!s->lineup.locked?"SET LINEUP":"NEXT RACE",
		"STANDINGS","RACERS","HALL OF FAME","LEAGUE NEWS","DIFFICULTY","LAST RACE","OTHER RACES"
	};
	const int count=LeagueMenu_Rows(book->league);
	const int member=LeagueMenu_Player();
	const SeasonRow *r=LeagueMenu_ChampRank(member) ? Season_Row(s,member) : NULL;
	char meta[48],line[112];
	for (int i=0;i<count;i++)
	{
		const int stride=count>7 ? 13 : 15;
		int y=34+i*stride;
		const bool selected=i==s_leagueMenu.row;
		LeagueMenu_Label(choices[i],23,y,i==LEAGUE_DIFFICULTY?77:160,0,selected?kRacerGold:!s && i==LEAGUE_POINTS?kLeagueMuted:kLeagueWhite,FONT_SMALL);
		if (i==LEAGUE_DIFFICULTY)
		{
			LeagueMenu_Label(LeagueMenu_DifficultyName(),186,y,80,JUSTIFY_RIGHT,kLeagueAccent,FONT_SMALL);
		}
		if (selected) { RacerMenu_Highlight(12,y-3,183,stride-1); }
		else { RacerMenu_Box(12,y-3,183,stride-1,&kLeagueTile); }
	}
	if (s) { snprintf(meta,sizeof(meta),"S%u    %u/%d DONE",s->info.number,s->info.completed,SEASON_ROUNDS); }
	else { snprintf(meta,sizeof(meta),"AI   %s",LeagueMenu_DifficultyName()); }
	if (done)
	{
		const int winner=s->info.champion;
		LeagueMenu_Label("GLOBAL CHAMPION",217,38,242,0,kRacerGold,FONT_SMALL);
		LeagueMenu_Label(LeagueSession_Name(winner),217,54,266,0,LeagueMenu_Ink(winner),FONT_BIG);
		snprintf(line,sizeof(line),"%u FINALS POINTS    %u TITLES",Season_Row(s,winner)->points,Season_Row(s,winner)->titles);
	}
	else if (s)
	{
		int k=s->info.completed;
		if (k<SEASON_CUT) { snprintf(line,sizeof(line),"RACE %d/%d    %s",k+1,SEASON_CUT,Season_CupName(k/SEASON_LEGS)); }
		else { snprintf(line,sizeof(line),"FINALS CUP    %d/%d",k-SEASON_CUT+1,SEASON_LEGS); }
		LeagueMenu_Label(line,217,38,270,0,kLeagueAccent,FONT_SMALL);
		LeagueMenu_Label(s->info.schedule[k].title,217,54,268,0,kLeagueWhite,FONT_BIG);
		if (s_leagueMenu.level<0) { snprintf(line,sizeof(line),"UNAVAILABLE   REPLACE TO CONTINUE"); }
		else if (r && k>0 && k<SEASON_CUT && s_champCount>SEASON_FINALISTS)
		{
			const bool inside=LeagueMenu_ChampRank(member)<=SEASON_FINALISTS;
			const int gap=Season_Rating(s,member)-s_champOrder[SEASON_FINALISTS-(inside?0:1)].score;
			if (!gap) { snprintf(line,sizeof(line),"TIED AT CUT    %s",inside?"IN TOP 16":"OUTSIDE TOP 16"); }
			else if (inside) { snprintf(line,sizeof(line),"%d ABOVE CUT    %d RACES LEFT",gap,SEASON_CUT-k); }
			else { snprintf(line,sizeof(line),"%d BELOW CUT    %d RACES LEFT",-gap,SEASON_CUT-k); }
		}
		else if (k<SEASON_CUT) { snprintf(line,sizeof(line),"TOP 16 QUALIFY IN %d RACES",SEASON_CUT-k); }
		else { snprintf(line,sizeof(line),"%s",!r?"FINALS GRID LOCKED":Season_Finalist(s,member)?"QUALIFIED FOR THE TITLE":"RACING FOR 17TH AND BELOW"); }
	}
	else
	{
		LeagueMenu_Label("ONE GLOBAL LEAGUE",217,38,270,0,kLeagueAccent,FONT_SMALL);
		LeagueMenu_Label("16 RACES + FINALS",217,54,266,0,kLeagueWhite,FONT_BIG);
		snprintf(line,sizeof(line),"TOP 16 BY RATING RACE FOR THE TITLE");
	}
	LeagueMenu_Label(line,217,78,270,0,kLeagueMuted,FONT_SMALL);
	RacerMenu_Box(206,31,294,62,&kLeagueTile);
	LeagueMenu_Name(member,217,102,156,0);
	int pos=LeagueMenu_ChampRank(member);
	LeagueMenu_Rank(pos,489,102,110,JUSTIFY_RIGHT);
	if (Season_Finalist(s,member)) { snprintf(line,sizeof(line),"GLOBAL %d    %u FINALS PTS",pos,r->points); }
	else if (r && pos) { snprintf(line,sizeof(line),"GLOBAL %d    %d RATING    %u WINS",pos,Season_Rating(s,member),r->wins); }
	else { snprintf(line,sizeof(line),"%d RACERS    %s",LeagueSession_Total(),member==LEAGUE_GUEST?"AI RESULTS SAVE":LeagueMenu_DifficultyName()); }
	LeagueMenu_Label(line,217,116,270,0,kLeagueMuted,FONT_SMALL);
	RacerMenu_Box(206,97,294,32,&kLeagueTile);
	for (int j=0;j<3 && j<(s?s_champCount:LeagueSession_Total());j++)
	{
		int id=s?s_champOrder[j].id:LeagueSession_Member(j);
		int y=140+j*17;
		RacerMenu_Number(j+1,234,y);
		LeagueMenu_Name(id,247,y,154,0);
		if (s) { snprintf(line,sizeof(line),s_champOrder[j].tie?"%d PTS":"%d",s_champOrder[j].score); }
		else { line[0]=0; }
		LeagueMenu_Label(line,489,y,78,JUSTIFY_RIGHT,kLeagueWhite,FONT_SMALL);
	}
	RacerMenu_Box(206,133,294,56,&kLeagueTile);
	const bool locked=s && s->lineup.locked;
	LeagueMenu_Label(locked?"SEASON LINEUP":"SEASON SETUP",22,145,162,0,kLeagueAccent,FONT_SMALL);
	if (locked && s->lineup.count==1)
	{
		const SeasonSeat *seat=&s->lineup.seats[0];
		LeagueMenu_Portrait(0,21,159,FP(0.9));
		LeagueMenu_Name(seat->family,66,160,119,0);
		LeagueMenu_Label(LeagueSession_EngineName(seat->family),66,175,119,0,kLeagueMuted,FONT_SMALL);
	}
	else if (locked && s->lineup.count)
	{
		for (unsigned i=0;i<s->lineup.count;i++)
		{
			const int x=22+85*(i%2),y=161+14*(i/2);
			LeagueMenu_Name(s->lineup.seats[i].family,x,y,78,0);
		}
	}
	else
	{
		LeagueMenu_Label(locked?"SPECTATOR ONLY":"PICK YOUR RACERS",22,161,163,0,kLeagueWhite,FONT_SMALL);
		if (!locked) { LeagueMenu_Label("ONE LINEUP ALL SEASON",22,175,163,0,kLeagueMuted,FONT_SMALL); }
	}
	RacerMenu_Box(12,139,183,50,&kLeagueTile);
	const char *hint=s_leagueMenu.row==LEAGUE_NEXT && locked && !done ? "* WORLD MAP      ^ BACK" : "* SELECT      ^ BACK";
	if (s_leagueMenu.row==LEAGUE_POINTS && Season_AtAwards(s)) { hint="* STANDINGS    [ REPLAY AWARDS    ^ BACK"; }
	if (s_leagueMenu.notice) { hint=s_leagueMenu.notice; }
	LeagueMenu_Panel("LEAGUE HQ",meta,hint);
}

static void LeagueMenu_Update(struct RectMenu *menu)
{
	(void)menu;
	LeagueMenu_Input(SharedMenu_Pad()->buttonsTapped);
	const RacerBook *book = RacerSession_LeagueBook();
	if (!s_leagueMenu.ready)
	{
		RacerMenu_Text("LEAGUE UNAVAILABLE", 256, 87, JUSTIFY_CENTER | WHITE);
		RacerMenu_Text("CHECK RACERS AND PROFILE SAVE", 256, 117, JUSTIFY_CENTER | PERIWINKLE);
		LeagueMenu_Panel("LEAGUE", "SETUP", "^ BACK");
	}
	else if (s_leagueMenu.editDifficulty) { LeagueMenu_DifficultyDraw(); }
	else if (s_leagueMenu.awards) { Awards_Draw(book->league->season); }
	else if (s_hall.active) { Hall_Draw(&book->league->hall); }
	else if (s_leagueMenu.preview) { LeagueMenu_PreviewDraw(book->league->season); }
	else if (s_proposed.locked || s_leagueMenu.attendance) { LeagueMenu_LineupDraw(book->league->season); }
	else if (s_leagueMenu.confirmSeason)
	{
		RacerMenu_Title("START A NEW SEASON?",256,68,448,JUSTIFY_CENTER|ORANGE);
		RacerMenu_Text("NEW TRACKS AND A FRESH FINALS CUT",256,105,JUSTIFY_CENTER|WHITE);
		RacerMenu_Text("RATINGS MOVE HALFWAY TO 1500",256,128,JUSTIFY_CENTER|WHITE);
		LeagueMenu_Panel("NEW SEASON","20 RACES","* CONTINUE    ^ BACK");
	}
	else if (s_leagueMenu.recap) { LeagueResults_Draw(book->league); }
	else if (s_leagueMenu.card) { LeagueMenu_Card(book); }
	else if (s_leagueMenu.table && s_leagueMenu.row==LEAGUE_NEXT) { LeagueMap_Draw(book->league->season); }
	else if (s_leagueMenu.table && s_leagueMenu.row==LEAGUE_POINTS) { LeagueMenu_PointsBoard(book->league->season); }
	else if (s_leagueMenu.table && s_leagueMenu.row == LEAGUE_FEED) { LeagueMenu_News(book->league); }
	else if (s_leagueMenu.table) { LeagueMenu_Table(book); }
	else { LeagueMenu_Hub(book); }
}
