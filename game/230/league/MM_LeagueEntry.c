// League setup uses the regular profile and character pickers once. The
// temporary controller order only lives from race launch to the return to HQ.
static void LeagueMenu_FinishSetup(int humans)
{
	if (!LeagueSession_Capture(&s_proposed,humans))
	{
		s_proposed=(SeasonLineup){0};
		s_selectionFailed=true;
	}
	MM_JumpTo_Title_Returning();
}

static void LeagueMenu_Attendance(const LeagueSeason *s)
{
	s_leagueMenu.attendance=true;
	s_leagueMenu.seat=0;
	s_leagueMenu.mask=(1u<<s->lineup.count)-1;
	s_leagueMenu.notice=NULL;
}

static void LeagueMenu_EnterRace(const LeagueSeason *s, bool confirmed)
{
	const SeasonLineup *locals=&s->lineup;
	if (!locals->locked || s->info.completed>=SEASON_ROUNDS) { return; }
	if (!confirmed) { LeagueMenu_Attendance(s); }
	unsigned mask=s_leagueMenu.mask;
	int humans=0,group=-1;
	for (unsigned i=0;i<locals->count;i++)
	{
		if (!(mask & (1u<<i))) { continue; }
		const int member=locals->seats[i].member;
		if (!confirmed && League_Human(RacerSession_Player(humans))!=member)
		{
			s_leagueMenu.notice="CONFIRM THE PROFILES FOR THIS RACE";
			return;
		}
		const int title=Season_Finalist(s,member);
		if (group>=0 && group!=title)
		{
			s_leagueMenu.notice="SELECT TITLE OR PLACEMENT RACERS TOGETHER";
			return;
		}
		group=title;
		humans++;
	}
	if (humans>1 && !MainFrame_HaveAllPads(humans))
	{
		s_leagueMenu.notice="CONNECT MORE PADS OR SIT A PLAYER OUT";
		return;
	}
	for (unsigned i=0;i<locals->count;i++)
	{
		if ((mask&(1u<<i)) && s_leagueMenu.portraits[i].baseID<0)
		{
			s_leagueMenu.notice="ENABLE MISSING RACERS OR SIT THEM OUT";
			return;
		}
	}
	if (!LeagueMenu_Preview(mask))
	{
		s_leagueMenu.notice="HEAT UNAVAILABLE    CHECK THE ACTIVE ROSTER";
		return;
	}
	s_leagueMenu.attendance=false;
	s_leagueMenu.preview=true;
	s_leagueMenu.notice=NULL;
}

// Bind profiles and resources only after confirmation on the heat screen.
static void LeagueMenu_Launch(const LeagueSeason *s, int humans)
{
	const SeasonLineup *locals=&s->lineup;
	const unsigned mask=s_leagueMenu.mask;
	if (humans>1 && !MainFrame_HaveAllPads(humans))
	{
		s_leagueMenu.notice="CONNECT MORE PADS OR SIT A PLAYER OUT";
		return;
	}
	if (!LeagueSession_SeatDrivers(mask))
	{
		s_leagueMenu.notice="ENABLE MISSING RACERS OR SIT THEM OUT";
		return;
	}
	if (humans)
	{
		for (int i=0;i<SEASON_LOCALS;i++) { s_beforeRace[i]=RacerSession_Player(i); }
		s_restoreProfiles=true;
		int slot=0;
		for (unsigned i=0;i<locals->count;i++)
		{
			if (!(mask & (1u<<i))) { continue; }
			int id=locals->seats[i].member;
			if (!RacerSession_Assign(slot++,id==LEAGUE_GUEST ? RACER_GUEST : -1-id))
			{
				LeagueMenu_RestoreProfiles();
				s_leagueMenu.notice="PROFILE UNAVAILABLE";
				return;
			}
		}
		memset(sdata->selectedEngineClass,0,sizeof(sdata->selectedEngineClass));
		MM_Characters_BackupIDs();
	}
	LeagueMenu_Start(humans);
}

