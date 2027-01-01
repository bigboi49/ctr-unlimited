#include <shared/ctr_test_scratch.h>
#include <common.h>
#include <character_reference.h>
#include <level_info.h>
#include <platform/custom-tracks/native_track_registry.h>
#include <platform/native_log.h>
#include <platform/native_racer_profiles.h>
#include <game/league/LeagueSession.h>
static bool s_classify;
bool LeagueSession_Finish(struct GameTracker *game)
{
	if (!s_classify || game->leagueRace != LEAGUE_SCHEDULED) { CtrTest_Bail("ordinary results cannot score a league"); }
	s_classify = false;
	return true;
}

#include <game/twin-turbo/TwinTurbo.h>
TwinSession g_twin;
struct sData sdata_static;
struct Data data;
static struct GameTracker s_game;
static struct Driver s_karts[4];
static const struct NativeTrackMetadata s_track = {.identity="wow:nexus", .title="THE NEXUS"};
static const struct NativeCharacterMetadata s_custom = {.identity="wow:murloc", .name="MURLOC"};

void Platform_LogWarn(const char *fmt, ...) { (void)fmt; }
struct LevelInfo LevelInfo_Lookup(int level)
{
	return level >= NATIVE_TRACK_CUSTOM_ID_BASE ? (struct LevelInfo){.kind=LEVEL_INFO_CUSTOM, .custom=&s_track} :
	                                            (struct LevelInfo){.kind=LEVEL_INFO_RETAIL};
}
const char *LevelInfo_Title(const struct LevelInfo *level, char *const *strings)
{
	(void)strings;
	return level->custom ? level->custom->title : "CRASH COVE";
}
struct CharacterReference Character_FromDriver(int seat)
{
	return (struct CharacterReference){.baseID=0, .identity=seat ? NULL : s_custom.identity};
}
const struct NativeCharacterMetadata *NativeCharacterLibrary_Find(const char *id)
{
	return strcmp(id, s_custom.identity) == 0 ? &s_custom : NULL;
}

static void Fixture(void)
{
	static char *names[] = {"CRASH"};
	sdata->lngStrings = names;
	memset(&s_game, 0, sizeof(s_game));
	memset(s_karts, 0, sizeof(s_karts));
	s_game.numPlyrCurrGame = 2;
	s_game.numLaps = 3;
	s_game.levelID = 3;
	s_game.gameMode1 = ARCADE_MODE;
	for (int i = 0; i < 4; i++)
	{
		s_game.drivers[i] = &s_karts[i];
		s_karts[i].driverRank = i;
		s_karts[i].lapIndex = 3;
		s_karts[i].timeElapsedInRace = 96000;
		s_karts[i].timeSpentDrifting = 9600;
		s_karts[i].numTimesHitWeaponBox = 4;
		s_karts[i].numTimesAttacking = 2;
	}
}

static void TestProfiles(const char *path)
{
	CTR_TEST_SECTION("Creating, joining and guest isolation");
	RacerSession_Start(NULL);
	CTR_TEST_CHECK(!RacerSession_Enabled(), "test launches have no active profile");
	RacerSession_End();
	RacerSession_Start(path);
	CTR_TEST_CHECK(!RacerSession_Unavailable() && !RacerSession_Count(), "missing save is fresh");
	RacerSession_Record(&s_game);
	CTR_TEST_CHECK(!SDL_GetPathInfo(path, NULL), "guest-only play writes no file");
	const char *invalid[] = {"", "GUEST", " A", "A ", "DEN@NIS", "ABC\nXYZ", "ABCDEFGHIJKLM"};
	for (int i = 0; i < (int)len(invalid); ++i)
	{
		CTR_TEST_CHECK_EQ(RacerSession_Name(0,invalid[i]), RACER_EDIT_INVALID, "reserved and unsafe names rejected");
	}
	CTR_TEST_CHECK_EQ(RacerSession_Name(0,"VOLT"), RACER_EDIT_OK, "first profile saved");
	CTR_TEST_CHECK_EQ(RacerSession_Name(1,"VOLT"), RACER_EDIT_TAKEN, "duplicate name rejected");
	CTR_TEST_CHECK_EQ(RacerSession_Name(1,"JAMIE"), RACER_EDIT_OK, "second profile saved");
	CTR_TEST_CHECK_EQ(RacerSession_Count(), 2, "two distinct profiles");
	if (RacerSession_Count() != 2) { CtrTest_Bail("scratch profile creation failed"); }
	CTR_TEST_CHECK_EQ(RacerSession_Get(0)->stats.leagueRating, RACER_UNRANKED, "league rating pending");
	CTR_TEST_CHECK(RacerSession_Assign(0,0) && !RacerSession_Assign(1,0), "one saved player cannot take two seats");
	CTR_TEST_CHECK(RacerSession_Assign(1,1) && RacerSession_Assign(2,-1) && RacerSession_Assign(3,-1), "Guests can share a lobby");
	CTR_TEST_CHECK(!RacerSession_Assign(4,0) && !RacerSession_Assign(0,2), "bad seats and indices refused");
	s_game.numPlyrCurrGame = 4;
	RacerSession_Record(&s_game);
	const RacerProfile *p = RacerSession_Get(0);
	const RacerProfile *other = RacerSession_Get(1);
	CTR_TEST_CHECK(p->stats.events == 1 && p->stats.wins == 1 && other->stats.wins == 0 && other->stats.podiums == 1,
	               "split screen credits each local result exactly once");
	CTR_TEST_CHECK(!strcmp(p->characters.rows[0].title,"MURLOC") && !strcmp(other->characters.rows[0].title,"CRASH"),
	               "custom driver is distinct from the same retail base");
	CTR_TEST_CHECK(p->stats.seconds == 100 && p->stats.driftSeconds == 10 && p->stats.laps == 3 &&
	               p->stats.attacks == 2 && p->stats.boxes == 4, "career counters use the race clock");
	CTR_TEST_CHECK(RacerSession_Assign(0,0) && RacerSession_Player(1) == RACER_GUEST, "new selection clears the other seats");
	s_game.numPlyrCurrGame = 1;
	s_game.levelID = NATIVE_TRACK_CUSTOM_ID_BASE;
	RacerSession_Record(&s_game);
	CTR_TEST_CHECK(!strcmp(p->tracks.rows[0].title, "CRASH COVE"), "the original favourite wins a tie");
	s_game.levelID++;
	s_karts[0].driverRank = 3;
	RacerSession_Record(&s_game);
	CTR_TEST_CHECK(p->tracks.count == 2 && !strcmp(p->tracks.rows[0].title, "THE NEXUS") && p->tracks.rows[0].plays == 2,
	               "stable identity survives reassigned custom track IDs");
	CTR_TEST_CHECK(p->stats.currentStreak == 0 && p->stats.bestStreak == 2 && p->stats.podiums == 2, "streak resets after a loss");
	CTR_TEST_CHECK_EQ(other->stats.events, 1, "inactive second player earns no results");

	CTR_TEST_SECTION("Mode eligibility and personal bests");
	s_game.spectatorRace = true;
	RacerSession_Record(&s_game);
	s_game.spectatorRace = false;
	s_game.boolDemoMode = 1;
	RacerSession_Record(&s_game);
	s_game.boolDemoMode = 0;
	s_karts[0].drivingAI.enabled = true;
	RacerSession_Record(&s_game);
	s_karts[0].drivingAI.enabled = false;
	s_karts[0].lapIndex = 1;
	RacerSession_Record(&s_game);
	CTR_TEST_CHECK_EQ(p->stats.events, 3, "no spectators, demos, bots or unfinished races");
	s_game.gameMode1 = TIME_TRIAL;
	s_karts[0].driverRank = 0;
	s_karts[0].lapIndex = 3;
	RacerSession_Record(&s_game);
	s_karts[0].timeElapsedInRace = 95210;
	RacerSession_Record(&s_game);
	s_karts[0].timeElapsedInRace = 96945;
	RacerSession_Record(&s_game);
	s_karts[0].timeElapsedInRace = 35487;
	s_karts[0].lapIndex = s_game.numLaps = 1;
	RacerSession_Record(&s_game);
	CTR_TEST_CHECK(p->stats.trials == 4 && p->tracks.rows[0].bestTrial == 95210, "only faster three-lap trials replace the record");
	s_game.gameMode1 = BATTLE_MODE;
	RacerSession_Record(&s_game);
	CTR_TEST_CHECK(p->stats.battles == 1 && p->stats.races == 3 && p->stats.wins == 2, "battle and solo runs cannot inflate wins");
	CTR_TEST_CHECK_EQ(RacerSession_Name(0,"VOLT-2"), RACER_EDIT_OK, "rename keeps progress");
	RacerSession_End();
	RacerSession_Start(path);
	CTR_TEST_CHECK_EQ(RacerSession_Player(0), RACER_GUEST, "no automatic login after restart");
	p = RacerSession_Get(0);
	CTR_TEST_CHECK(p && !strcmp(p->stats.name,"VOLT-2") && p->stats.events == 8 && p->tracks.rows[0].bestTrial == 95210 &&
	               p->characters.rows[0].plays == 8, "profiles, usage and records survive a restart");
	RacerSession_End();
}

