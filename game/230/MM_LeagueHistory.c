// Draw the live and background stories from the saved journal. Reading
// this page never advances a round, rolls a result or changes a profile.
enum { LEAGUE_STORIES_PER_PAGE = 4, LEAGUE_COURSES_PER_PAGE = 5 };

static int LeagueMenu_NewsPages(const LeagueState *state)
{
	const int n = state->archive.log.stories;
	return n ? (n+LEAGUE_STORIES_PER_PAGE-1)/LEAGUE_STORIES_PER_PAGE : 1;
}

static void LeagueMenu_Clock(char *out, size_t size, uint32_t units)
{
	const unsigned hundredths = (unsigned)((uint64_t)units * 100 / 960);
	snprintf(out,size,"%u:%02u.%02u",hundredths / 6000,hundredths / 100 % 60,hundredths % 100);
}

static void LeagueMenu_News(const LeagueState *state)
{
	const LeagueJournal *log = &state->archive.log;
	char label[32];
	snprintf(label,sizeof(label),"PAGE %d/%d",s_leagueMenu.page+1,LeagueMenu_NewsPages(state));
	if (!log->stories)
	{
		RacerMenu_Title("NO RESULTS YET",256,84,390,JUSTIFY_CENTER | ORANGE);
		RacerMenu_Text("FINISH A LEAGUE RACE FOR NEWS",256,121,JUSTIFY_CENTER | WHITE);
	}
	for (int i=0; i<LEAGUE_STORIES_PER_PAGE; ++i)
	{
		const unsigned index=s_leagueMenu.page*LEAGUE_STORIES_PER_PAGE+i;
		if (index>=log->stories) { break; }
		const LeagueStory *s=&log->news[index];
		const char *venue=s->course?state->archive.tracks[s->course-1].data.title:"LEAGUE";
		char line[96],detail[128],time[32];
		const int y=32+40*i;
		snprintf(detail,sizeof(detail),"%s",venue);
		switch (s->kind)
		{
		case NEWS_WIN: snprintf(line,sizeof(line),"TAKES FIRST PLACE"); break;
		case NEWS_STREAK: snprintf(line,sizeof(line),"WINS %d IN A ROW",s->value); break;
		case NEWS_UPSET: snprintf(line,sizeof(line),"BEATS");
			snprintf(detail,sizeof(detail),"%d POINT UPSET    %s",s->value,venue); break;
		case NEWS_DUEL: snprintf(line,sizeof(line),"VS");
			snprintf(detail,sizeof(detail),"RIVALRY HEATS UP    %s",venue); break;
		case NEWS_CLIMB: case NEWS_SLUMP:
			snprintf(line,sizeof(line),"%s %d IN FIVE STARTS",s->value>0?"GAINS":"DROPS",abs(s->value)); break;
		case NEWS_RECORD:
			LeagueMenu_Clock(time,sizeof(time),s->value);
			snprintf(line,sizeof(line),"CUTS %s OFF BEST",time); break;
		case NEWS_CHAMPION:
			snprintf(line,sizeof(line),"TAKES THE TITLE");
			snprintf(detail,sizeof(detail),"%s",s->cup); break;
		case NEWS_PHOTO:
			LeagueMenu_Clock(time,sizeof(time),s->value);
			snprintf(line,sizeof(line),"EDGES");
			snprintf(detail,sizeof(detail),"BY %s    %s",time,venue); break;
		default: continue;
		}
		char stamp[24];
		snprintf(stamp,sizeof(stamp),"R%u",s->round);
		LeagueMenu_Label(stamp,50,y+6,66,JUSTIFY_CENTER,kLeagueWhite,FONT_SMALL);
		LeagueMenu_Label(s->simulated?"AI HEAT":s->kind==NEWS_CHAMPION?"CUP":"RACE",50,y+21,66,JUSTIFY_CENTER,kLeagueAccent,FONT_SMALL);
		LeagueMenu_Name(s->member,104,y+6,147,0);
		if (s->other!=LEAGUE_GUEST)
		{
			LeagueMenu_Label(line,285,y+6,58,JUSTIFY_CENTER,kLeagueWhite,FONT_SMALL);
			LeagueMenu_Name(s->other,326,y+6,161,0);
		}
		else { LeagueMenu_Label(line,489,y+6,229,JUSTIFY_RIGHT,kLeagueWhite,FONT_SMALL); }
		LeagueMenu_Label(detail,104,y+21,382,0,kLeagueMuted,FONT_SMALL);
		RacerMenu_Box(12,y,75,36,&kRacerInk);
		RacerMenu_Box(87,y,2,36,&kLeagueRule);
		RacerMenu_Box(89,y,411,36,&kLeagueTile);
	}
	LeagueMenu_Panel("LEAGUE NEWS",label,"LEFT RIGHT PAGE         ^ BACK");
}

