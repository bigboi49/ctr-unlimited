static void TestManoeuvrePlanner(void)
{
	CTR_TEST_SECTION("Whole-corner plans respect resolved engines and actual road space");
	struct Driver driver = {.kartState = KS_NORMAL, .speedApprox = 14000, .reserves = 3000, .fireSpeedCap = 16000,
	                        .const_Speed_ClassStat = 11000, .const_TurnRate = 28, .const_Accel_ClassStat = 400,
	                        .const_Accel_Reserves = 600, .const_BrakeFriction = 500, .collisionFlags = DRIVER_COLL_FLAG_GROUNDED};
	{
		struct Driver approach = driver;
		const Vec3 start = {0, 0, 0}, end = {0, 0, 1024}, entry = {1200, 0, -600};
		approach.angle = ANG_PI + ANG_PI / 2;
		approach.velocity.x = -65 * 256;
		CTR_TEST_CHECK(VehAIManoeuvre_ExitBrake(&approach, entry, start, end, 230), "brake for projected exit overshoot");
		CTR_TEST_CHECK(!VehAIManoeuvre_ExitBrake(&approach, entry, start, end, 3000), "wide exit leaves room to turn");
		approach.angle = 0;
		CTR_TEST_CHECK(!VehAIManoeuvre_ExitBrake(&approach, entry, start, end, 230), "drive out once facing down the exit");
		approach.angle = ANG_PI + ANG_PI / 2;
		approach.collisionFlags = 0;
		CTR_TEST_CHECK(!VehAIManoeuvre_ExitBrake(&approach, entry, start, end, 230), "do not brake mid-flight");
	}
	struct Driver boosted = driver;
	boosted.speedApprox = (s16)34000;
	boosted.velocity.z = 34000;
	boosted.const_TurnInputDelay = 2000;
	const struct Driver unchangedBoosted = boosted;
	CTR_TEST_CHECK(VehAI_ForwardSpeed(&boosted) == 34000, "wrapped forward super-pad speed remains forward in AI perception");
	CTR_TEST_CHECK(VehAIManoeuvre_Capability(&boosted).speed > 130, "a wrapped speed cannot collapse the manoeuvre preview to walking pace");
	CTR_TEST_CHECK(VehAIManoeuvre_Steer(&boosted, (Vec3){0}, (Vec3){600, 0, 1200}) < 128 &&
	               VehAIManoeuvre_Steer(&boosted, (Vec3){0}, (Vec3){-600, 0, 1200}) > 128,
	               "super-pad approach steering still corrects toward either side of the target");
	CTR_TEST_CHECK(!memcmp(&boosted, &unchangedBoosted, sizeof(boosted)), "speed unwrapping never mutates player physics fields");
	boosted.speedApprox = -3000;
	boosted.velocity.z = -3000;
	CTR_TEST_CHECK(VehAI_ForwardSpeed(&boosted) == -3000, "genuine backward travel is not mistaken for a wrapped boost");
	VehAIRoadPlan road = {.active = true, .manoeuvres = true, .pathCount = 3, .path = {{0, 0, 0}, {0, 0, 1300}, {1400, 0, 2300}}};
	Vec3 curve[VEH_AI_MANOEUVRE_POINTS];
	for (int i = 0; i < VEH_AI_MANOEUVRE_POINTS; i++)
	{
		curve[i] = VehAIManoeuvre_Along(road.path, road.pathCount, i * 280);
	}
	float limits[VEH_AI_MANOEUVRE_POINTS], strongLimits[VEH_AI_MANOEUVRE_POINTS];
	const float ordinary = VehAIManoeuvre_Profile(&driver, curve, limits, false);
	driver.const_TurnRate = 42;
	const float stronger = VehAIManoeuvre_Profile(&driver, curve, strongLimits, false);
	CTR_TEST_CHECK(stronger < ordinary && strongLimits[4] > limits[4], "a higher-turning engine can carry more speed through the same bend");
	struct Driver entry = driver;
	entry.velocity.z = entry.speedApprox;
	VehAIManoeuvre_Profile(&entry, curve, limits, false);
	const float alignedEntry = limits[0];
	entry.velocity.z = 0;
	entry.velocity.x = entry.speedApprox;
	const struct Driver unchangedEntry = entry;
	VehAIManoeuvre_Profile(&entry, curve, limits, false);
	CTR_TEST_CHECK(limits[0] < alignedEntry, "sideways entry momentum requires a real turn before following a straight target");
	float rounded[VEH_AI_MANOEUVRE_POINTS];
	VehAIManoeuvre_Profile(&entry, curve, rounded, true);
	CTR_TEST_CHECK(rounded[0] >= limits[0] && rounded[0] < alignedEntry,
	               "a rounded entry still respects incoming sideways velocity");
	for (int i = 1; i < VEH_AI_MANOEUVRE_POINTS; ++i)
	{
		CTR_TEST_CHECK(rounded[i] == limits[i], "rounding leaves downstream braking limits unchanged");
	}
	CTR_TEST_CHECK(!memcmp(&entry, &unchangedEntry, sizeof(entry)), "entry correction plans braking without editing velocity or reserves");
	driver.reserves = 0;
	driver.speedApprox = 3000;
	driver.const_Accel_ClassStat = 250;
	const float slowAcceleration = VehAIManoeuvre_Profile(&driver, curve, limits, false);
	driver.const_Accel_ClassStat = 600;
	CTR_TEST_CHECK(VehAIManoeuvre_Profile(&driver, curve, limits, false) < slowAcceleration, "a stronger accelerator recovers exit speed sooner without changing its top speed");
	driver.speedApprox = 14000;
	driver.reserves = 3000;
	const Vec3 physicalPosition = driver.posCurr;
	struct Driver expected = driver;
	const VehAIManoeuvrePlan plan = VehAIManoeuvre_Update(&driver, (Vec3){0}, 650, &road);
	CTR_TEST_CHECK(plan.active && driver.drivingAI.manoeuvre.count == VEH_AI_MANOEUVRE_POINTS, "the complete supported corner produces bounded cached intent");
	CTR_TEST_CHECK(driver.speedApprox == 14000 && driver.reserves == 3000 && !memcmp(&physicalPosition, &driver.posCurr, sizeof(physicalPosition)),
	               "planning cannot move the kart, grant speed, or award reserves");
	expected.drivingAI = driver.drivingAI;
	CTR_TEST_CHECK(!memcmp(&expected, &driver, sizeof(driver)), "every field outside AI intent remains unchanged by planning");
	struct Driver exiting = driver;
	VehAIManoeuvreState *exitState = &exiting.drivingAI.manoeuvre;
	exitState->count = 3;
	exitState->ticks = 6;
	for (int i = 0; i < 3; i++)
	{
		exitState->points[i][0] = exitState->points[i][1] = 0;
		exitState->points[i][2] = i * 1000;
	}
	exitState->speeds[0] = 6000;
	exitState->speeds[1] = 12000;
	exitState->speeds[2] = 16000;
	exiting.speedApprox = 8000;
	VehAIRoadPlan exitRoad = road;
	const VehAIManoeuvrePlan acceleratingExit = VehAIManoeuvre_Update(&exiting, (Vec3){0, 0, 500}, 400, &exitRoad);
	CTR_TEST_CHECK(acceleratingExit.active && !acceleratingExit.brake && acceleratingExit.speedLimit > 9000 && acceleratingExit.speedLimit < 10000,
	               "past the apex, speed guidance follows segment progress rather than braking to its old entry limit");
	CTR_TEST_CHECK(exiting.speedApprox == 8000 && exiting.reserves == driver.reserves,
	               "raising the exit target never accelerates the kart or awards reserves directly");
	const int attempts = driver.drivingAI.manoeuvre.planned;
	VehAIManoeuvre_Update(&driver, (Vec3){0, 0, 60}, 650, &road);
	CTR_TEST_CHECK(driver.drivingAI.manoeuvre.planned == attempts, "following a cached curve does not repeat the candidate search every tick");
	driver.collisionFlags = 0;
	driver.drivingAI.manoeuvre.ticks = 1;
	CTR_TEST_CHECK(VehAIManoeuvre_Update(&driver, (Vec3){0, 30, 70}, 650, &road).active && driver.drivingAI.manoeuvre.planned == attempts,
	               "an entry hop retains its supported landing curve without searching airborne geometry");
	driver.collisionFlags = DRIVER_COLL_FLAG_GROUNDED;
	driver.const_TurnRate = 30;
	VehAIManoeuvre_Update(&driver, (Vec3){0, 0, 80}, 650, &road);
	CTR_TEST_CHECK(driver.drivingAI.manoeuvre.planned == attempts + 1,
	               "changing the resolved engine invalidates the previous capability plan");
	s_corridorBlocked = true;
	CTR_TEST_CHECK(!VehAIManoeuvre_Update(&driver, (Vec3){0, 0, 120}, 650, &road).active, "a newly blocked immediate approach invalidates cached intent");
	s_corridorBlocked = false;
	s_exitBlocked = true;
	CTR_TEST_CHECK(!VehAIManoeuvre_Update(&driver, (Vec3){0}, 650, &road).active, "a locally open entry without a supported exit cannot become a selected manoeuvre");
	s_exitBlocked = false;
	road.committed = true;
	CTR_TEST_CHECK(!VehAIManoeuvre_Update(&driver, (Vec3){0}, 650, &road).active, "ground-curve smoothing cannot overwrite an approved jump commitment");
	road.committed = false;
	VehAI_SetAbilities(&driver, (VehAIAbilities){35, 35, 35, 35, 35, 35, 35, 35});
	CTR_TEST_CHECK(!VehAIManoeuvre_Update(&driver, (Vec3){0}, 650, &road).active, "the initial advanced-driving pilot preserves lower-skill driving behavior");
	VehAI_SetAbilities(&driver, (VehAIAbilities){100, 100, 100, 100, 100, 100, 100, 100});
	road.manoeuvres = true;
	VehAIManoeuvre_SetEnabled(false);
	CTR_TEST_CHECK(!VehAIManoeuvre_Update(&driver, (Vec3){0}, 650, &road).active && !VehAIRoad_Manoeuvres(),
	               "the comparison override disables both curve planning and its jump approach policy");
	VehAIManoeuvre_SetEnabled(true);
	struct Driver padDriver = driver;
	memset(&padDriver.drivingAI.manoeuvre, 0, sizeof(padDriver.drivingAI.manoeuvre));
	const VehAIRoadPlan padRoad = {.active = true, .manoeuvres = true, .pathCount = 2, .path = {{0, 0, 0}, {0, 0, 3000}}};
	s_boostFixture = true;
	CTR_TEST_CHECK(VehAIManoeuvre_Choose(&padDriver, &padRoad) && padDriver.drivingAI.manoeuvre.selected >= 2,
	               "a reachable boost pad can justify a small legal detour before candidate pruning");
	s_boostFixture = false;
	s_pickupFixture = true;
	memset(&padDriver.drivingAI.manoeuvre, 0, sizeof(padDriver.drivingAI.manoeuvre));
	CTR_TEST_CHECK(VehAIManoeuvre_Choose(&padDriver, &padRoad) && padDriver.drivingAI.manoeuvre.selected != 0,
	               "a nearby pickup can justify a supported small detour in the whole-corner planner");
	s_roadHalfWidth = 100;
	CTR_TEST_CHECK(VehAIManoeuvre_Choose(&padDriver, &padRoad) && padDriver.drivingAI.manoeuvre.selected == 0,
	               "pickup rewards never override the corridor clearance check");
	s_roadHalfWidth = 0;
	VehAIRoadPlan jumpRoad = padRoad;
	jumpRoad.committed = jumpRoad.preparing = true;
	const int pickupQueries = s_pickupQueries;
	VehAIManoeuvre_Choose(&padDriver, &jumpRoad);
	CTR_TEST_CHECK(s_pickupQueries == pickupQueries, "committed jump approaches do not request pickup detours");
	s_pickupFixture = false;
	driver.rotationSpinRate = 0;
	driver.simpTurnState = 0;
	driver.numFramesSpentSteering = 0;
	driver.const_TurnInputDelay = 2000;
	driver.const_SteerAccelTurnVelScale = 128;
	driver.const_SteerAccel_Stage1_MinSteer = 3072;
	driver.const_SteerAccel_Stage1_MaxSteer = 3072;
	driver.const_SteerAccelTurnVelScale = 0;
	const float unresistedCurve = VehAIManoeuvre_Profile(&driver, curve, limits, false);
	driver.const_SteerAccelTurnVelScale = 128;
	CTR_TEST_CHECK(VehAIManoeuvre_Profile(&driver, curve, limits, false) > unresistedCurve,
	               "ground resistance changes whole-corner feasibility before a high-speed ramp approach");
	const float groundTurn = VehAIManoeuvre_Heading(&driver, 1);
	driver.collisionFlags = 0;
	CTR_TEST_CHECK(VehAIManoeuvre_Heading(&driver, 1) > groundTurn,
	               "steering prediction distinguishes real airborne turning from ground steering resistance");
	driver.collisionFlags = DRIVER_COLL_FLAG_GROUNDED;
	driver.const_SteerAccel_Stage2_FirstFrame = 4;
	driver.const_SteerAccel_Stage2_FrameLength = 8;
	driver.const_SteerAccel_Stage4_FirstFrame = 64;
	driver.const_SteerAccelTurnVelLimit = 256;
	driver.numFramesSpentSteering = 64;
	driver.simpTurnState = 28;
	driver.rotationSpinRate = 28 * 256;
	driver.const_TurnInputDelay = 256;
	const float released = VehAIManoeuvre_Heading(&driver, 128);
	const float reversing = VehAIManoeuvre_Heading(&driver, 255);
	driver.const_SteerAccelTurnVelScale = 0;
	CTR_TEST_CHECK(released == VehAIManoeuvre_Heading(&driver, 128),
	               "releasing the stick removes steering resistance while residual spin decays normally");
	CTR_TEST_CHECK(reversing > VehAIManoeuvre_Heading(&driver, 255),
	               "reversing the stick accounts for residual rotation in the old direction before it turns back");
}