static void TestLeagueClassification(const char *path)
{
	CTR_TEST_SECTION("A classified League result saves without a finish lap");
	Fixture();
	RacerSession_Start(path);
	CTR_TEST_CHECK(RacerSession_Name(0, "RACER") == RACER_EDIT_OK && RacerSession_Assign(0, 0), "enter a local racer");
	s_game.gameMode1 |= END_OF_RACE;
	s_game.numPlyrCurrGame = 1;
	s_game.leagueRace = LEAGUE_SCHEDULED;
	s_karts[0].lapIndex = 2;
	s_karts[0].driverRank = 3;
	s_classify = true;
	RacerSession_Record(&s_game);
	RacerBook saved = {0};
	uint32_t revision = 0;
	CTR_TEST_CHECK(NativeRacers_Load(path, &saved, &revision) && saved.count == 1 && saved.profiles[0].stats.races == 1 &&
	               saved.profiles[0].stats.laps == 2 && !saved.profiles[0].stats.wins && !saved.profiles[0].tracks.rows[0].bestTrial,
	               "the result is on disk before closing with actual laps and no fake best time");
	RacerProfiles_Free(&saved);
	RacerSession_End();
}

static void TestLeagueSave(const char *path)
{
	CTR_TEST_SECTION("League generation, scoring and profile migration");
	RacerBook book = {0};
	uint32_t revision = 0;
	if (!NativeRacers_Load(path,&book,&revision) || book.league) { CtrTest_Bail("missing version 1 history"); }
	LeagueState *league = book.league = calloc(1, sizeof(LeagueState));
	if (!league) { CtrTest_Bail("league allocation"); }
	league->data.seed = 20261218;
	league->data.baseline = DIFFICULTY_ULTRA_HARD;
	int a = League_Register(league, "new-family"), b = League_Register(league, "#4");
	if (a < 0 || b < 0) { CtrTest_Bail("new family"); }
	LeagueState reverse = {.data.seed = league->data.seed};
	League_Register(&reverse, "#4");
	League_Register(&reverse, "new-family");
	CTR_TEST_CHECK(a == League_Register(league, "new-family") && league->data.count == 2 &&
	               !memcmp(&reverse.opponents[1],&league->opponents[a],sizeof(LeagueOpponent)), "stable rolls use identity, independent of install order");
	free(reverse.opponents);
	LeagueOpponent *ai = &league->opponents[a];
	LeagueDrive strong = League_Driver(ai,DIFFICULTY_ULTRA_HARD,123);
	LeagueDrive easy = League_Driver(ai,DIFFICULTY_EASY,123);
	CTR_TEST_CHECK(strong.abilities.turning >= 94 && strong.abilities.shortcuts >= 94 &&
	               !easy.abilities.powerslide && !easy.abilities.shortcuts, "a different baseline reuses the same personality");
	LeagueOpponent trainee = *ai, trained = *ai;
	trainee.talent.powerslide = trainee.talent.boostTiming = trainee.talent.consistency = 25;
	trained.talent.powerslide = trained.talent.boostTiming = trained.talent.consistency = 95;
	const LeagueDrive isolated = League_Driver(&trained,DIFFICULTY_ULTRA_HARD,123);
	const LeagueDrive novice = League_Driver(&trainee,DIFFICULTY_ULTRA_HARD,123);
	CTR_TEST_CHECK(isolated.profile.tripleChance > novice.profile.tripleChance &&
	               isolated.profile.chainRecovery < novice.profile.chainRecovery, "technique alone still improves chain selection");
	// Match the supporting skills in each pair so only the slide and
	// item attributes differ between otherwise expert racers.
	trainee.line = trained.line = trainee.awareness = trained.awareness = 80;
	trainee.recovery = trained.recovery = trainee.composure = trained.composure = 80;
	trainee.talent.traffic = trained.talent.traffic = trainee.talent.turning = trained.talent.turning = 80;
	trainee.talent.items = 25;
	trained.talent.items = 95;
	const LeagueDrive early = League_Driver(&trainee,DIFFICULTY_ULTRA_HARD,123);
	const LeagueDrive late = League_Driver(&trained,DIFFICULTY_ULTRA_HARD,123);
	CTR_TEST_CHECK(early.profile.entryChance < late.profile.entryChance && !easy.profile.entryChance &&
	               early.profile.tripleChance < late.profile.tripleChance && !easy.profile.tripleChance &&
	               early.abilities.turning == late.abilities.turning && early.abilities.shortcuts == late.abilities.shortcuts,
	               "slide technique varies separately from expert route and corner eligibility");
	LeagueOpponent itemNovice = trained;
	itemNovice.talent.items = 25;
	const LeagueDrive itemPractice = League_Driver(&itemNovice,DIFFICULTY_ULTRA_HARD,123);
	CTR_TEST_CHECK(late.abilities.items - itemPractice.abilities.items >= 18 &&
	               late.profile.tripleChance == itemPractice.profile.tripleChance && late.profile.precision == itemPractice.profile.precision,
	               "item training changes judgement independently of steering or slide precision");
	ai->rating = 1900;
	LeagueDrive replay = League_Driver(ai,DIFFICULTY_ULTRA_HARD,123);
	CTR_TEST_CHECK(!memcmp(&strong.abilities,&replay.abilities,sizeof(strong.abilities)) &&
	               !memcmp(&strong.style,&replay.style,sizeof(strong.style)) && !memcmp(&strong.profile, &replay.profile, sizeof(strong.profile)), "rating never grants ability");
	const LeagueFinish duplicate[] = {{.member=a},{.member=a}};
	CTR_TEST_CHECK(!League_Score(&book,duplicate,2,NULL) && !ai->stats.starts, "reject duplicate drivers without partial updates");
	const LeagueFinish solo[] = {{.member=LEAGUE_GUEST},{.member=a}};
	CTR_TEST_CHECK(!League_Score(&book,solo,2,NULL) && !league->data.rounds, "guests do not provide rating points");
	const LeagueFinish human[] = {{.member=League_Human(0)},{.member=LEAGUE_GUEST},{.member=a,.hits=2,.attempts=1}};
	LeagueOpponent before = *ai;
	CTR_TEST_CHECK(League_Score(&book,human,3,NULL), "upset result recorded");
	int points = League_Rating(&book,League_Human(0));
	CTR_TEST_CHECK(points > LEAGUE_INITIAL_RATING + 28 && points + ai->rating == LEAGUE_INITIAL_RATING + 1900 &&
	               league->data.humans[0].wins == 1 && !league->opponents[b].stats.starts, "strong opponent is worth more with symmetric exchanges");
	CTR_TEST_CHECK(memcmp(&before.aggression,&ai->aggression,LEAGUE_TRAIT_COUNT) && ai->rival == League_Human(0),
	               "personality develops, ignoring the guest in the rival draw");
	const LeagueFinish rivals[] = {{.member=a},{.member=b}};
	for (int i=0;i<600;i++)
	{
		if (!League_Score(&book,rivals,2,NULL)) { CtrTest_Bail("repeat scoring"); }
	}
	CTR_TEST_CHECK(League_Valid(&book) && ai->stats.starts == 601 && league->data.humans[0].starts == 1,
	               "long runs stay bounded and absent players do not develop");
	LeagueOpponent saved = *ai;
	CTR_TEST_CHECK(NativeRacers_Save(path,&book,&revision) && NativeRacers_Load(path,&book,&revision) &&
	               book.league && book.league->data.rounds == 601 && !memcmp(&saved,&book.league->opponents[a],sizeof(saved)) &&
	               book.profiles[0].stats.events == 8 && book.profiles[0].stats.leagueRating == points &&
	               book.profiles[0].characters.rows[0].plays == 8, "the journal carries full version one history alongside opponent stats");
	RacerProfiles_Free(&book);
}