static int LeagueMenu_TrackCount(const LeagueState *state, int member)
{
	int count = 0;
	for (unsigned i = 0; i < state->archive.log.courses; ++i)
	{
		if (League_TrackRecord(&state->archive.tracks[i],member)) { count++; }
	}
	return count;
}

static int LeagueMenu_CoursePages(const LeagueState *state, int member)
{
	const int count = LeagueMenu_TrackCount(state,member);
	return count ? (count+LEAGUE_COURSES_PER_PAGE-1)/LEAGUE_COURSES_PER_PAGE : 1;
}

static void LeagueMenu_Tracks(const LeagueState *state, int member)
{
	const LeagueTrack *best = League_BestCourse(state,member);
	char line[128], time[32];
	const int pages = LeagueMenu_CoursePages(state,member);
	int page = s_leagueMenu.page % pages;
	if (best) { snprintf(line,sizeof(line),"BEST   %s   %uL",best->data.title,best->data.laps); }
	else { snprintf(line,sizeof(line),"BEST TRACK AFTER %d STARTS",LEAGUE_TRACK_MIN); }
	RacerMenu_Fit(line,45,68,340,ORANGE);
	snprintf(line,sizeof(line),"%d/%d",page+1,pages);
	RacerMenu_Fit(line,464,68,68,JUSTIFY_RIGHT | WHITE);
	RacerMenu_Text("TRACK",45,86,PERIWINKLE);
	RacerMenu_Text("RUNS",267,86,JUSTIFY_RIGHT | PERIWINKLE);
	RacerMenu_Text("WINS",320,86,JUSTIFY_RIGHT | PERIWINKLE);
	RacerMenu_Text("BEAT",378,86,JUSTIFY_RIGHT | PERIWINKLE);
	RacerMenu_Text("BEST",465,86,JUSTIFY_RIGHT | PERIWINKLE);
	int row = -page * LEAGUE_COURSES_PER_PAGE;
	for (unsigned i = 0; i < state->archive.log.courses && row < LEAGUE_COURSES_PER_PAGE; i++)
	{
		const LeagueTrack *track = &state->archive.tracks[i];
		const LeagueTrackRecord *r = League_TrackRecord(track,member);
		if (!r) { continue; }
		if (row++ < 0) { continue; }
		const int y = 103 + (row-1)*16;
		snprintf(line,sizeof(line),"%uL %s",track->data.laps,track->data.title);
		RacerMenu_Fit(line,45,y,169,track==best ? ORANGE : WHITE);
		snprintf(line,sizeof(line),"%u",r->starts);
		RacerMenu_Fit(line,267,y,45,JUSTIFY_RIGHT | WHITE);
		snprintf(line,sizeof(line),"%u",r->wins);
		RacerMenu_Fit(line,320,y,46,JUSTIFY_RIGHT | WHITE);
		snprintf(line,sizeof(line),"%u%%",(League_FinishScore(r)+50)/100);
		RacerMenu_Fit(line,378,y,49,JUSTIFY_RIGHT | WHITE);
		if (r->bestTime) { LeagueMenu_Clock(time,sizeof(time),r->bestTime); }
		else { snprintf(time,sizeof(time),"-"); }
		RacerMenu_Fit(time,465,y,78,JUSTIFY_RIGHT | WHITE);
		if (track==best || row%2) { RacerMenu_Box(19,y-3,474,15,track==best?&kRacerBlue:&kLeagueTile); }
	}
	if (row>0) { LeagueMenu_Label("BEAT MEANS AVERAGE PERCENT OF RIVALS BEATEN",256,182,440,JUSTIFY_CENTER,kLeagueMuted,FONT_SMALL); }
	if (!row) { RacerMenu_Text("NO COURSE RESULTS YET",256,128,JUSTIFY_CENTER | WHITE); }
}

static void LeagueMenu_Ratings(const LeagueCareer *c)
{
	uint32_t low = c->trend[0].rating, high = low;
	for (unsigned j=1; j<c->samples; ++j)
	{
		const unsigned r = c->trend[j].rating;
		if (r < low) { low = r; }
		if (r > high) { high = r; }
	}
	const unsigned span = high-low < 60 ? 60 : high-low;
	char label[52];
	snprintf(label,sizeof(label),"LAST %u START%s",c->samples,c->samples == 1 ? "" : "S");
	RacerMenu_Text(label,46,70,PERIWINKLE);
	snprintf(label,sizeof(label),"%u TO %u",c->trend[c->samples-1].rating,c->trend[0].rating);
	RacerMenu_Fit(label,465,70,212,JUSTIFY_RIGHT | ORANGE);
	const int pitch = 416 / LEAGUE_TREND;
	const int first = 258 - (int)c->samples * pitch / 2;
	for (unsigned j = 0; j < c->samples; j++)
	{
		const LeaguePoint *p = &c->trend[c->samples-1-j];
		const int height = 5 + 54 * (p->rating-low) / span;
		RacerMenu_Box(first + pitch*j,150-height,pitch-3,height,p->place == 1 ? &kRacerGold : &kRacerTrim);
	}
	RacerMenu_Box(46,151,419,1,&kRacerTrim);
	snprintf(label,sizeof(label),"R%u",c->trend[c->samples-1].round);
	RacerMenu_Fit(label,46,160,116,WHITE);
	RacerMenu_Text("GOLD MARKS WINS",256,160,JUSTIFY_CENTER | ORANGE);
	snprintf(label,sizeof(label),"LOW %u     HIGH %u     CHANGE %+d",low,high,(int)c->trend[0].rating-(int)c->trend[c->samples-1].rating);
	LeagueMenu_Label(label,256,180,461,JUSTIFY_CENTER,kLeagueMuted,FONT_SMALL);
	snprintf(label,sizeof(label),"R%u",c->trend[0].round);
	RacerMenu_Fit(label,465,160,116,JUSTIFY_RIGHT | WHITE);
}

