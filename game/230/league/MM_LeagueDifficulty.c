// The stored enum has Normal at zero for save compatibility.
static const struct
{
	enum DifficultyLevel level;
	const char *name, *description;
} s_leagueLevels[] = {
	{DIFFICULTY_EASY,       "EASY",       "NO DRIFTS OR OPTIONAL SHORTCUTS"},
	{DIFFICULTY_NORMAL,     "NORMAL",     "OCCASIONAL DRIFTS AND SHORTCUTS"},
	{DIFFICULTY_HARD,       "HARD",       "MORE BOOSTS AND FASTER COUNTERS"},
	{DIFFICULTY_SUPER_HARD, "SUPER HARD", "MORE TRIPLE BOOSTS AND SHORTCUTS"},
	{DIFFICULTY_ULTRA_HARD, "ULTRA HARD", "EXPERT LINES AND LONG BOOST CHAINS"},
};
CTR_STATIC_ASSERT(len(s_leagueLevels) == DIFFICULTY_COUNT);

static int LeagueMenu_DifficultyIndex(void)
{
	const int current = LeagueSession_Baseline();
	for (int i = 0; i < DIFFICULTY_COUNT; ++i)
	{
		if (s_leagueLevels[i].level == current) { return i; }
	}
	return DIFFICULTY_COUNT - 1;
}

static const char *LeagueMenu_DifficultyName(void)
{
	return s_leagueLevels[LeagueMenu_DifficultyIndex()].name;
}

static void LeagueMenu_StepDifficulty(u32 tapped)
{
	int step = tapped & (BTN_LEFT | BTN_UP) ? -1 : 1;
	s_leagueMenu.difficulty = (s_leagueMenu.difficulty + DIFFICULTY_COUNT + step) % DIFFICULTY_COUNT;
	s_leagueMenu.notice = NULL;
	OtherFX_Play(0, 1);
}

static void LeagueMenu_DifficultyInput(u32 tapped)
{
	if (FullScreenMenu_Back(tapped))
	{
		s_leagueMenu.difficulty = LeagueMenu_DifficultyIndex();
		s_leagueMenu.editDifficulty = false;
		s_leagueMenu.notice = NULL;
	}
	else if (tapped & (BTN_UP | BTN_DOWN | BTN_LEFT | BTN_RIGHT)) { LeagueMenu_StepDifficulty(tapped); }
	else if (FullScreenMenu_Confirm(tapped))
	{
		const int selection = s_leagueMenu.difficulty;
		if (selection != LeagueMenu_DifficultyIndex() && !LeagueSession_SaveBaseline(s_leagueLevels[selection].level))
		{
			s_leagueMenu.notice = "COULD NOT SAVE DIFFICULTY    TRY AGAIN";
			return;
		}
		s_leagueMenu.editDifficulty = false;
		s_leagueMenu.notice = NULL;
	}
}

static void LeagueMenu_DifficultyDraw(void)
{
	const int current = LeagueMenu_DifficultyIndex();
	LeagueMenu_Label("ALL HEATS FROM THE NEXT RACE",256,34,463,JUSTIFY_CENTER,kLeagueAccent,FONT_SMALL);
	for (int i = 0; i < DIFFICULTY_COUNT; ++i)
	{
		const bool selected = i == s_leagueMenu.difficulty;
		const int y = 55 + 24*i;
		LeagueMenu_Label(s_leagueLevels[i].name,26,y,112,0,selected?kRacerGold:kLeagueWhite,FONT_SMALL);
		LeagueMenu_Label(s_leagueLevels[i].description,150,y,265,0,selected?kLeagueWhite:kLeagueMuted,FONT_SMALL);
		if (i == current) { LeagueMenu_Label("CURRENT",486,y,60,JUSTIFY_RIGHT,kLeagueUp,FONT_SMALL); }
		if (selected) { RacerMenu_Highlight(14,y-6,484,21); }
		else { RacerMenu_Box(14,y-6,484,21,&kLeagueTile); }
	}
	LeagueMenu_Label("RACERS KEEP THEIR SKILLS AND CAREER PROGRESS",256,177,466,JUSTIFY_CENTER,kLeagueMuted,FONT_SMALL);
	LeagueMenu_Panel("AI DIFFICULTY","LEAGUE HQ",s_leagueMenu.notice?s_leagueMenu.notice:"UP DOWN SELECT     * SAVE     ^ CANCEL");
}