static void TestLeagueBaselines(void)
{
	CTR_TEST_SECTION("League skill bands, persistent styles and temporary form");
	const struct { int level, low, high, entryLow, entryHigh, cutLow, cutHigh; } bands[] = {
		{DIFFICULTY_EASY, 1, 20, 0, 0, 0, 0},
		{DIFFICULTY_NORMAL, 21, 40, 10, 25, 5, 20},
		{DIFFICULTY_HARD, 41, 60, 35, 55, 30, 50},
		{DIFFICULTY_SUPER_HARD, 61, 80, 60, 80, 55, 80},
		{DIFFICULTY_ULTRA_HARD, 81, 95, 80, 98, 80, 98},
	};
	LeagueState state = {.data.seed = 44003};
	bool tiers = true, identity = true, expert = true, specialty = false, varies = false;
	for (int i = 0; i < 128; i++)
	{
		char key[32];
		snprintf(key, sizeof(key), "career-%d", i);
		if (League_Register(&state, key) != i) { CtrTest_Bail("career bands"); }
		const LeagueOpponent saved = state.opponents[i];
		const LeagueDrive start = League_Driver(&saved, DIFFICULTY_ULTRA_HARD, 517);
		for (int t = 0; t < (int)len(bands); t++)
		{
			state.data.baseline = bands[t].level;
			const LeagueDrive run = League_RaceDriver(&state, i, 517);
			const VehAIRaceProfile *p = &run.profile;
			const unsigned char *skills = (const unsigned char *)&p->skills;
			for (int n = 0; n < LEAGUE_ATTRIBUTE_COUNT; n++)
			{
				tiers &= skills[n] >= 1 && skills[n] >= bands[t].low - 5 && skills[n] <= bands[t].high + 5;
				specialty |= skills[n] == 100;
			}
			tiers &= p->overall >= bands[t].low && p->overall <= bands[t].high &&
			         p->entryChance >= bands[t].entryLow && p->entryChance <= bands[t].entryHigh &&
			         run.style.shortcutIntent >= bands[t].cutLow && run.style.shortcutIntent <= bands[t].cutHigh;
			identity &= p->seed == saved.seed && p->raceSeed == start.profile.raceSeed &&
			            run.style.aggression == saved.aggression && run.style.risk == saved.risk &&
			            run.style.patience == saved.patience && run.style.adaptability == saved.adaptability &&
			            run.style.revenge == saved.revenge && run.style.flair == saved.flair && run.style.rivalry == saved.rivalry;
			if (bands[t].level == DIFFICULTY_ULTRA_HARD)
			{
				expert &= p->precision >= 94 && run.abilities.turning >= 94 && run.abilities.powerslide >= 94 &&
				          run.abilities.shortcuts >= 94 && p->tripleChance >= 70 && p->tripleChance <= p->doubleChance;
			}
			if (bands[t].level == DIFFICULTY_EASY)
			{
				tiers &= !run.abilities.powerslide && !run.abilities.shortcuts && !p->doubleChance && !p->tripleChance;
			}
		}
		const LeagueDrive again = League_RaceDriver(&state, i, 517), next = League_RaceDriver(&state, i, 518);
		identity &= !memcmp(&saved, &state.opponents[i], sizeof(saved)) &&
		            !memcmp(&start.profile, &again.profile, sizeof(start.profile));
		varies |= !!memcmp(&again.profile.skills, &next.profile.skills, sizeof(next.profile.skills));
	}
	CTR_TEST_CHECK(tiers && expert && specialty, "all five bands use the shared gates and leave room for Ultra specialties");
	CTR_TEST_CHECK(identity && varies, "level changes are reversible and race form varies without rewriting a career");
	free(state.opponents);
}

static void TestOtherRaces(const char *path)
{
	CTR_TEST_SECTION("One League round with live and off-screen fields");
	RacerBook book = {0}, replay = {0};
	uint32_t revision = 0, prior = 0;
	if (!NativeRacers_Load(path, &book, &revision) || !book.league) { CtrTest_Bail("league without heats"); }
	LeagueState *state = book.league;
	CTR_TEST_CHECK(!League_HeatCount(state), "pre-simulation saves do not invent past results");
	enum { ACTIVE = 163, GRID = 16 };
	LeagueEntry entries[ACTIVE];
	LeagueFinish order[GRID] = {{.member=League_Human(0)}};
	// Leave the first two saved drivers inactive. No retroactive catch-up.
	LeagueOpponent disabled = state->opponents[0];
	for (int i=0; i<ACTIVE; ++i)
	{
		char key[32];
		snprintf(key,sizeof(key),"sim-%d",i);
		int id = League_Register(state, key);
		if (id < 0) { CtrTest_Bail("simulation grid allocation"); }
		entries[i] = (LeagueEntry){.id=(uint16_t)id,.turning=i%2==0 ? 2 : -4,.speed=i%2==1 ? 760 : -190,.acceleration=i%2==1 ? -32 : 32};
		if (i < GRID-1) { order[i+1].member = id; }
	}
	if (!NativeRacers_Save(path,&book,&revision) || !NativeRacers_Load(path,&replay,&prior)) { CtrTest_Bail("duplicate scratch league"); }
	LeagueRound round = {.entries=entries,.count=ACTIVE,.raceSeed=8901,.laps=3,.corners=66,.ramps=2,.shortcuts=1,.items=LEAGUE_ALL_ITEMS};
	uint32_t oldRounds = state->data.rounds;
	const int oldAI = entries[ACTIVE-1].id;
	entries[ACTIVE-1].id = entries[0].id;
	CTR_TEST_CHECK(!League_Score(&book,order,GRID,&round) && state->data.rounds == oldRounds &&
	               !state->opponents[entries[0].id].stats.starts, "invalid roster rejects the whole round before scoring");
	entries[ACTIVE-1].id = oldAI;
	CTR_TEST_CHECK(League_Score(&book,order,GRID,&round) && League_Score(&replay,order,GRID,&round), "seeded rounds can be repeated");
	CTR_TEST_CHECK(state->data.rounds == oldRounds+1 && state->data.lastCount == GRID && state->data.lastOrder[0] == League_Human(0) &&
	               state->data.lastOrder[15] == entries[14].id, "background results cannot replace the real grid or advance the calendar twice");
	CTR_TEST_CHECK(state->otherCount == 148 && League_HeatCount(state) == 10 && League_Valid(&book),
	               "148 other drivers fill ten disjoint fields");
	int covered = 0, delta = 0;
	bool balanced = true, winners = true, starts = true;
	for (int i=0; i<League_HeatCount(state); ++i)
	{
		LeagueHeat heat = League_HeatAt(state,i);
		balanced &= heat.start == covered && (heat.count == 14 || heat.count == 15);
		for (int p=0; p<heat.count; ++p)
		{
			const LeagueOpponent *ai = &state->opponents[state->otherOrder[heat.start+p]];
			winners &= ai->stats.wins == (uint32_t)(p == 0);
			delta += ai->stats.change;
		}
		covered += heat.count;
	}
	for (int i=0; i<ACTIVE; ++i) { starts &= state->opponents[entries[i].id].stats.starts == 1; }
	CTR_TEST_CHECK(winners && balanced && covered == 148 && delta == 0, "balanced heats have a single winner and conserve rating");
	CTR_TEST_CHECK(starts && !memcmp(&disabled,&state->opponents[0],sizeof(disabled)) &&
	               !state->data.humans[1].starts, "every active AI races once while inactive AI and absent players sit out");
	CTR_TEST_CHECK(!memcmp(state->otherOrder,replay.league->otherOrder,148*sizeof(uint16_t)) &&
	               !memcmp(state->opponents,replay.league->opponents,state->data.count*sizeof(LeagueOpponent)),
	               "same seed and course recreate every result and change");
	const uint16_t first = state->otherOrder[0];
	state->otherOrder[0] = (uint16_t)order[1].member;
	CTR_TEST_CHECK(!League_Valid(&book) && !NativeRacers_Save(path,&book,&revision), "a live driver duplicated into a heat cannot be saved");
	state->otherOrder[0] = first;
	CTR_TEST_CHECK(NativeRacers_Save(path,&book,&revision) && NativeRacers_Load(path,&book,&revision) &&
	               book.league->otherCount == 148 && book.league->data.rounds == oldRounds+1 &&
	               !memcmp(book.league->otherOrder,replay.league->otherOrder,148*sizeof(uint16_t)) &&
	               book.profiles[0].stats.events == 8, "the new save keeps both classifications and prior career history");
	RacerProfiles_Free(&book);
	RacerProfiles_Free(&replay);
}

