// The controller fixture includes the same sources as the vehicle unity.
// Test the generator, the binding lifetime and real decision gates separately.
static void TestArcadeSampler(void)
{
	CTR_TEST_SECTION("Arcade field composition and bounded specialties");
	const struct { int difficulty, lo, hi, mean2; } expected[] = {
		{DIFFICULTY_EASY, 1, 20, 21}, {DIFFICULTY_NORMAL, 21, 40, 61},
		{DIFFICULTY_HARD, 41, 60, 101}, {DIFFICULTY_SUPER_HARD, 61, 80, 141},
		{DIFFICULTY_ULTRA_HARD, 81, 95, 181},
	};
	for (int tier = 0; tier < (int)len(expected); ++tier)
	{
		const int low = expected[tier].lo > 5 ? expected[tier].lo - 5 : 1;
		const int high = expected[tier].hi + 5;
		int minSkill = 101, maxSkill = 0, minRating = 101, maxRating = 0;
		bool valid = true, diverse = false, styles = true;
		u32 state = 17081207;
		for (int n = 1; n <= RACE_FIELD_CONFIG_MAX_RACERS; ++n)
		{
			int total = 0;
			for (int field = 0; field < 256; ++field)
			{
				VehAIRaceProfile drawn[RACE_FIELD_CONFIG_MAX_RACERS] = {0};
				VehAIRaceProfile *seats[RACE_FIELD_CONFIG_MAX_RACERS];
				for (int i = 0; i < n; ++i) { seats[i] = &drawn[i]; }
				VehAI_DrawArcadeProfiles(seats, n, &state, expected[tier].difficulty);
				for (int i = 0; i < n; ++i)
				{
					const VehAIRaceProfile racer = drawn[i];
					valid &= racer.seed != 0;
					const int rating = racer.overall;
					total += rating;
					if (rating < minRating) { minRating = rating; }
					if (rating > maxRating) { maxRating = rating; }
					const u8 *values = (const u8 *)&racer.skills;
					int sum = 0;
					for (int j = 0; j < 13; ++j)
					{
						const int v = values[j];
						valid &= abs(v - rating) <= 10;
						sum += v;
						if (v < minSkill) { minSkill = v; }
						if (v > maxSkill) { maxSkill = v; }
					}
					valid &= sum == 13 * rating;
					const int traits[] = {racer.aggression, racer.risk, racer.patience, racer.adaptability};
					for (int j = 0; j < (int)len(traits); ++j)
					{
						styles &= traits[j] >= 10 && traits[j] <= 90;
					}
					diverse |= racer.aggression < 25 && racer.patience > 75 &&
					           abs(racer.skills.talent.items - racer.skills.talent.powerslide) >= 12;
				}
			}
			if (n >= 7)
			{
				CTR_TEST_CHECK(fabs(total / (256.0 * n) - expected[tier].mean2 / 2.) < .18,
				               "the expected average is stable across different field sizes");
			}
		}
		CTR_TEST_CHECK(valid && styles && diverse, "exact 13-skill budget, bounded strengths and independent personalities");
		CTR_TEST_CHECK(minSkill == low && maxSkill == high, "five extra specialty points can be spent up to 100");
		CTR_TEST_CHECK(minRating == expected[tier].lo && maxRating == expected[tier].hi, "overall rolls span only the selected bracket");
	}
}

