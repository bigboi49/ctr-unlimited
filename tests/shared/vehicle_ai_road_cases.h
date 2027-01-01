// Included by the controller fixture. Internal graph inspection checks the
// generated topology without depending on a user disc or a graphics window.
static void TestRoadReturns(void)
{
	CTR_TEST_SECTION("A walled pocket has a way out without creating a racing shortcut");
	const VehAIRoadNetwork *saved = s_roadNetwork;
	struct Level *oldLevel = GAME_TRACKER->level1;
	struct LevVertex vertices[1] = {0};
	struct QuadBlock floors[2] = {0};
	struct mesh_info mesh = {.numQuadBlock = 2, .numVertex = 1, .ptrQuadBlockArray = floors, .ptrVertexArray = vertices};
	struct Level level = {.ptr_mesh_info = &mesh};
	GAME_TRACKER->level1 = &level;
	const VehAIRoadArea area = {.center = {0, 20, 500}};
	const VehAIRoadReturn gate = {.quad = 1, .area = 0, .middle = 5, .mouth = {0, 0, 80}, .step = true};
	const VehAIRoadNetwork network = {.areas = &area, .numAreas = 1, .returns = &gate, .returnCount = 1};
	s_roadNetwork = &network;
	vertices[0].pos = gate.mouth;
	struct Driver racer = {.underDriver = &floors[1], .kartState = KS_NORMAL, .speedApprox = 6300};
	VehAIRoadPlan plan = {0};
	CTR_TEST_CHECK(!VehAIRoad_Return(&racer, (Vec3){0}, &plan), "a kart flying above the recess keeps its intended route");
	racer.collisionFlags = DRIVER_COLL_FLAG_GROUNDED;
	CTR_TEST_CHECK(VehAIRoad_Return(&racer, (Vec3){0}, &plan) && plan.active && plan.committed && plan.hop &&
	               plan.target.z > gate.mouth.z && plan.target.z < plan.further.z,
	               "aim through the shared opening and request a normal hop for a raised step");
	racer.angle = ANG_PI;
	plan = (VehAIRoadPlan){0};
	CTR_TEST_CHECK(VehAIRoad_Return(&racer, (Vec3){0}, &plan) && !plan.hop, "turn towards the opening before hopping");
	vertices[0].pos.x++;
	CTR_TEST_CHECK(!VehAIRoad_Return(&racer, (Vec3){0}, &plan), "reject stale contact geometry");
	vertices[0].pos = gate.mouth;
	racer.underDriver = &floors[0];
	CTR_TEST_CHECK(!VehAIRoad_Return(&racer, (Vec3){0}, &plan), "the normal planner takes over on the connected road");
	GAME_TRACKER->level1 = oldLevel;
	s_roadNetwork = saved;
}