// Freeze the same two drivers for every trial. Exchange only their engine
// snapshots, aim or defence. Alternate seats and clear accumulated form
// so the last result of one matchup cannot influence the next.
typedef struct { int wins, hits; } LeagueDuelStats;
static LeagueDuelStats LeagueControlledDuel(RacerBook *book, LeagueEntry left, LeagueEntry right,
                                             int turns, unsigned items, unsigned gateItems, int edge, int guard)
{
	const LeagueFinish live[] = {{.member=0},{.member=1}};
	LeagueEntry grid[2] = {left, right};
	LeagueRound round = {.entries=grid,.count=2,.laps=3,.corners=turns,.items=items,.gateItems=gateItems};
	const LeagueOpponent saved[] = {book->league->opponents[2], book->league->opponents[3]};
	LeagueOpponent base = saved[0];
	if (!LeagueHistory_Prepare(book->league, &round)) { CtrTest_Bail("duel history"); }
	LeagueCareer *pair = &book->league->archive.careers[RACER_MAX_PROFILES + 2];
	memset(&base.talent, 70, sizeof(base.talent));
	base.awareness = base.composure = base.line = base.recovery = base.defence = 70;
	base.rival = LEAGUE_GUEST;
	LeagueDuelStats result = {0};
	for (int k = 0; k < 1200; k++)
	{
		memset(pair, 0, 2 * sizeof(*pair));
		grid[0].id = 2 + (k % 2);
		grid[1].id = 3 - (k % 2);
		book->league->opponents[grid[0].id] = base;
		book->league->opponents[grid[1].id] = base;
		snprintf(book->league->opponents[3].key, sizeof(base.key), "racer-3");
		book->league->opponents[grid[0].id].talent.items += edge;
		book->league->opponents[grid[1].id].talent.items -= edge;
		book->league->opponents[grid[0].id].defence += guard;
		book->league->opponents[grid[1].id].defence -= guard;
		round.raceSeed = (k + 1) * 0x9e3779b9u;
		if (!League_Score(book, live, 2, &round)) { CtrTest_Bail("controlled League duel"); }
		result.wins += book->league->otherOrder[0] == grid[0].id;
		// One rival in a duel. Its history counts contacts in either direction.
		result.hits += pair[0].rivals[0].hits;
	}
	memcpy(&book->league->opponents[2], saved, sizeof(saved));
	return result;
}

static int LeagueDuel(RacerBook *book, LeagueEntry left, LeagueEntry right, int turns, unsigned items, int edge, int guard)
{
	return LeagueControlledDuel(book,left,right,turns,items,0,edge,guard).wins;
}

static void TestHeatPace(void)
{
	CTR_TEST_SECTION("Simulated race decisions");
	RacerBook book = {0};
	book.league = calloc(1,sizeof(LeagueState));
	if (!book.league) { CtrTest_Bail("test league"); }
	LeagueState *state = book.league;
	state->data.seed = 317;
	state->data.baseline = DIFFICULTY_ULTRA_HARD;
	const LeagueFinish live[] = {{.member=0},{.member=1}};
	LeagueEntry field[5] = {0};
	for (int i=0; i<5; ++i)
	{
		char key[16];
		snprintf(key,sizeof(key),"racer-%d",i);
		if (League_Register(state,key) != i) { CtrTest_Bail("test racer"); }
		field[i].id = i;
	}
	LeagueRound round = {.entries=field,.count=3,.laps=3,.corners=45};
	CTR_TEST_CHECK(League_Score(&book,live,2,&round) && !League_HeatCount(state) && !state->opponents[2].stats.starts,
	               "no free solo wins for a leftover entrant");
	round.count = 5;
	CTR_TEST_CHECK(League_Score(&book,live,2,&round) && League_HeatAt(state,0).count == 3 && !League_HeatAt(state,1).count,
	               "odd head-to-head fields absorb the extra driver");
	round.count = 4;
	round.shortcuts = 1;
	round.ramps = 3;
	LeagueOpponent strong = state->opponents[2], weak = state->opponents[3];
	memset(&strong.talent, 92, sizeof(strong.talent));
	memset(&weak.talent, 32, sizeof(weak.talent));
	strong.rating = 900;
	weak.rating = 1950;
	int upsets = 0, changes = 0;
	for (int i=0; i<400; ++i)
	{
		state->opponents[2] = strong;
		state->opponents[3] = weak;
		round.raceSeed = 0x9e3779b9u * (i+1);
		if (!League_Score(&book,live,2,&round)) { CtrTest_Bail("simulated round"); }
		upsets += state->otherOrder[0] == 3;
		changes += memcmp(&strong.aggression,&state->opponents[2].aggression,LEAGUE_TRAIT_COUNT) != 0;
	}
	printf("Off-screen head-to-head: %d upsets in 400 races\n",upsets);
	CTR_TEST_CHECK(upsets > 0 && upsets < 130, "skill beats a much higher rating over time while leaving room for upsets");
	CTR_TEST_CHECK(changes == 400 && state->opponents[2].rival != LEAGUE_GUEST,
	               "background competitors develop preferences and remember rivals");
	CTR_TEST_SECTION("Same-skill engine and item controls");
	const LeagueEntry speed = {.speed=760,.turning=-4,.acceleration=-32,.turnLoss=1586};
	const LeagueEntry turn = {.speed=-190,.turning=2,.acceleration=32,.turnLoss=3172};
	const LeagueEntry accel = {.speed=380,.turning=-2,.acceleration=64,.turnLoss=5000};
	const LeagueEntry balanced = {0};
	LeagueEntry control = accel;
	control.turnLoss = 0;
	CTR_TEST_CHECK(League_EnginePace(&accel, 32, 0) < League_EnginePace(&accel, 32, 50) &&
	               League_EnginePace(&accel, 32, 50) < League_EnginePace(&control, 32, 50) &&
	               League_EnginePace(&accel, 32, 100) == League_EnginePace(&control, 32, 100) &&
	               League_EnginePace(&accel, 0, 0) == League_EnginePace(&control, 0, 0),
	               "only unprotected turns incur the engine's steering speed loss");
	CTR_TEST_CHECK(League_EnginePace(&speed, 0, 0) > League_EnginePace(&speed, 0, 65) &&
	               League_EnginePace(&speed, 0, 65) > League_EnginePace(&balanced, 0, 65) &&
	               League_EnginePace(&speed, 0, 100) == League_EnginePace(&speed, 0, 120),
	               "sustained fire reduces the relative cruise advantage while retaining the engine difference");
	const int fast = LeagueDuel(&book, speed, turn, 20, 0, 0, 0);
	const int bends = LeagueDuel(&book, speed, turn, 40, 0, 0, 0);
	const int start = LeagueDuel(&book, accel, balanced, 32, 0, 0, 0);
	const int off = LeagueDuel(&book, balanced, balanced, 32, 0, 30, 0);
	const int neutral = LeagueDuel(&book, balanced, balanced, 32, 0, 0, 0);
	const int armed = LeagueDuel(&book, balanced, balanced, 32, LEAGUE_ALL_ITEMS, 30, 0);
	const int shots = LeagueDuel(&book, balanced, balanced, 32, LEAGUE_SHOT, 30, 0);
	printf("1200 duels per condition. Speed vs Turn fast %d, tight %d. Accel vs Balanced %d. Item 100 vs 40 disabled %d, mixed %d, shots %d. Equal %d\n",
	       fast,bends,start,off,armed,shots,neutral);
	CTR_TEST_CHECK(fast > 700 && bends < 600 && start > 600, "course and engine change the predicted advantage");
	CTR_TEST_CHECK(off == neutral && shots > neutral && armed > neutral, "item ability matters only when items are in play");
	const int defOff = LeagueDuel(&book, balanced, balanced, 32, 0, 0, 30);
	const int defOn = LeagueDuel(&book, balanced, balanced, 32, LEAGUE_SHOT | LEAGUE_COVER, 0, 30);
	const int defEven = LeagueDuel(&book, balanced, balanced, 32, LEAGUE_SHOT | LEAGUE_COVER, 0, 0);
	printf("Defence 100 vs 40 disabled %d, shots and cover %d, equal %d\n", defOff, defOn, defEven);
	CTR_TEST_CHECK(defOff == neutral && defOn > defEven, "defensive judgement works independently of aim with weapons enabled");
	const LeagueDuelStats road = LeagueControlledDuel(&book,balanced,balanced,32,LEAGUE_SHOT,0,0,0);
	const LeagueDuelStats locked = LeagueControlledDuel(&book,balanced,balanced,32,LEAGUE_SHOT,LEAGUE_COVER,0,0);
	const LeagueDuelStats gate = LeagueControlledDuel(&book,balanced,balanced,32,LEAGUE_SHOT,LEAGUE_SHOT,0,0);
	CTR_TEST_CHECK(locked.wins == road.wins && locked.hits == road.hits && gate.hits > 0 && gate.hits < road.hits,
	               "only a compatible pickup can be spent opening a gate instead of hitting a rival");
	RacerProfiles_Free(&book);
}

