// The map owns course selection. This screen only inspects one draw.
// Sort a display index rather than moving drivers or changing race order.
static struct
{
	LeaguePreview field;
	int order[SEASON_FINALISTS], rank[SEASON_FINALISTS], points[SEASON_FINALISTS];
	int rating[SEASON_FINALISTS], duel, average;
	struct CharacterReference icons[SEASON_FINALISTS];
	bool localRival[SEASON_FINALISTS], titleHeat;
	char title[64];
} s_heat;

static bool LeagueMenu_Preview(unsigned mask)
{
	const RacerBook *book=RacerSession_LeagueBook();
	const LeagueSeason *s=book->league->season;
	LeaguePreview *field=&s_heat.field;
	if (!LeagueSession_Preview(mask,field)) { return false; }
	s_heat.duel=0;
	s_heat.titleHeat=s->info.completed>=SEASON_CUT && (!field->humans || Season_Finalist(s,field->seats[0].member));
	int total=0, rated=0;
	const struct LevelInfo level=LevelInfo_Lookup(s_leagueMenu.level);
	const char *title=LevelInfo_Title(&level,GAME_LANGUAGE_STRINGS);
	ContentText_Copy(s_heat.title,sizeof(s_heat.title),title && *title ? title : s->info.schedule[s->info.completed].title);
	for (int i=0;i<field->count;i++)
	{
		const SeasonSeat *seat=&field->seats[i];
		s_heat.icons[i]=LeagueSession_Character(seat);
		s_heat.localRival[i]=false;
		int rank=LeagueMenu_ChampRank(seat->member);
		s_heat.rank[i]=rank;
		s_heat.points[i]=s_heat.titleHeat && rank ? Season_Row(s,seat->member)->points : -1;
		int rating=s_heat.rating[i]=League_Rating(book,seat->member);
		if (rating>=0) { rated++; total+=rating; }
		int at=i;
		while (at && rank)
		{
			int prev=s_heat.order[at-1];
			if (s_heat.rank[prev] && s_heat.rank[prev]<=rank) { break; }
			s_heat.order[at--]=prev;
		}
		s_heat.order[at]=i;
	}
	s_heat.average=rated ? (total+rated/2)/rated : 0;
	for (int i=0;i<field->duelCount;i++)
	{
		const LeaguePreviewDuel *pair=&field->duels[i];
		if (pair->left<field->humans) { s_heat.localRival[pair->right]=true; }
	}
	return true;
}

static void LeagueMenu_PreviewInput(u32 tapped)
{
	const LeagueSeason *s=RacerSession_LeagueBook()->league->season;
	if (FullScreenMenu_Back(tapped))
	{
		s_leagueMenu.preview=false;
		s_leagueMenu.notice=NULL;
		return;
	}
	if ((tapped&BTN_SQUARE) && s->lineup.count)
	{
		s_leagueMenu.preview=false;
		s_leagueMenu.attendance=true;
		s_leagueMenu.notice=NULL;
		OtherFX_Play(0,1);
		return;
	}
	int n=s_heat.field.duelCount;
	if (n>1 && (tapped&(BTN_LEFT|BTN_RIGHT|BTN_L1|BTN_R1)))
	{
		int step=(tapped&(BTN_LEFT|BTN_L1)) ? -1 : 1;
		s_heat.duel=(s_heat.duel+n+step)%n;
		OtherFX_Play(0,1);
		return;
	}
	if (FullScreenMenu_Confirm(tapped)) { LeagueMenu_Launch(s,s_heat.field.humans); }
}