static void TestRoadNetwork(void)
{
	TestRoadReturns();
	s_roadNetwork = &s_road_crash_cove;
	s_roadGateOpen = false;
	s_roadFastTerrain = false;
	CTR_TEST_SECTION("Connected road areas and optional jumps preserve player physics");
	CTR_TEST_CHECK(VehAIRoad_ShortcutCount(s_road_crash_cove.level,false) > 0 &&
	               VehAIRoad_ShortcutCount(TIGER_TEMPLE,true) > VehAIRoad_ShortcutCount(TIGER_TEMPLE,false) &&
	               VehAIRoad_ShortcutCount(-1,true) == 0, "course summaries distinguish jumps, item gates and unmapped tracks");
	bool cycles = false, walkingJump = false;
	for (int start = 0; start < s_roadNetwork->numAreas; start++)
	{
		int node = start, goal = VehAIRoad_Goal(s_roadNetwork->areas[start].checkpoint);
		for (int step = 0; step <= s_roadNetwork->numAreas; step++)
		{
			const int edge = VehAIRoad_Flow(goal, node);
			if (edge == ROAD_NONE)
			{
				cycles |= s_roadNetwork->areas[node].checkpoint != goal;
				break;
			}
			walkingJump |= s_roadNetwork->edges[edge].kind == ROAD_JUMP;
			cycles |= step == s_roadNetwork->numAreas;
			node = s_roadNetwork->edges[edge].to;
		}
	}
	CTR_TEST_CHECK(!cycles, "every admitted road area reaches its next course gate without a graph cycle");
	CTR_TEST_CHECK(!walkingJump, "ordinary flow cannot silently cross a jump link");
	bool landingOutside = false;
	for (int i = 0; i < s_roadNetwork->numEdges; i++)
	{
		const VehAIRoadEdge *edge = &s_roadNetwork->edges[i];
		float height;
		if (edge->kind != ROAD_WALK)
		{
			landingOutside |= !VehAIRoad_Height(&s_roadNetwork->areas[edge->to], VehAIRoad_Vector(edge->b), &height);
		}
	}
	CTR_TEST_CHECK(!landingOutside, "jump destinations contain their landing points instead of routing back through a portal behind them");
	const int lower = VehAIRoad_Locate((Vec3){-5700, 190, 4270}, 28);
	const int upper = VehAIRoad_Locate((Vec3){-5700, 580, 4270}, 28);
	CTR_TEST_CHECK(lower >= 0 && upper >= 0 && lower != upper, "overlapping ground and raised ledge are separate road areas");
	Vec3 left[] = {{100, 0, 100}, {100, 0, 200}, {0, 0, 300}}, right[] = {{-100, 0, 100}, {-100, 0, 200}, {0, 0, 300}}, path[ROAD_MAX_PORTALS];
	int count = VehAIRoad_Funnel((Vec3){0}, left, right, 3, path);
	CTR_TEST_CHECK(count == 2 && path[1].z == 300, "a clear corridor becomes one continuous approach instead of steering at every polygon centre");
	struct Driver driver = {0};
	driver.const_Speed_ClassStat = driver.speedApprox = 12000;
	driver.reserves = 1234;
	driver.drivingAI.personaSeed = 42;
	CTR_TEST_CHECK(!VehAIRoad_CanChoose(&driver, 0, 1), "Easy keeps the normal road route");
	driver.speedApprox = 100;
	CTR_TEST_CHECK(!VehAIRoad_CanChoose(&driver, 4, 1), "even Ultra declines a shortcut without enough approach speed");
	driver.speedApprox = 12000;
	driver.clockReceive = 100;
	CTR_TEST_CHECK(!VehAIRoad_CanChoose(&driver, 4, 1), "Clock disruption prevents a new jump commitment");
	driver.clockReceive = 0;
	driver.drivingAI.roadPhase = ROAD_FLIGHT;
	for (int edge = 0; edge < s_roadNetwork->numEdges; edge++)
	{
		if (s_roadNetwork->edges[edge].kind == ROAD_JUMP)
		{
			driver.drivingAI.roadLink = edge + 1;
			break;
		}
	}
	VehAIRoad_Cancel(&driver);
	driver.drivingAI.roadCooldown = 0;
	CTR_TEST_CHECK(!VehAIRoad_CanChoose(&driver, 4, 1), "an abandoned jump is not repeatedly retried during the same lap");
	CTR_TEST_CHECK(driver.speedApprox == 12000 && driver.reserves == 1234 && driver.posCurr.x == 0,
	               "route eligibility and cancellation cannot grant speed, reserves or position");
	struct Driver approach = driver;
	approach.drivingAI.roadLink = 0;
	for (int i = 0; i < s_roadNetwork->numEdges; i++)
	{
		const VehAIRoadEdge *edge = &s_roadNetwork->edges[i];
		if (edge->kind == ROAD_JUMP)
		{
			approach.drivingAI.roadLink = i + 1;
			approach.drivingAI.roadPhase = ROAD_ALIGN;
			approach.drivingAI.roadTicks = 0;
			approach.angle = ratan2(edge->b.x - edge->a.x, edge->b.z - edge->a.z);
			const Vec3 position = {-9750, -32, 1700};
			const VehAIRoadPlan late = VehAIRoad_Link(&approach, position, -1, 750, 4);
			CTR_TEST_CHECK(late.target.x > position.x, "an entrant beyond the run-up beginning continues forward rather than turning back");
			Vec3 startA, endA, startB, endB;
			VehAIRoad_LinkPoints(&approach, edge, &startA, &endA);
			approach.drivingAI.personaSeed++;
			VehAIRoad_LinkPoints(&approach, edge, &startB, &endB);
			CTR_TEST_CHECK(endA.x != endB.x || endA.z != endB.z, "racers can aim within a landing gate without sharing a fixed landing pixel");
		}
		if (edge->kind == ROAD_DROP && edge->a.x > -6000)
		{
			approach.drivingAI.roadLink = i + 1;
			approach.drivingAI.roadPhase = ROAD_FLIGHT;
			approach.drivingAI.roadTicks = 0;
			const VehAIRoadPlan drop = VehAIRoad_Link(&approach, (Vec3){-4750, 500, 4200}, -1, 750, 4);
			CTR_TEST_CHECK(drop.target.x > -4150 && drop.target.z < 5100,
			               "the shortcut drop aims through the bridge entrance rather than beyond its outer edge");
		}
	}
	struct Driver slide = {0};
	slide.speedApprox = 14000;
	slide.kartState = KS_DRIFTING;
	slide.collisionFlags = DRIVER_COLL_FLAG_GROUNDED;
	slide.multDrift = 14 * 256;
	slide.const_TurnRate = 26;
	slide.const_SteerVel_DriftSwitchWay = -10;
	slide.const_SteerVel_DriftStandard = 22;
	slide.const_DriftSpinRateAccel = slide.const_DriftSpinRateDecel = 512;
	s_roadHalfWidth = 100;
	const int alternative = VehAI_ClearDriftSteer(&slide, 250, 0);
	CTR_TEST_CHECK(!VehAI_SlideSpace(&slide, 250, 0) && alternative >= 0 && VehAI_SlideSpaceForSteer(&slide, 250, 0, alternative),
	               "a blocked preferred drift arc can use a clear countersteering arc without cancelling");
	s_roadHalfWidth = 0;
	driver.drivingAI.shortcutAttempts = 2;
	driver.drivingAI.shortcutSuccesses = 1;
	VehAI_ResetForSpawn(&driver, false);
	CTR_TEST_CHECK(driver.drivingAI.shortcutAttempts == 2 && driver.drivingAI.shortcutSuccesses == 1 && driver.drivingAI.roadAttemptLap == 1,
	               "a mask rescue preserves shortcut outcomes and the failed-approach memory");
	VehAI_ResetForSpawn(&driver, true);
	CTR_TEST_CHECK(driver.drivingAI.shortcutAttempts == 0 && driver.drivingAI.roadAttemptLap == 0 && driver.drivingAI.personaSeed == 0,
	               "a new race starts fresh shortcut decisions and observations");
	VehAIRoad_BeginFrame(&s_tracker);
	CTR_TEST_CHECK(!VehAIRoad_Plan(&driver, (Vec3){0}, 400, 4, false).active, "tracks without this geometry use the existing navigation fallback");

	CTR_TEST_SECTION("Retail network catalog, course branches and closed gates");
	CTR_TEST_CHECK(VehAIRoad_Network(DRAGON_MINES) == &s_road_dragon_mines && VehAIRoad_Network(SEWER_SPEEDWAY) == &s_road_sewer_speedway &&
	                   VehAIRoad_Network(POLAR_PASS) == &s_road_polar_pass && VehAIRoad_Network(COCO_PARK) == &s_road_coco_park &&
	                   VehAIRoad_Network(ROO_TUBES) == &s_road_roo_tubes && VehAIRoad_Network(TIGER_TEMPLE) == &s_road_tiger_temple &&
	                   VehAIRoad_Network(N_GIN_LABS) == &s_road_ngin_labs && VehAIRoad_Network(CORTEX_CASTLE) == &s_road_cortex_castle &&
	                   VehAIRoad_Network(MYSTERY_CAVES) == &s_road_mystery_caves && VehAIRoad_Network(TINY_ARENA) == &s_road_tiny_arena &&
	                   VehAIRoad_Network(HOT_AIR_SKYWAY) == &s_road_hot_air_skyway && VehAIRoad_Network(OXIDE_STATION) == &s_road_oxide_station &&
	                   VehAIRoad_Network(SLIDE_COLISEUM) == &s_road_slide_coliseum && VehAIRoad_Network(TURBO_TRACK) == &s_road_turbo_track &&
	                   !VehAIRoad_Network(255),
	               "both bonus tracks have their own networks and unknown tracks retain their fallback");
	for (int network = 0; network < len(s_roadNetworks); network++)
	{
		s_roadNetwork = s_roadNetworks[network];
		struct mesh_info source = {.numQuadBlock = s_roadNetwork->quadCount, .numVertex = s_roadNetwork->vertexCount};
		source.ptrQuadBlockArray = calloc(source.numQuadBlock, sizeof(*source.ptrQuadBlockArray));
		source.ptrVertexArray = calloc(source.numVertex, sizeof(*source.ptrVertexArray));
		CTR_TEST_CHECK(source.ptrQuadBlockArray && source.ptrVertexArray && source.numVertex >= s_roadNetwork->numAreas * 4,
		               "the source geometry fixture fits the generated catalog");
		if (!source.ptrQuadBlockArray || !source.ptrVertexArray || source.numVertex < s_roadNetwork->numAreas * 4)
		{
			free(source.ptrQuadBlockArray);
			free(source.ptrVertexArray);
			continue;
		}
		const int order[] = {0, 1, 3, 2};
		for (int i = 0; i < s_roadNetwork->numAreas; i++)
		{
			const VehAIRoadArea *area = &s_roadNetwork->areas[i];
			struct QuadBlock *quad = &source.ptrQuadBlockArray[area->quad];
			quad->quadFlags = QUADBLOCK_FLAG_GROUND;
			quad->checkpointIndex = area->sourceCheckpoint;
			for (int corner = 0; corner < len(order); corner++)
			{
				quad->index[order[corner]] = (u16)(i * 4 + corner);
				source.ptrVertexArray[i * 4 + corner].pos = area->corners[corner];
			}
		}
		struct Level level = {.ptr_mesh_info = &source, .cnt_restart_points = s_roadNetwork->checkpointCount};
		struct GameTracker game = {.levelID = s_roadNetwork->level, .level1 = &level};
		VehAIRoad_BeginFrame(&game);
		CTR_TEST_CHECK(s_roadAvailable, "reviewed navigation labels register against unchanged source collision labels");
		CTR_TEST_CHECK(s_locationNetwork == s_roadNetwork, "the location index fits the retail network");
		bool ordered = true;
		u16 cursor[ROAD_GRID_SIZE];
		memcpy(cursor, s_locationStart, sizeof(cursor));
		for (int i = 0; i < s_roadNetwork->numAreas; i++)
		{
			const VehAIRoadBounds bounds = VehAIRoad_Cells(&s_roadNetwork->areas[i]);
			for (int z = bounds.z0; z <= bounds.z1; z++)
			{
				for (int x = bounds.x0; x <= bounds.x1; x++)
				{
					const int cell = z * ROAD_CELL_COUNT + x;
					const int at = cursor[cell]++;
					ordered &= at < s_locationStart[cell + 1] && s_locationAreas[at] == i;
				}
			}
			const VehAIRoadArea *area = &s_roadNetwork->areas[i];
			for (int point = -1; point < 4; ++point)
			{
				const Vec3 position = VehAIRoad_Vector(point < 0 ? area->center : area->corners[point]);
				const int indexed = VehAIRoad_Locate(position, area->checkpoint);
				s_locationNetwork = NULL;
				const int scanned = VehAIRoad_Locate(position, area->checkpoint);
				s_locationNetwork = s_roadNetwork;
				ordered &= indexed == scanned;
			}
		}
		for (int cell = 0; cell < ROAD_GRID_SIZE; cell++)
		{
			ordered &= cursor[cell] == s_locationStart[cell + 1];
		}
		CTR_TEST_CHECK(ordered, "indexed floor candidates preserve every original area and overlap tie-break in order");
		if (game.levelID == SEWER_SPEEDWAY)
		{
			const Vec3 floorPoint = {-7350, -195, -6910};
			const struct QuadBlock *floor = &source.ptrQuadBlockArray[766];
			const int at = VehAIRoad_BranchFloor(&source, floor, floorPoint, 13);
			CTR_TEST_CHECK(at >= 0 && s_roadNetwork->areas[at].quad == 766, "a kart on the lower unmarked fork can follow its actual floor");
			CTR_TEST_CHECK(VehAIRoad_BranchFloor(&source, floor, floorPoint, 90) == -1, "a distant checkpoint cannot borrow a fork");
			CTR_TEST_CHECK(VehAIRoad_BranchFloor(&source, floor, (Vec3){-7350, 90, -6910}, 13) == -1,
			               "the lower floor is rejected from the upper level");
		}
		source.ptrQuadBlockArray[s_roadNetwork->areas[0].quad].checkpointIndex ^= 1;
		VehAIRoad_BeginFrame(&game);
		CTR_TEST_CHECK(!s_roadAvailable, "a genuinely changed source checkpoint still rejects a stale network");
		free(source.ptrQuadBlockArray);
		free(source.ptrVertexArray);
		for (int mode = 0; mode < 4; mode++)
		{
			s_roadGateOpen = (mode & 2) != 0;
			s_roadFastTerrain = (mode & 1) != 0;
			for (int start = 0; start < s_roadNetwork->numAreas; start++)
			{
				int node = start, goal = VehAIRoad_Goal(s_roadNetwork->areas[start].checkpoint);
				bool closedGate = false, optionalJump = false;
				int steps = 0;
				while (steps++ < s_roadNetwork->numAreas)
				{
					const int next = VehAIRoad_Flow(goal, node);
					if (next == ROAD_NONE)
					{
						break;
					}
					const VehAIRoadEdge *edge = &s_roadNetwork->edges[next];
					closedGate |= !s_roadGateOpen && edge->kind == ROAD_GATE;
					optionalJump |= edge->kind == ROAD_JUMP;
					node = edge->to;
				}
				CTR_TEST_CHECK(goal != s_roadNetwork->areas[start].checkpoint && steps <= s_roadNetwork->numAreas &&
				                   s_roadNetwork->areas[node].checkpoint == goal && !closedGate && !optionalJump,
				               "every converted floor reaches its next course gate without a loop, closed door or unrequested jump");
			}
		}
	}
	s_roadNetwork = &s_road_cortex_castle;
	for (int i = 0; i < s_roadNetwork->numEdges; i++)
	{
		const VehAIRoadEdge *edge = &s_roadNetwork->edges[i];
		if (edge->kind != ROAD_JUMP)
		{
			continue;
		}
		const VehAIRoadArea *source = &s_roadNetwork->areas[edge->source];
		CTR_TEST_CHECK(source->quad == 2344 && source->corners[0].y != source->corners[1].y,
		               "Cortex's intended shortcut launches on its rising bank, not the flat beyond it");
		struct Driver pilot = {.kartState = KS_NORMAL, .collisionFlags = DRIVER_COLL_FLAG_GROUNDED, .speedApprox = 16000,
		                       .const_Speed_ClassStat = 12000, .reserves = 2000};
		pilot.drivingAI.roadLink = i + 1;
		pilot.drivingAI.roadPhase = ROAD_ALIGN;
		Vec3 takeoff, landing;
		VehAIRoad_LinkPoints(&pilot, edge, &takeoff, &landing);
		const Vec3 axis = VehAIRoad_LaunchVector(edge, takeoff, landing);
		const float axisLength = hypotf(axis.x, axis.z);
		pilot.angle = ratan2(axis.x, axis.z);
		const Vec3 approach = {takeoff.x - (int)(axis.x * 2000 / axisLength), takeoff.y,
		                       takeoff.z - (int)(axis.z * 2000 / axisLength)};
		const VehAIRoadPlan aligned = VehAIRoad_Link(&pilot, approach, edge->source, 600, DIFFICULTY_ULTRA_HARD);
		CTR_TEST_CHECK(aligned.committed && aligned.preserveSpeed && !aligned.brake && !aligned.preparing &&
		               VehAIRoad_Distance(approach, aligned.target) <= 602,
		               "a clear supported run-up starts its bounded steering early and preserves earned momentum");
		pilot.drivingAI.roadPhase = ROAD_APPROACH;
		pilot.drivingAI.roadTicks = 0;
		s_jumpUnreachable = true;
		const Vec3 lip = {takeoff.x - (int)(axis.x * 10 / axisLength), takeoff.y,
		                  takeoff.z - (int)(axis.z * 10 / axisLength)};
		const VehAIRoadPlan unfunded = VehAIRoad_Link(&pilot, lip, edge->source, 600, DIFFICULTY_ULTRA_HARD);
		CTR_TEST_CHECK(!unfunded.hop && !pilot.drivingAI.shortcutAttempts && !pilot.drivingAI.roadPhase,
		               "a previously admitted jump cannot launch after losing its actual landing capability");
		CTR_TEST_CHECK(pilot.speedApprox == 16000 && pilot.reserves == 2000,
		               "launch revalidation grants or removes no physical speed or reserves");
		s_jumpUnreachable = false;
		pilot.drivingAI.roadPhase = ROAD_APPROACH;
		pilot.drivingAI.roadLink = i + 1;
		pilot.drivingAI.roadTicks = 0;
		pilot.velocity = (Vec3){(int)(axis.x * 16000 / axisLength), 0, (int)(axis.z * 16000 / axisLength)};
		const Vec3 missedGate = {takeoff.x - (int)(axis.x * 350 / axisLength) + (int)(axis.z * 220 / axisLength), takeoff.y,
		                        takeoff.z - (int)(axis.z * 350 / axisLength) - (int)(axis.x * 220 / axisLength)};
		const VehAIRoadPlan abandon = VehAIRoad_Link(&pilot, missedGate, edge->source, 600, DIFFICULTY_ULTRA_HARD);
		CTR_TEST_CHECK(!abandon.active && !pilot.drivingAI.roadPhase && !pilot.drivingAI.shortcutAttempts,
		               "a missed precise gate is abandoned while supported floor remains before the lip");
		pilot.drivingAI.roadPhase = ROAD_FLIGHT;
		pilot.drivingAI.roadLink = i + 1;
		pilot.drivingAI.roadTicks = 0;
		pilot.drivingAI.roadAirborne = 1;
		pilot.collisionFlags = 0;
		Vec3 arriving = VehAIRoad_Lerp(takeoff, landing, .8f);
		arriving.y = landing.y + 150;
		const VehAIRoadPlan runout = VehAIRoad_Link(&pilot, arriving, -1, 700, DIFFICULTY_ULTRA_HARD);
		float supportHeight;
		CTR_TEST_CHECK(runout.target.z > landing.z && VehAIRoad_Height(&s_roadNetwork->areas[edge->to], runout.target, &supportHeight),
		               "a long supported landing starts airborne exit alignment before the kart touches down");
	}

	bool sawLip = false, sawMiddle = false;
	for (int i = 0; i < s_roadNetwork->numAreas; i++)
	{
		const VehAIRoadArea *area = &s_roadNetwork->areas[i];
		if (area->quad == 437)
		{
			sawLip = true;
			CTR_TEST_CHECK(VehAIRoad_ForwardRamp(i, VehAIRoad_Vector(area->center)), "the next nearby required ramp remains available");
		}
		if (area->checkpoint == 50)
		{
			sawMiddle = true;
			CTR_TEST_CHECK(!VehAIRoad_ForwardRamp(i, VehAIRoad_Vector(area->center)), "an ordinary mid-lap corner cannot target a ramp behind it");
		}
	}
	CTR_TEST_CHECK(sawLip && sawMiddle, "the ramp-order regression checks both a real lip and a normal corner");
	for (int i = 0; i < s_roadNetwork->numEdges; i++)
	{
		const VehAIRoadEdge *edge = &s_roadNetwork->edges[i];
		if (edge->kind != ROAD_RAMP || edge->a.x != -4460 || edge->a.z != 300)
		{
			continue;
		}
		struct Driver launched = {.kartState = KS_NORMAL, .collisionFlags = DRIVER_COLL_FLAG_GROUNDED, .speedApprox = -32000,
		                          .const_Speed_ClassStat = 11000, .angle = ANG_PI / 2, .clockReceive = 10};
		launched.drivingAI.roadPhase = ROAD_APPROACH;
		launched.drivingAI.roadLink = i + 1;
		Vec3 takeoff, landing;
		VehAIRoad_LinkPoints(&launched, edge, &takeoff, &landing);
		const Vec3 position = {takeoff.x - 100, takeoff.y, takeoff.z + 320};
		launched.posCurr = (Vec3){position.x * 256, position.y * 256, position.z * 256};
		launched.posPrev = launched.posCurr;
		launched.posPrev.x -= 128 * 256;
		s_rampLip = true;
		const VehAIRoadPlan mandatory = VehAIRoad_Link(&launched, position, edge->source, 600, DIFFICULTY_ULTRA_HARD);
		CTR_TEST_CHECK(mandatory.hop && launched.drivingAI.roadPhase == ROAD_FLIGHT,
		               "a compulsory lip still requests a real hop after a clock or super-pad speed-field wrap");
		CTR_TEST_CHECK(launched.speedApprox == -32000 && launched.clockReceive == 10 && launched.reserves == 0,
		               "required-jump intent changes no speed, item effect or reserves");
		launched.drivingAI.roadPhase = ROAD_ALIGN;
		launched.drivingAI.roadAirborne = 0;
		launched.collisionFlags = 0;
		launched.jump_CooldownMS = 100;
		const VehAIRoadPlan airborne = VehAIRoad_Link(&launched, (Vec3){takeoff.x + 100, takeoff.y + 100, takeoff.z}, -1, 600, DIFFICULTY_ULTRA_HARD);
		CTR_TEST_CHECK(airborne.active && launched.drivingAI.roadPhase == ROAD_FLIGHT && airborne.target.x > takeoff.x + 100,
		               "an already launched required jump continues toward its landing instead of returning to its takeoff");
		s_rampLip = false;
		break;
	}
	s_roadNetwork = &s_road_polar_pass;
	struct Driver longFlight = {0};
	longFlight.kartState = KS_NORMAL;
	longFlight.speedApprox = 20000;
	longFlight.drivingAI.roadPhase = ROAD_FLIGHT;
	int nextIsland = -1;
	for (int i = 0; i < s_roadNetwork->numAreas; i++)
	{
		if (s_roadNetwork->areas[i].quad == 553)
		{
			nextIsland = i;
		}
	}
	for (int i = 0; i < s_roadNetwork->numEdges; i++)
	{
		const VehAIRoadEdge *edge = &s_roadNetwork->edges[i];
		if (edge->kind == ROAD_RAMP && s_roadNetwork->areas[edge->source].quad == 597)
		{
			longFlight.drivingAI.roadLink = i + 1;
		}
	}
	const Vec3 pastLanding = {5350, 240, -7800};
	VehAIRoadPlan longFlightPlan = VehAIRoad_Link(&longFlight, pastLanding, nextIsland, 600, DIFFICULTY_ULTRA_HARD);
	CTR_TEST_CHECK(longFlightPlan.active && longFlightPlan.target.z > pastLanding.z,
	               "a fast ramp flight that clears an extra island continues forward instead of steering back at its nominal landing");
	CTR_TEST_CHECK_EQ(longFlight.speedApprox, 20000, "flight replanning never changes the actual speed");
	VehAIRoadNetwork distantShortcut = s_road_polar_pass;
	distantShortcut.jumpFirst = 110;
	distantShortcut.jumpLast = 116;
	s_roadNetwork = &distantShortcut;
	longFlightPlan = VehAIRoad_Link(&longFlight, pastLanding, nextIsland, 600, DIFFICULTY_ULTRA_HARD);
	CTR_TEST_CHECK(longFlightPlan.active && longFlightPlan.target.z > pastLanding.z,
	               "a shortcut region later in the lap cannot hijack the exit of a required island jump");
	s_roadNetwork = &s_road_tiger_temple;
	s_roadFastTerrain = false;
	CTR_TEST_CHECK(s_roadNetwork->distance[72 * s_roadNetwork->checkpointCount + 80] == 1,
	               "Tiger Temple follows the real checkpoint branch from 72 to 80 instead of entering the shortcut backward");
	int entrance = -1;
	for (int i = 0; i < s_roadNetwork->numAreas; i++)
	{
		if (s_roadNetwork->areas[i].quad == 422)
		{
			entrance = i;
		}
	}
	for (int gates = 0; gates < 2; gates++)
	{
		s_roadGateOpen = gates;
		int node = entrance;
		bool crossed = false;
		for (int step = 0; node >= 0 && step < s_roadNetwork->numAreas; step++)
		{
			const int edge = VehAIRoad_Flow(82, node);
			if (edge == ROAD_NONE)
			{
				break;
			}
			crossed |= s_roadNetwork->edges[edge].kind == ROAD_GATE;
			node = s_roadNetwork->edges[edge].to;
		}
		CTR_TEST_CHECK(crossed == (gates != 0), "Tiger's shortcut is selected only while its door is open");
	}
	CTR_TEST_SECTION("Breakable shortcuts consume ordinary item intent and confirm actual opening");
	s_roadAvailable = true;
	s_roadGate = (RBTeethObservation){.available = true, .position = {10701, -772, 5819}};
	struct Driver gateDriver = {0};
	gateDriver.checkpoint.currentIndex = 53;
	gateDriver.const_Speed_ClassStat = 10000;
	gateDriver.speedApprox = 12000;
	const Vec3 gateApproach = VehAIRoad_Vector(s_roadNetwork->areas[entrance].center);
	VehAIRoadPlan gatePlan = VehAIRoad_Plan(&gateDriver, gateApproach, 600, DIFFICULTY_ULTRA_HARD, false);
	CTR_TEST_CHECK(gatePlan.active && !gatePlan.breakable, "without a usable item the closed-door detour remains selected");
	gatePlan = VehAIRoad_Plan(&gateDriver, gateApproach, 600, DIFFICULTY_ULTRA_HARD, true);
	CTR_TEST_CHECK(gatePlan.active && gatePlan.breakable && gateDriver.drivingAI.roadPhase == ROAD_INTERACT,
	               "a suitable earned item admits a bounded approach to the closed gate");
	gateDriver.speedApprox = 0;
	gatePlan = VehAIRoad_Plan(&gateDriver, gateApproach, 600, DIFFICULTY_ULTRA_HARD, false);
	CTR_TEST_CHECK(gatePlan.wait && !gatePlan.brake && gatePlan.breakable, "after firing, a stopped kart waits without reversing or assuming the gate opened");
	gateDriver.actionsFlagSet |= ACTION_MASK_WEAPON;
	gatePlan = VehAIRoad_Plan(&gateDriver, gateApproach, 600, DIFFICULTY_ULTRA_HARD, true);
	CTR_TEST_CHECK(!gatePlan.wait && !gatePlan.brake, "an active mask approaches far enough to open the door by normal contact");
	gateDriver.actionsFlagSet &= ~ACTION_MASK_WEAPON;
	s_roadGate.open = true;
	gatePlan = VehAIRoad_Plan(&gateDriver, gateApproach, 600, DIFFICULTY_ULTRA_HARD, false);
	CTR_TEST_CHECK(gatePlan.active && !gatePlan.breakable && !gateDriver.drivingAI.roadPhase,
	               "actual door opening releases the kart into the connected shortcut");
	s_roadGate.open = false;
	gatePlan = VehAIRoad_Plan(&gateDriver, gateApproach, 600, DIFFICULTY_ULTRA_HARD, true);
	struct Driver missed = gateDriver;
	missed.drivingAI.roadTicks = ROAD_GATE_SHOT_GRACE;
	VehAIRoadPlan miss = VehAIRoad_Plan(&missed, gateApproach, 600, DIFFICULTY_ULTRA_HARD, false);
	CTR_TEST_CHECK(!miss.active && missed.drivingAI.roadCooldown, "no prolonged wait after a spent gate shot misses");
	gateDriver.drivingAI.roadTicks = ROAD_LINK_TIMEOUT;
	gatePlan = VehAIRoad_Plan(&gateDriver, gateApproach, 600, DIFFICULTY_ULTRA_HARD, false);
	CTR_TEST_CHECK(!gatePlan.active && gateDriver.drivingAI.roadCooldown > 0, "an unsuccessful gate attempt times out and yields to ordinary route recovery");
	gateDriver = (struct Driver){.heldItemID = HELD_ITEM_BOMB_1X};
	CTR_TEST_CHECK(VehAI_CanBreakGate(&gateDriver) && VehAI_BreakGateAction(&gateDriver, (Vec3){0, 0, 1000}) == BTN_CIRCLE,
	               "an aligned bowling bomb uses the normal fire button");
	gateDriver.heldItemID = HELD_ITEM_POTION;
	CTR_TEST_CHECK(VehAI_BreakGateAction(&gateDriver, (Vec3){0, 0, 500}) == (BTN_CIRCLE | BTN_UP), "a potion uses the player's forward throw");
	gateDriver.heldItemID = HELD_ITEM_TNT;
	CTR_TEST_CHECK(!VehAI_CanBreakGate(&gateDriver), "a backward TNT drop is not misrepresented as a forward gate shot");
	gateDriver.heldItemID = HELD_ITEM_BOMB_1X;
	s_shotBlocked = true;
	CTR_TEST_CHECK(!VehAI_BreakGateAction(&gateDriver, (Vec3){0, 0, 1000}), "a wall blocks a tempting gate shot");
	s_shotBlocked = false;
	s_roadGate = (RBTeethObservation){0};
	CTR_TEST_SECTION("New jump approaches budget actual speed and rough landing exits");
	s_roadNetwork = &s_road_blizzard_bluff;
	data.MetaDataTerrain[TERRAIN_SNOW].speedMultiplier = 180;
	int river = 0;
	while (river < s_roadNetwork->numAreas && s_roadNetwork->areas[river].quad != 465)
	{
		river++;
	}
	struct Driver riverDriver = {.const_Speed_ClassStat = 10000, .speedApprox = 10000};
	const Vec3 riverPosition = VehAIRoad_Vector(s_roadNetwork->areas[river].center);
	s_offroadReady = true;
	CTR_TEST_CHECK(!VehAIRoad_CanReachJump(&riverDriver, river, riverPosition), "a river approach below its required speed remains on the ordinary road");
	riverDriver.speedApprox = 17400; // Above the surveyed lip threshold of 17200.
	s_offroadReady = false;
	CTR_TEST_CHECK(!VehAIRoad_CanReachJump(&riverDriver, river, riverPosition), "speed alone does not fund a shortcut's rough landing");
	s_offroadReady = true;
	CTR_TEST_CHECK(!VehAIRoad_CanReachJump(&riverDriver, river, riverPosition),
	               "a fast instant without reserves cannot fund an expert river-jump approach below its required cruise speed");
	riverDriver.reserves = 4000;
	CTR_TEST_CHECK(VehAIRoad_CanReachJump(&riverDriver, river, riverPosition), "earned speed and reserves admit the route through its firm-road exit");
	s_jumpUnreachable = true;
	CTR_TEST_CHECK(!VehAIRoad_CanReachJump(&riverDriver, river, riverPosition), "reserves cannot substitute for enough flight height to reach the landing");
	s_jumpUnreachable = false;
	s_offroadReady = false;
	CTR_TEST_SECTION("Off-road cuts require earned momentum and a route to firm ground");
	data.MetaDataTerrain[TERRAIN_DIRT].speedMultiplier = 140;
	s_roadNetwork = &s_road_roo_tubes;
	s_roadGateOpen = false;
	int approachArea = -1;
	for (int i = 0; i < s_roadNetwork->numAreas; i++)
	{
		if (s_roadNetwork->areas[i].checkpoint == 65 && s_roadNetwork->areas[i].terrain == TERRAIN_ASPHALT)
		{
			approachArea = i;
			break;
		}
	}
	CTR_TEST_CHECK(approachArea >= 0, "Roo's shortcut has a firm-ground approach before its dirt");
	if (approachArea >= 0)
	{
		const int goal = VehAIRoad_Goal(65);
		s_offroadReady = false;
		CTR_TEST_CHECK(!VehAIRoad_FastTerrain(&driver, approachArea, goal), "an unprepared racer keeps the road route");
		s_offroadReady = true;
		CTR_TEST_CHECK(VehAIRoad_FastTerrain(&driver, approachArea, goal), "the shortcut budget continues past a goal inside dirt to the actual road exit");
		s_offroadReady = false;
	}
	for (int i = 0; i < s_roadNetwork->numAreas; i++)
	{
		if (s_roadNetwork->areas[i].quad == 411)
		{
			CTR_TEST_CHECK(!VehAIRoad_FastTerrain(&driver, i, VehAIRoad_Goal(68)),
			               "being knocked onto dirt does not admit an unfunded continuation through more off road");
		}
	}
	struct Driver hopper = {0};
	hopper.const_Speed_ClassStat = 10000;
	hopper.speedApprox = 15000;
	hopper.collisionFlags = DRIVER_COLL_FLAG_GROUNDED;
	s_terrainScale = 140;
	s_offroadReady = false;
	CTR_TEST_CHECK(!VehAI_TerrainHop(&hopper, (Vec3){0, 0, 600}, 0), "off-road hopping is not requested without an affordable boost");
	s_offroadReady = true;
	CTR_TEST_CHECK(VehAI_TerrainHop(&hopper, (Vec3){0, 0, 600}, 0) && (hopper.drivingAI.held & BTN_L1),
	               "a clear boosted approach uses the normal hop button to carry momentum over rough ground");
	hopper.collisionFlags = 0;
	CTR_TEST_CHECK(!VehAI_TerrainHop(&hopper, (Vec3){0, 0, 600}, 0), "terrain planning cannot add an air jump");
	s_offroadReady = false;
	s_terrainScale = 256;
	s_roadNetwork = &s_road_coco_park;
	s_roadGateOpen = false;
	s_roadAvailable = true;
	for (int skill = DIFFICULTY_EASY; skill < DIFFICULTY_COUNT; skill++)
	{
		struct Driver racer = {0};
		racer.checkpoint.currentIndex = s_roadNetwork->areas[0].checkpoint;
		const VehAIRoadPlan plan = VehAIRoad_Plan(&racer, VehAIRoad_Vector(s_roadNetwork->areas[0].center), 400, skill, false);
		CTR_TEST_CHECK(plan.active && !plan.hop, "all difficulty tiers use the connected floor network without granting a jump or boost");
	}
	CTR_TEST_CHECK(VehAIRoad_Locate((Vec3){0}, 255) < 0, "an unassigned checkpoint cannot index outside a track's course table");
	s_roadAvailable = false;
	s_roadNetwork = &s_road_crash_cove;
}