static void LeagueMenu_Career(const LeagueCareer *c)
{
	char line[96];
	snprintf(line,sizeof(line),"%u",c->peak);
	LeagueMenu_Metric("PEAK",line,0);
	snprintf(line,sizeof(line),"%u",c->podiums);
	LeagueMenu_Metric("PODIUMS",line,1);
	snprintf(line,sizeof(line),"%u",c->titles);
	LeagueMenu_Metric("TITLES",line,2);
	LeagueMenu_Label("BEST STREAK",22,98,120,0,kLeagueMuted,FONT_SMALL);
	snprintf(line,sizeof(line),"%u WIN%s",c->bestStreak,c->bestStreak==1?"":"S");
	LeagueMenu_Label(line,489,98,191,JUSTIFY_RIGHT,kLeagueWhite,FONT_SMALL);
	LeagueMenu_Label("LAST TITLE",22,115,120,0,kLeagueMuted,FONT_SMALL);
	RacerMenu_Fit(c->titles?c->lastCup:"NONE YET",489,115,310,JUSTIFY_RIGHT | WHITE);
	LeagueMenu_Label("BIGGEST UPSET",22,132,137,0,kLeagueMuted,FONT_SMALL);
	if (c->upset)
	{
		LeagueMenu_Name(c->upsetAgainst,403,132,221,JUSTIFY_RIGHT);
		snprintf(line,sizeof(line),"+%u",c->upset);
		LeagueMenu_Label(line,489,132,72,JUSTIFY_RIGHT,kLeagueUp,FONT_SMALL);
	}
	else { RacerMenu_Text("NONE YET",489,132,JUSTIFY_RIGHT | WHITE); }
	const LeagueRival *r=&c->rivals[0];
	if (r->heat)
	{
		LeagueMenu_Label("RIVAL",22,156,63,0,kLeagueAccent,FONT_SMALL);
		LeagueMenu_Name(r->member,86,156,187,0);
		snprintf(line,sizeof(line),"%u W   %u L",r->ahead,r->behind);
		LeagueMenu_Label(line,489,156,192,JUSTIFY_RIGHT,kLeagueWhite,FONT_SMALL);
		snprintf(line,sizeof(line),"%u CLOSE FINISHES    %u HITS TRADED",r->close,r->hits);
		LeagueMenu_Label(line,22,174,456,0,kLeagueMuted,FONT_SMALL);
	}
	else { RacerMenu_Text("NO RIVAL YET",256,164,JUSTIFY_CENTER | WHITE); }
	RacerMenu_Box(12,149,488,40,&kLeagueTile);
}

static void LeagueMenu_History(const LeagueState *state, int member)
{
	static const char *const titles[] = {"RACER CARD","CAREER","RATING HISTORY","TRACK RECORDS"};
	const LeagueCareer *c = League_Career(state,member);
	LeagueMenu_Banner(member,c);
	if (!c)
	{
		RacerMenu_Text(member == LEAGUE_GUEST ? "GUEST RESULTS ARE UNSAVED" : "FINISH A LEAGUE RACE",256,112,JUSTIFY_CENTER | WHITE);
	}
	else if (s_leagueMenu.tab == 1) { LeagueMenu_Career(c); }
	else if (s_leagueMenu.tab == 2) { LeagueMenu_Ratings(c); }
	else { LeagueMenu_Tracks(state,member); }
	const int pos=LeagueMenu_ChampRank(member);
	const char *band=pos ? Season_DivisionName(Season_DivisionOfSeed(pos)) : "UNRANKED";
	LeagueMenu_Panel(titles[s_leagueMenu.tab],band,s_leagueMenu.tab == 3 ?
	                "UP DOWN VIEW   L1 R1 PAGE   ^ BACK" : "UP DOWN VIEW   LEFT RIGHT RACER   ^ BACK");
}