static void LeagueMenu_HeatColumn(int col, const LeaguePreviewDuel *pair, bool opener)
{
	const LeaguePreview *field=&s_heat.field;
	const int x=9+250*col;
	const int capacity=SEASON_FINALISTS/2;
	LeagueMenu_Label(opener?"SEED":"POS",x+30,30,28,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
	LeagueMenu_Label("RACER",x+58,30,83,0,kLeagueMuted,FONT_SMALL);
	int right=x+(s_heat.titleHeat?207:184);
	LeagueMenu_Label("RATING",right,30,43,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
	LeagueMenu_Label(s_heat.titleHeat?"PTS":"RANK",x+240,30,48,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
	for (int j=0;j<capacity && col*capacity+j<field->count;j++)
	{
		const int i=s_heat.order[col*capacity+j],y=45+j*15;
		const bool local=i<field->humans;
		const bool duel=pair && (pair->left==i || pair->right==i);
		const int id=field->seats[i].member;
		char value[24];
		if (s_heat.rank[i]) { snprintf(value,sizeof(value),"%d",s_heat.rank[i]); }
		else { snprintf(value,sizeof(value),"-"); }
		LeagueMenu_Label(value,x+30,y,28,JUSTIFY_RIGHT,
		                 s_heat.rank[i] && s_heat.rank[i]<=3 ? kRacerGold:kLeagueMuted,FONT_SMALL);
		Color tint=MM_CHARACTER_SELECT_NEUTRAL_COLOR;
		RECTMENU_DrawPolyGT4(LOAD_GetCharacterIcon(s_heat.icons[i]),x+35,y-2,&GAME_TRACKER->backBuffer->primMem,
		                     GAME_TRACKER->backBuffer->otMem.uiOT,tint,tint,tint,tint,TRANS_50_DECAL,FP(0.48));
		const bool mark=local || duel || s_heat.localRival[i];
		LeagueMenu_Name(id==LEAGUE_GUEST ? field->seats[i].family : id,x+58,y,mark?(s_heat.titleHeat?84:63):(s_heat.titleHeat?103:82),0);
		if (local)
		{
			snprintf(value,sizeof(value),"P%d",i+1);
			LeagueMenu_Label(value,right-45,y,17,JUSTIFY_RIGHT,kRacerGold,FONT_SMALL);
		}
		else if (mark) { LeagueMenu_Label("VS",right-45,y,17,JUSTIFY_RIGHT,kLeagueDown,FONT_SMALL); }
		if (s_heat.rating[i]>=0) { snprintf(value,sizeof(value),"%d",s_heat.rating[i]); }
		else { snprintf(value,sizeof(value),"%s",id==LEAGUE_GUEST?"-":"NEW"); }
		LeagueMenu_Label(value,right,y,40,JUSTIFY_RIGHT,kLeagueWhite,FONT_SMALL);
		if (!s_heat.titleHeat) { LeagueMenu_Rank(s_heat.rank[i],x+240,y,49,JUSTIFY_RIGHT); }
		else if (s_heat.points[i]>=0) { snprintf(value,sizeof(value),"%d",s_heat.points[i]); }
		else { snprintf(value,sizeof(value),"-"); }
		if (s_heat.titleHeat) { LeagueMenu_Label(value,x+239,y,28,JUSTIFY_RIGHT,kLeagueAccent,FONT_SMALL); }
		if (duel || local) { RacerMenu_Box(x,y-3,2,14,local?&kRacerGold:&kLeagueDown); }
		if (duel) { RacerMenu_Highlight(x+2,y-3,240,14); }
		else if (local || !(j%2)) { RacerMenu_Box(x+2,y-3,240,14,local?&kLeagueRule:&kLeagueTile); }
	}
}

static void LeagueMenu_HeatFeature(const LeaguePreviewDuel *pair)
{
	const LeaguePreview *field=&s_heat.field;
	char text[96];
	if (pair)
	{
		int a=field->seats[pair->left].member, b=field->seats[pair->right].member;
		snprintf(text,sizeof(text),"RIVALRY %d/%d",s_heat.duel+1,field->duelCount);
		LeagueMenu_Label(text,18,174,103,0,kLeagueDown,FONT_SMALL);
		LeagueMenu_Name(a,270,167,136,JUSTIFY_RIGHT);
		if (pair->ahead || pair->behind) { snprintf(text,sizeof(text),"%u - %u",pair->ahead,pair->behind); }
		else { snprintf(text,sizeof(text),"VS"); }
		LeagueMenu_Label(text,312,167,75,JUSTIFY_CENTER,kRacerGold,FONT_SMALL);
		LeagueMenu_Name(b,355,167,138,0);
		snprintf(text,sizeof(text),"%u CLOSE FINISH%s    %u HIT%s TRADED",
		         pair->close,pair->close==1?"":"ES",pair->hits,pair->hits==1?"":"S");
		LeagueMenu_Label(text,312,181,349,JUSTIFY_CENTER,kLeagueMuted,FONT_SMALL);
	}
	else
	{
		snprintf(text,sizeof(text),"%d KARTS",field->count);
		LeagueMenu_Label(text,19,174,89,0,kLeagueAccent,FONT_SMALL);
		snprintf(text,sizeof(text),"AVG RATING  %d",s_heat.average);
		LeagueMenu_Label(text,116,174,133,0,kLeagueWhite,FONT_SMALL);
		LeagueMenu_Label("NO RIVALRIES IN THIS HEAT",493,174,231,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL);
	}
	RacerMenu_Box(9,163,3,29,pair?&kLeagueDown:&kLeagueAccent);
	RacerMenu_Box(12,163,490,29,&kLeagueTile);
}

static void LeagueMenu_PreviewDraw(const LeagueSeason *s)
{
	const LeaguePreview *field=&s_heat.field;
	const LeaguePreviewDuel *pair=field->duelCount ? &field->duels[s_heat.duel] : NULL;
	const bool title=!field->humans || Season_Finalist(s,field->seats[0].member);
	const char *type=s->info.completed>=SEASON_CUT ? (title?"TITLE":"PLACEMENT") :
	                 Season_RivalRound(s) ? "RIVAL DRAW":"MIXED DRAW";
	char meta[48], hint[96];
	snprintf(meta,sizeof(meta),"R%u/%d   %s",s->info.completed+1,SEASON_ROUNDS,type);
	LeagueMenu_Label(s_heat.title,257,9,126,JUSTIFY_CENTER,kRacerGold,FONT_SMALL);
	LeagueMenu_HeatColumn(0,pair,!s->info.completed);
	LeagueMenu_HeatColumn(1,pair,!s->info.completed);
	RacerMenu_Box(255,30,1,129,&kLeagueRule);
	LeagueMenu_HeatFeature(pair);
	snprintf(hint,sizeof(hint),"AI  %s     %s%s* %s     ^ MAP",LeagueMenu_DifficultyName(),field->duelCount>1?"L1 R1 RIVALRY     ":"",
	         s->lineup.count?"[ LINEUP     ":"",field->humans?"START RACE":"WATCH RACE");
	LeagueMenu_Panel("YOUR HEAT",meta,s_leagueMenu.notice?s_leagueMenu.notice:hint);
}