static void TestIndependentArcadeCuts(void)
{
	const VehAIRaceProfile saved = sdata->raceOpponents.slots[0];
	struct Driver racer = {.speedApprox = 15000, .const_Speed_ClassStat = 12000};
	racer.drivingAI.abilitiesReady = true;
	racer.drivingAI.abilities.shortcuts = 100;
	racer.drivingAI.style = (VehAIStyle){.enabled = true, .shortcutIntent = 50};
	racer.drivingAI.decisionRng = 31919;
	const int first = VehAIRoad_JumpSector(50, 0), next = VehAIRoad_JumpSector(78, 0);
	int firstOnly = 0, nextOnly = 0;
	bool repeatable = true;
	for (u32 seed = 1; seed <= 512; ++seed)
	{
		racer.drivingAI.personaSeed = sdata->raceOpponents.slots[0].raceSeed = seed;
		const bool a = VehAIRoad_CanChoose(&racer, DIFFICULTY_HARD, first);
		const bool b = VehAIRoad_CanChoose(&racer, DIFFICULTY_HARD, next);
		firstOnly += a && !b;
		nextOnly += b && !a;
		repeatable &= a == VehAIRoad_CanChoose(&racer, DIFFICULTY_HARD, VehAIRoad_JumpSector(52, 0)) &&
		              b == VehAIRoad_CanChoose(&racer, DIFFICULTY_HARD, VehAIRoad_JumpSector(75, 0));
	}
	CTR_TEST_CHECK(first != next && firstOnly > 60 && nextOnly > 60,
	               "Arcade drivers can decline either shortcut without declining the other");
	CTR_TEST_CHECK(repeatable && racer.drivingAI.decisionRng == 31919,
	               "one choice per approach, independent of frame count and the item stream");
	sdata->raceOpponents.slots[0] = saved;
}