static void TestCareer(void)
{
	CTR_TEST_SECTION("League careers preserve identity while developing individual strengths");
	RacerBook book = {0};
	book.league = calloc(1, sizeof(LeagueState));
	if (!book.league) { CtrTest_Bail("career test league"); }
	LeagueState *s = book.league;
	s->data.seed = 20261218;
	s->data.baseline = DIFFICULTY_ULTRA_HARD;
	if (League_Register(s, "racer-a") != 0 || League_Register(s, "racer-b") != 1) { CtrTest_Bail("career test opponents"); }
	const LeagueOpponent initial = s->opponents[0];
	LeagueOpponent specialist = initial;
	memset(&specialist.talent, 65, sizeof(specialist.talent));
	specialist.line = specialist.awareness = specialist.defence = specialist.recovery = specialist.composure = 65;
	CTR_TEST_CHECK(League_Scout(&specialist).rounded, "a balanced skill set does not invent a weakness");
	specialist.talent.shortcuts = 100;
	specialist.talent.items = 15;
	const LeagueSpecialties card = League_Scout(&specialist);
	CTR_TEST_CHECK(!card.rounded && card.best == 3 && card.weakest == 6, "card displays the two real relative outliers");
	LeagueOpponent careful = specialist;
	careful.talent.shortcuts = 15;
	careful.risk = 12;
	specialist.risk = 90;
	const LeagueDrive safe = League_Driver(&careful, DIFFICULTY_ULTRA_HARD, 135);
	const LeagueDrive keen = League_Driver(&specialist, DIFFICULTY_ULTRA_HARD, 135);
	CTR_TEST_CHECK(keen.style.shortcutIntent >= safe.style.shortcutIntent + 10 && safe.style.shortcutIntent >= 80 &&
	               safe.abilities.shortcuts >= 94 && keen.abilities.shortcuts >= 94 &&
	               !League_Driver(&specialist, DIFFICULTY_EASY, 135).style.shortcutIntent,
	               "route preference varies separately from clearance or difficulty eligibility");
	const unsigned char *origin = (const unsigned char *)&initial + offsetof(LeagueOpponent, talent);
	bool limits = true, cadence = true, coherent = true, improved = false, declined = false;
	int focus = -1;
	for (int race = 1; race <= 1000; ++race)
	{
		const LeagueOpponent prev = s->opponents[0];
		const LeagueFinish field[2] = {{.member=race%2},{.member=1-race%2}};
		if (!League_Score(&book, field, 2, NULL)) { CtrTest_Bail("career round"); }
		const unsigned char *now = (const unsigned char *)&s->opponents[0] + offsetof(LeagueOpponent, talent);
		const unsigned char *before = (const unsigned char *)&prev + offsetof(LeagueOpponent, talent);
		if (race % 8 == 1) { focus = -1; }
		int changes = 0;
		for (int j = 0; j < LEAGUE_ATTRIBUTE_COUNT; j++)
		{
			limits &= abs(now[j] - origin[j]) <= 12 && now[j] >= 10 && now[j] <= 100;
			if (now[j] == before[j]) { continue; }
			coherent &= focus < 0 || focus == j;
			focus = j;
			improved |= now[j] > origin[j];
			declined |= now[j] < origin[j];
			changes += abs(now[j] - before[j]);
		}
		cadence &= changes <= 1 && (!(race % 2) || !changes);
	}
	CTR_TEST_CHECK(limits && improved && declined, "long careers have bounded gains and losses");
	CTR_TEST_CHECK(cadence && coherent && League_Valid(&book), "one discipline per eight starts and one point at a time");
	RacerProfiles_Free(&book);
}

static void TestHistory(void)
{
	CTR_TEST_SECTION("Career journal, confidence and course independence");
	char dir[768], path[1024];
	const char *suite = "test-league-history", *file = "journal.dat";
	CtrTestScratch_Open(dir,sizeof(dir),suite,file);
	snprintf(path,sizeof(path),"%s%s",dir,file);
	RacerBook b = {0}, copy = {0};
	uint32_t revision = 0;
	LeagueState *s = b.league = calloc(1,sizeof(LeagueState));
	if (!s || RacerProfiles_Name(&b,0,"LEX") != RACER_EDIT_OK) { CtrTest_Bail("history setup"); }
	s->data.seed = 32;
	s->data.baseline = DIFFICULTY_ULTRA_HARD;
	LeagueEntry entrants[16] = {0};
	for (int i=0; i<16; ++i)
	{
		char name[20];
		snprintf(name,sizeof(name),"bot-%d",i);
		if (League_Register(s,name) != i) { CtrTest_Bail("history roster"); }
		entrants[i].id = i;
	}
	s->opponents[0].rating = 2000;
	s->opponents[1].rating = 1200;
	s->opponents[1].talent.items = 55;
	// Before any results, a League still writes the original v2 roster.
	CTR_TEST_CHECK(NativeRacers_Save(path,&b,&revision) && NativeRacers_Load(path,&copy,&revision) &&
	               !copy.league->archive.log.racers && !copy.league->otherCount &&
	               copy.league->opponents[0].rating == 2000, "version two roster loads before the first race");
	const int me = League_Human(0);
	LeagueFinish field[] = {{.member=me,.slot=2,.clock=120000}, {.member=0,.slot=0,.clock=120384}, {.member=1,.slot=1}};
	LeagueRound race = {.entries=entrants,.count=16,.laps=3,.corners=36,.ramps=2,.shortcuts=1,
	                    .items=LEAGUE_ALL_ITEMS,.trackKey="park",.trackTitle="PARK"};
	for (int i=0; i<3; ++i)
	{
		field[0].clock -= 100;
		field[1].clock -= 100;
		if (!League_Score(&b,field,3,&race)) { CtrTest_Bail("history classification"); }
		if (i < 2) { CTR_TEST_CHECK(!League_BestCourse(s,me), "a couple of good rounds do not establish a best track"); }
	}
	const LeagueCareer *player = League_Career(s,me);
	const LeagueTrack *track = League_BestCourse(s,0);
	if (!player || !track || !League_TrackRecord(track,2)) { CtrTest_Bail("missing course history"); }
	CTR_TEST_CHECK(player->upset == 650 && player->upsetAgainst == 0 && player->bestStreak == 3 &&
	               player->podiums == 3 && player->peak == (unsigned)League_Rating(&b,me) && !player->morale,
	               "upset uses pre-race ratings and human results never modify controls");
	CTR_TEST_CHECK(player->rivals[0].member == 0 && player->rivals[0].close == 3 && player->rivals[0].ahead == 3 &&
	               s->opponents[0].rival == me, "close finishes build a lasting rivalry");
	CTR_TEST_CHECK(League_TrackRecord(track,me)->bestTime == 119700 && League_FinishScore(League_TrackRecord(track,0)) == 5000 &&
	               !League_TrackRecord(track,1)->bestTime && !League_TrackRecord(track,2)->bestTime,
	               "only real finishes improve times, every classification counts toward relative placing");
	CTR_TEST_CHECK(!League_Champion(&b,2,"CUP") && League_Champion(&b,0,"TEST CUP") && !League_Champion(&b,me,"CUP") &&
	               s->archive.log.news[0].kind == NEWS_CHAMPION && League_Career(s,0)->titles == 1,
	               "one title goes to the live Cup winner even when they lost the last race");
	// Recreate the v3 prefix, with a heat but no career journal.
	const LeagueArchive archive = s->archive;
	s->archive = (LeagueArchive){0};
	CTR_TEST_CHECK(NativeRacers_Save(path,&b,&revision) && NativeRacers_Load(path,&copy,&revision) &&
	               copy.league->otherCount == 14 && !copy.league->archive.log.racers, "version three keeps heat order without inventing history");
	s->archive = archive;
	CTR_TEST_CHECK(League_Score(&copy,field,3,&race) && League_Valid(&copy) && copy.league->data.rounds == 4 &&
	               copy.league->data.humans[0].wins == 4 && !League_Career(copy.league,0)->titles &&
	               League_Career(copy.league,0)->samples == 1 && League_Career(copy.league,0)->rivals[0].close == 1,
	               "an old league keeps ratings and wins while starting its detailed journal at the next result");
	const LeagueDrive low = League_RaceDriver(s,1,314);
	const LeagueDrive neutral = League_Driver(&s->opponents[1],s->data.baseline,314);
	CTR_TEST_CHECK(League_Career(s,1)->morale == -3 && low.abilities.items + 1 == neutral.abilities.items,
	               "temporary confidence is bounded and applied once to race form");
	LeagueFinish next[] = {{.member=0,.slot=0}, {.member=1,.slot=1}, {.member=me,.slot=2}};
	race.laps = 1;
	if (!League_Score(&b,next,3,&race)) { CtrTest_Bail("one lap"); }
	CTR_TEST_CHECK(s->archive.log.courses == 2 && League_Career(s,1)->morale == -2 && League_Career(s,0)->morale == 2 &&
	               League_BestCourse(s,me)->data.laps == 3, "a midfield result cools form and alternate lap counts stay separate");
	if (!NativeRacers_Save(path,&b,&revision) || !NativeRacers_Load(path,&copy,&revision)) { CtrTest_Bail("career save"); }
	LeagueState *t = copy.league;
	CTR_TEST_CHECK(!memcmp(&s->archive.log,&t->archive.log,sizeof(LeagueJournal)) &&
	               !memcmp(League_Career(t,0),League_Career(s,0),sizeof(LeagueCareer)) &&
	               League_TrackRecord(League_BestCourse(t,me),me)->bestTime == 119700, "journal, trophies, form and records load intact");
	// Same inputs and course demands but different names, identities and histories.
	// Every AI gets the same finish and exact same skill development in both worlds.
	bool same = true;
	for (int j=0; j<32; ++j)
	{
		race.raceSeed = j+200;
		race.laps = 3;
		LeagueRound other = race;
		other.trackKey = "elsewhere";
		other.trackTitle = "ELSEWHERE";
		if (!League_Score(&b,next,3,&race) || !League_Score(&copy,next,3,&other)) { CtrTest_Bail("parallel rounds"); }
		same &= !memcmp(&s->data,&t->data,sizeof(LeagueHeader)) && !memcmp(s->opponents,t->opponents,16*sizeof(LeagueOpponent)) &&
		        !memcmp(s->otherOrder,t->otherOrder,sizeof(s->otherOrder));
	}
	CTR_TEST_CHECK(same && t->archive.log.courses == 3 && s->archive.log.courses == 2,
	               "track identity and history leave results and development unchanged");
	CTR_TEST_CHECK(League_Career(s,0)->samples == LEAGUE_TREND && s->archive.log.stories == LEAGUE_NEWS &&
	               League_Career(s,0)->trend[LEAGUE_TREND-1].round == 13 && League_Valid(&b), "bounded windows retain the newest rounds");
	t->archive.log.news[0].course = 99;
	CTR_TEST_CHECK(!League_Valid(&copy) && !NativeRacers_Save(path,&copy,&revision), "bad archive references cannot replace a good save");
	CTR_TEST_CHECK(League_Register(s,"late-entry") == 16 && !League_Career(s,16) && League_Valid(&b) &&
	               League_Score(&b,next,3,NULL) && League_Career(s,0)->titles == 1 &&
	               NativeRacers_Save(path,&b,&revision) && NativeRacers_Load(path,&copy,&revision) &&
	               !copy.league->otherCount && League_Career(copy.league,0)->titles == 1,
	               "an expanded roster and an empty off-screen field preserve careers");
	RacerProfiles_Free(&b);
	RacerProfiles_Free(&copy);
	CtrTestScratch_Remove(suite,file);
}