static void LeagueMenu_LineupInput(u32 tapped)
{
	RacerBook *book=RacerSession_LeagueBook();
	const LeagueSeason *s=book->league->season;
	if (FullScreenMenu_Back(tapped))
	{
		s_leagueMenu.attendance=false;
		s_leagueMenu.notice=NULL;
		if (s_proposed.locked)
		{
			s_proposed=(SeasonLineup){0};
			LeagueMenu_Open();
		}
		return;
	}
	if (s_proposed.locked)
	{
		if (tapped & (BTN_LEFT | BTN_RIGHT))
		{
			LeagueMenu_StepDifficulty(tapped);
			return;
		}
		if (!FullScreenMenu_Confirm(tapped)) { return; }
		if (!LeagueMenu_Lock(book,&s_proposed))
		{
			s_leagueMenu.notice="COULD NOT SAVE SEASON    CHECK PROFILE";
			return;
		}
		s_proposed=(SeasonLineup){0};
		s_leagueMenu.fromMap=true;
		LeagueMenu_Open();
		return;
	}
	int count=s->lineup.count;
	if (!count) { return; }
	if (tapped & (BTN_UP|BTN_DOWN))
	{
		s_leagueMenu.seat=(s_leagueMenu.seat+count+(tapped&BTN_UP?-1:1))%count;
		OtherFX_Play(0,1);
	}
	else if (tapped & (BTN_LEFT|BTN_RIGHT|BTN_SQUARE))
	{
		s_leagueMenu.notice=NULL;
		if (tapped&BTN_SQUARE) { s_leagueMenu.mask=s_leagueMenu.mask ? 0 : (1u<<count)-1; }
		else { s_leagueMenu.mask^=1u<<s_leagueMenu.seat; }
		OtherFX_Play(0,1);
	}
	else if (FullScreenMenu_Confirm(tapped)) { LeagueMenu_EnterRace(s,true); }
}

static void LeagueMenu_Portrait(int index, int x, int y, int scale)
{
	struct Icon *icon=LOAD_GetCharacterIcon(s_leagueMenu.portraits[index]);
	Color tint=MM_CHARACTER_SELECT_NEUTRAL_COLOR;
	RECTMENU_DrawPolyGT4(icon,x,y,&GAME_TRACKER->backBuffer->primMem,GAME_TRACKER->backBuffer->otMem.uiOT,
	                     tint,tint,tint,tint,TRANS_50_DECAL,scale);
}