static void TestArcadeChoices(struct GameTracker *race, struct Driver *d)
{
	CTR_TEST_SECTION("Arcade uses the shared planner and individual decision gates");
	const int levels[] = {ARCADE_DIFFICULTY_EASY, ARCADE_DIFFICULTY_NORMAL, ARCADE_DIFFICULTY_HARD,
	                      ARCADE_DIFFICULTY_SUPER_HARD, ARCADE_DIFFICULTY_ULTRA_HARD};
	const int entryLow[] = {0, 10, 35, 60, 80}, entryHigh[] = {0, 25, 55, 80, 98};
	const int tripleLow[] = {0, 0, 10, 40, 70}, tripleHigh[] = {0, 5, 25, 65, 98};
	const int cutLow[] = {0, 5, 30, 55, 80}, cutHigh[] = {0, 20, 50, 80, 98};
	for (int level = 0; level < (int)len(levels); ++level)
	{
		race->arcadeDifficulty = levels[level];
		sdata->raceOpponents = (VehAIEventField){0};
		VehAI_ArcadeGrid(race);
		const VehAIRaceProfile *p = VehAI_RaceProfile(d);
		if (!p) { CtrTest_Bail("missing AI-only arcade profile"); }
		const VehAISkill *skill = VehAI_SkillFor(d);
		const int cut = VehAI_ShortcutChance(d, VehAI_CurrentDifficulty());
		CTR_TEST_CHECK(p->entryChance >= entryLow[level] && p->entryChance <= entryHigh[level] &&
		               p->tripleChance >= tripleLow[level] && p->tripleChance <= tripleHigh[level] &&
		               p->tripleChance <= p->doubleChance && p->doubleChance <= 100 &&
		               cut >= cutLow[level] && cut <= cutHigh[level],
		               "each level maps to the expected slide and shortcut opportunities");
		CTR_TEST_CHECK(skill->lookahead == VehAI_AbilityField(p->precision, offsetof(VehAISkill, lookahead)) &&
		               d->drivingAI.style.defence == p->skills.defence && d->drivingAI.abilities.items == p->skills.talent.items,
		               "the controller sees its own steering, defence and item scores");
		int yes = 0, twice = 0, triples = 0;
		bool reroll = false;
		for (int i = 0; i < 20000; ++i)
		{
			d->drivingAI.slideCooldown = 0;
			if (VehAI_ChooseSlide(d, skill))
			{
				++yes;
				twice += d->drivingAI.slideGoal >= 2;
				triples += d->drivingAI.slideGoal == 3;
			}
			else if (level && !d->drivingAI.slideCooldown) { reroll = true; }
		}
		CTR_TEST_CHECK(abs(yes - p->entryChance * 200) < 300 && !reroll, "declined openings cannot be retried every tick");
		CTR_TEST_CHECK((!level && !yes && !cut) || (level && yes &&
		               abs(100 * twice - p->doubleChance * yes) < 3 * yes &&
		               abs(100 * triples - p->tripleChance * yes) < 3 * yes),
		               "one conditional roll chooses how far to chain a slide");
		if (levels[level] == ARCADE_DIFFICULTY_ULTRA_HARD)
		{
			for (int i = 0; i < (int)len(race->drivers); ++i)
			{
				struct Driver *bot = race->drivers[i];
				const int cooldown = VehAI_SlideCooldown(bot, VehAI_SkillFor(bot));
				CTR_TEST_CHECK(VehAI_ExpertTurn(bot) && VehAI_ExpertSlide(bot) &&
				               cooldown >= 1 && cooldown <= 10 && cooldown == VehAI_RaceProfile(bot)->chainRecovery,
				               "all Ultra Hard drivers have expert techniques and a short individual recovery");
			}
		}
	}
}