static void TestQualifyingDraw(LeagueState *state, int me)
{
	enum { ENTRIES=160, SEATS=16 };
	LeagueEntry sorted[ENTRIES], shuffled[ENTRIES];
	for (int i=0;i<ENTRIES;i++)
	{
		sorted[i]=(LeagueEntry){.id=i,.speed=i+20};
		shuffled[ENTRIES-1-i]=sorted[i];
	}
	League_QualifyingGrid(state,sorted,ENTRIES,NULL,0,SEATS);
	League_QualifyingGrid(state,shuffled,ENTRIES,NULL,0,SEATS);
	bool fair=true;
	for (int i=0;i<SEATS;i++) { fair &= sorted[i].id/10==i && sorted[i].speed==sorted[i].id+20; }
	CTR_TEST_CHECK(fair && !memcmp(sorted,shuffled,sizeof(sorted)),
	               "one driver per seed band, independent of loading order, with original engine values");
	LeagueSeason *s=state->season;
	const uint32_t completed=s->info.completed;
	const int locals[]={me,LEAGUE_GUEST,LEAGUE_GUEST,LEAGUE_GUEST};
	bool ok=true;
	for (int n=13;n<ENTRIES;n++)
	{
		s->info.completed=n%SEASON_CUT;
		for (int i=0;i<n;i++) { shuffled[i].id=i; }
		League_QualifyingGrid(state,shuffled,n,locals,4,12);
		bool used[ENTRIES]={false};
		for (int i=0;i<n;i++)
		{
			unsigned id=shuffled[i].id;
			if (id>=(unsigned)n || used[id]) { ok=false; break; }
			used[id]=true;
		}
	}
	s->info.completed=completed;
	CTR_TEST_CHECK(ok,"split-screen and short pools keep the whole field exactly once");
}