static void LeagueMenu_LineupDraw(const LeagueSeason *s)
{
	const bool setup=s_proposed.locked!=0;
	const SeasonLineup *locals=setup ? &s_proposed : &s->lineup;
	char meta[48];
	if (setup) { snprintf(meta,sizeof(meta),"SEASON %u",s ? s->info.number+(s->info.completed==SEASON_ROUNDS) : 1); }
	else { snprintf(meta,sizeof(meta),"RACE %u/%d",s->info.completed+1,SEASON_ROUNDS); }
	const char *intro=setup ? "LOCK THESE RACERS FOR THE SEASON?" : "WHO IS RACING THIS ROUND?";
	LeagueMenu_Label(locals->count?intro:"WATCH THE WHOLE SEASON?",256,setup?35:40,462,JUSTIFY_CENTER,kRacerGold,FONT_BIG);
	int pad=0;
	for (unsigned i=0;i<locals->count;i++)
	{
		const SeasonSeat *seat=&locals->seats[i];
		const bool active=setup || (s_leagueMenu.mask&(1u<<i));
		const bool solo=locals->count==1;
		const int y=(setup ? 97 : 106)-12*((int)locals->count-1)+24*i;
		char label[28];
		if (!active) { snprintf(label,sizeof(label),"OUT"); }
		else { snprintf(label,sizeof(label),"P%d",++pad); }
		LeagueMenu_Label(label,37,y,33,0,active?kLeagueAccent:kLeagueMuted,FONT_SMALL);
		LeagueMenu_Portrait(i,78,solo?y-17:y-5,solo?FP(1.65):FP(0.72));
		LeagueMenu_Name(seat->member,solo?163:123,solo?y-10:y,103,0);
		LeagueMenu_Label(LeagueSession_Name(seat->family),solo?163:233,solo?y+4:y,solo?204:137,0,
		                 LeagueMenu_Ink(seat->family),solo?FONT_BIG:FONT_SMALL);
		const char *status=setup ? (seat->member==LEAGUE_GUEST?"UNRANKED":"ENTERED") : !active?"SIT OUT":
		    s->info.completed<SEASON_CUT?"RACING":Season_Finalist(s,seat->member)?"TITLE":"PLACEMENT";
		LeagueMenu_Label(status,477,y,95,JUSTIFY_RIGHT,active?kLeagueUp:kLeagueMuted,FONT_SMALL);
		if (solo) { LeagueMenu_Label(LeagueSession_EngineName(seat->family),477,y+14,96,JUSTIFY_RIGHT,kLeagueMuted,FONT_SMALL); }
		const int top=solo?y-23:y-6, height=solo?53:21;
		if (!setup && (int)i==s_leagueMenu.seat) { RacerMenu_Highlight(26,top,460,height); }
		else { RacerMenu_Box(26,top,460,height,&kLeagueTile); }
	}
	if (!locals->count)
	{
		LeagueMenu_Label("NO LOCAL RACERS WILL BE ENTERED",256,92,460,JUSTIFY_CENTER,kLeagueWhite,FONT_SMALL);
		LeagueMenu_Label("YOU CAN JOIN WHEN THE NEXT SEASON STARTS",256,114,460,JUSTIFY_CENTER,kLeagueMuted,FONT_SMALL);
	}
	if (setup)
	{
		LeagueMenu_Label("AI DIFFICULTY",167,154,153,JUSTIFY_CENTER,kLeagueWhite,FONT_SMALL);
		LeagueMenu_Label(s_leagueLevels[s_leagueMenu.difficulty].name,339,154,124,JUSTIFY_CENTER,kRacerGold,FONT_SMALL);
		LeagueMenu_Icon(LEAGUE_ARROW_ICON,264,158,FP(1.1),kRacerGold,kRacerGold,0);
		LeagueMenu_Icon(LEAGUE_ARROW_ICON,414,158,FP(1.1),kRacerGold,kRacerGold,ANG(180));
		RacerMenu_Highlight(26,149,460,18);
	}
	const char *detail=setup ? "YOUR RACERS AND THEIR SKINS ARE RESERVED ALL SEASON" :
	    pad ? "SITTING OUT KEEPS YOUR RATING UNCHANGED" : "WATCH THE RACE    LOCAL RATINGS STAY PUT";
	if (locals->count || s_leagueMenu.notice)
	{
		LeagueMenu_Label(s_leagueMenu.notice?s_leagueMenu.notice:detail,256,173,475,JUSTIFY_CENTER,
		                 s_leagueMenu.notice?kLeagueDown:kLeagueMuted,FONT_SMALL);
	}
	const char *action=setup ? (locals->count?"LEFT RIGHT DIFFICULTY     * LOCK LINEUP     ^ CANCEL":"LEFT RIGHT DIFFICULTY     * SPECTATE     ^ CANCEL") :
	    pad ? "UP DOWN SELECT   LEFT RIGHT IN OUT   [ ALL OUT   * HEAT   ^ MAP" :
	          "UP DOWN SELECT   LEFT RIGHT IN OUT   [ ALL IN   * HEAT   ^ MAP";
	LeagueMenu_Panel(setup?"SEASON LINEUP":"RACE LINEUP",meta,action);
}