static void TestArcadeRevTiming(struct GameTracker *race)
{
	CTR_TEST_SECTION("Arcade starts use timing and composure independently of turning");
	struct Driver test = *race->drivers[0];
	VehAIRaceProfile *p = &sdata->raceOpponents.slots[0];
	const VehAIRaceProfile saved = *p;
	const int timer = race->trafficLightsTimer;
	test.kartState = KS_ENGINE_REVVING;
	test.const_AccelSpeed_ClassStat = 12000;
	test.const_SacredFireSpeed = 6000;
	memset(&test.KartStates, 0, sizeof(test.KartStates));
	race->trafficLightsTimer = 1024;
	p->precision = 95;
	p->skills.talent.boostTiming = p->skills.composure = 15;
	CTR_TEST_CHECK_EQ(VehAI_CountdownInput(&test), 0, "a good turner with poor timing waits for the last light");
	race->trafficLightsTimer = 512;
	CTR_TEST_CHECK_EQ(VehAI_CountdownInput(&test), BTN_CROSS, "late starter can still make a partial charge");
	race->trafficLightsTimer = 1024;
	p->precision = 15;
	p->skills.talent.boostTiming = p->skills.composure = 24;
	CTR_TEST_CHECK_EQ(VehAI_CountdownInput(&test), BTN_CROSS, "a weaker turner can specialise in starts");
	test.KartStates.RevEngine.lockoutFlags = REV_ENGINE_LOCKOUT_ALL;
	CTR_TEST_CHECK_EQ(VehAI_CountdownInput(&test), 0, "even a timing specialist must respect rev lockout");
	*p = saved;
	race->trafficLightsTimer = timer;
}

static void TestArcadeSkillComparison(struct GameTracker *race)
{
	CTR_TEST_SECTION("Isolated driving comparisons change the skill package alone");
	const struct NativeLaunchOptions saved = s_testLaunch;
	const struct RngDeadCoedState rng = sdata->advRng;
	const int count = len(race->drivers);
	race->trialFieldSeed = 41410;
	s_testLaunch.trialProfiles = true;
	s_testLaunch.swapProfileSkills = false;
	sdata->raceOpponents = (VehAIEventField){0};
	VehAI_ArcadeGrid(race);
	const VehAIEventField original = sdata->raceOpponents;
	sdata->raceOpponents = (VehAIEventField){0};
	s_testLaunch.swapProfileSkills = true;
	VehAI_ArcadeGrid(race);
	const VehAIEventField swapped = sdata->raceOpponents;
	bool sameField = original.seed && original.seed == swapped.seed;
	bool reversed = true;
	int changed = 0;
	for (int i = 0; i < count; ++i)
	{
		const VehAIRaceProfile *a = &original.slots[i], *b = &swapped.slots[i];
		sameField &= a->seed == b->seed && a->raceSeed == b->raceSeed && a->character == b->character &&
		             a->custom == b->custom && a->aggression == b->aggression && a->risk == b->risk &&
		             a->patience == b->patience && a->adaptability == b->adaptability;
		changed += a->overall != b->overall;
		int matches = 0;
		for (int j = 0; j < count; ++j)
		{
			const VehAIRaceProfile *other = &original.slots[j];
			matches += b->overall == other->overall && !memcmp(&b->skills, &other->skills, sizeof(b->skills));
			if (a->overall < other->overall && b->overall < swapped.slots[j].overall)
			{
				reversed = false;
			}
		}
		reversed &= matches == 1;
	}
	CTR_TEST_CHECK(sameField && changed >= count / 2 && reversed, "identical entrants and personalities with strongest and weakest skills swapped");
	VehAI_ArcadeGrid(race);
	CTR_TEST_CHECK(!memcmp(&swapped, &sdata->raceOpponents, sizeof(swapped)), "a restart does not reverse the test assignment again");
	s_testLaunch = saved;
	race->trialFieldSeed = 0;
	sdata->advRng = rng;
	sdata->raceOpponents = (VehAIEventField){0};
}