static void TestSeason(bool driveFinal)
{
	CTR_TEST_SECTION("Global season, qualifying and placement races");
	char dir[768], path[1024];
	const char *suite="test-league-season", *file="calendar.dat";
	CtrTestScratch_Open(dir,sizeof(dir),suite,file);
	snprintf(path,sizeof(path),"%s%s",dir,file);
	RacerBook book={0};
	uint32_t revision=0;
	LeagueState *state=book.league=calloc(1,sizeof(*state));
	if (!state || RacerProfiles_Name(&book,0,"JAY")!=RACER_EDIT_OK) { CtrTest_Bail("season setup"); }
	state->data.seed=20261218;
	state->data.baseline=DIFFICULTY_ULTRA_HARD;
	enum { BOTS=163, LIVE=16 };
	LeagueEntry grid[BOTS+1]={0};
	int roster[BOTS+2];
	const int me=League_Human(0);
	roster[0]=me;
	for (int id=0;id<BOTS;id++)
	{
		char name[32];
		snprintf(name,sizeof(name),"driver-%d",id);
		if (League_Register(state,name)!=id) { CtrTest_Bail("season roster"); }
		grid[id].id=id;
		roster[id+1]=id;
	}
	LeagueCircuit pool[26]={0};
	for (int i=0;i<26;i++)
	{
		snprintf(pool[i].key,sizeof(pool[i].key),"custom-%d",i);
		snprintf(pool[i].title,sizeof(pool[i].title),"TRACK %d",i);
	}
	LeagueSeason *s=state->season=Season_Create(&book,pool,26,roster,BOTS+1);
	if (!s) { CtrTest_Bail("season allocation"); }
	CTR_TEST_CHECK(League_Rating(&book,me)==1500 && League_Rating(&book,0)==1500 &&
	               League_CareerRating(&book,me)==RACER_UNRANKED,
	               "human and AI entrants start level without rewriting career ratings");
	bool unique=true;
	for (int i=0;i<20;i++)
	{
		for (int j=0;j<i;j++) { unique &= strcmp(s->info.schedule[i].key,s->info.schedule[j].key)!=0; }
	}
	CTR_TEST_CHECK(unique && !Season_Create(&book,pool,26,roster,BOTS+1), "twenty distinct events and no mid-season reset");
	CTR_TEST_CHECK(Season_Points(1)==25 && Season_Points(2)==20 && Season_Points(8)==8 &&
	               Season_Points(15)==1 && !Season_Points(16) && !Season_Points(0), "points schedule includes zero for last and absent");
	LeagueCircuit saved[SEASON_ROUNDS];
	memcpy(saved,s->info.schedule,sizeof(saved));
	if (!NativeRacers_Save(path,&book,&revision) || !NativeRacers_Load(path,&book,&revision)) { CtrTest_Bail("empty season round trip"); }
	state=book.league;
	s=state->season;
	CTR_TEST_CHECK(s && !s->info.completed && !memcmp(saved,s->info.schedule,sizeof(saved)) && !state->archive.log.racers,
	               "calendar survives a restart before the first scored event");
	TestQualifyingDraw(state,me);
	LeagueFinish live[LIVE]={0};
	LeagueRound round={.entries=grid,.count=BOTS,.laps=3,.corners=33,.shortcuts=1,.items=LEAGUE_ALL_ITEMS,.scheduled=true};
	for (int i=0;i<LIVE;i++) { live[i].slot=i; live[i].member=i?i-1:me; }
	round.trackKey="wrong-track";
	CTR_TEST_CHECK(!League_Score(&book,live,LIVE,&round) && !state->data.rounds && !s->info.completed,
	               "a different event cannot consume a scheduled round");
	SeasonStanding board[BOTS+2];
	int cupSeeds[BOTS+2]={0};
	bool all=true, movement=true;
	for (int race=0;race<20;race++)
	{
		// Keep a fixed-Ultra season as a control. Change the other between
		// stages and carry its baseline through each profile reload.
		const int rotation[] = {DIFFICULTY_NORMAL, DIFFICULTY_EASY, DIFFICULTY_SUPER_HARD, DIFFICULTY_ULTRA_HARD, DIFFICULTY_HARD};
		const int baseline = driveFinal ? DIFFICULTY_ULTRA_HARD : rotation[race / SEASON_LEGS];
		state->data.baseline = baseline;
		round.raceSeed=race+123;
		if (race==8)
		{
			grid[BOTS].id=League_Register(state,"newcomer");
			roster[BOTS+1]=BOTS;
			round.count=BOTS+1;
		}
		if (race<16)
		{
			for (int i=0;i<LIVE;i++) { live[i].member=driveFinal ? (i?i-1:me) : (i==15?me:i); }
		}
		else
		{
			int n=Season_Standings(s,-1,-1,board);
			if (race==16)
			{
				CTR_TEST_CHECK(n==BOTS+2 && Season_Finalist(s,me)==driveFinal && Season_Finalist(s,board[15].id) &&
				               !Season_Finalist(s,board[16].id), "a single global cut locks the top sixteen");
				for (int i=0;i<n;i++)
				{
					all &= !Season_Row(s,board[i].id)->points && board[i].score==League_Rating(&book,board[i].id) &&
					       (i==0 || board[i-1].score>=board[i].score);
				}
				live[0].member=board[0].id;
				live[1].member=board[16].id;
				for (int i=2;i<LIVE;i++) { live[i].member=board[i].id; }
				round.trackKey=saved[race].key;
				CTR_TEST_CHECK(!League_Score(&book,live,LIVE,&round) && s->info.completed==16,
				               "mixing title and placement racers is rejected before scoring");
			}
			int slots=1;
			live[0].member=me;
			for (int i=0;i<n && slots<LIVE;i++)
			{
				int id=board[i].id;
				if (id!=me && Season_Finalist(s,id)==driveFinal) { live[slots++].member=id; }
			}
		}
		round.trackKey=saved[race].key;
		round.trackTitle=saved[race].title;
		if (race%SEASON_LEGS==0)
		{
			for (int i=0;i<(int)round.count+1;i++)
			{
				const SeasonRow *row=Season_Row(s,roster[i]);
				cupSeeds[i]=row ? row->seed : 0;
			}
		}
		if (!League_Score(&book,live,LIVE,&round)) { CtrTest_Bail("season round"); }
		movement &= Season_AtAwards(s)==((race+1)%SEASON_LEGS==0);
		if (Season_AtAwards(s))
		{
			for (int i=0;i<(int)round.count+1;i++)
			{
				if (cupSeeds[i]) { movement &= Season_CupSeed(s,roster[i])==cupSeeds[i]; }
			}
			movement &= !Season_CupSeed(s,LEAGUE_GUEST);
		}
		else { movement &= !Season_CupSeed(s,me); }
		all &= League_Valid(&book) && s->info.completed==race+1 && state->data.rounds==race+1;
		if (race==0)
		{
			bool balanced=true;
			for (int j=0;j<League_HeatCount(state);j++)
			{
				const LeagueHeat heat=League_HeatAt(state,j);
				int low=BOTS,high=0;
				for (int k=0;k<heat.count;k++)
				{
					int id=state->otherOrder[heat.start+k];
					if (id<low) { low=id; }
					if (id>high) { high=id; }
				}
				balanced &= low<42 && high>=121;
			}
			CTR_TEST_CHECK(balanced,"every background opening heat includes high and low seeds");
			const LeagueCareer *career=League_Career(state,me);
			if (!career || !career->rivals[0].heat) { CtrTest_Bail("first qualifying rival"); }
			int rival=career->rivals[0].member;
			LeagueEntry replay[BOTS];
			memcpy(replay,grid,sizeof(replay));
			League_QualifyingGrid(state,replay,BOTS,&me,1,LIVE-1);
			bool paired=false;
			for (int i=0;i<LIVE-1;i++) { paired |= replay[i].id==rival; }
			CTR_TEST_CHECK(Season_RivalRound(s) && paired,"the next rival draw includes the player's strongest available opponent");
		}
		for (int id=0;id<round.count;id++)
		{
			all &= state->opponents[id].stats.starts==race+1-(id==BOTS?8:0);
		}
		if (race>=16 && !driveFinal)
		{
			LeagueHeat title=League_HeatAt(state,0);
			all &= title.count==16 && s->info.otherFinal==16;
			for (int i=0;i<title.count;i++) { all &= Season_Finalist(s,state->otherOrder[i]); }
		}
		if (Season_AtAwards(s) || race==10 || race==17)
		{
			if (!NativeRacers_Save(path,&book,&revision) || !NativeRacers_Load(path,&book,&revision)) { CtrTest_Bail("ongoing season save"); }
			state=book.league;
			s=state->season;
			all &= state->data.baseline == baseline && !memcmp(saved,s->info.schedule,sizeof(saved));
			for (int i=0;i<(int)round.count+1;i++)
			{
				int id=roster[i], expected=SEASON_BASE;
				const SeasonRating *entry=&s->ladder[RACER_MAX_PROFILES+id];
				for (int n=0;n<=race;n++) { expected+=entry->changes[n]; }
				all &= entry->rating==expected && entry->rating==League_Rating(&book,id);
				if (race<SEASON_CUT || !Season_Finalist(s,id)) { all &= !Season_Row(s,id)->points; }
			}
			if (Season_AtAwards(s) && race<SEASON_CUT)
			{
				bool restored=s->awardRound==race+1;
				for (int i=0;i<(int)round.count+1;i++)
				{
					if (cupSeeds[i]) { restored &= Season_CupSeed(s,roster[i])==cupSeeds[i]; }
				}
				CTR_TEST_CHECK(restored,"every qualifying stage restores the old rank for all active heats");
				uint16_t prior=s->openingSeed[RACER_MAX_PROFILES+1];
				s->openingSeed[RACER_MAX_PROFILES+1]=s->openingSeed[RACER_MAX_PROFILES];
				CTR_TEST_CHECK(!League_Valid(&book),"duplicate previous seeds fail validation");
				s->openingSeed[RACER_MAX_PROFILES+1]=prior;
			}
		}
	}
	CTR_TEST_CHECK(movement && Season_AtAwards(s) && Season_CupSeed(s,me)==Season_Row(s,me)->seed,
	               "all five ceremonies use each stage's entry seeds including reloads and a simulated title");
	CTR_TEST_CHECK(Season_DivisionOfSeed(0)==-1 && Season_DivisionOfSeed(16)==0 && Season_DivisionOfSeed(17)==1 &&
	               Season_DivisionOfSeed(128)==4 && Season_DivisionOfSeed(129)==5,
	               "promotion and relegation comparisons use the championship division boundaries");
	CTR_TEST_CHECK(all,"season scores each active entrant once per event, with mid-season additions and saved Finals heats");
	Season_Standings(s,-1,-1,board);
	int champion=s->info.champion;
	CTR_TEST_CHECK(champion==board[0].id && (champion==me)==driveFinal && Season_Finalist(s,champion) &&
	               Season_Row(s,champion)->titles==1 && League_Career(state,champion)->titles==1 &&
	               state->archive.log.news[0].kind==NEWS_CHAMPION, "only the winning finalist is crowned, live or off-screen");
	CTR_TEST_CHECK(Season_Row(s,me)->points==(driveFinal ? 100 : 0) && (driveFinal ? board[0].score==100 : !Season_Finalist(s,me)) &&
	               !League_Score(&book,live,LIVE,&round), "four placement wins cannot win the Finals and a completed season cannot score again");
	CTR_TEST_CHECK(state->hall.count==1 && state->hall.entries[0].number==1 &&
	               state->hall.entries[0].count==SEASON_MEDALS &&
	               state->hall.entries[0].podium[0].seat.member==champion &&
	               state->hall.entries[0].podium[1].seat.member==board[1].id &&
	               state->hall.entries[0].podium[2].seat.member==board[2].id &&
	               state->hall.entries[0].podium[0].points==board[0].score &&
	               !memcmp(state->hall.entries[0].places,Season_Row(s,champion)->places,SEASON_ROUNDS) &&
	               !strcmp(state->hall.entries[0].tracks[19],saved[19].title),
	               "Hall preserves the actual Finals medalists and all twenty champion finishes after reload");
	// Reconstruct the pre-v9 fields across both live and simulated heats.
	LeagueSeason *old=malloc(sizeof(*old));
	if (!old) { CtrTest_Bail("legacy fixture"); }
	*old=*s;
	memset(old->ladder,0,sizeof(old->ladder));
	for (unsigned j=0;j<old->info.rows;j++)
	{
		SeasonRow *r=&old->rows[j];
		r->points=0;
		for (int n=0;n<SEASON_ROUNDS;n++)
		{
			int pts=Season_Points(r->places[n]);
			r->legacyCup[n/SEASON_LEGS]+=pts;
			r->points+=pts;
		}
	}
	state->season=old;
	old->rows[0].legacyCup[0]++;
	CTR_TEST_CHECK(!Season_UpgradeRatings(&book),"migration rejects invalid legacy points");
	old->rows[0].legacyCup[0]--;
	CTR_TEST_CHECK(Season_UpgradeRatings(&book) && League_Valid(&book) &&
	               !memcmp(old->rows,s->rows,sizeof(s->rows)) && Season_Rating(old,me)==League_CareerRating(&book,me) &&
	               old->ladder[RACER_MAX_PROFILES+me].changes[0]==SEASON_UNKNOWN_CHANGE &&
	               Season_Finalist(old,me)==driveFinal,"old saves retain the cut and discard only non-title points");
	state->season=s;
	free(old);
	SeasonHonour first=state->hall.entries[0];
	state->hall.entries[0].podium[0].points++;
	CTR_TEST_CHECK(!NativeRacers_Save(path,&book,&revision),"reject title points inconsistent with the saved finishes");
	state->hall.entries[0]=first;
	// Exercise the legacy title importer when a recovered season lacks its archive.
	free(state->hall.entries);
	state->hall=(SeasonHall){0};
	if (!NativeRacers_Save(path,&book,&revision) || !NativeRacers_Load(path,&book,&revision)) { CtrTest_Bail("recover completed title"); }
	state=book.league;
	s=state->season;
	CTR_TEST_CHECK(state->hall.count==1 && !memcmp(&first,state->hall.entries,sizeof(first)) &&
	               Season_ImportTitles(&book) && state->hall.count==1,"legacy season import is exact and idempotent");
	s->rows[RACER_MAX_PROFILES].points++;
	CTR_TEST_CHECK(!League_Valid(&book) && !NativeRacers_Save(path,&book,&revision),"reject corrupt score totals");
	s->rows[RACER_MAX_PROFILES].points--;
	int rating=League_Rating(&book,me),career=League_CareerRating(&book,me);
	LeagueSeason *next=Season_Create(&book,pool,3,roster,BOTS+2);
	CTR_TEST_CHECK(next && Season_Rating(next,me)==(rating+1501)/2 && League_CareerRating(&book,me)==career &&
	               rating!=career && !next->ladder[RACER_MAX_PROFILES+me].changes[0],
	               "new season halves the gap to 1500, preserving independent career strength");
	if (!next) { CtrTest_Bail("new calendar"); }
	bool noRepeat=true;
	for (int i=1;i<20;i++) { noRepeat &= strcmp(next->info.schedule[i].key,next->info.schedule[i-1].key)!=0; }
	CTR_TEST_CHECK(noRepeat && next->info.number==2 && !next->info.completed && !Season_Row(next,champion)->points &&
	               Season_Row(next,champion)->titles==1 && next->info.previousChampion==champion, "small pools rotate and a new season keeps titles");
	free(s);
	state->season=next;
	next->lineup=(SeasonLineup){.locked=1,.count=2,.seats={{me,0,"driver-0"},{LEAGUE_GUEST,1,"driver-skin"}}};
	if (!NativeRacers_Save(path,&book,&revision) || !NativeRacers_Load(path,&book,&revision)) { CtrTest_Bail("lineup round trip"); }
	state=book.league;
	next=state->season;
	CTR_TEST_CHECK(next->lineup.locked && next->lineup.count==2 && next->lineup.seats[0].member==me &&
	               !strcmp(next->lineup.seats[1].key,"driver-skin") && Season_Reserved(next,1) &&
	               !Season_Reserved(next,me) && Season_Entered(next,LEAGUE_GUEST),
	               "restore entrants, guest and exact skin identity");
	CTR_TEST_CHECK(state->hall.count==1 && !memcmp(&first,state->hall.entries,sizeof(first)),
	               "a new lineup and season retain the prior title after restart");
	next->lineup.seats[1].family=0;
	CTR_TEST_CHECK(!League_Valid(&book), "duplicate reserved family rejected");
	next->lineup.seats[1].family=1;
	next->lineup.count=SEASON_LOCALS+1;
	CTR_TEST_CHECK(!League_Valid(&book), "reject an invalid local seat count");
	next->lineup.count=2;
	const LeagueOpponent held[]={state->opponents[0],state->opponents[1]};
	const uint32_t starts=state->data.humans[0].starts;
	for (int i=0;i<LIVE;i++) { live[i].member=i; }
	round.trackKey=next->info.schedule[0].key;
	round.trackTitle=next->info.schedule[0].title;
	CTR_TEST_CHECK(!League_Score(&book,live,LIVE,&round) && !next->info.completed,"a reserved AI invalidates the live result");
	for (int i=0;i<LIVE;i++) { live[i].member=i+2; }
	bool withheld=true;
	for (int r=0;r<SEASON_LEGS;r++)
	{
		round.trackKey=next->info.schedule[r].key;
		round.trackTitle=next->info.schedule[r].title;
		withheld &= League_Score(&book,live,LIVE,&round) && League_Valid(&book);
		for (unsigned j=0;j<state->otherCount;j++) { withheld &= state->otherOrder[j]>=2; }
	}
	CTR_TEST_CHECK(withheld && next->info.completed==SEASON_LEGS && !memcmp(held,state->opponents,sizeof(held)) &&
	               state->data.humans[0].starts==starts && Season_Standings(next,-1,-1,board)==BOTS,
	               "a cup watched from the sidelines leaves both families and absent human untouched through reseeding");
	// A v7 save after rollover has a previous champion, but no old grid.
	free(state->hall.entries);
	state->hall=(SeasonHall){0};
	if (!NativeRacers_Save(path,&book,&revision) || !NativeRacers_Load(path,&book,&revision)) { CtrTest_Bail("previous champion import"); }
	state=book.league;
	CTR_TEST_CHECK(state->hall.count==1 && !state->hall.entries[0].count && state->hall.entries[0].number==1 &&
	               state->hall.entries[0].podium[0].seat.member==champion && state->season->info.number==2,
	               "a replaced calendar yields only the previous champion without made-up finishes");
	CTR_TEST_CHECK(NativeRacers_Save(path,&book,&revision) && NativeRacers_Load(path,&book,&revision) &&
	               book.league->hall.count==1 && !book.league->hall.entries[0].count,
	               "a champion-only record survives another restart");
	RacerProfiles_Free(&book);
	CtrTestScratch_Remove(suite,file);
}