static void TestExpertJumpLinks(void)
{
	CTR_TEST_SECTION("Turning jumps use reviewed takeoff directions and independent opportunities");
	s_roadNetwork = &s_road_papu_pyramid;
	CTR_TEST_CHECK(VehAIRoad_JumpSector(50, 0) && VehAIRoad_JumpSector(78, 0) && !VehAIRoad_JumpSector(65, 0),
	               "separate shortcuts have distinct approach windows with normal road between them");
	TestIndependentArcadeCuts();
	struct Driver racer = {.kartState = KS_NORMAL, .speedApprox = 19000, .const_Speed_ClassStat = 13140,
	                       .collisionFlags = DRIVER_COLL_FLAG_GROUNDED};
	const VehAIRoadEdge *gate = NULL;
	for (int i = 0; i < s_roadNetwork->numEdges; i++)
	{
		if (s_roadNetwork->edges[i].launchAtGate)
		{
			gate = &s_roadNetwork->edges[i];
			racer.drivingAI.roadLink = i + 1;
			break;
		}
	}
	CTR_TEST_CHECK(gate != NULL, "Papu's final intended jump has a reviewed early takeoff gate");
	if (gate)
	{
		Vec3 takeoff, landing;
		VehAIRoad_LinkPoints(&racer, gate, &takeoff, &landing);
		const Vec3 axis = VehAIRoad_LaunchVector(gate, takeoff, landing);
		racer.angle = ratan2(axis.x, axis.z);
		racer.drivingAI.roadPhase = ROAD_APPROACH;
		s_rampLip = false;
		const Vec3 before = {takeoff.x + 80, takeoff.y, takeoff.z + 80};
		CTR_TEST_CHECK(!VehAIRoad_Link(&racer, before, gate->source, 700, DIFFICULTY_ULTRA_HARD).hop,
		               "an early wall jump waits until its reviewed gate instead of launching short");
		struct Driver displaced = racer;
		const Vec3 besideGate = {takeoff.x + 100, takeoff.y, takeoff.z - 100};
		const VehAIRoadPlan unsafeGate = VehAIRoad_Link(&displaced, besideGate, gate->source, 700, DIFFICULTY_ULTRA_HARD);
		CTR_TEST_CHECK(!unsafeGate.hop && !displaced.drivingAI.roadPhase,
		               "a wall-clearance jump aborts an off-axis crossing rather than hopping into the adjacent wall");
		struct Driver crossing = racer;
		const Vec3 nearGate = {takeoff.x + 45, takeoff.y, takeoff.z + 45};
		CTR_TEST_CHECK(VehAIRoad_Link(&crossing, nearGate, gate->source, 700, DIFFICULTY_ULTRA_HARD).hop,
		               "a fast crossing accounts for collision movement before the shared jump stage");
		const struct Driver physics = racer;
		CTR_TEST_CHECK(VehAIRoad_Link(&racer, takeoff, gate->source, 700, DIFFICULTY_ULTRA_HARD).hop,
		               "an authored wall-clearance gate can request an ordinary hop before the geometric crest");
		CTR_TEST_CHECK(racer.posCurr.x == physics.posCurr.x && racer.speedApprox == physics.speedApprox && racer.reserves == physics.reserves,
		               "launch decisions neither move the racer nor grant the missing speed or boost");
		racer.collisionFlags = 0;
		const Vec3 mid = VehAIRoad_Lerp(takeoff, landing, .35f);
		const VehAIRoadPlan flight = VehAIRoad_Link(&racer, mid, -1, 700, DIFFICULTY_ULTRA_HARD);
		CTR_TEST_CHECK(flight.target.z < mid.z && flight.target.x > landing.x - 200,
		               "the curved flight turns toward the narrow landing before overshooting its side");
	}
	// Leaving one approach unlocks another opportunity without changing lap or physics.
	s_roadAvailable = true;
	racer.drivingAI.roadPhase = racer.drivingAI.roadLink = 0;
	racer.drivingAI.roadAttemptLap = 1;
	for (int node = 0; node < s_roadNetwork->numAreas; node++)
	{
		if (s_roadNetwork->areas[node].checkpoint == 65)
		{
			racer.checkpoint.currentIndex = 65;
			VehAIRoad_Plan(&racer, VehAIRoad_Vector(s_roadNetwork->areas[node].center), 500, DIFFICULTY_ULTRA_HARD, false);
			break;
		}
	}
	CTR_TEST_CHECK_EQ(racer.drivingAI.roadAttemptLap, 0, "the pillar's outcome cannot suppress the final shortcut in the same lap");
	s_roadNetwork = &s_road_polar_pass;
	bool wallJump = false;
	for (int edge = 0; edge < s_roadNetwork->numEdges; edge++)
	{
		const VehAIRoadEdge *link = &s_roadNetwork->edges[edge];
		if (link->kind == ROAD_JUMP)
		{
			const Vec3 axis = VehAIRoad_LaunchVector(link, VehAIRoad_Vector(link->a), VehAIRoad_Vector(link->b));
			wallJump = s_roadNetwork->areas[link->source].quad == 2180 && s_roadNetwork->areas[link->to].quad == 2202 && axis.x < 0 && abs(axis.z) < abs(axis.x) / 3;
		}
	}
	CTR_TEST_CHECK(wallJump, "Polar's intended wall jump launches along the rising ramp before turning toward the landing");
	CTR_TEST_SECTION("Missed optional gates retain their connected ordinary ramp landing");
	s_roadNetwork = &s_road_crash_cove;
	for (int i = 0; i < s_roadNetwork->numEdges; i++)
	{
		if (s_roadNetwork->edges[i].kind == ROAD_JUMP)
		{
			CTR_TEST_CHECK(VehAIRoad_FallbackEdge(&s_roadNetwork->edges[i]) < 0,
			               "a curved bank without a shared ordinary ramp keeps its normal alignment policy");
		}
	}
	s_roadNetwork = &s_road_hot_air_skyway;
	for (int i = 0; i < s_roadNetwork->numEdges; i++)
	{
		const VehAIRoadEdge *jump = &s_roadNetwork->edges[i];
		if (jump->kind != ROAD_JUMP)
		{
			continue;
		}
		struct Driver pilot = {.kartState = KS_NORMAL, .speedApprox = 25000, .const_Speed_ClassStat = 13000,
		                       .collisionFlags = DRIVER_COLL_FLAG_GROUNDED};
		pilot.drivingAI.roadLink = i + 1;
		pilot.drivingAI.roadPhase = ROAD_APPROACH;
		pilot.angle = ratan2(jump->launch.x, jump->launch.z);
		Vec3 takeoff, landing;
		VehAIRoad_LinkPoints(&pilot, jump, &takeoff, &landing);
		const Vec3 offAxis = {takeoff.x + 50, takeoff.y, takeoff.z + 160};
		const VehAIRoadPlan fallback = VehAIRoad_Link(&pilot, offAxis, jump->source, 700, DIFFICULTY_ULTRA_HARD);
		CTR_TEST_CHECK(fallback.active && fallback.committed && pilot.drivingAI.roadLink &&
		               s_roadNetwork->edges[pilot.drivingAI.roadLink - 1].kind == ROAD_RAMP,
		               "an off-axis shortcut retains the main landing instead of reverting to ground navigation above a gap");
		CTR_TEST_CHECK(!pilot.drivingAI.shortcutAttempts && pilot.drivingAI.shortcutAborts == 1 && pilot.speedApprox == 25000,
		               "fallback is an abandoned opportunity, never a shortcut success or a speed grant");
		pilot.drivingAI.roadLink = i + 1;
		pilot.drivingAI.roadPhase = ROAD_FLIGHT;
		pilot.collisionFlags = 0;
		pilot.kartState = KS_BLASTED;
		const VehAIRoadPlan damagedFlight = VehAIRoad_Link(&pilot, VehAIRoad_Lerp(takeoff, landing, .5f), -1, 700, DIFFICULTY_ULTRA_HARD);
		CTR_TEST_CHECK(damagedFlight.active && pilot.drivingAI.roadPhase == ROAD_FLIGHT && pilot.kartState == KS_BLASTED,
		               "an airborne item hit retains landing intent without cancelling the real damage state");
	}
	CTR_TEST_SECTION("Race forks stay committed and never alter kart physics");
	const VehAIRoadNetwork *splitTracks[] = {&s_road_dingo_canyon, &s_road_polar_pass};
	for (int track = 0; track < len(splitTracks); track++)
	{
		s_roadNetwork = splitTracks[track];
		for (int group = 0; group < s_roadNetwork->splitCount; group++)
		{
			const VehAIRoadSplit *split = &s_roadNetwork->splits[group];
			int start = 0;
			while (s_roadNetwork->areas[start].checkpoint != split->entries[0]) { start++; }
			const Vec3 position = VehAIRoad_Vector(s_roadNetwork->areas[start].center);
			int chosen[2] = {0};
			for (int seed = 1; seed <= 64; seed++)
			{
				struct Driver pilot = {.speedApprox = 12345, .reserves = 1234, .kartState = KS_NORMAL};
				pilot.drivingAI.personaSeed = seed;
				s_roadRaceChoices = true;
				VehAIRoad_ChooseSplit(&pilot, start, position, DIFFICULTY_ULTRA_HARD);
				const VehAIRoadChoiceState picked = pilot.drivingAI.routeChoice;
				chosen[picked.option]++;
				CTR_TEST_CHECK(picked.active && picked.index == group + 1, "only a real entrance admits a branch choice");
				VehAIRoad_ChooseSplit(&pilot, start, position, DIFFICULTY_ULTRA_HARD);
				CTR_TEST_CHECK(pilot.drivingAI.routeChoice.option == picked.option, "traffic replanning cannot reroll an already committed fork");
				int node = start;
				bool visitedGate = false, reachedJoin = false;
				for (int step = 0; step < s_roadNetwork->numAreas; step++)
				{
					const int cp = s_roadNetwork->areas[node].checkpoint;
					visitedGate |= cp == split->gates[picked.option];
					if (cp == split->joins[picked.option]) { reachedJoin = true; break; }
					const int edge = VehAIRoad_Flow(VehAIRoad_Goal(cp), node);
					if (edge == ROAD_NONE) { break; }
					node = s_roadNetwork->edges[edge].to;
				}
				CTR_TEST_CHECK(visitedGate && reachedJoin, "selected normal branch reaches its own gate and rejoin without circling the lap");
				CTR_TEST_CHECK(pilot.speedApprox == 12345 && pilot.reserves == 1234, "route choices cannot grant speed or reserves");
				s_roadRaceChoices = false;
				VehAIRoad_ChooseSplit(&pilot, start, position, DIFFICULTY_ULTRA_HARD);
				CTR_TEST_CHECK(!pilot.drivingAI.routeChoice.active && !s_roadSplit, "Time Trial keeps normal pace routing even after restoring race intent");
			}
			CTR_TEST_CHECK(chosen[0] > 0 && chosen[1] > 0, "even expert races admit both affordable normal-road options across personalities");
		}
	}
	s_roadSplit = NULL;
	s_roadRaceChoices = false;
	s_roadNetwork = &s_road_crash_cove;
	s_roadAvailable = false;
}