static void TestArcadeProfiles(void)
{
	static struct GameTracker race;
	static struct Driver racers[RACE_FIELD_CONFIG_MAX_RACERS];
	struct GameTracker *saved = GAME_TRACKER;
	const struct RngDeadCoedState originalRng = sdata->advRng;
	const VehAIEventField originalGrid = sdata->raceOpponents;
	const int originalSize = sdata->loadedRaceFieldSize;
	const struct CustomCupRaceState cup = sdata->customCupRace;
	struct CustomCharacterSelection custom[len(sdata->customCharacters)];
	s16 ids[len(data.characterIDs)];
	memcpy(custom, sdata->customCharacters, sizeof(custom));
	memcpy(ids, data.characterIDs, sizeof(ids));
	memset(sdata->customCharacters, 0, sizeof(custom));
	sdata->gGT = &race;
	race.gameMode1 = ARCADE_MODE;
	race.spectatorRace = true;
	race.numPlyrCurrGame = 1;
	race.arcadeDifficulty = ARCADE_DIFFICULTY_ULTRA_HARD;
	sdata->advRng = (struct RngDeadCoedState){5104, 2411};
	for (int i = 0; i < (int)len(racers); ++i)
	{
		race.drivers[i] = &racers[i];
		racers[i].driverID = i;
		data.characterIDs[i] = i;
		VehAI_ResetForSpawn(&racers[i], true);
	}
	TestArcadeSampler();
	TestArcadeChoices(&race, racers);
	TestArcadeRevTiming(&race);
	TestArcadeSkillComparison(&race);
	CTR_TEST_SECTION("Easy coasts on open road and keeps the run-up for jumps");
	race.arcadeDifficulty = ARCADE_DIFFICULTY_EASY;
	LOAD_RosterFinalize(0, len(racers));
	VehAI_ArcadeGrid(&race);
	struct Driver novice = racers[0];
	novice.const_Speed_ClassStat = 12000;
	novice.kartState = KS_NORMAL;
	novice.drivingAI.held = novice.drivingAI.previousHeld = BTN_CROSS;
	VehAIRoadPlan plan = {0};
	CTR_TEST_CHECK(VehAI_NoviceLift(&novice, &plan, 12000, 0, 0), "Easy eases off at full speed");
	CTR_TEST_CHECK(!VehAI_NoviceLift(&novice, &plan, 6000, 0, 0), "Easy accelerates normally at low speed");
	CTR_TEST_CHECK(!VehAI_NoviceLift(&novice, &plan, 12000, 0, 96), "a rising road can be an unmarked takeoff");
	CTR_TEST_CHECK(VehAI_NoviceLift(&novice, &plan, 10080, 0, 0), "a fast Easy driver still leaves room for non-drifters");
	novice.const_Accel_ClassStat = 256;
	VehAIRoadEdge lip = {.kind = ROAD_RAMP, .runup = 1100};
	const Vec3 approach = {2400, 0, 0};
	CTR_TEST_CHECK(!VehAIRoad_ProtectRunUp(&novice, &lip, approach, DIFFICULTY_EASY, 900),
	               "a distant ramp still allows coasting through the preceding corner");
	CTR_TEST_CHECK(VehAIRoad_ProtectRunUp(&novice, &lip, approach, DIFFICULTY_NORMAL, 900),
	               "experienced drivers keep their full approach");
	lip.kind = ROAD_DROP;
	CTR_TEST_CHECK(VehAIRoad_ProtectRunUp(&novice, &lip, approach, DIFFICULTY_EASY, 1700),
	               "a drop needs its longer commitment distance");
	lip.runup = 2700;
	CTR_TEST_CHECK(VehAIRoad_ProtectRunUp(&novice, &lip, approach, DIFFICULTY_EASY, 900),
	               "protect the full authored run-up");
	lip.kind = ROAD_JUMP;
	CTR_TEST_CHECK(VehAIRoad_ProtectRunUp(&novice, &lip, (Vec3){5000, 0, 0}, DIFFICULTY_EASY, 900),
	               "mandatory jump preparation is unchanged");
	plan.runUp = true;
	CTR_TEST_CHECK(!VehAI_NoviceLift(&novice, &plan, 12000, 0, 0), "protect jump approaches");
	plan.runUp = false;
	novice.reserves = 100;
	CTR_TEST_CHECK(!VehAI_NoviceLift(&novice, &plan, 12000, 0, 0), "preserve earned boosts");
	novice.reserves = 0;
	race.arcadeDifficulty = ARCADE_DIFFICULTY_NORMAL;
	CTR_TEST_CHECK(!VehAI_NoviceLift(&novice, &plan, 12000, 0, 0), "Normal keeps full throttle");
	race.arcadeDifficulty = ARCADE_DIFFICULTY_ULTRA_HARD;
	sdata->raceOpponents = (VehAIEventField){0};
	CTR_TEST_SECTION("Event lifetime, identity, retries, local players and exclusions");
	for (int humans = 1; humans <= 4; ++humans)
	{
		race.numPlyrCurrGame = humans;
		race.spectatorRace = false;
		LOAD_RosterFinalize(humans, len(racers));
		struct RngDeadCoedState expected = sdata->advRng;
		for (int i = humans; i < (int)len(racers); ++i) { RngDeadCoed(&expected); }
		VehAI_ArcadeGrid(&race);
		CTR_TEST_CHECK(!memcmp(&expected, &sdata->advRng, sizeof(expected)), "one ordinary personality draw per AI, no additional shared RNG");
		for (int i = 0; i < (int)len(racers); ++i)
		{
			CTR_TEST_CHECK((VehAI_RaceProfile(&racers[i]) != NULL) == (i >= humans), "never bind an opponent to a local player");
		}
	}
	race.spectatorRace = true;
	race.numPlyrCurrGame = 1;
	for (int i = 0; i < 2; ++i)
	{
		data.characterIDs[i] = COCO_BANDICOOT;
		sdata->customCharacters[i].baseID = COCO_BANDICOOT;
		snprintf(sdata->customCharacters[i].identity, sizeof(sdata->customCharacters[i].identity), "test-racer-%d", i);
	}
	for (int mode = 0; mode < 3; ++mode)
	{
		race.gameMode2 = mode ? CUP_ANY_KIND : 0;
		race.cup.trackIndex = 0;
		sdata->customCupRace = (struct CustomCupRaceState){.active = mode == 2, .trackCount = 6};
		LOAD_RosterFinalize(0, len(racers));
		VehAI_ArcadeGrid(&race);
		const VehAIEventField first = sdata->raceOpponents;
		int coupled = 0;
		for (int i = 1; i < (int)len(racers); ++i)
		{
			const VehAIRaceProfile *a = &first.slots[i - 1], *b = &first.slots[i];
			coupled += a->risk == b->aggression && a->patience == b->risk && a->adaptability == b->patience;
		}
		CTR_TEST_CHECK(coupled < 2, "neighbouring racers do not share a shifted random stream");
		CTR_TEST_CHECK(first.slots[0].custom && first.slots[1].custom && first.slots[0].custom != first.slots[1].custom,
		               "two imported competitors using the same base have separate profiles");
		const u32 cursor = VehAI_Random(&racers[0]);
		VehAI_ResetForSpawn(&racers[0], false);
		CTR_TEST_CHECK(VehAI_RaceProfile(&racers[0]) && racers[0].drivingAI.decisionRng == cursor,
		               "a rescue keeps the same driver and decision stream");
		for (int i = 0; i < (int)len(racers); ++i) { VehAI_ResetForSpawn(&racers[i], true); }
		VehAI_ArcadeGrid(&race);
		CTR_TEST_CHECK(!memcmp(&first, &sdata->raceOpponents, sizeof(first)) &&
		               racers[0].drivingAI.decisionRng == first.slots[0].raceSeed, "a restart restores the same field without a reroll");
		if (!mode)
		{
			LOAD_RosterFinalize(0, len(racers));
			VehAI_ArcadeGrid(&race);
			CTR_TEST_CHECK(first.slots[0].seed != sdata->raceOpponents.slots[0].seed,
			               "a new Arcade race redraws even if the character list is identical");
			continue;
		}
		struct CustomCharacterSelection swap = sdata->customCharacters[0];
		sdata->customCharacters[0] = sdata->customCharacters[1];
		sdata->customCharacters[1] = swap;
		for (int round = 1; round < (mode == 2 ? 6 : 4); ++round)
		{
			race.cup.trackIndex = round;
			sdata->customCupRace.trackIndex = round;
			LOAD_RosterFinalize(0, len(racers));
			for (int i = 0; i < (int)len(racers); ++i) { VehAI_ResetForSpawn(&racers[i], true); }
			VehAI_ArcadeGrid(&race);
			for (int i = 0; i < (int)len(racers); ++i)
			{
				const VehAIRaceProfile *now = VehAI_RaceProfile(&racers[i]);
				const VehAIRaceProfile *then = &first.slots[i < 2 ? 1 - i : i];
				CTR_TEST_CHECK(now && now->seed == then->seed && now->raceSeed != then->raceSeed &&
				               !memcmp(&now->skills, &then->skills, sizeof(now->skills)) && now->risk == then->risk,
				               "Cup identity and skills stay fixed while the decision stream changes by round");
			}
		}
		// Replace the second import in its original slot after it moved to slot zero.
		const struct CustomCharacterSelection restore = sdata->customCharacters[1];
		snprintf(sdata->customCharacters[1].identity, sizeof(sdata->customCharacters[1].identity), "replacement");
		VehAI_ArcadeGrid(&race);
		CTR_TEST_CHECK(sdata->raceOpponents.slots[0].seed == first.slots[1].seed &&
		               sdata->raceOpponents.slots[1].seed != first.slots[1].seed &&
		               sdata->raceOpponents.slots[1].seed != first.slots[0].seed, "a new entrant cannot clone a returning driver's seed");
		sdata->customCharacters[1] = restore;
	}
	race.gameMode2 = 0;
	LOAD_RosterFinalize(0, len(racers));
	const struct RngDeadCoedState before = sdata->advRng;
	const VehAIStyle style = racers[0].drivingAI.style;
	race.arcadeDifficulty = ARCADE_DIFFICULTY_EASY;
	race.gameMode2 = CHEAT_SUPERHARD;
	CTR_TEST_CHECK_EQ(VehAI_CurrentDifficulty(), DIFFICULTY_SUPER_HARD, "ordinary cheat still applies in Arcade");
	race.leagueRace = LEAGUE_SCHEDULED;
	CTR_TEST_CHECK_EQ(VehAI_CurrentDifficulty(), DIFFICULTY_EASY, "League keeps its own baseline even with the Arcade cheat active");
	race.gameMode2 = 0;
	VehAI_ArcadeGrid(&race);
	race.leagueRace = 0;
	race.trialFieldSeed = 91;
	VehAI_ArcadeGrid(&race);
	race.trialFieldSeed = 0;
	race.boolDemoMode = true;
	VehAI_ArcadeGrid(&race);
	race.boolDemoMode = false;
	const int flags[] = {TIME_TRIAL, BATTLE_MODE, ADVENTURE_MODE, ADVENTURE_CUP, GAME_CUTSCENE, MAIN_MENU};
	for (int i = 0; i < (int)len(flags); ++i)
	{
		race.gameMode1 = ARCADE_MODE | flags[i];
		VehAI_ArcadeGrid(&race);
	}
	CTR_TEST_CHECK(!sdata->raceOpponents.seed && !memcmp(&before, &sdata->advRng, sizeof(before)) &&
	               !memcmp(&style, &racers[0].drivingAI.style, sizeof(style)), "League, trials, demos and other modes keep their own AI");
	memcpy(sdata->customCharacters, custom, sizeof(custom));
	memcpy(data.characterIDs, ids, sizeof(ids));
	sdata->customCupRace = cup;
	sdata->loadedRaceFieldSize = originalSize;
	sdata->raceOpponents = originalGrid;
	sdata->advRng = originalRng;
	sdata->gGT = saved;
}