static void TestIntegrity(const char *path)
{
	CTR_TEST_SECTION("Safe save and recovery");
	RacerBook entries = {0};
	uint32_t revision = 0;
	CTR_TEST_CHECK(NativeRacers_Load(path, &entries, &revision), "round trip succeeds");
	uint32_t stale = revision;
	entries.profiles[0].stats.leagueRating = 1234;
	CTR_TEST_CHECK(NativeRacers_Save(path, &entries, &revision), "rating can be stored");
	CTR_TEST_CHECK(!NativeRacers_Save(path, &entries, &stale), "a stale session cannot overwrite newer records");
	CTR_TEST_CHECK(NativeRacers_Load(path, &entries, &revision) && entries.profiles[0].stats.leagueRating == 1234, "reserved league field restored");
	FILE *f = fopen(path,"r+b");
	if (!f) { CtrTest_Bail("scratch file not found"); }
	fseek(f, -1, SEEK_END);
	int last = fgetc(f);
	fseek(f, -1, SEEK_END);
	fputc(last ^ 1, f);
	fclose(f);
	CTR_TEST_CHECK(!NativeRacers_Load(path, &entries, &revision) && entries.count == 2, "damage leaves in-memory book intact");
	CTR_TEST_CHECK(!NativeRacers_Save(path, &entries, &revision), "bad checksum prevents replacement");
	RacerSession_Start(path);
	CTR_TEST_CHECK(RacerSession_Unavailable() && RacerSession_Assign(0,RACER_GUEST), "Guest remains available after read failure");
	CTR_TEST_CHECK_EQ(RacerSession_Name(0, "NEW"), RACER_EDIT_FAILED, "creation cannot overwrite unreadable save");
	RacerSession_End();
	RacerProfiles_Free(&entries);
}

int main(void)
{
	char dir[768], path[1024];
	const char *suite = "test-racer-profiles", *file = "book.dat";
	CtrTestScratch_Open(dir, sizeof(dir), suite, file);
	snprintf(path, sizeof(path), "%s%s", dir, file);
	Fixture();
	TestProfiles(path);
	TestLeagueSave(path);
	TestLeagueBaselines();
	TestOtherRaces(path);
	TestHeatPace();
	TestCareer();
	TestHistory();
	TestSeason(true);
	TestSeason(false);
	TestIntegrity(path);
	CtrTestScratch_Remove(suite, file);
	const char *classification = "classified.dat";
	CtrTestScratch_Open(dir, sizeof(dir), suite, classification);
	snprintf(path, sizeof(path), "%s%s", dir, classification);
	TestLeagueClassification(path);
	CtrTestScratch_Remove(suite, classification);
	return CtrTest_Summary();
}
