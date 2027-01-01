#include <shared/ctr_test.h>
#include <common.h>
#include <math.h>
int rsin(int angle) { return (int)(sinf(angle * (6.28318530718f / 4096)) * 4096); }
int rcos(int angle) { return (int)(cosf(angle * (6.28318530718f / 4096)) * 4096); }
#include <game/Vehicle/VehAIWorld.h>
#include <game/CustomTrialTargets.h>
#include <game/231/RB_Teeth.h>

#include <game/twin-turbo/TwinTurbo.h>
TwinSession g_twin;
bool Twin_HumanRider(const struct Driver *d) { (void)d; return false; }
bool Twin_DriverItem(const struct Driver *d) { (void)d; return true; }
struct sData sdata_static;
struct Data data;
static bool s_pickupFixture;
static int s_pickupQueries;
static struct Instance s_pickupInstance;
NativeConfig g_config;
static struct GameTracker s_tracker;
static struct GamepadSystem s_pads;
static struct Driver s_drivers[RACE_FIELD_CONFIG_MAX_RACERS];
static struct Instance *s_instances[RACE_FIELD_CONFIG_MAX_RACERS];
static struct Thread s_threads[RACE_FIELD_CONFIG_MAX_RACERS];
static int s_stages[RACE_FIELD_CONFIG_MAX_RACERS];
static bool s_trafficFixture, s_corridorBlocked, s_rampLip, s_shotBlocked, s_exitBlocked, s_boostFixture;
static int s_roadHalfWidth;
static bool s_gateOpen;
static bool s_offroadReady;
static bool s_jumpUnreachable;
int VehPhysGeneral_GetBaseSpeed(struct Driver *driver) { return driver->const_Speed_ClassStat; }
bool VehAIWorld_CanMakeJump(const struct Driver *driver, Vec3 takeoff, Vec3 landing)
{
	(void)driver;
	(void)takeoff;
	(void)landing;
	return !s_jumpUnreachable;
}
static int s_terrainScale = 256;
bool VehAIWorld_CanCarryOffroad(const struct Driver *driver, float distance)
{
	(void)driver;
	(void)distance;
	return s_offroadReady;
}
static bool s_runoffMissing;
static int s_runoffLimit;
static int s_runoffChecks;
bool VehAIWorld_Supports(Vec3 point)
{
	++s_runoffChecks;
	return !s_runoffMissing && (!s_runoffLimit || point.z < s_runoffLimit);
}
int VehAIWorld_TerrainScale(Vec3 point)
{
	(void)point;
	return s_terrainScale;
}
RBTeethObservation RB_Teeth_Observe(Vec3 near)
{
	return (RBTeethObservation){.available = true, .open = s_gateOpen, .position = near};
}
void VehAIWorld_CacheFloor(bool enabled) { (void)enabled; }
void VehAIWorld_BeginFrame(struct GameTracker *game)
{
	(void)game;
}
static bool s_boxAhead, s_incomingShot, s_fruitAhead;
bool VehAIWorld_FruitAhead(const struct Driver *driver, int missing, int ticks)
{
	(void)driver;
	return s_fruitAhead && missing > 0 && ticks > 0;
}
bool VehAIWorld_IncomingShot(const struct Driver *driver)
{
	(void)driver;
	return s_incomingShot;
}
bool VehAIWorld_BoxAhead(const struct Driver *driver)
{
	(void)driver;
	return s_boxAhead;
}
VehAIPickup VehAIWorld_Pickup(const struct Driver *driver, const Vec3 *path, int count)
{
	(void)driver;
	s_pickupQueries++;
	return s_pickupFixture ? (VehAIPickup){.instance = &s_pickupInstance, .position = {240, 0, 1000}, .value = 6,
	                                     .length = path[count - 1].z, .along = 1000, .offset = {240, 0, 0}} : (VehAIPickup){0};
}
bool VehAIWorld_PickupCurve(VehAIPickup pickup, const Vec3 *base, int count, Vec3 *curve)
{
	if (!pickup.instance)
	{
		return false;
	}
	for (int i = 0; i < count; i++)
	{
		curve[i] = base[i];
		const float w = fmaxf(0, fminf(base[i].z / 1000.0f, (pickup.length - base[i].z) / (pickup.length - 1000)));
		curve[i].x += (int)(240 * w);
	}
	return true;
}
float VehAIWorld_PickupReward(const struct Driver *driver, VehAIPickup pickup, const Vec3 *path, int count)
{
	(void)driver;
	if (!pickup.instance || !s_pickupFixture)
	{
		return 0;
	}
	for (int i = 1; i < count; i++)
	{
		if (path[i - 1].z <= 1000 && path[i].z >= 1000 && path[i].z > path[i - 1].z)
		{
			const float t = (1000.0f - path[i - 1].z) / (path[i].z - path[i - 1].z);
			return fabsf(path[i - 1].x + (path[i].x - path[i - 1].x) * t - 240) <= 110 ? 6 : 0;
		}
	}
	return 0;
}
VehAIRisk VehAIWorld_Risk(const struct Driver *driver, Vec3 start, Vec3 end, int horizon)
{
	(void)driver;
	(void)start;
	(void)horizon;
	return (VehAIRisk){.cost = s_trafficFixture && abs(end.x) < 160 ? 60 : 0, .contactCost = s_trafficFixture && abs(end.x) < 160 ? 60 : 0, .imminent = false, .traffic = s_trafficFixture};
}
VehAIRisk VehAIWorld_RiskAt(const struct Driver *driver, Vec3 start, Vec3 end, int arrival, int horizon)
{
	(void)arrival;
	return VehAIWorld_Risk(driver, start, end, horizon);
}
int VehAIWorld_PatrolLane(const struct Driver *driver, const Vec3 *line, int count, int width, int spacing, int clearance)
{
	(void)driver; (void)line; (void)count; (void)width; (void)spacing; (void)clearance;
	return 0;
}
bool VehAIWorld_ClearCorridor(Vec3 start, Vec3 end)
{
	(void)start;
	(void)end;
	return !s_corridorBlocked && (!s_roadHalfWidth || abs(end.x) <= s_roadHalfWidth) && (!s_exitBlocked || end.z <= 700);
}
bool VehAIWorld_ClearSlideCorridor(Vec3 start, Vec3 end)
{
	return VehAIWorld_ClearCorridor(start, end);
}
bool VehAIWorld_RampLip(Vec3 position, Vec3 ahead)
{
	(void)position;
	(void)ahead;
	return s_rampLip;
}
bool VehAIWorld_RisingLip(Vec3 position, Vec3 ahead)
{
	return VehAIWorld_RampLip(position, ahead);
}
bool VehAIWorld_ClearJump(Vec3 start, Vec3 end)
{
	return VehAIWorld_ClearCorridor(start, end);
}
u32 VehAIWorld_BoostAt(Vec3 position)
{
	return s_boostFixture && position.x >= 80 ? COLL_STEP_TRIGGER_TURBO_PAD : 0;
}
bool VehAIWorld_ClearShot(Vec3 start, Vec3 end)
{
	(void)start;
	(void)end;
	return !s_shotBlocked;
}
#include <game/MixRNG/RngDeadCoed.c>
#include <game/Vehicle/VehCalc.c>
#include <game/Vehicle/VehPhysJoystick.c>

// The controller is exercised against route fixtures. Vehicle integration is
// checked by full native races; these doubles cannot move or boost a kart.
struct Thread *PROC_BirthWithObject(ThreadFlags flags, void *tick, const char *name, struct Thread *relative)
{
	(void)flags;
	(void)tick;
	(void)name;
	(void)relative;
	CtrTest_Bail("route fixtures must not spawn extra karts");
	return NULL;
}
void VehBirth_NonGhost(struct Thread *thread, int index)
{
	(void)thread;
	(void)index;
}
void VehBirth_TeleportSelf(struct Driver *driver, u32 flags, int y)
{
	(void)driver;
	(void)flags;
	(void)y;
}
bool Chaos_ShouldFreezeThread(const struct Thread *thread)
{
	return (thread->flags & THREAD_FLAG_DEAD) != 0;
}
enum ChaosAudioOwner Chaos_SetThreadAudio(const struct Thread *thread)
{
	(void)thread;
	return 0;
}
enum ChaosAudioOwner Chaos_SetAudioOwner(enum ChaosAudioOwner owner)
{
	return owner;
}
void VehPickupItem_ShootOnCirclePress(struct Driver *driver)
{
	(void)driver;
}
void UI_UpdateHiddenDriver(struct Driver *driver)
{
	(void)driver;
}
void RB_Player_ModifyWumpa(struct Driver *driver, int amount)
{
	driver->numWumpas += amount;
}
int ratan2(int y, int x)
{
	return (int)(atan2((double)y, (double)x) * 4096.0 / (2.0 * 3.141592653589793));
}
int Chaos_GravityForDriver(const struct Driver *driver)
{
	return driver->const_Gravity;
}
#include <game/Vehicle/VehAIRoad.c>

static struct NativeTrackMetadata s_testCustomTrack;
static int s_testCustomLevel;
const struct NativeTrackRegistry *NativeTrackLibrary_Current(void)
{
	return NULL;
}
const struct NativeTrackMetadata *NativeTrackRegistry_Get(const struct NativeTrackRegistry *registry, int levelID)
{
	(void)registry;
	return levelID == s_testCustomLevel ? &s_testCustomTrack : NULL;
}
#include <game/Vehicle/VehAIManoeuvre.c>
#include <platform/native_launch.h>
static struct NativeLaunchOptions s_testLaunch;
const struct NativeLaunchOptions *NativeLaunch_Get(void) { return &s_testLaunch; }
#include <game/231/RB_Tracker.c>
#include <game/Vehicle/VehAICombat.c>
#include <game/Vehicle/VehAI.c>
#include <game/Vehicle/VehAIArcade.c>
#include <game/LOAD/LOAD_Roster.h>
// The fixture finalizes the roster but never opens a character file.
const char *NativeCharacterLibrary_ModelPath(const struct NativeCharacterMetadata *entry, int detail)
{
	(void)entry;
	(void)detail;
	return NULL;
}
#include "shared/vehicle_ai_arcade_cases.h"

static u32 VehAI_ItemAction(const struct Driver *driver, int error, int corner, bool incoming)
{
	return VehAICombat_Action(driver, error, corner, incoming, VehAI_SkillFor(driver)->itemInterval <= 28);
}
#include "shared/vehicle_ai_road_cases.h"
#include "shared/vehicle_ai_manoeuvre_cases.h"

static void CountStage(struct Thread *thread, struct Driver *driver)
{
	CTR_TEST_CHECK(thread == driver->instSelf->thread, "each physics stage receives its own kart");
	s_stages[driver->driverID]++;
}

static void TestAbilitiesAndGuide(void)
{
	CTR_TEST_SECTION("Independent abilities preserve physics and race identity");
	struct Driver driver = {.speedApprox = 12000, .reserves = 3000};
	s_tracker.gameMode1 = ARCADE_MODE;
	s_tracker.arcadeDifficulty = ARCADE_DIFFICULTY_ULTRA_HARD;
	VehAIAbilities abilities = {100, 0, 100, 0, 100, 100, 0, 100};
	VehAI_SetAbilities(&driver, abilities);
	CTR_TEST_CHECK(VehAI_SkillFor(&driver)->slideChance == 0 && VehAI_SkillFor(&driver)->lookahead == 370,
	               "an excellent cornering profile can independently have no planned powerslides");
	CTR_TEST_CHECK(VehAI_ShortcutChance(&driver, DIFFICULTY_ULTRA_HARD) == 0 && VehAI_SkillFor(&driver)->itemChance == 65,
	               "shortcut judgement and item proficiency are independent from turning");
	abilities.powerslide = 255;
	abilities.boostTiming = 0;
	VehAI_SetAbilities(&driver, abilities);
	CTR_TEST_CHECK(VehAI_GetAbilities(&driver).powerslide == 100 && VehAI_SkillFor(&driver)->windowPercent == 75,
	               "profile values clamp safely and strong slide technique can have weaker boost timing");
	const VehAIAbilities before = VehAI_GetAbilities(&driver);
	VehAI_ResetForSpawn(&driver, false);
	CTR_TEST_CHECK(!memcmp(&before, &driver.drivingAI.abilities, sizeof(before)) && driver.drivingAI.abilitiesReady,
	               "ordinary rescue preserves the supplied racer abilities");
	CTR_TEST_CHECK(driver.speedApprox == 12000 && driver.reserves == 3000, "ability resolution never alters vehicle speed or reserves");
	VehAI_SetAbilities(&driver, (VehAIAbilities){97, 97, 97, 97, 97, 97, 97, 97});
	CTR_TEST_CHECK(VehAI_SkillFor(&driver)->reactionTicks == 2 && VehAI_SkillFor(&driver)->lapseChance == 3,
	               "a small Ultra ability variation does not round reactions and consistency down by an entire tier");
	VehAI_ResetForSpawn(&driver, true);
	CTR_TEST_CHECK(!driver.drivingAI.abilitiesReady, "a new race releases the old profile before assigning its new field");
	for (int difficulty = 0; difficulty < DIFFICULTY_COUNT; difficulty++)
	{
		const int levels[] = {ARCADE_DIFFICULTY_EASY, ARCADE_DIFFICULTY_NORMAL, ARCADE_DIFFICULTY_HARD, ARCADE_DIFFICULTY_SUPER_HARD,
		                      ARCADE_DIFFICULTY_ULTRA_HARD};
		s_tracker.arcadeDifficulty = levels[difficulty];
		for (int seed = 1; seed <= 32; seed++)
		{
			driver.drivingAI.personaSeed = seed;
			VehAI_InitAbilities(&driver);
			const u8 *values = (const u8 *)&driver.drivingAI.abilities;
			for (int dimension = 0; dimension < sizeof(VehAIAbilities); dimension++)
			{
				CTR_TEST_CHECK(abs(values[dimension] - s_vehAIAbilityTiers[difficulty].value) <= 3,
				               "random personalities stay close to the selected difficulty in every ability");
			}
			CTR_TEST_CHECK(difficulty != 0 || (VehAI_SkillFor(&driver)->slideChance == 0 && VehAI_ShortcutChance(&driver, difficulty) == 0),
			               "default Easy personalities never inherit expert slide or shortcut permissions");
		}
	}
	CTR_TEST_SECTION("Preferred curves yield to missing ground and traffic");
	VehAIRoad_SetGuideEnabled(true);
	s_corridorBlocked = s_exitBlocked = s_trafficFixture = false;
	s_roadHalfWidth = 0;
	const int tracks[] = {3, 5, 12};
	for (int i = 0; i < len(tracks); i++)
	{
		s_roadNetwork = VehAIRoad_Network(tracks[i]);
		bool guided = false, gapRejected = false;
		for (int node = 0; node < s_roadNetwork->numAreas; node++)
		{
			VehAIRoadPlan plan = {0};
			guided |= VehAIRoad_Guide(&driver, node, VehAIRoad_Vector(s_roadNetwork->areas[node].center), 500, &plan);
		}
		for (int point = 0; point < s_roadNetwork->guideCount; point++)
		{
			if (!s_roadNetwork->guide[point].connected)
			{
				Vec3 target;
				gapRejected |= !VehAIRoad_GuideSample(point, 0, 50, &target);
			}
		}
		CTR_TEST_CHECK(guided, "each pilot has reachable preferred guidance on its actual road");
		CTR_TEST_CHECK(gapRejected, "a recording's unsupported sections yield to graph jump/recovery planning");
	}
	const VehAIRoadNetwork *savedNetwork = s_roadNetwork;
	const VehAIRacingPoint triangle[] = {{{0, 0, 0}, 0, true}, {{0, 0, 500}, 0, true}, {{500, 0, 500}, 0, true}};
	const VehAIRoadArea triangleArea = {.center = {0, 0, 0}};
	const u16 anchor = 0;
	const u8 courseDistance = 0;
	const VehAIRoadNetwork smallGuide = {
	    .areas = &triangleArea, .numAreas = 1, .guide = triangle, .guideCount = 3, .guideAnchors = &anchor, .checkpointCount = 1, .distance = &courseDistance};
	s_roadNetwork = &smallGuide;
	VehAIRoadPlan smallPlan = {0};
	CTR_TEST_CHECK(VehAIRoad_Guide(&driver, 0, (Vec3){0}, 100, &smallPlan) && smallPlan.target.z == 100,
	               "a small authored loop wraps backward lookup safely without indexing before its first point");
	s_roadNetwork = savedNetwork;
	VehAI_Reset(&driver);
	driver.angle = 0;
	VehAIRoad_SetGuideEnabled(false);
	VehAIRoadPlan disabled = {0};
	CTR_TEST_CHECK(!VehAIRoad_Guide(&driver, 0, VehAIRoad_Vector(s_roadNetwork->areas[0].center), 500, &disabled),
	               "comparison mode disables curve guidance without changing the graph or abilities");
	VehAIRoad_SetGuideEnabled(true);
	s_trafficFixture = true;
	const Vec3 target = VehAI_PlanTraffic(&driver, (Vec3){0}, (Vec3){0, 0, 600}, (Vec3){0}, (Vec3){0, 0, 1200}, true, VehAI_SkillFor(&driver));
	CTR_TEST_CHECK(target.x != 0 && driver.drivingAI.tactic == VEH_AI_PASS, "nearby racers can move the immediate target away from the preferred curve");
	s_trafficFixture = false;
}

static void TestCornerChoices(void)
{
	CTR_TEST_SECTION("Reusable corner plans and optional exits");
	const VehAIRoadNetwork *saved = s_roadNetwork;
	{
		const VehAIRoadPace plan[2][NUM_CLASSES] = {
		    {{LINE_ARC, FIRE_LIFT}, {LINE_FLOW, FIRE_SUSTAIN}},
		    {{LINE_STANDARD, FIRE_HOP}, {LINE_ARC, FIRE_LAUNCH}}};
		VehAIRoadNetwork network = {.checkpointCount = 2, .sections = plan,
		                            .lineByEngine = {LINE_FLOW}, .fireByEngine = {FIRE_HOP}};
		struct Driver test = {0};
		s_roadNetwork = &network;
		VehAIRoadPace pace = VehAIRoad_PractisedPace(&test, 0);
		CTR_TEST_CHECK(pace.line == LINE_ARC && pace.fire == FIRE_LIFT, "the opening gate uses both practised decisions");
		test.checkpoint.currentIndex = 1;
		pace = VehAIRoad_PractisedPace(&test, 1);
		CTR_TEST_CHECK(pace.line == LINE_ARC && pace.fire == FIRE_LAUNCH, "the section uses the selected engine");
		pace = VehAIRoad_PractisedPace(&test, NUM_CLASSES);
		CTR_TEST_CHECK(pace.line == LINE_STANDARD && pace.fire == FIRE_STANDARD, "unknown engines retain ordinary controls");
		test.checkpoint.currentIndex = 2;
		pace = VehAIRoad_PractisedPace(&test, 0);
		CTR_TEST_CHECK(pace.line == LINE_FLOW && pace.fire == FIRE_HOP, "outside the table the previous controller remains available");
		network.sections = NULL;
		test.checkpoint.currentIndex = 0;
		pace = VehAIRoad_PractisedPace(&test, 0);
		CTR_TEST_CHECK(pace.line == LINE_FLOW && pace.fire == FIRE_HOP, "untrained networks use the earlier circuit choices");
		const u8 descent[] = {STAIR_APPROACH, STAIR_LEFT, STAIR_EXIT};
		network.numAreas = len(descent);
		network.descent = descent;
		network.descentMode[0] = AI_DESCENT_BANK;
		network.descentMode[1] = AI_DESCENT_PROTECT;
		CTR_TEST_CHECK(VehAIRoad_StairPhase(0, 0, 4200) == STAIR_APPROACH &&
		               VehAIRoad_StairPhase(1, 0, 4200) == STAIR_NONE, "only full banking changes the crest");
		CTR_TEST_CHECK(VehAIRoad_StairPhase(1, 1, 3499) == STAIR_NONE &&
		               VehAIRoad_StairPhase(1, 1, 3500) == STAIR_LEFT, "protect learns a funded run-up");
		CTR_TEST_CHECK(VehAIRoad_StairPhase(1, 2, 450) == STAIR_EXIT &&
		               VehAIRoad_StairPhase(2, 2, 450) == STAIR_NONE, "protect the final turn on trained engines");
		CTR_TEST_CHECK(VehAIRoad_StairPhase(NUM_CLASSES, 1, 4200) == STAIR_NONE &&
		               VehAIRoad_StairPhase(0, -1, 4200) == STAIR_NONE &&
		               VehAIRoad_StairPhase(0, len(descent), 4200) == STAIR_NONE, "invalid stair indices fall back");
		network.descent = NULL;
		CTR_TEST_CHECK(VehAIRoad_StairPhase(0, 1, 4200) == STAIR_NONE, "unmarked road uses existing behaviour");
		network.forkMode[0] = AI_FORK_BOTH;
		network.stepMode[1] = AI_STEP_CLOSE;
		CTR_TEST_CHECK(VehAIRoad_Fork(0) == AI_FORK_BOTH && VehAIRoad_Fork(1) == AI_FORK_NORMAL,
		               "split tactics are independent of other engines");
		CTR_TEST_CHECK(VehAIRoad_Steps(1) == AI_STEP_CLOSE && VehAIRoad_Steps(0) == AI_STEP_NORMAL,
		               "step anticipation is independent of split timing");
		CTR_TEST_CHECK(VehAIRoad_Fork(NUM_CLASSES) == AI_FORK_NORMAL && VehAIRoad_Steps(NUM_CLASSES) == AI_STEP_NORMAL,
		               "unknown engines keep ordinary drift and descent controls");
		network.exitMode[1] = AI_EXIT_HOLD;
		CTR_TEST_CHECK(VehAIRoad_Exit(1) == AI_EXIT_HOLD && VehAIRoad_Exit(0) == AI_EXIT_NORMAL,
		               "learned exits stay local to the selected engine");
		CTR_TEST_CHECK(VehAIRoad_Exit(NUM_CLASSES) == AI_EXIT_NORMAL, "unknown engines retain their exit inputs");
		network.entryMode[1] = ENTRY_APEX;
		CTR_TEST_CHECK(VehAIRoad_Entry(1) == ENTRY_APEX && VehAIRoad_Entry(0) == ENTRY_NORMAL,
		               "the entry preference belongs to one engine");
		CTR_TEST_CHECK(VehAIRoad_Entry(NUM_CLASSES) == ENTRY_NORMAL, "unknown engines retain the original steering");
		const u8 ticks[] = {48, 90};
		network.reserveTicks = ticks;
		const unsigned engine = Character_DriverEngine(test.driverID);
		network.reserveMode[engine] = RESERVE_BANK;
		test.drivingAI.abilitiesReady = true;
		test.drivingAI.abilities.powerslide = 100;
		test.drivingAI.abilities.turning = 100;
		test.reserves = 256;
		test.fireSpeedCap = 4096;
		VehAIRoadPlan road = {.active = true, .manoeuvres = true};
		VehAIRoad_Budget(&test, &road);
		CTR_TEST_CHECK(road.reserveMode == RESERVE_BANK && road.reserveTarget == 48 * 32,
		               "practice selects an engine and a reserve forecast at the current checkpoint");
		test.checkpoint.currentIndex = 1;
		VehAIRoad_Budget(&test, &road);
		CTR_TEST_CHECK(road.reserveTarget == 90 * 32 && test.reserves == 256 && test.fireSpeedCap == 4096,
		               "a higher forecast only changes controller intent");
		const u8 masks[] = {(u8)(1u << ((engine + 1) % NUM_CLASSES)), (u8)(1u << engine)};
		network.topUpMask = masks;
		VehAIRoad_Budget(&test, &road);
		CTR_TEST_CHECK(road.topUp, "reviewed drift exit is available before the jump");
		test.checkpoint.currentIndex = 0;
		VehAIRoad_Budget(&test, &road);
		CTR_TEST_CHECK(!road.topUp, "other engines have independent drift exit sections");
		test.checkpoint.currentIndex = 1;
		test.speedApprox = 14500;
		network.dropHop[(engine + 1) % NUM_CLASSES] = 20;
		CTR_TEST_CHECK(!VehAIRoad_CanBankDrop(&test, 384, 0, 0, 0), "an untrained engine rolls off the step");
		network.dropHop[engine] = 8;
		CTR_TEST_CHECK(!VehAIRoad_CanBankDrop(&test, 850, 0, 0, 1u << ((engine + 1) % NUM_CLASSES)) &&
		               VehAIRoad_CanBankDrop(&test, 850, 0, 0, 1u << engine),
		               "only hop over a tall drop with an exit for this engine");
		CTR_TEST_CHECK(VehAIRoad_CanBankDrop(&test, 384, 0, 0, 0), "a low bank can earn a landing boost on a shallow drop");
		CTR_TEST_CHECK(!VehAIRoad_CanBankDrop(&test, 1300, 0, 0, 0) &&
		               !VehAIRoad_CanBankDrop(&test, 384, 500, 0, 0) && !VehAIRoad_CanBankDrop(&test, 384, 0, 450, 0),
		               "large falls and a poor line cannot trigger optional hops");
		test.reserves++;
		CTR_TEST_CHECK(!VehAIRoad_CanBankDrop(&test, 384, 0, 0, 0), "a funded engine saves the hop");
		test.reserves--;
		test.drivingAI.abilities.powerslide = 75;
		CTR_TEST_CHECK(!VehAIRoad_CanBankDrop(&test, 384, 0, 0, 0), "league skill can veto the advanced landing");
		test.drivingAI.abilities.powerslide = 100;
		test.speedApprox = 8000;
		CTR_TEST_CHECK(!VehAIRoad_CanBankDrop(&test, 384, 0, 0, 0), "a slow recovery keeps the kart grounded");
		test.speedApprox = 0;
		network.dropHop[engine] = network.dropHop[(engine + 1) % NUM_CLASSES] = 0;
		const u8 localTicks[] = {30, 120};
		network.engineReserveTicks[(engine + 1) % NUM_CLASSES] = localTicks;
		VehAIRoad_Budget(&test, &road);
		CTR_TEST_CHECK(road.reserveTarget == 90 * 32, "another engine's budget cannot change our inputs");
		network.engineReserveTicks[engine] = localTicks;
		VehAIRoad_Budget(&test, &road);
		CTR_TEST_CHECK(road.reserveTarget == 120 * 32 && test.reserves == 256 && test.fireSpeedCap == 4096,
		               "a trained engine uses its own time to recharge without changing the real bank");
		test.checkpoint.currentIndex = 2;
		VehAIRoad_Budget(&test, &road);
		CTR_TEST_CHECK(road.reserveMode == RESERVE_DEFAULT && !road.topUp && !road.reserveTarget, "unknown checkpoints clear the last forecast");
		test.checkpoint.currentIndex = 0;
		test.drivingAI.abilities.powerslide = 70;
		VehAIRoad_Budget(&test, &road);
		CTR_TEST_CHECK(!road.reserveTarget, "ordinary drivers retain their existing powerslide decisions");
		test.drivingAI.abilities.powerslide = 100;
		test.drivingAI.yieldAction = VEH_AI_BRAKE;
		VehAIRoad_Budget(&test, &road);
		CTR_TEST_CHECK(!road.reserveTarget, "traffic avoidance overrides practice");
		s_roadNetwork = saved;
	}
	s_roadSplit = NULL;
	s_sideExit = ROAD_NONE;
	for (int i = 0; i < len(s_roadNetworks); i++)
	{
		const VehAIRoadNetwork *network = s_roadNetworks[i];
		for (int engine = 0; engine < NUM_CLASSES; engine++)
		{
			CTR_TEST_CHECK(!network->trafficRange || (network->momentum && network->trafficRange <= 10800),
			               "traffic horizon requires a valid sequence and bounded range");
			if (network->momentum)
			{
				for (int cp = 0; cp < network->checkpointCount; cp++)
				{
					CTR_TEST_CHECK(network->momentum[cp][engine] < MOMENTUM_COUNT, "valid turn response for this engine");
				}
			}
			CTR_TEST_CHECK(network->descentMode[engine] < AI_DESCENT_COUNT &&
			               (network->descent || !network->descentMode[engine]), "valid stair descent plan");
			CTR_TEST_CHECK(network->forkMode[engine] < AI_FORK_COUNT && network->stepMode[engine] < AI_STEP_COUNT,
			               "valid crossing responses for every engine");
			CTR_TEST_CHECK(network->splitCount || !network->forkMode[engine], "fork tactics require a route split");
			CTR_TEST_CHECK(network->exitMode[engine] < AI_EXIT_COUNT, "valid exit preferences for every engine");
			CTR_TEST_CHECK(network->entryMode[engine] < ENTRY_COUNT, "valid entry controls for every engine");
			CTR_TEST_CHECK(network->reserveMode[engine] < RESERVE_COUNT &&
			               (!network->reserveMode[engine] || network->reserveTicks), "valid reserve forecasts for every engine");
			CTR_TEST_CHECK(network->landingByEngine[engine] < LANDING_COUNT, "each engine has a valid landing strategy");
		}
		CTR_TEST_CHECK(network->cornerCount > 0 && network->cornerGuide && network->cornerAnchors,
		               "each original circuit has a geometry-derived candidate");
		bool valid = true;
		for (int n = 0; n < network->numAreas; n++)
		{
			const int index = network->cornerAnchors[n];
			if (index != ROAD_NONE)
			{
				valid &= index < network->cornerCount && network->cornerGuide[index].connected &&
				         network->cornerGuide[index].checkpoint == network->areas[n].checkpoint;
			}
		}
		CTR_TEST_CHECK(valid, "every usable anchor is connected to the expected checkpoint");
		if (network->sections)
		{
			for (int cp = 0; cp < network->checkpointCount; cp++)
			{
				for (int e = 0; e < NUM_CLASSES; e++)
				{
					const VehAIRoadPace pace = network->sections[cp][e];
					valid &= pace.fire <= FIRE_LAUNCH && pace.line < LINE_COUNT &&
					         (!pace.line || (network->lines[pace.line].count && network->lines[pace.line].anchors &&
					                         network->lines[pace.line].points));
				}
			}
			CTR_TEST_CHECK(valid, "all learned gates select a compiled line and a known fire strategy");
		}
	}
	s_roadNetwork = &s_road_sewer_speedway;
	const int index = s_roadNetwork->numEdges - 1;
	const VehAIRoadEdge *exit = &s_roadNetwork->edges[index];
	CTR_TEST_CHECK(s_roadNetwork->sideExitCount == 1 && exit->kind == ROAD_DROP, "the upper tunnel retains a separate side opening");
	const Vec3 pos = VehAIRoad_Vector(s_roadNetwork->areas[exit->source].center);
	struct Driver driver = {.kartState = KS_NORMAL, .collisionFlags = DRIVER_COLL_FLAG_GROUNDED, .speedApprox = 16500,
	                        .const_Speed_ClassStat = 13000, .reserves = 1200};
	driver.angle = ratan2(exit->a.x - pos.x, exit->a.z - pos.z);
	VehAI_SetAbilities(&driver, (VehAIAbilities){100, 100, 100, 100, 100, 100, 100, 100});
	const int goal = VehAIRoad_Goal(s_roadNetwork->areas[exit->source].checkpoint);
	const int ordinary = VehAIRoad_Flow(goal, exit->source);
	CTR_TEST_CHECK(ordinary != ROAD_NONE && ordinary != index, "a through-route remains when no optional exit is chosen");
	s_shotBlocked = true;
	CTR_TEST_CHECK_EQ(VehAIRoad_SideExit(&driver, exit->source, pos), ROAD_NONE, "a closed opening retains the through-route");
	s_shotBlocked = false;
	s_sideExit = VehAIRoad_SideExit(&driver, exit->source, pos);
	CTR_TEST_CHECK_EQ(s_sideExit, index, "an aligned racer can use an open drop");
	CTR_TEST_CHECK_EQ(VehAIRoad_Flow(goal, exit->source), index, "a chosen exit can end a local approach");
	driver.drivingAI.abilities.shortcuts = 65;
	s_sideExit = VehAIRoad_SideExit(&driver, exit->source, pos);
	CTR_TEST_CHECK_EQ(s_sideExit, ROAD_NONE, "a lower shortcut skill keeps the original exit");
	CTR_TEST_CHECK_EQ(VehAIRoad_Flow(goal, exit->source), ordinary, "a second driver retains the full branch");
	CTR_TEST_CHECK(driver.reserves == 1200 && driver.speedApprox == 16500 && driver.posCurr.x == 0, "exit selection cannot move or accelerate a kart");
	s_roadNetwork = saved;
}

// Original-disc tests always run. Each optional integration test also runs
// when the corresponding privately installed course was compiled.
static bool TestHasCourse(const char *identity)
{
	for (int i = 0; i < len(s_customRoadNetworks); ++i)
	{
		const char *name = s_customRoadNetworks[i].identity;
		if (name && !strcmp(identity, name)) { return true; }
	}
	return false;
}

static void TestDungeonRoads(void)
{
	const VehAIRoadNetwork *saved = s_roadNetwork;
	const char *courses[] = {"local:gundrak-circuit", "local:halls-of-lightning", "local:the-nexus"};
	s_testCustomLevel = NATIVE_TRACK_CUSTOM_ID_BASE;
	for (int track = 0; track < len(courses); ++track)
	{
		if (!TestHasCourse(courses[track])) { continue; }
		s_testCustomTrack.identity = courses[track];
		const VehAIRoadNetwork *net = VehAIRoad_Network(s_testCustomLevel);
		CTR_TEST_CHECK(net && net->manoeuvres && net->cornerCount && net->checkpointCount == 240,
		               "dungeon uses the shared manoeuvre controller");
		if (!net) { continue; }
		s_roadNetwork = net;
		VehAIRoad_IndexLocations(net);
		CTR_TEST_CHECK(s_locationNetwork == net, "dense network fits the spatial index");
		CTR_TEST_CHECK(net->flowPlanes == 1 || net->flowPlanes == 2, "dungeon uses compact route tables");
		for (int id = 0; id < net->numAreas; id += 19)
		{
			const VehAIRoadArea *area = &net->areas[id];
			for (int corner = -1; corner < 4; ++corner)
			{
				const Vec3 point = VehAIRoad_Vector(corner < 0 ? area->center : area->corners[corner]);
				const int indexed = VehAIRoad_Locate(point, area->checkpoint);
				s_locationNetwork = NULL;
				const int scanned = VehAIRoad_Locate(point, area->checkpoint);
				s_locationNetwork = net;
				CTR_TEST_CHECK_EQ(indexed, scanned, "index agrees with full scan on floors and shared edges");
			}
			for (int mode = 0; mode < 4; ++mode)
			{
				const int edge = VehAIRoad_NextEdge(mode, net->goals[area->checkpoint], id);
				CTR_TEST_CHECK(edge < net->numEdges && net->edges[edge].source == id,
				               "compact route plane resolves the current floor");
			}
		}
	}
	s_roadNetwork = saved;
}

static void TestPractisedApproach(void)
{
	const VehAIArcPoint points[] = {
		{{0, 0, 0}, 0, 1000, ROAD_ARC_DISABLED_HOP},
		{{0, 0, 800}, 800, 1000, 100},
		{{600, 0, 800}, 1400, 1000, ROAD_ARC_DISABLED_HOP},
		{{1200, 0, 800}, 2000, 1000, ROAD_ARC_DISABLED_HOP}
	};
	const VehAIArc arc = {.points = points, .width = 350, .count = len(points), .approach = 1, .exit = 2};
	const Vec3 position = {80, 0, 300};
	VehAIArc limited = arc;
	limited.entry.minOffset = -90;
	limited.entry.maxOffset = 90;
	limited.entry.minHeading = -100;
	limited.entry.maxHeading = 100;
	limited.entry.maxSpeed = 15000;
	limited.entry.maxBank = 500;
	struct Driver arrival = {.speedApprox = 13000, .reserves = 224};
	CTR_TEST_CHECK(VehAIRoad_EntryFits(&arrival, &limited, position), "learned entry accepts an aligned approach");
	CTR_TEST_CHECK(!VehAIRoad_EntryFits(&arrival, &limited, (Vec3){-96,0,300}), "reject a different lane");
	arrival.angle = 160;
	CTR_TEST_CHECK(!VehAIRoad_EntryFits(&arrival, &limited, position), "reject a different approach angle");
	arrival.angle = 0;
	arrival.speedApprox = 17000;
	CTR_TEST_CHECK(!VehAIRoad_EntryFits(&arrival, &limited, position), "a faster arrival keeps the fallback");
	arrival.speedApprox = 13000;
	arrival.reserves = 720;
	CTR_TEST_CHECK(!VehAIRoad_EntryFits(&arrival, &limited, position) && VehAIRoad_EntryFits(&arrival, &arc, position),
	               "the reserve gate cannot narrow other approaches");
	VehAIArc choices[2] = {arc, arc};
	choices[0].first = choices[0].last = 6;
	choices[1].first = choices[1].last = 4;
	for (int i = 0; i < NUM_CLASSES; i++) { choices[0].engines[i] = true; }
	const VehAIRoadNetwork *saved = s_roadNetwork;
	const VehAIRoadNetwork network = {.arcs = choices, .arcCount = 2, .manoeuvres = true};
	s_roadNetwork = &network;
	arrival.drivingAI.abilitiesReady = true;
	arrival.drivingAI.abilities.turning = arrival.drivingAI.abilities.powerslide = 100;
	arrival.drivingAI.arc.index = 2;
	arrival.checkpoint.currentIndex = 6;
	VehAIRoadPlan next = {0};
	CTR_TEST_CHECK(VehAIRoad_PractisedArc(&arrival, position, 600, 100, &next) && arrival.drivingAI.arc.index == 1,
	               "an expired line cannot hide an earlier candidate in the table");
	CTR_TEST_CHECK(!VehAIRoad_Practice(&(VehAIPractice){.arcCount = 1}, 1) &&
	               !VehAIRoad_Practice(&(VehAIPractice){.arcs = choices, .arcCount = -1}, 1),
	               "an invalid practice overlay is never installed");
	s_roadNetwork = saved;
	VehAIArcProjection hit = {0};
	CTR_TEST_CHECK(VehAIRoad_ProjectArc(&arc, position, &hit) && hit.segment == 0 && hit.progress == 300,
	               "a sideways offset preserves the distance to the takeoff");
	const Vec3 target = VehAIRoad_ArcTarget(&arc, hit.segment, hit.progress + 800);
	CTR_TEST_CHECK(target.x == 300 && target.z == 800, "steer ahead through the bend by distance");
	const Vec3 below = {80, -1050, 300}, tooWide = {-500, 0, 300};
	CTR_TEST_CHECK(!VehAIRoad_ProjectArc(&arc, below, &hit), "ignore another storey under the route");
	CTR_TEST_CHECK(!VehAIRoad_ProjectArc(&arc, tooWide, &hit), "leave the line when knocked off course");

	struct Driver driver = {.speedApprox = 14000, .reserves = 900, .kartState = KS_NORMAL,
	                        .collisionFlags = DRIVER_COLL_FLAG_GROUNDED};
	VehAIRoadPlan plan = {0};
	VehAIRoad_ArcHop(&driver, &arc, 300, &plan);
	CTR_TEST_CHECK(plan.saveHop && !plan.hop, "reserve a shoulder input before reaching the ramp");
	VehAIRoad_ArcHop(&driver, &arc, 700, &plan);
	CTR_TEST_CHECK(plan.hop, "request a hop at the spatial lead");
	driver.drivingAI.previousHeld = BTN_L1;
	VehAIRoad_ArcHop(&driver, &arc, 700, &plan);
	CTR_TEST_CHECK(!plan.hop, "a held shoulder must be released before a second hop");
	driver.drivingAI.previousHeld = 0;
	driver.collisionFlags = 0;
	VehAIRoad_ArcHop(&driver, &arc, 700, &plan);
	CTR_TEST_CHECK(!plan.hop, "no new hop while airborne");

	const VehAIArcGate gate = {.position = {0,0,240}, .heading = 0, .width = 95, .tolerance = 155,
	                           .speed = 12000, .reserves = 700};
	const Vec3 wide = {115,0,300};
	CTR_TEST_CHECK(VehAIRoad_ArcGate(&driver, &gate, position, target), "a clean landing can continue to the second jump");
	CTR_TEST_CHECK(!VehAIRoad_ArcGate(&driver, &gate, wide, target), "a wide landing rejects the second jump");
	driver.angle = 260;
	CTR_TEST_CHECK(!VehAIRoad_ArcGate(&driver, &gate, position, target), "a sideways landing rejects the second jump");
	driver.angle = 0;
	driver.reserves = 300;
	CTR_TEST_CHECK(!VehAIRoad_ArcGate(&driver, &gate, position, target), "depleted reserves reject the second jump");
	driver.drivingAI.arc.index = 1;
	driver.drivingAI.arc.airBrake = true;
	VehAIRoad_Cancel(&driver);
	CTR_TEST_CHECK(!driver.drivingAI.arc.index && !driver.drivingAI.arc.passed && !driver.drivingAI.arc.airBrake,
	               "recovery clears the approach and brake controls");
	CTR_TEST_CHECK(driver.speedApprox == 14000 && driver.reserves == 300 && driver.posCurr.x == 0,
	               "the approach never moves the kart or changes its boost");
}

static void TestArcProgress(void)
{
	CTR_TEST_SECTION("A long climb keeps its boost plan only while the kart makes progress");
	VehAIArcState arc = {.index = 3, .ticks = 233, .passed = true, .airBrake = true, .furthest = 18};
	VehAIRoad_AdvanceArc(&arc, 17);
	CTR_TEST_CHECK(arc.ticks == 234 && arc.furthest == 18, "backtracking cannot reset the timeout");
	VehAIRoad_AdvanceArc(&arc, 18);
	CTR_TEST_CHECK(arc.ticks == 235, "the same stretch still counts toward the timeout");
	VehAIRoad_AdvanceArc(&arc, 19);
	CTR_TEST_CHECK(arc.ticks == 236 % ROAD_ARC_RISK_INTERVAL && arc.furthest == 19 && arc.passed && arc.airBrake,
	               "advance without changing hazard timing or the current hop");
	CTR_TEST_CHECK(VehAIRoad_LipCorrection(75, -20, -400, true) < 0 &&
	               VehAIRoad_LipCorrection(75, -50, -400, true) > 0,
	               "the projected crossing side accounts for lateral velocity");
	CTR_TEST_CHECK(VehAIRoad_LipCorrection(75, -20, -100, true) == 0, "straighten before a shallow takeoff");
}

static void TestRoomRunoff(void)
{
	CTR_TEST_SECTION("Open room turns only need approach braking near an edge");
	const bool available = s_roadAvailable;
	s_roadAvailable = false;
	struct Driver racer = {.const_TurnRate = 24};
	struct NavFrame turn[16] = {0};
	for (int i = 0; i < len(turn); ++i)
	{
		turn[i].distToNextNavXZ = 75;
		turn[i].rot[1] = i < 8 ? 0 : 40;
	}
	s_runoffChecks = 0;
	CTR_TEST_CHECK(!VehAI_DeckApproach(&racer, turn, len(turn), 0, 0), "a paved exit stays open for sliding");
	CTR_TEST_CHECK(s_runoffChecks == 1, "only check support beyond the limiting bend");
	s_runoffMissing = true;
	const int limit = VehAI_DeckApproach(&racer, turn, len(turn), 0, 0);
	CTR_TEST_CHECK(limit > 0 && limit < 15600, "a tight unguarded bend gets a usable entry speed");
	CTR_TEST_CHECK(!VehAI_DeckApproach(&racer, turn, len(turn), 9, 0), "never scan past the end of the route");
	s_roadAvailable = true;
	CTR_TEST_CHECK(!VehAI_DeckApproach(&racer, turn, len(turn), 0, 0), "a road network keeps its own planner");
	CTR_TEST_CHECK(s_runoffChecks == 2, "skip redundant probes when no room estimate applies");
	s_roadAvailable = available;
	s_runoffMissing = false;
}

static void TestPadRecovery(void)
{
	CTR_TEST_SECTION("A stalled kart can hop off a pad after repeated impacts");
	struct Driver racer = {.kartState = KS_NORMAL, .speedApprox = 7900, .reserves = 970,
	                       .actionsFlagSet = ACTION_NEW_BOOST, .stepFlagSet = COLL_STEP_TRIGGER_TURBO_PAD_MASK,
	                       .collisionFlags = DRIVER_COLL_FLAG_GROUNDED};
	VehAIRoadPlan plan = {0};
	racer.drivingAI.steer = 51;
	CTR_TEST_CHECK(!VehAI_ClearPad(&racer, &plan, 7), "the first contact with a pad is ordinary driving");
	racer.drivingAI.noProgressTicks = 12;
	CTR_TEST_CHECK(!VehAI_ClearPad(&racer, &plan, 45), "a kart moving normally keeps the planned exit");
	racer.speedApprox = 17500;
	CTR_TEST_CHECK(!VehAI_ClearPad(&racer, &plan, 7), "a fast kart keeps its line");
	racer.speedApprox = 7900;
	plan.saveHop = true;
	CTR_TEST_CHECK(!VehAI_ClearPad(&racer, &plan, 7), "protect a planned takeoff");
	plan.saveHop = false;
	plan.committed = true;
	racer.drivingAI.roadPhase = ROAD_APPROACH;
	racer.drivingAI.noProgressTicks = 5;
	CTR_TEST_CHECK(!VehAI_ClearPad(&racer, &plan, 7), "a restart on a takeoff pad has time to accelerate");
	racer.drivingAI.noProgressTicks = 12;
	CTR_TEST_CHECK(VehAI_ClearPad(&racer, &plan, 7), "a genuine wall pin still clears on a ramp");
	plan.committed = false;
	racer.drivingAI.roadPhase = 0;
	racer.actionsFlagSet = 0;
	CTR_TEST_CHECK(!VehAI_ClearPad(&racer, &plan, 7), "a spent pad leaves recovery to the usual controller");
	racer.actionsFlagSet = ACTION_NEW_BOOST;
	CTR_TEST_CHECK(VehAI_ClearPad(&racer, &plan, 7) && racer.drivingAI.held == (BTN_CROSS | BTN_L1),
	               "hop off the pad at the first available input");
	racer.drivingAI.previousHeld = racer.drivingAI.held;
	CTR_TEST_CHECK(VehAI_ClearPad(&racer, &plan, 7) && racer.drivingAI.held == BTN_CROSS,
	               "release the button instead of starting a slide on the wall");
	CTR_TEST_CHECK(racer.drivingAI.steer == 51 && racer.reserves == 970 && racer.speedApprox == 7900,
	               "pad recovery preserves the exit direction and leaves speed and fire to kart physics");
}

static void TestLinkedHops(void)
{
	CTR_TEST_SECTION("A linked shortcut must earn its entry and keep the next hop available");
	struct Driver racer = {.kartState = KS_NORMAL, .const_TurnRate = 28, .speedApprox = 17000,
	                       .const_turboFullBarReserveGain = 60, .reserves = 1920};
	CTR_TEST_CHECK(!VehAIRoad_DriftEntry(&racer), "straight approaches keep the rolling line");
	racer.kartState = KS_DRIFTING;
	CTR_TEST_CHECK(VehAIRoad_DriftEntry(&racer), "one full tap is eligible for the short entry");
	racer.reserves += 32;
	CTR_TEST_CHECK(!VehAIRoad_DriftEntry(&racer), "a larger bank stays on the carry line");

	racer.kartState = KS_NORMAL;
	VehAIRoadPlan plan = {.linkedHop = true, .saveHop = true};
	const Vec3 pos = {0}, target = {0, 0, 960};
	CTR_TEST_CHECK(!VehAI_ChargeDrive(&racer, &plan, pos, target, 17000, 60, 0, true),
	               "wait for the reviewed takeoff on the ground");
	CTR_TEST_CHECK(VehAI_ChargeDrive(&racer, &plan, pos, target, 17000, 60, 0, false) &&
	               racer.drivingAI.held == BTN_CROSS && racer.drivingAI.steer < 128,
	               "steer between the hops without starting a slide");
	plan.brake = true;
	CTR_TEST_CHECK(!VehAI_ChargeDrive(&racer, &plan, pos, target, 17000, 60, 0, false),
	               "hazard braking still wins during a linked approach");
	for (int i = 0; i <= 150; ++i)
	{
		const int amount = VehAI_HopSteer(i);
		CTR_TEST_CHECK(amount >= 48 && amount <= 127 && amount <= VehAI_HopSteer(i + 1), "monotone legal stick input");
	}
}

static void TestSectionCues(const struct Driver *source)
{
	CTR_TEST_SECTION("Snapshot practice changes choices under normal driver rules");
	const VehAIRoadNetwork *previous = s_roadNetwork;
	const bool available = s_roadAvailable;
	s_roadAvailable = true;
	s_roadNetwork = &s_road_papu_pyramid;
	struct Driver racer = *source;
	racer.kartState = KS_NORMAL;
	racer.checkpoint.currentIndex = 23;
	racer.const_turboLowRoomWarning = 15;
	racer.turbo_MeterRoomLeft = 192;
	const unsigned engine = Character_DriverEngine(racer.driverID);
	VehAISectorCue cue = {.first = 22, .last = 25, .engines = 1 << engine, .tapTicks = 2, .maxBank = 960};
	const VehAISectorCue duplicate[] = {cue, cue};
	CTR_TEST_CHECK(!VehAIRoad_Practice(&(VehAIPractice){.sectors = duplicate, .sectorCount = 2}, 1), "reject competing requests for one engine and turn");
	CTR_TEST_CHECK(VehAIRoad_Practice(&(VehAIPractice){.sectors = &cue, .sectorCount = 1}, 1) && VehAIRoad_SectorCue(&racer) == &cue, "a local low-reserve cue is selected");
	racer.reserves = 992;
	CTR_TEST_CHECK(VehAIRoad_SectorCue(&racer) != &cue, "retain the normal driver with a full bank");
	racer.reserves = 96;
	CTR_TEST_CHECK(VehAI_SectorTap(&racer, &cue, 32) == 160, "protect fire before it expires");
	racer.reserves = 0;
	CTR_TEST_CHECK(VehAI_SectorTap(&racer, &cue, 32) == 64 && VehAI_SectorTap(&racer, NULL, 32) == 32,
	               "choose only a meter mark and leave the ordinary timing alone elsewhere");
	racer.drivingAI.roadPhase = ROAD_ALIGN;
	CTR_TEST_CHECK(!VehAIRoad_SectorCue(&racer), "committed launch retains control");
	racer.drivingAI.roadPhase = 0;
	racer.drivingAI.abilities.powerslide = 50;
	CTR_TEST_CHECK(!VehAIRoad_SectorCue(&racer), "a novice keeps the baseline controls");
	racer.drivingAI.abilities.powerslide = 100;
	CTR_TEST_CHECK(VehAIRoad_Practice(NULL, 0), "clear section trials");
	racer.reserves = 0;
	VehAIPractice mixed[RACE_FIELD_CONFIG_MAX_RACERS] = {0};
	mixed[racer.driverID] = (VehAIPractice){.sectors = &cue, .sectorCount = 1};
	CTR_TEST_CHECK(!VehAIRoad_Practice(mixed, 2) && VehAIRoad_Practice(mixed, len(mixed)) &&
	               VehAIRoad_SectorCue(&racer) == &cue, "screen a complete field with separate approaches");
	struct Driver peer = racer;
	peer.driverID = (racer.driverID + 1) % len(mixed);
	CTR_TEST_CHECK(!VehAIRoad_PracticeFor(&peer)->sectorCount, "a peer cannot borrow an assigned plan");
	mixed[peer.driverID].sectorCount = 2;
	mixed[racer.driverID].sectorCount = 0;
	CTR_TEST_CHECK(!VehAIRoad_Practice(mixed, len(mixed)) && VehAIRoad_SectorCue(&racer) == &cue,
	               "one bad candidate leaves the whole original batch intact");
	VehAIRoad_Practice(NULL, 0);

	int index = 0;
	while (index < s_roadNetwork->numEdges && !s_roadNetwork->edges[index].launchAtGate) { index++; }
	CTR_TEST_CHECK(index < s_roadNetwork->numEdges, "a reviewed cross-bank link exists");
	if (index < s_roadNetwork->numEdges)
	{
		const VehAIRoadEdge *edge = &s_roadNetwork->edges[index];
		const Vec3 floor = VehAIRoad_Vector(s_roadNetwork->areas[edge->to].center);
		CTR_TEST_CHECK(VehAIRoad_ExitContact(edge, floor) &&
		               !VehAIRoad_ExitContact(edge, (Vec3){floor.x, floor.y - 1024, floor.z}) &&
		               !VehAIRoad_ExitContact(edge, VehAIRoad_Vector(edge->a)),
		               "only a supported landing on the connected exit counts");
		// An observed touchdown after a fast turn landed two connected
		// floors downhill, just beyond the original detection boundary.
		const Vec3 far = {-3946, 830, -7760};
		CTR_TEST_CHECK(VehAIRoad_ExitContact(edge, far) &&
		               !VehAIRoad_ExitContact(edge, (Vec3){far.x, far.y - 360, far.z}),
		               "touchdown past the first exit still needs the correct floor");
		VehAIRoadJumpCue jump = {index, 17000, 1 << engine, edge->a, 8};
		jump.takeoff.x += 25;
		VehAIRoadEdge scratch;
		CTR_TEST_CHECK(VehAIRoad_Practice(&(VehAIPractice){.jumps = &jump, .jumpCount = 1}, 1) && VehAIRoad_DriverEdge(&racer, index, &scratch) == &scratch &&
		               scratch.a.x == edge->a.x + 25 && scratch.coastTicks == 8, "a trial selects aim on an existing lip");
		VehAIRoad_Practice(NULL, 0);
		jump.precision = 101;
		CTR_TEST_CHECK(!VehAIRoad_Practice(&(VehAIPractice){.jumps = &jump, .jumpCount = 1}, 1), "a practice cue cannot expand a launch lane");
		jump.precision = 90;
		jump.lane = -101;
		CTR_TEST_CHECK(!VehAIRoad_Practice(&(VehAIPractice){.jumps = &jump, .jumpCount = 1}, 1), "reject an aim outside the surveyed strip");
		jump.lane = 35;
		CTR_TEST_CHECK(VehAIRoad_Practice(&(VehAIPractice){.jumps = &jump, .jumpCount = 1}, 1) && VehAIRoad_DriverEdge(&racer, index, &scratch) == &scratch &&
		               scratch.precision == 90 && scratch.lane == 35 && scratch.width == edge->width,
		               "narrow the aim only within the original gate");
		VehAIRoad_Practice(NULL, 0);
		jump.takeoff.y++;
		CTR_TEST_CHECK(!VehAIRoad_Practice(&(VehAIPractice){.jumps = &jump, .jumpCount = 1}, 1), "practice cannot raise the launch");
		jump.takeoff = edge->a;
		jump.coastTicks = 19;
		CTR_TEST_CHECK(!VehAIRoad_Practice(&(VehAIPractice){.jumps = &jump, .jumpCount = 1}, 1), "reserve allowances are bounded");
	}
	s_roadNetwork = &s_road_blizzard_bluff;
	index = 0;
	while (index < s_roadNetwork->numEdges && s_roadNetwork->edges[index].kind != ROAD_DROP) { index++; }
	CTR_TEST_CHECK(index < s_roadNetwork->numEdges, "a surveyed drop is available");
	if (index < s_roadNetwork->numEdges)
	{
		const VehAIRoadEdge *edge = &s_roadNetwork->edges[index];
		VehAIRoadJumpCue drop = {.link = index, .minSpeed = edge->minSpeed, .takeoff = edge->a,
		                         .engines = 1 << engine, .precision = 100, .lane = 0};
		VehAIRoadEdge scratch;
		Vec3 takeoff, landing;
		CTR_TEST_CHECK(VehAIRoad_Practice(&(VehAIPractice){.jumps = &drop, .jumpCount = 1}, 1) &&
		               VehAIRoad_DriverEdge(&racer, index, &scratch) == &scratch,
		               "practice can select a stable shoulder of a drop");
		VehAIRoad_LinkPoints(&racer, &scratch, &takeoff, &landing);
		CTR_TEST_CHECK(takeoff.x == edge->a.x && takeoff.y == edge->a.y && takeoff.z == edge->a.z &&
		               landing.x == edge->b.x && landing.y == edge->b.y && landing.z == edge->b.z,
		               "full precision at lane zero uses the original centre");
		struct Driver retry = racer;
		retry.drivingAI.rescuePlan = 2;
		bool differentLane = false;
		for (int i = 0; i < 8 && !differentLane; i++)
		{
			retry.drivingAI.personaSeed++;
			VehAIRoad_LinkPoints(&retry, &scratch, &takeoff, &landing);
			differentLane = takeoff.x != edge->a.x || takeoff.z != edge->a.z;
		}
		CTR_TEST_CHECK(differentLane && VehAIRoad_Distance(takeoff, VehAIRoad_Vector(edge->a)) <= edge->width,
		               "repeated rescues can still try another legal line");
		VehAIRoad_Practice(NULL, 0);
		drop.minSpeed--;
		CTR_TEST_CHECK(!VehAIRoad_Practice(&(VehAIPractice){.jumps = &drop, .jumpCount = 1}, 1), "a ramp lane cannot lower the approach threshold");
		drop.minSpeed++;
		drop.takeoff.z--;
		CTR_TEST_CHECK(!VehAIRoad_Practice(&(VehAIPractice){.jumps = &drop, .jumpCount = 1}, 1), "a ramp lane cannot move the lip");
	}
	CTR_TEST_CHECK(racer.speedApprox == source->speedApprox && racer.turbo_MeterRoomLeft == 192 && !racer.reserves,
	               "the planner awards neither speed nor boost");
	s_roadNetwork = previous;
	s_roadAvailable = available;
}

static void TestReserveTapTiming(void)
{
	CTR_TEST_SECTION("Practice changes the tap time without changing the meter");
	struct Driver racer = {.const_turboLowRoomWarning = 15, .const_turboFullBarReserveGain = 60,
	                       .const_turboMaxRoom = 30, .const_SacredFireSpeed = 4096, .turbo_MeterRoomLeft = 352};
	VehAIRoadPlan plan = {.boostTiming = BOOST_TIMING_RESTART};
	const int normal = 80;
	CTR_TEST_CHECK(VehAI_ReserveTap(&racer, NULL, normal) == normal &&
	               VehAI_ReserveTap(&racer, &plan, normal) == normal, "unobserved sectors use normal decisions");
	plan.reserveTarget = 1920;
	CTR_TEST_CHECK(VehAI_ReserveTap(&racer, &plan, normal) == 264, "rebuild an empty bank on the first tap");
	racer.drivingAI.style.enabled = true;
	racer.drivingAI.style.patience = 50;
	racer.drivingAI.abilities.boostTiming = 60;
	CTR_TEST_CHECK(VehAI_ReserveTap(&racer, &plan, normal) == 360, "league timing still influences a practised tap");
	racer.drivingAI.style.enabled = false;
	racer.KartStates.Drifting.numBoostsSuccess = 1;
	CTR_TEST_CHECK(VehAI_ReserveTap(&racer, &plan, normal) == normal, "restart is only for the first tap");
	plan.boostTiming = BOOST_TIMING_CHAIN;
	CTR_TEST_CHECK(VehAI_ReserveTap(&racer, &plan, normal) == 350, "raise the next tier sooner");
	racer.reserves = 1824;
	plan.boostTiming = BOOST_TIMING_BRIDGE;
	const int chain = VehAI_ReserveTap(&racer, &plan, normal);
	racer.KartStates.Drifting.numBoostsSuccess = 2;
	plan.reserveTarget = 3088;
	CTR_TEST_CHECK(chain == 312 && VehAI_ReserveTap(&racer, &plan, normal) == 90,
	               "the last tap has to fund the entire crossing");
	racer.fireSpeedCap = 4096;
	CTR_TEST_CHECK(VehAI_ReserveTap(&racer, &plan, normal) == normal, "do not rush an already hot engine");
	plan.active = true;
	plan.topUp = true;
	racer.drivingAI.slideGoal = 3;
	CTR_TEST_CHECK(VehAI_CanTopUp(&racer, &plan), "there is time to improve a weak exit tap");
	plan.saveHop = true;
	CTR_TEST_CHECK(!VehAI_CanTopUp(&racer, &plan), "never take a planned launch button");
	plan.saveHop = false;
	racer.turbo_MeterRoomLeft = 256;
	CTR_TEST_CHECK(!VehAI_CanTopUp(&racer, &plan), "use the ordinary exit tap after half a bar window");
	racer.turbo_MeterRoomLeft = 352;
	racer.reserves = 384;
	CTR_TEST_CHECK(!VehAI_CanTopUp(&racer, &plan), "protect a nearly empty bank");
	racer.reserves = 1824;
	plan.topUp = false;
	plan.boostTiming = BOOST_TIMING_BANK;
	CTR_TEST_CHECK(VehAI_ReserveTap(&racer, &plan, normal) == 32, "build a larger bank when needed");
	racer.reserves = 64;
	CTR_TEST_CHECK(VehAI_ReserveTap(&racer, &plan, normal) == 352, "tap in time to retain sacred fire");
	racer.turbo_MeterRoomLeft = 672;
	CTR_TEST_CHECK(VehAI_ReserveTap(&racer, &plan, normal) < 480 && racer.turbo_MeterRoomLeft == 672 &&
	               racer.reserves == 64 && racer.fireSpeedCap == 4096, "no early tap or free reserve");
}

static void TestReserveDecisions(void)
{
	CTR_TEST_SECTION("A trained corner requests ordinary controller inputs");
	const Vec3 pos = {0}, target = {0, 0, 1000};
	struct Driver racer = {.kartState = KS_NORMAL, .const_TurnRate = 28, .speedApprox = 15360,
	                       .const_turboLowRoomWarning = 15, .const_SingleTurboSpeed = 2048, .const_SacredFireSpeed = 4096};
	VehAIRoadPlan plan = {.chargeDirection = 1, .chargeDistance = 3600};
	CTR_TEST_CHECK(!VehAI_ChargeDrive(&racer, &plan, pos, target, 15360, 55, 0, true),
	               "routes without a trained target keep their regular driving");
	plan.chargeTarget = 2400;
	plan.saveHop = true;
	CTR_TEST_CHECK(!VehAI_ChargeDrive(&racer, &plan, pos, target, 15360, 55, 0, true),
	               "a required jump takes precedence over building reserves");
	plan.saveHop = false;
	racer.clockReceive = 32;
	CTR_TEST_CHECK(!VehAI_ChargeDrive(&racer, &plan, pos, target, 15360, 55, 0, true),
	               "a clock interruption cancels the practice request");
	racer.clockReceive = 0;
	CTR_TEST_CHECK(VehAI_ChargeDrive(&racer, &plan, pos, target, 15360, 55, 0, true) &&
	               (racer.drivingAI.held & BTN_L1) && (racer.drivingAI.held & BTN_CROSS),
	               "a clear approach with an empty bank requests a real drift hop");
	racer.reserves = 2700;
	CTR_TEST_CHECK(VehAI_ChargeDrive(&racer, &plan, pos, target, 15360, 55, 0, true) &&
	               racer.drivingAI.held == BTN_CROSS, "a funded kart can carry its speed through the same bend");
	racer.reserves = 0;
	plan.chargeDistance = 420;
	CTR_TEST_CHECK(VehAI_ChargeDrive(&racer, &plan, pos, target, 15360, 55, 0, true) &&
	               racer.drivingAI.held == BTN_CROSS, "do not start a charge too close to the exit");
	racer.kartState = KS_DRIFTING;
	racer.buttonUsedToStartDrift = BTN_L1;
	racer.multDrift = 1024;
	racer.turbo_MeterRoomLeft = 480;
	racer.reserves = 96;
	racer.fireSpeedCap = 4096;
	VehAI_ChargeDrive(&racer, &plan, pos, target, 15360, 55, 0, true);
	CTR_TEST_CHECK(!(racer.drivingAI.held & BTN_R1), "a low bank cannot bypass the legal tap window");
	racer.turbo_MeterRoomLeft = 160;
	VehAI_ChargeDrive(&racer, &plan, pos, target, 15360, 55, 0, true);
	CTR_TEST_CHECK((racer.drivingAI.held & (BTN_L1 | BTN_R1)) == (BTN_L1 | BTN_R1),
	               "save the fire using the other shoulder while still in the window");
	racer.drivingAI.previousHeld = BTN_L1 | BTN_R1;
	VehAI_ChargeDrive(&racer, &plan, pos, target, 15360, 55, 0, true);
	CTR_TEST_CHECK(!(racer.drivingAI.held & BTN_R1), "release between taps");
	CTR_TEST_CHECK(racer.speedApprox == 15360 && racer.reserves == 96 && racer.fireSpeedCap == 4096 &&
	               racer.turbo_MeterRoomLeft == 160 && racer.KartStates.Drifting.numBoostsSuccess == 0,
	               "only the player physics can award speed, reserves or a successful boost");
	racer.drivingAI.previousHeld = 0;
	racer.fireSpeedCap = 5800;
	racer.reserves = 1500;
	racer.turbo_MeterRoomLeft = 32;
	VehAI_ChargeDrive(&racer, &plan, pos, target, 15360, 55, 0, true);
	CTR_TEST_CHECK(!(racer.drivingAI.held & BTN_R1), "do not overwrite a stronger super-pad boost");
	racer.kartState = KS_NORMAL;
	racer.drivingAI.previousHeld = 0;
	racer.reserves = 160;
	plan.airCarryThreshold = 160;
	plan.carryAngle = 420;
	CTR_TEST_CHECK(VehAI_CarryTurn(&racer, &plan, 15360, -420), "local carry includes the practised limit");
	CTR_TEST_CHECK(!VehAI_CarryTurn(&racer, &plan, 15360, 421), "steeper turns keep the emergency pivot");
	plan.carryAngle = 0;
	const Vec3 apex = {420, 0, 0};
	VehAI_ChargeDrive(&racer, &plan, pos, apex, 15360, 600, 0, false);
	CTR_TEST_CHECK(racer.drivingAI.held == BTN_CROSS && !racer.drivingAI.arc.airBrake && racer.drivingAI.steer < 128,
	               "a funded airborne turn retains throttle and steering");
	racer.drivingAI.yieldAction = VEH_AI_BRAKE;
	CTR_TEST_CHECK(!VehAI_CarryTurn(&racer, &plan, 15360, 600), "traffic can veto the carry");
	racer.drivingAI.yieldAction = 0;
	racer.reserves = 96;
	VehAI_ChargeDrive(&racer, &plan, pos, apex, 15360, 600, 0, false);
	CTR_TEST_CHECK((racer.drivingAI.held & BTN_SQUARE) && racer.drivingAI.arc.airBrake && racer.reserves == 96,
	               "a tight turn below the trained threshold still asks for the usual pivot");
}

static void TestWeaponJudgement(void)
{
	CTR_TEST_SECTION("Item timing, observed motion and driver-specific judgement");
	int count[4] = {0};
	const int skills[] = {20, 40, 70, 90};
	for (unsigned n = 0; n < 80; n++)
	{
		const u32 roll = VehAIItem_Opportunity(1327, n, 0);
		CTR_TEST_CHECK_EQ(roll, VehAIItem_Opportunity(1327, n, 0), "the same pickup keeps the same judgement");
		for (int i = 0; i < len(skills); i++)
		{
			count[i] += VehAIItem_Anticipate(skills[i], roll);
		}
		CTR_TEST_CHECK(VehAIItem_Fuse(100, roll) >= 3 && VehAIItem_Fuse(20, roll) > VehAIItem_Fuse(90, roll),
		               "accuracy shortens the follow-up without instantaneous taps");
	}
	CTR_TEST_CHECK(count[0] == 0 && count[1] > 0 && count[1] < count[2] && count[2] < count[3] && count[3] == 80,
	               "anticipation becomes more consistent with skill");
	const Vec3 crossing = {-20, 0, 36}, leaving = {20, 0, 36};
	CTR_TEST_CHECK(VehAITargeting_Miss(300, 900, crossing, 0, 1, false, 100) < 60 &&
	               VehAITargeting_Miss(300, 900, leaving, 0, 1, false, 100) > 450,
	               "predict crossings instead of firing at the old position");
	CTR_TEST_CHECK(VehAITargeting_Miss(0, -620, crossing, 0, 1, false, 100) > 1000 &&
	               VehAITargeting_Miss(0, -620, (Vec3){0, 0, 36}, 0, 1, true, 100) < 10,
	               "a chaser requires a backwards shot");
	float landing;
	CTR_TEST_CHECK(VehAITargeting_Potion(1950, 20, 0, 40, 0, 90, &landing) && fabsf(landing - 3000) < 1,
	               "a thrown potion can land just ahead of a moving kart");
	CTR_TEST_CHECK(!VehAITargeting_Potion(2800, 0, 0, 50, 0, 90, &landing) &&
	               !VehAITargeting_Potion(1950, 0, 340, 40, 0, 90, &landing) &&
	               !VehAITargeting_Potion(1950, 0, 0, 40, 20, 90, &landing),
	               "avoid a late throw, another deck or a target moving out of lane");
	struct Driver target = {.heldItemID = HELD_ITEM_BOMB_1X};
	target.drivingAI.held = BTN_DOWN | BTN_SQUARE;
	CTR_TEST_CHECK(VehAI_ConflictingAim(&target, BTN_CIRCLE) && !VehAI_ConflictingAim(&target, BTN_CIRCLE | BTN_DOWN),
	               "do not accidentally shoot backwards during an air turn");
	target.heldItemID = HELD_ITEM_POTION;
	CTR_TEST_CHECK(VehAI_ConflictingAim(&target, BTN_CIRCLE | BTN_UP) && !VehAI_ConflictingAim(&target, BTN_CIRCLE),
	               "do not cancel a pivot to lob a beaker");
}

static void TestRacecraft(void)
{
	CTR_TEST_SECTION("field decisions use the driver's own controls and observable threats");
	static struct GameTracker race;
	struct GameTracker *previous = sdata->gGT;
	sdata->gGT = &race;
	race.gameMode1 = ARCADE_MODE;
	race.arcadeDifficulty = ARCADE_DIFFICULTY_ULTRA_HARD;
	struct Instance kart = {0};
	struct Driver a = {.instSelf = &kart, .kartState = KS_NORMAL, .heldItemID = HELD_ITEM_SMOKE};
	struct Driver b = {.driverID = 1, .kartState = KS_NORMAL};
	race.drivers[0] = &a;
	race.drivers[1] = &b;
	a.drivingAI.decisionRng = 1;
	VehAI_SetAbilities(&a, (VehAIAbilities){.items = 100, .traffic = 100, .consistency = 100});
	a.drivingAI.style = (VehAIStyle){.enabled = true, .awareness = 100, .composure = 100, .defence = 100};
	struct Model model = {.id = DYNAMIC_ROCKET};
	b.posCurr.z = -180 * 256;
	b.posPrev.z = -150 * 256;
	CTR_TEST_CHECK(!VehAI_CrowdedLanding(&a), "a completed pass does not spoil a landing");
	b.instBubbleHold = &kart;
	CTR_TEST_CHECK(VehAI_CrowdedLanding(&a), "a nearby shield still warrants clearance");
	b.instBubbleHold = NULL;
	b.posPrev.z = -210 * 256;
	CTR_TEST_CHECK(VehAI_CrowdedLanding(&a), "a closing rival still affects the landing");
	b.posCurr = b.posPrev = (Vec3){0};
	struct TrackerWeapon weapon = {.driverParent = &b, .driverTarget = &a};
	struct Instance rocket = {.model = &model};
	struct Thread targeting = {.inst = &rocket, .object = &weapon};
	race.threadBuckets[TRACKING].thread = &targeting;
	rocket.matrix.t[2] = -660;
	CTR_TEST_CHECK(!VehAI_UseItem(&a, 0, 0, NULL) && !VehAI_UseItem(&a, 0, 0, NULL),
	               "even a strong defender needs time to react");
	CTR_TEST_CHECK_EQ(VehAI_UseItem(&a, 0, 0, NULL), BTN_CIRCLE, "a real locked rocket prompts a timed smoke drop");
	CTR_TEST_CHECK(a.heldItemID == HELD_ITEM_SMOKE && weapon.driverTarget == &a, "the decision cannot cancel a lock or spend inventory");
	targeting.flags = THREAD_FLAG_DEAD;
	CTR_TEST_CHECK(!VehAI_UseItem(&a, 0, 0, NULL) && !a.drivingAI.warningTicks, "a vanished rocket clears the reaction");
	targeting.flags = 0;
	a.drivingAI.style.defence = 0;
	for (int i = 0; i < 6; i++)
	{
		CTR_TEST_CHECK(!VehAI_UseItem(&a, 0, 0, NULL), "good aim alone cannot buy a quick counter");
	}
	a.heldItemID = HELD_ITEM_BOMB_1X;
	CTR_TEST_CHECK(VehAI_CounterBomb(&a, &targeting), "a trailing missile can be met with a rear bomb");
	rocket.matrix.t[0] = 520;
	CTR_TEST_CHECK(!VehAI_CounterBomb(&a, &targeting), "a missile off the rear axis does not waste a bomb");
	a.instTntRecv = &rocket;
	CTR_TEST_CHECK(!VehAI_UseItem(&a, 0, 0, NULL) && !a.drivingAI.warningTicks, "a carried crate takes priority over a counter");
	a.drivingAI.personaSeed = 0;
	a.collisionFlags = DRIVER_COLL_FLAG_GROUNDED;
	a.drivingAI.abilities.jumps = 100;
	a.drivingAI.decisionRng = 1;
	CTR_TEST_CHECK(VehAI_RemoveTnt(&a) && VehAI_RemoveTnt(&a) && !(a.drivingAI.held & BTN_L1),
	               "a poor defender with strong jump skills still has to notice carried TNT");
	a.drivingAI.style.defence = 100;
	a.drivingAI.tntReactionTicks = 0;
	CTR_TEST_CHECK(VehAI_RemoveTnt(&a) && VehAI_RemoveTnt(&a) && (a.drivingAI.held & BTN_L1),
	               "the same jumper with good defence can start the hop rhythm earlier");
	a.instTntRecv = NULL;
	const int oldMissileSpeed = g_config.missileSpeedMultiplier;
	g_config.missileSpeedMultiplier = 100;
	rocket.matrix.t[0] = 0;
	rocket.matrix.t[2] = -1420;
	CTR_TEST_CHECK(!VehAI_TrapWindow(&a, &targeting), "do not drop before the brief distraction window");
	rocket.matrix.t[2] = -680;
	CTR_TEST_CHECK(VehAI_TrapWindow(&a, &targeting), "the approaching missile can reach the mine during its distraction");
	g_config.missileSpeedMultiplier = oldMissileSpeed;

	weapon.driverParent = &a;
	weapon.driverTarget = &b;
	b.posCurr.z = b.posPrev.z = 710 * 256;
	a.heldItemID = HELD_ITEM_MISSILE_3X;
	CTR_TEST_CHECK(!VehAI_MissileTarget(&a), "do not waste the next missile on our own active lock");
	struct Driver c = {.driverID = 2, .kartState = KS_NORMAL};
	c.posCurr.z = c.posPrev.z = 1090 * 256;
	race.drivers[2] = &c;
	CTR_TEST_CHECK(VehAI_MissileTarget(&a) == &c, "a second visible target is eligible for the next missile");
	c.invisibleTimer = 10;
	targeting.flags = THREAD_FLAG_DEAD;
	CTR_TEST_CHECK(VehAI_MissileTarget(&a) == &b, "a visible target becomes eligible when the previous missile is gone");
	race.threadBuckets[TRACKING].thread = NULL;
	race.drivers[2] = NULL;

	// A lock during a powerslide is not yet a good launch.
	g_config.missileSpeedMultiplier = 100;
	a.rotCurr.y = 740;
	CTR_TEST_CHECK(!VehAI_MissileOpening(&a, &b, 100) && VehAI_MissileOpening(&a, &b, 20),
	               "experienced drivers wait for the nose to face the target");
	a.rotCurr.y = 0;
	CTR_TEST_CHECK(VehAI_MissileOpening(&a, &b, 100), "a straight shot is a real opportunity");
	b.instBubbleHold = &rocket;
	CTR_TEST_CHECK(!VehAI_MissileOpening(&a, &b, 100), "hold one missile against a distant shield");
	a.numHeldItems = 2;
	CTR_TEST_CHECK(VehAI_MissileOpening(&a, &b, 100), "a stack can trade its first shot for the shield");
	a.numHeldItems = 0;
	b.instBubbleHold = NULL;
	b.posCurr.z = 1400 * 256;
	b.posPrev.z = 1330 * 256;
	CTR_TEST_CHECK(!VehAI_MissileOpening(&a, &b, 100), "a distant boosted kart can outrun an ordinary lock for too long");
	a.numWumpas = DRIVER_WUMPA_JUICED_COUNT;
	CTR_TEST_CHECK(VehAI_MissileOpening(&a, &b, 100), "an upgraded missile closes the gap");
	a.numWumpas = 0;
	g_config.missileSpeedMultiplier = oldMissileSpeed;

	b.posCurr.z = -610 * 256;
	b.posPrev.z = -565 * 256;
	CTR_TEST_CHECK(!VehAI_Pursued(&a, 1100, 175, 100), "a receding racer will not reach the trap");
	b.posPrev.z = -655 * 256;
	CTR_TEST_CHECK(VehAI_Pursued(&a, 1100, 175, 100), "a closing racer on the same line can reach the trap");
	s_shotBlocked = true;
	CTR_TEST_CHECK(!VehAI_Pursued(&a, 1100, 175, 100), "a pursuer behind a wall cannot be targeted");
	s_shotBlocked = false;
	a.heldItemID = HELD_ITEM_TNT;
	const VehAIItemSkills skills = VehAIItem_Skills(a.drivingAI.abilities, &a.drivingAI.style);
	b.posCurr.z = b.posPrev.z = -1650 * 256;
	s_boxAhead = true;
	CTR_TEST_CHECK(VehAI_RefreshTrap(&a, NULL, 20, 10, skills), "a visible fresh box and pursuit offer a useful replacement");
	VehAIRoadPlan launch = {.committed = true};
	CTR_TEST_CHECK(!VehAI_RefreshTrap(&a, &launch, 20, 10, skills), "a committed jump takes precedence over replacement");
	s_boxAhead = false;
	CTR_TEST_CHECK(!VehAI_RefreshTrap(&a, NULL, 20, 10, skills), "a spent or absent box is no replacement");
	a.stepFlagSet = COLL_STEP_TRIGGER_TURBO_PAD;
	CTR_TEST_CHECK(!VehAI_RefreshTrap(&a, NULL, 20, 10, skills), "a stopped racer behind us is not crossing the pad");
	b.posPrev.z -= 62 * 256;
	CTR_TEST_CHECK(VehAI_RefreshTrap(&a, NULL, 20, 10, skills), "a visible racer following onto the pad makes a trap worthwhile");
	CTR_TEST_CHECK(!VehAI_RefreshTrap(&a, &launch, 20, 10, skills), "the pad strategy cannot break a takeoff");
	a.stepFlagSet = 0;
	a.actionsFlagSet = ACTION_AIRBORNE;
	s_runoffMissing = true;
	b.posCurr.z = -560 * 256;
	b.posPrev.z = -610 * 256;
	CTR_TEST_CHECK(!VehAI_ItemAction(&a, 0, 0, false) && VehAI_ItemAction(&a, 0, 0, true) == BTN_CIRCLE,
	               "hold a trap over a void unless defending against a lock");
	s_runoffMissing = false;
	a.actionsFlagSet = 0;
	b.posCurr.z = b.posPrev.z = -1650 * 256;

	a.heldItemID = HELD_ITEM_ROULETTE;
	a.itemRollTimer = 46;
	CTR_TEST_CHECK(!VehAI_QuickRoll(&a, skills, false), "a chaser alone does not force a fast roulette stop");
	s_incomingShot = true;
	CTR_TEST_CHECK(VehAI_QuickRoll(&a, skills, false), "a visible projectile warrants accelerating a permitted roll");
	a.rainCloudEffect = RAIN_CLOUD_EFFECT_ITEM_ROLL;
	CTR_TEST_CHECK(!VehAI_QuickRoll(&a, skills, true), "a red beaker's item scramble is not a usable roll");
	a.rainCloudEffect = RAIN_CLOUD_EFFECT_NONE;
	a.itemRollTimer = VEH_ITEM_ROLL_FAST_STOP_FRAMES;
	CTR_TEST_CHECK(!VehAI_QuickRoll(&a, skills, true), "a lock cannot bypass the minimum roulette time");
	struct Instance bubble = {0};
	a.instBubbleHold = &bubble;
	CTR_TEST_CHECK(VehAI_KeepShield(&a, NULL, 0), "hold protection against an observed projectile");
	s_incomingShot = false;
	CTR_TEST_CHECK(!VehAI_KeepShield(&a, NULL, 0), "a clear approach releases the shield");
	b.posCurr.z = 490 * 256;
	b.posPrev.z = 478 * 256;
	CTR_TEST_CHECK(!VehAI_KeepShield(&a, NULL, 0), "a clear shot pulling away is not a threat to a defensive racer");
	b.posPrev.z = 530 * 256;
	CTR_TEST_CHECK(VehAI_KeepShield(&a, NULL, 0), "a closing contact is a reason to save protection");
	b.posCurr.z = b.posPrev.z = 855 * 256;
	a.instBubbleHold = NULL;
	a.heldItemID = HELD_ITEM_SHIELD;
	a.numWumpas = 9;
	a.PickupWumpaHUD.numCollected = 1;
	a.PickupWumpaHUD.cooldown = 4;
	CTR_TEST_CHECK(VehAI_ChargeSoon(&a, skills, NULL), "a patient driver can wait a few ticks for a blue shield");
	CTR_TEST_CHECK(!VehAI_ChargeSoon(&a, skills, &launch), "a launch takes precedence over juicing");
	s_incomingShot = true;
	CTR_TEST_CHECK(!VehAI_ChargeSoon(&a, skills, NULL), "a shot takes precedence over the last fruit");
	s_incomingShot = false;
	a.PickupWumpaHUD.numCollected = 0;
	CTR_TEST_CHECK(!VehAI_ChargeSoon(&a, skills, NULL), "do not wait for fruit after losing a pickup");
	a.raceItems.drops = 1;
	a.raceItems.dripMS = 250;
	CTR_TEST_CHECK(VehAI_ChargeSoon(&a, skills, NULL), "the last Wumpa Drip is another visible opportunity");
	a.raceItems.drops = 0;
	s_fruitAhead = true;
	CTR_TEST_CHECK(VehAI_ChargeSoon(&a, skills, NULL), "prefer a visible upgrade in reach");
	a.numWumpas = 10;
	CTR_TEST_CHECK(!VehAI_ChargeSoon(&a, skills, NULL), "do not wait when already juiced");
	a.numWumpas = 0;
	s_fruitAhead = false;
	a.heldItemID = HELD_ITEM_NONE;
	a.itemRollTimer = 0;

	const int oldRadius = g_config.bombExplosionRadiusMultiplier;
	g_config.bombExplosionRadiusMultiplier = 100;
	struct Instance bomb = {.thread = &targeting};
	a.instBombThrow = &bomb;
	b.posCurr.z = b.posPrev.z = 855 * 256;
	bomb.matrix.t[2] = 740;
	CTR_TEST_CHECK(VehAI_Detonate(&a, 95), "press Circle with a rival in the observed blast radius");
	bomb.matrix.t[2] = -530;
	CTR_TEST_CHECK(VehAI_Intercept(&a, &targeting, 100), "a rear bomb can be detonated as a visible rocket crosses its blast");
	s_shotBlocked = true;
	CTR_TEST_CHECK(!VehAI_Intercept(&a, &targeting, 100), "a wall hides the interception");
	s_shotBlocked = false;
	bomb.matrix.t[2] = 250;
	CTR_TEST_CHECK(!VehAI_Detonate(&a, 95), "keep rolling when nobody is in range");
	a.instBombThrow = NULL;
	g_config.bombExplosionRadiusMultiplier = oldRadius;

	CTR_TEST_SECTION("Recovery discards stale intent and respects exits");
	a.drivingAI.escapeTicks = 20;
	a.drivingAI.reverseTicks = 18;
	a.drivingAI.laneTarget = -160;
	a.drivingAI.warningTicks = 3;
	a.drivingAI.slideHopTicks = 40;
	a.drivingAI.manoeuvre.count = 3;
	a.drivingAI.held = 0;
	a.const_Speed_ClassStat = 14500;
	a.speedApprox = 3500;
	a.kartState = KS_BLASTED;
	CTR_TEST_CHECK(!VehAI_AfterImpact(&a) && !a.drivingAI.reverseTicks, "discard old reverse while controls are locked");
	a.kartState = KS_NORMAL;
	CTR_TEST_CHECK(VehAI_AfterImpact(&a) && a.drivingAI.impactTicks == VEH_AI_RESTART_TICKS &&
	               !a.drivingAI.escapeTicks && !a.drivingAI.warningTicks && !a.drivingAI.slideHopTicks &&
	               !a.drivingAI.manoeuvre.count && !a.drivingAI.laneTarget, "start one fresh plan on return to control");
	CTR_TEST_CHECK(!VehAI_AfterImpact(&a) && a.drivingAI.impactTicks == VEH_AI_RESTART_TICKS - 1, "impact window counts down");
	const VehAIRoadPlan open = {0};
	s_corridorBlocked = true;
	CTR_TEST_CHECK(!VehAI_Restart(&a, &open, (Vec3){0}, 0), "no forced acceleration into a wall");
	s_corridorBlocked = false;
	CTR_TEST_CHECK(!VehAI_Restart(&a, &launch, (Vec3){0}, 0), "the landing owns its throttle");
	CTR_TEST_CHECK(VehAI_Restart(&a, &open, (Vec3){0}, 0) && a.drivingAI.held == BTN_CROSS &&
	               a.speedApprox == 3500 && !a.reserves, "request acceleration through the pad only");
	s_runoffMissing = true;
	CTR_TEST_CHECK(!VehAI_CatchEdge(&a, &launch, (Vec3){0}, 800) && VehAI_CatchEdge(&a, &open, (Vec3){0}, 800) &&
	               a.drivingAI.held == (BTN_SQUARE | BTN_DOWN), "a visible drop after a hit requests a turn outside committed jumps");
	CTR_TEST_CHECK_EQ(a.drivingAI.steer, 1, "braking a forward kart keeps its turn direction");
	a.speedApprox = 0;
	CTR_TEST_CHECK(VehAI_CatchEdge(&a, &open, (Vec3){0}, 800) && a.drivingAI.steer == 255, "reverse from rest accounts for steering inversion");
	a.speedApprox = -900;
	CTR_TEST_CHECK(VehAI_CatchEdge(&a, &open, (Vec3){0}, -800) && a.drivingAI.steer == 1, "reverse recovery also turns the other way");
	s_runoffMissing = false;
	a.kartState = KS_MASK_GRABBED;
	CTR_TEST_CHECK(!VehAI_AfterImpact(&a) && !a.drivingAI.impactTicks, "rescue owns the next rejoin");
	sdata->gGT = previous;
}

static void TestCrowdedCrossings(void)
{
	CTR_TEST_SECTION("Recovery on stacked roads and exposed banks");
	const VehAIRoadNetwork *saved = s_roadNetwork;
	const VehAIRoadArea areas[] = {
		{.checkpoint = 0},
		{.checkpoint = 1, .center = {0, 0, 1430},
		 .corners = {{-400,0,970}, {400,0,970}, {-400,0,1880}, {400,0,1880}}},
		{.checkpoint = 2}
	};
	const u8 distance[] = {0,1,18, 18,0,17, 19,20,0};
	VehAIRoadEdge edge = {.kind = ROAD_DROP, .to = 1, .a = {0,820,0}, .b = {0,0,1430}, .minSpeed = 9600};
	const VehAIRoadNetwork network = {.areas = areas, .numAreas = len(areas), .edges = &edge, .numEdges = 1,
	                                  .distance = distance, .checkpointCount = 3};
	s_roadNetwork = &network;
	struct Driver d = {.kartState = KS_NORMAL, .const_Gravity = 900, .speedApprox = 9400, .const_Speed_ClassStat = 15000};
	const Vec3 lip = {0,820,0};
	d.drivingAI.roadLink = 1;
	d.drivingAI.roadPhase = ROAD_APPROACH;
	const Vec3 below = {0,-900,0};
	CTR_TEST_CHECK(!VehAIRoad_BelowCrossing(&d, 2, below), "passing over another road cannot cancel the approach");
	d.collisionFlags = DRIVER_COLL_FLAG_GROUNDED;
	CTR_TEST_CHECK(VehAIRoad_BelowCrossing(&d, 2, below) && !VehAIRoad_BelowCrossing(&d, 1, below) &&
	               !VehAIRoad_BelowCrossing(&d, 2, lip), "only contact on a separate lower deck releases the stale crossing");
	CTR_TEST_CHECK(VehAIRoad_ShortOfBank(&d, &edge, lip, 0, 1, 0, 0), "a slow mask restart needs the normal hop");
	d.velocity.y = 32 * 256;
	CTR_TEST_CHECK(!VehAIRoad_ShortOfBank(&d, &edge, lip, 0, 1, 0, 0), "an uphill launch already reaches the bank");
	d.velocity.y = 0;
	d.kartState = KS_BLASTED;
	CTR_TEST_CHECK(!VehAIRoad_ShortOfBank(&d, &edge, lip, 0, 1, 0, 0), "an item lock cannot request a recovery hop");
	d.kartState = KS_NORMAL;
	d.speedApprox = 18000;
	edge.kind = ROAD_RAMP;
	edge.b.y = 900;
	CTR_TEST_CHECK(VehAIRoad_RampBrake(&d, &edge, 390), "spare speed allows alignment");
	CTR_TEST_CHECK(VehAIRoad_SaveCrestHop(&d, (Vec3){0}, lip, (Vec3){0,420,3200}, 3200, false),
	               "reserve the takeoff on a fast approach to a climbing ramp");
	d.speedApprox = 11000;
	CTR_TEST_CHECK(!VehAIRoad_RampBrake(&d, &edge, 390) && VehAIRoad_RampBrake(&d, &edge, 780),
	               "keep launch speed unless approaching sideways");
	d.drivingAI.abilitiesReady = true;
	d.drivingAI.abilities.turning = 100;
	d.collisionFlags = 0;
	d.velocity = (Vec3){0, -24 * 256, 42 * 256};
	VehAIRoadPlan bend = {.active = true, .guided = true};
	const Vec3 above = {0, 300, 0}, exit = {550, 0, 200};
	s_runoffLimit = 380;
	VehAI_AirTurn(&d, &bend, above, exit, d.speedApprox, 600, 0, false);
	CTR_TEST_CHECK(d.drivingAI.held == (BTN_DOWN | BTN_SQUARE) && d.drivingAI.steer == 1 &&
	               d.velocity.z == 42 * 256 && d.speedApprox == 11000, "turn back towards the supported exit using only pad input");
	d.drivingAI.held = BTN_CROSS;
	VehAI_AirTurn(&d, &bend, above, exit, d.speedApprox, 600, 0, true);
	CTR_TEST_CHECK(d.drivingAI.held == BTN_CROSS, "release the emergency correction at touchdown");
	bend.hop = true;
	VehAI_AirTurn(&d, &bend, above, exit, d.speedApprox, 600, 0, false);
	CTR_TEST_CHECK(d.drivingAI.held == BTN_CROSS, "a planned takeoff keeps its input");
	bend.hop = false;
	s_runoffLimit = 0;
	CTR_TEST_CHECK(!VehAI_ExposedLanding(&d, &bend, above, exit, 600), "ordinary runoff preserves the driving plan");
	s_roadNetwork = saved;
}

static void TestPinnedExit(void)
{
	CTR_TEST_SECTION("Escape from posts after a collision");
	const Vec3 start = {0}, goal = {0, 0, 800};
	VehAIRoadPlan plan = {.active = true};
	struct Driver driver = {.kartState = KS_NORMAL, .actionsFlagSet = ACTION_DRIVING_AGAINST_WALL,
	                        .collisionFlags = DRIVER_COLL_FLAG_GROUNDED | DRIVER_COLL_FLAG_SURFACE_PUSHBACK};
	driver.drivingAI.noProgressTicks = 4;
	s_shotBlocked = true;
	CTR_TEST_CHECK(!VehAI_Pinned(&driver, &plan, start), "ignore a brief wall rub");
	driver.drivingAI.impactTicks = 15;
	CTR_TEST_CHECK(VehAI_Pinned(&driver, &plan, start), "an item impact can press a kart against a post");
	driver.drivingAI.impactTicks = 0;
	driver.drivingAI.noProgressTicks = 22;
	CTR_TEST_CHECK(VehAI_Pinned(&driver, &plan, start), "persistent contact also warrants a way out");
	plan.preparing = true;
	CTR_TEST_CHECK(!VehAI_Pinned(&driver, &plan, start), "leave ramp alignment in charge");
	plan.preparing = false;
	driver.speedApprox = 7000;
	CTR_TEST_CHECK(!VehAI_Pinned(&driver, &plan, start), "a moving kart can steer normally");
	driver.speedApprox = 0;
	driver.collisionFlags &= ~DRIVER_COLL_FLAG_GROUNDED;
	CTR_TEST_CHECK(!VehAI_Pinned(&driver, &plan, start), "wait for the wheels to touch down");
	driver.collisionFlags |= DRIVER_COLL_FLAG_GROUNDED;
	CTR_TEST_CHECK(!VehAI_HoldExit(&driver, &plan, start, true, goal), "do not attempt an exit through another wall");
	s_shotBlocked = false;
	CTR_TEST_CHECK(!VehAI_Pinned(&driver, &plan, start), "a clear nose needs no detour");
	driver.drivingAI.escapeTicks = 6;
	driver.drivingAI.escapeAngle = 300;
	driver.speedApprox = -600;
	driver.forwardDir = -1;
	CTR_TEST_CHECK(VehAI_HoldExit(&driver, &plan, start, false, goal) && driver.drivingAI.steer == 255,
	               "steer into the exit while the kart is rolling backwards");
	driver.speedApprox = 600;
	CTR_TEST_CHECK(VehAI_HoldExit(&driver, &plan, start, false, goal) && driver.drivingAI.steer == 1,
	               "switch the stick back as soon as the kart rolls forward");
	driver.collisionFlags = 0;
	driver.speedApprox = 0;
	driver.drivingAI.escapeAngle = 720;
	CTR_TEST_CHECK(VehAI_HoldExit(&driver, &plan, start, false, goal) && driver.drivingAI.steer == 255 &&
	               driver.drivingAI.held == (BTN_SQUARE | BTN_DOWN), "down and brake engage reverse from rest");
	plan.hop = true;
	CTR_TEST_CHECK(!VehAI_HoldExit(&driver, &plan, start, false, goal) && !driver.drivingAI.escapeTicks,
	               "release the exit as soon as the planned jump takes priority");
}

static void TestIcyRoad(void)
{
	CTR_TEST_SECTION("Ice shoulders, controls and consecutive ramps");
	const VehAIRoadNetwork *saved = s_roadNetwork;
	VehAIRoadArea areas[] = {
		{.terrain = TERRAIN_ICE, .corners = {{-700, 0, -800}, {700, 0, -800}, {700, 0, 800}, {-700, 0, 800}}},
		{.terrain = TERRAIN_ICE, .center = {1400, 0, 0}, .first = 1, .count = 1,
		 .corners = {{700, 0, -800}, {2100, 0, -800}, {2100, 0, 800}, {700, 0, 800}}},
	};
	VehAIRoadEdge edges[] = {
		{.kind = ROAD_WALK, .to = 1, .a = {700, 0, 800}, .b = {700, 0, -800}},
		{.kind = ROAD_WALK, .to = 0, .a = {700, 0, -800}, .b = {700, 0, 800}},
		{.kind = ROAD_RAMP, .to = 1},
	};
	u16 ramps[] = {2, ROAD_NONE};
	const u16 anchors[] = {0, ROAD_NONE};
	const u8 distance[] = {0};
	VehAIRacingPoint curve[] = {
		{.position = {0, 0, 0}, .connected = true},
		{.position = {0, 0, 1000}, .connected = true},
		{.position = {0, 0, 2000}},
	};
	const VehAIRoadNetwork ice = {
		.areas = areas, .numAreas = len(areas), .edges = edges, .numEdges = len(edges), .rampApproach = ramps,
		.checkpointCount = 1, .distance = distance, .cornerGuide = curve, .cornerAnchors = anchors, .cornerCount = len(curve),
	};
	s_roadNetwork = &ice;
	VehAIRoadPlan plan = {.active = true, .referenceAllowed = true};
	struct Driver d = {.kartState = KS_NORMAL, .collisionFlags = DRIVER_COLL_FLAG_GROUNDED, .currentTerrain = TERRAIN_ICE};
	d.drivingAI.roadArea = 1;
	d.velocity.z = 40 * 256;
	Vec3 aim = {0, 0, 400};
	CTR_TEST_CHECK(!VehAIRoad_IceLine(&d, &plan, (Vec3){0}, true, &aim) && aim.x == 0, "flat ice retains the normal line");
	areas[0].corners[1].y = areas[0].corners[2].y = 280;
	s_corridorBlocked = true;
	CTR_TEST_CHECK(VehAIRoad_IceLine(&d, &plan, (Vec3){0}, true, &aim) && aim.x == 0, "do not steer into a wall on the high side");
	s_corridorBlocked = false;
	CTR_TEST_CHECK(VehAIRoad_IceLine(&d, &plan, (Vec3){0}, true, &aim) && aim.x > 0 && aim.y == 0 && aim.z == 400,
	               "bias the aim uphill across a bank");
	d.drivingAI.routeChoice.active = true;
	CTR_TEST_CHECK(!VehAIRoad_IceLine(&d, &plan, (Vec3){0}, true, &aim), "leave a chosen split alone");
	d.drivingAI.routeChoice.active = false;
	plan.preparing = true;
	CTR_TEST_CHECK(!VehAIRoad_IceLine(&d, &plan, (Vec3){0}, true, &aim), "jump alignment owns its target");
	plan.preparing = false;
	VehAIRoad_IceGuide(&d, (Vec3){0}, &plan);
	CTR_TEST_CHECK(plan.guided && plan.further.z > plan.target.z && plan.target.z > 0, "preview a continuous bend on sloping ice");
	plan.target.x = 500;
	VehAIRoad_IceGuide(&d, (Vec3){0}, &plan);
	CTR_TEST_CHECK_EQ(plan.target.x, 500, "keep a previously selected guide");
	plan.guided = false;
	curve[1].connected = false;
	VehAIRoad_IceGuide(&d, (Vec3){0}, &plan);
	CTR_TEST_CHECK(!plan.guided, "a broken guide cannot cross a gap");
	curve[1].connected = true;
	d.drivingAI.abilitiesReady = true;
	d.drivingAI.abilities.turning = VEH_AI_EXPERT_ABILITY;
	VehAIRoad_IceGuide(&d, (Vec3){0}, &plan);
	CTR_TEST_CHECK(!plan.guided, "an expert retains their own corner plan");
	d.drivingAI.abilities.turning = 40;
	areas[0].corners[1].y = 0;
	areas[0].corners[3].y = 280;
	d.velocity.x = 8 * 256;
	const Vec3 position = {600, 0, 0};
	aim = (Vec3){600, 0, 400};
	CTR_TEST_CHECK(VehAIRoad_IceLine(&d, &plan, position, false, &aim) && aim.x < position.x, "give a sliding kart room before an exposed edge");
	areas[0].count = 1;
	aim.x = position.x;
	CTR_TEST_CHECK(VehAIRoad_IceLine(&d, &plan, position, false, &aim) && aim.x == position.x,
	               "matching walk portals in either direction are safe to cross");
	d.drivingAI.roadArea = len(areas) + 1;
	CTR_TEST_CHECK(!VehAIRoad_IceLine(&d, &plan, position, true, &aim), "ignore a stale area after a track change");

	{
		const VehAIRoadNetwork *previous = s_roadNetwork;
		VehAIRoadArea lanes[4] = {{.count=1}, {.first=1, .count=2}, {.first=3, .count=1}, {0}};
		VehAIRoadEdge crossings[] = {
			{.source=0, .to=2, .kind=ROAD_RAMP, .b={0, 0, 1200}},
			{.source=1, .to=0, .kind=ROAD_WALK},
			{.source=1, .to=3, .kind=ROAD_RAMP, .a={600, 0, 0}, .b={600, 0, 1200}},
			{.source=2, .to=3, .kind=ROAD_WALK},
		};
		VehAIRoadNetwork pairNetwork = {.areas=lanes, .edges=crossings, .numEdges=len(crossings)};
		s_roadNetwork = &pairNetwork;
		const Vec3 inLane = {525, 0, -80};
		CTR_TEST_CHECK(VehAIRoad_MatchRamp(0, 1, inLane) == 2, "use the hop on the occupied strip of a wide ramp");
		CTR_TEST_CHECK(VehAIRoad_MatchRamp(0, 1, (Vec3){310, 0, -80}) == 0, "keep the selected lane near a seam");
		lanes[2].count = 0;
		CTR_TEST_CHECK(VehAIRoad_MatchRamp(0, 1, inLane) == 0, "disconnected landings cannot exchange lanes");
		lanes[2].count = 1;
		crossings[2].a.y = 165;
		CTR_TEST_CHECK(VehAIRoad_MatchRamp(0, 1, inLane) == 0, "stacked takeoffs cannot exchange lanes");
		s_roadNetwork = previous;
	}

	{
		const VehAIRoadNetwork *previous = s_roadNetwork;
		VehAIRoadArea shelfAreas[3] = {{.count=1}, {.first=1, .count=1}, {0}};
		VehAIRoadEdge steps[] = {
			{.source=0, .to=1, .kind=ROAD_DROP, .a={0, 260, -200}, .b={0, 0, 0}},
			{.source=1, .to=2, .kind=ROAD_RAMP, .a={0, 0, 600}, .b={400, -180, 2100}},
			{.source=1, .to=2, .kind=ROAD_WALK},
		};
		VehAIRoadNetwork network = {.areas=shelfAreas, .edges=steps, .numEdges=len(steps)};
		s_roadNetwork = &network;
		CTR_TEST_CHECK(VehAIRoad_ShelfRamp(steps) == 1, "look through a step to its compulsory launch");
		struct Driver kart = {0};
		kart.const_TurnRate = 26;
		kart.velocity.z = 45 * 256;
		const Vec3 entry = {0, 0, 0}, runway = {0, 0, 900};
		CTR_TEST_CHECK(!VehAIRoad_ShelfBrake(&kart, entry, entry, runway), "carry speed on line");
		kart.velocity.x = 60 * 256;
		CTR_TEST_CHECK(VehAIRoad_ShelfBrake(&kart, entry, entry, runway), "brake for a projected overshoot");
		kart.velocity.x = -60 * 256;
		CTR_TEST_CHECK(!VehAIRoad_ShelfBrake(&kart, (Vec3){450, 0, -700}, entry, runway), "allow steering toward the lane");
		CTR_TEST_CHECK(VehAIRoad_ShelfRamp(steps + 1) < 0, "a ramp cannot recursively hand off");
		shelfAreas[1].count = 2;
		CTR_TEST_CHECK(VehAIRoad_ShelfRamp(steps) < 0, "leave split routes to normal navigation");
		shelfAreas[1].count = 1;
		steps[1].kind = ROAD_JUMP;
		CTR_TEST_CHECK(VehAIRoad_ShelfRamp(steps) < 0, "do not force an optional jump");
		steps[1].kind = ROAD_RAMP;
		steps[1].b.z = -900;
		CTR_TEST_CHECK(VehAIRoad_ShelfRamp(steps) < 0, "do not aim across a switchback");
		s_roadNetwork = previous;
	}

	const Vec3 landing = {0, -125, 800};
	const VehAIRoadEdge first = {.kind = ROAD_RAMP, .to = 0};
	d.velocity.x = 0;
	d.velocity.z = 50 * 256;
	d.velocity.y = 25 * 256;
	d.const_Gravity = 3 * 256;
	CTR_TEST_CHECK(VehAIRoad_CoastRamp(&d, &first, (Vec3){0}, landing), "save the hop for the second ramp when momentum clears the first");
	d.velocity.y = 20 * 256;
	CTR_TEST_CHECK(VehAIRoad_CoastRamp(&d, &first, (Vec3){0}, landing), "the final supported step does not incur free fall");
	d.collisionFlags = 0;
	CTR_TEST_CHECK(!VehAIRoad_CoastRamp(&d, &first, (Vec3){0}, landing), "the airborne kart must account for gravity immediately");
	d.collisionFlags = DRIVER_COLL_FLAG_GROUNDED;
	d.velocity.y = 25 * 256;
	d.velocity.z = 25 * 256;
	CTR_TEST_CHECK(!VehAIRoad_CoastRamp(&d, &first, (Vec3){0}, landing), "a slow launch still requires the ordinary hop");
	d.velocity.z = 50 * 256;
	d.velocity.x = 40 * 256;
	CTR_TEST_CHECK(!VehAIRoad_CoastRamp(&d, &first, (Vec3){0}, landing), "a sideways launch lacks clearance");
	d.velocity.x = 0;
	areas[0].terrain = TERRAIN_ASPHALT;
	VehAIRoadEdge pair = first;
	pair.b = (SVec3){0, -125, 800};
	pair.minSpeed = 8000;
	d.speedApprox = 50 * 256;
	CTR_TEST_CHECK(VehAIRoad_CoastRamp(&d, &pair, (Vec3){0}, landing), "coast at speed to avoid skipping the second takeoff");
	d.speedApprox = 12000;
	CTR_TEST_CHECK(!VehAIRoad_CoastRamp(&d, &pair, (Vec3){0}, landing), "ordinary approaches keep their hop");
	d.speedApprox = 50 * 256;
	pair.b.z = 1400;
	CTR_TEST_CHECK(!VehAIRoad_CoastRamp(&d, &pair, (Vec3){0}, landing), "keep the launch on a long gap");
	pair.b.z = 800;
	d.drivingAI.abilities.turning = VEH_AI_EXPERT_ABILITY;
	CTR_TEST_CHECK(!VehAIRoad_CoastRamp(&d, &pair, (Vec3){0}, landing), "preserve the expert airborne turn plan");
	d.drivingAI.abilities.turning = 40;
	areas[0].terrain = TERRAIN_ICE;
	ramps[0] = ROAD_NONE;
	CTR_TEST_CHECK(!VehAIRoad_CoastRamp(&d, &first, (Vec3){0}, landing), "keep the normal hop on an isolated ramp");
	const Vec3 exit = {400, 50, 1400};
	const Vec3 wide = VehAIRoad_LineUpDrop(&d, position, landing, exit, 0, 1, 800, 600);
	CTR_TEST_CHECK(wide.x < exit.x && wide.z > 0 && wide.y == landing.y, "prioritise reaching the pad when drifting wide of it");
	CTR_TEST_CHECK_EQ(VehAIRoad_LineUpDrop(&d, position, landing, exit, 0, 1, 120, 600).z, exit.z,
	                  "release the drop correction before the exit");
	VehAIRoadEdge ramp = {.kind = ROAD_RAMP, .source = 0, .launch = {4096, 0, 0}, .a = {0, -125, 1600},
	                      .minSpeed = 9500, .launchWindow = 350};
	d.speedApprox = 7000;
	CTR_TEST_CHECK(VehAIRoad_LateRamp(&d, &ramp, 125, -50, 30, 200, 40, 220), "a slowed kart uses more runway");
	const Vec3 bendStart = {100, 0, 300}, dropLip = {1400, 0, 1040};
	Vec3 runIn = {0};
	CTR_TEST_CHECK(!VehAIRoad_DropRunIn(bendStart, dropLip, 0, 1, -740, 1300, &runIn),
	               "a supported bend keeps the direct approach to a drop");
	s_exitBlocked = true;
	CTR_TEST_CHECK(VehAIRoad_DropRunIn(bendStart, dropLip, 0, 1, -740, 1300, &runIn) &&
	               runIn.z < 700 && runIn.x == dropLip.x,
	               "line up behind the edge when the inside of the turn is missing");
	CTR_TEST_CHECK(!VehAIRoad_DropRunIn(bendStart, dropLip, 0, 1, -740, 200, &runIn),
	               "an aligned kart can drive over the lip without a detour");
	s_corridorBlocked = true;
	CTR_TEST_CHECK(!VehAIRoad_DropRunIn(bendStart, dropLip, 0, 1, -740, 1300, &runIn),
	               "reject a proposed run-in if it also crosses the void");
	s_corridorBlocked = s_exitBlocked = false;
	VehAIRoadEdge uphill = ramp;
	uphill.b.y = uphill.a.y - 100;
	CTR_TEST_CHECK(!VehAIRoad_RisingRunway(&uphill, 550, 2000, 220, 7000, 60, 130, 115),
	               "a drop to a lower bank keeps its normal launch timing");
	uphill.b.y = uphill.a.y + 10;
	CTR_TEST_CHECK(!VehAIRoad_RisingRunway(&uphill, 550, 2000, 20, 7000, 60, 130, 115),
	               "a shallow ripple does not extend a missed approach");
	CTR_TEST_CHECK(VehAIRoad_RisingRunway(&uphill, 550, 2000, 220, 7000, 60, 130, 115),
	               "a rising bank can continue past a nominal takeoff marker");
	CTR_TEST_CHECK(!VehAIRoad_RisingRunway(&uphill, 550, 2000, 220, -500, 60, 130, 115),
	               "do not prolong the approach during a descent");
	CTR_TEST_CHECK(!VehAIRoad_RisingRunway(&uphill, 1010, 2000, 320, 7000, 60, 130, 115),
	               "a second bank cannot extend an earlier launch");
	CTR_TEST_CHECK(!VehAIRoad_RisingRunway(&uphill, 550, 2000, 220, 7000, 60, 130, 580),
	               "keep a driver outside the lane in normal recovery");
	{
		struct Driver rising = {0};
		rising.velocity.y = 5200;
		rising.jump_CoyoteTimerMS = 64;
		VehAIRoadEdge crest = {.kind=ROAD_RAMP, .launchWindow=200, .b={0, 150, 1200}};
		CTR_TEST_CHECK(VehAIRoad_EarlyCrest(&rising, &crest, -240, 50, 42, 90, 110, 340), "catch the early uphill lip");
		CTR_TEST_CHECK(!VehAIRoad_EarlyCrest(&rising, &crest, -690, 50, 42, 90, 110, 340), "ignore a distant bump");
		rising.jump_CoyoteTimerMS = 0;
		CTR_TEST_CHECK(!VehAIRoad_EarlyCrest(&rising, &crest, -240, 50, 42, 90, 110, 340), "no hop after support expires");
		rising.jump_CoyoteTimerMS = 64;
		crest.launchAtGate = true;
		CTR_TEST_CHECK(!VehAIRoad_EarlyCrest(&rising, &crest, -240, 50, 42, 90, 110, 340), "respect a marked gate");
	}
	ramp.launchAtGate = uphill.launchAtGate = true;
	CTR_TEST_CHECK(!VehAIRoad_RisingRunway(&uphill, 550, 2000, 220, 7000, 60, 130, 115),
	               "a precise gate always takes priority over the slope");
	CTR_TEST_CHECK(!VehAIRoad_LateRamp(&d, &ramp, 125, -50, 30, 200, 40, 220), "a marked takeoff cannot be delayed");
	ramp.launchAtGate = false;
	d.speedApprox = 10500;
	CTR_TEST_CHECK(!VehAIRoad_LateRamp(&d, &ramp, 125, -50, 40, 200, 40, 220), "keep the normal launch at speed");
	const Vec3 start = {0, 0, 0};
	const Vec3 lead = VehAIRoad_SetUpRamp(&d, &ramp, start, landing, exit, 0, 1, 400);
	CTR_TEST_CHECK(lead.x > exit.x && lead.z == exit.z, "prepare a sharp turn toward the next ramp");
	d.velocity.x = 25 * 256;
	CTR_TEST_CHECK_EQ(VehAIRoad_SetUpRamp(&d, &ramp, start, landing, exit, 0, 1, 400).x, exit.x, "do not add to existing lateral motion");
	VehAIRoadEdge crest = {.kind = ROAD_RAMP, .source = 1, .launch = {0, 0, 4096}, .a = {0, 500, 1200}, .b = {0, 390, 2500}};
	d.velocity.x = d.velocity.z = 40 * 256;
	const Vec3 approach = {-300, 0, 0};
	const Vec3 lip = VehAIRoad_Vector(crest.a);
	s_boostFixture = true;
	CTR_TEST_CHECK(VehAIRoad_SkewedCrest(&d, approach, lip, &crest, 900, &aim) && aim.x < 0 && aim.z > 0,
	               "line up before crossing a boosted ice ramp sideways");
	s_corridorBlocked = true;
	CTR_TEST_CHECK(!VehAIRoad_SkewedCrest(&d, approach, lip, &crest, 900, &aim), "respect a blocked approach");
	s_corridorBlocked = false;
	crest.b.y = -200;
	CTR_TEST_CHECK(!VehAIRoad_SkewedCrest(&d, approach, lip, &crest, 900, &aim), "leave deep drops to the landing plan");
	crest.b.y = 390;
	d.velocity.x = 0;
	CTR_TEST_CHECK(!VehAIRoad_SkewedCrest(&d, approach, lip, &crest, 900, &aim), "leave straight approaches alone");
	d.velocity.x = 40 * 256;
	s_boostFixture = false;
	CTR_TEST_CHECK(!VehAIRoad_SkewedCrest(&d, approach, lip, &crest, 900, &aim), "keep ordinary unboosted ramps unchanged");
	s_roadNetwork = saved;
}

int main(void)
{
	TestPractisedApproach();
	TestIcyRoad();
	TestPinnedExit();
	TestCrowdedCrossings();
	{
		struct Driver entry = {.speedApprox = 13000, .kartState = KS_NORMAL};
		VehAIRoadEdge jump = {.kind = ROAD_JUMP, .launchAtGate = true};
		entry.collisionFlags = DRIVER_COLL_FLAG_GROUNDED;
		CTR_TEST_CHECK(!VehAIRoad_SaveLaunchHop(&entry, &jump, -1100), "a distant launch leaves time for a slide");
		entry.speedApprox = 17000;
		CTR_TEST_CHECK(VehAIRoad_SaveLaunchHop(&entry, &jump, -1100), "boosted approach protects the launch hop");
		CTR_TEST_CHECK(!VehAIRoad_SaveLaunchHop(&entry, &jump, 10), "a passed gate cannot hold the shoulder");
		entry.kartState = KS_DRIFTING;
		CTR_TEST_CHECK(!VehAIRoad_SaveLaunchHop(&entry, &jump, -700), "allow an existing slide to finish charging");
		entry.kartState = KS_NORMAL;
		jump.launchAtGate = false;
		CTR_TEST_CHECK(!VehAIRoad_SaveLaunchHop(&entry, &jump, -700), "ordinary crests keep their own timing");
		entry.speedApprox = 13000;
		entry.collisionFlags = 0;
		const Vec3 pos = {0, 10, 0}, high = {0, 180, 1100}, down = {0, 10, 1900};
		CTR_TEST_CHECK(VehAIRoad_SaveCrestHop(&entry, pos, high, down, 800, false), "save hop for the next raised lip");
		CTR_TEST_CHECK(!VehAIRoad_SaveCrestHop(&entry, pos, high, down, 1400, false), "long gaps retain the run-up boost");
		const Vec3 closeIn = {0, 100, 470};
		CTR_TEST_CHECK(!VehAIRoad_SaveCrestHop(&entry, pos, high, down, 1400, true), "a distant crest still allows a boost");
		CTR_TEST_CHECK(VehAIRoad_SaveCrestHop(&entry, closeIn, high, down, 1400, true), "a reachable rising gate reserves its hop");
		CTR_TEST_CHECK(!VehAIRoad_SaveCrestHop(&entry, closeIn, high, down, 2200, true), "a gap outside the forecast needs more speed");
		const Vec3 deep = {0, -440, 1900};
		CTR_TEST_CHECK(!VehAIRoad_SaveCrestHop(&entry, pos, high, deep, 800, false), "deep drops keep the normal approach");
		entry.kartState = KS_DRIFTING;
		CTR_TEST_CHECK(!VehAIRoad_SaveCrestHop(&entry, pos, high, down, 800, false), "do not abort a slide already in progress");
	}
	TestDungeonRoads();
	const struct NativeTrackMetadata sample = {.identity = "saphi:6"};
	const struct NativeTrackMetadata unknown = {.identity = "unknown:missing"};
	const CustomTrialTarget *target = CustomTrial_Find(&sample);
	CTR_TEST_CHECK(target && !target->estimated && target->oxide == 99007 && target->tropy == 116862,
	               "Green Hill keeps its supplied clocks");
	CTR_TEST_CHECK(!CustomTrial_Find(NULL) && !CustomTrial_Find(&unknown), "unlisted tracks have no unrelated goal");
	CTR_TEST_CHECK(VehAIRoad_SightFactor(NUM_CLASSES, -15) == 1.0f, "unknown engine has no practice adjustment");
	s_testCustomTrack.identity = "saphi:6";
	s_testCustomLevel = NATIVE_TRACK_CUSTOM_ID_BASE;
	const VehAIRoadNetwork *custom = VehAIRoad_Network(s_testCustomLevel);
	CTR_TEST_CHECK(TestHasCourse("saphi:6") ? (custom && custom->manoeuvres && custom->cornerCount && custom->checkpointCount == 110) : !custom,
	               "Green Hill has a complete custom manoeuvre network");
	s_testCustomLevel += 23;
	CTR_TEST_CHECK(VehAIRoad_Network(NATIVE_TRACK_CUSTOM_ID_BASE) == NULL && VehAIRoad_Network(s_testCustomLevel) == custom,
	               "custom routes follow installation identity across rescans");
	s_testCustomTrack.identity = "local:culling-of-stratholme";
	const VehAIRoadNetwork *city = VehAIRoad_Network(s_testCustomLevel);
	CTR_TEST_CHECK(TestHasCourse("local:culling-of-stratholme") ? (city && city->manoeuvres && city->cornerCount && city->checkpointCount == 240) : !city,
	               "Culling of Stratholme uses the shared planner");
	s_testCustomTrack.identity = "saphi:1";
	const VehAIRoadNetwork *danger = VehAIRoad_Network(s_testCustomLevel);
	s_testCustomTrack.identity = "saphi:4";
	const VehAIRoadNetwork *depths = VehAIRoad_Network(s_testCustomLevel);
	CTR_TEST_CHECK(TestHasCourse("saphi:1") ? (danger && danger != city && danger->manoeuvres && danger->cornerCount) : !danger,
	               "Drive-Thru Danger uses its own optional manoeuvre plan");
	CTR_TEST_CHECK(TestHasCourse("saphi:4") ? (depths && depths != danger && depths != city && depths->manoeuvres && depths->cornerCount) : !depths,
	               "custom identities do not share a level sentinel as their driving record");
	s_testCustomTrack.identity = "saphi:17";
	const VehAIRoadNetwork *kong = VehAIRoad_Network(s_testCustomLevel);
	CTR_TEST_CHECK(TestHasCourse("saphi:17") ? (kong && kong->manoeuvres && kong->cornerCount) : !kong, "Kong uses the same manoeuvre planner");
	s_testCustomTrack.identity = "test:unmapped";
	CTR_TEST_CHECK(!VehAIRoad_Network(s_testCustomLevel), "unmapped customs keep the normal navigation fallback");

	sdata->gGT = &s_tracker;
	sdata->gGamepads = &s_pads;
	TestArcadeProfiles();
	TestArcProgress();
	TestPadRecovery();
	TestRoomRunoff();
	TestLinkedHops();
	TestReserveTapTiming();
	TestReserveDecisions();
	s_tracker.numPlyrCurrGame = 1;
	{
		struct Driver trial = {.speedApprox = 1234, .reserves = 456};
		s_tracker.gameMode1 = ARCADE_MODE;
		s_tracker.spectatorRace = true;
		s_tracker.trialFieldSeed = 1;
		s_testLaunch.perfectAI = true;
		VehAI_InitPersonality(&trial);
		const VehAIAbilities max = {100,100,100,100,100,100,100,100};
		CTR_TEST_CHECK(!memcmp(&trial.drivingAI.abilities, &max, sizeof(max)) && !trial.drivingAI.skillBias,
		               "practice maximises only the abilities in an independent trial field");
		CTR_TEST_CHECK(trial.speedApprox == 1234 && trial.reserves == 456, "practice leaves the vehicle alone");
		TestSectionCues(&trial);
		s_tracker.trialFieldSeed = 0;
		struct Driver racer = {0};
		VehAI_SetAbilities(&racer, (VehAIAbilities){68,55,48,84,61,36,42,76});
		VehAI_InitPersonality(&racer);
		CTR_TEST_CHECK(racer.drivingAI.abilities.powerslide == 55, "other races retain individual driver skill");
		s_testLaunch.perfectAI = false;
		s_tracker.spectatorRace = false;
		s_tracker.gameMode1 = 0;
	}
	struct NavFrame route[8] = {0};
	struct NavHeader header = {.numPoints = len(route)};
	sdata->NavPath_ptrHeader[0] = &header;
	sdata->NavPath_ptrNavFrameArray[0] = route;
	for (int i = 0; i < len(route); i++)
	{
		route[i].pos.z = i * 500;
	}
	for (int i = 0; i < RACE_FIELD_CONFIG_MAX_RACERS; i++)
	{
		struct Driver *d = &s_drivers[i];
		s_tracker.drivers[i] = d;
		d->driverID = i;
		s_instances[i] = calloc(1, sizeof(struct Instance));
		if (!s_instances[i])
		{
			CtrTest_Bail("fixture allocation failed");
		}
		d->instSelf = s_instances[i];
		d->instSelf->thread = &s_threads[i];
		d->botData.botNavFrame = route;
		d->const_Speed_ClassStat = 12000;
		d->heldItemID = HELD_ITEM_NONE;
		d->posCurr.z = 500 * 256;
		d->funcPtrs[DRIVER_FUNC_UPDATE] = CountStage;
		if (i > 0)
		{
			VehAI_Reset(d);
		}
	}
	CTR_TEST_SECTION("Sixteen independent controllers preserve human input and physics ownership");
	s_pads.gamepad[0].buttonsHeldCurrFrame = BTN_CIRCLE;
	s_pads.gamepad[0].stickLX = 20;
	struct GamepadSystem originalPads = s_pads;
	VehAI_UpdateAll(&s_tracker);
	for (int i = 1; i < RACE_FIELD_CONFIG_MAX_RACERS; i++)
	{
		struct GamepadBuffer pad = VehAI_GetInput(&s_drivers[i]);
		CTR_TEST_CHECK((pad.buttonsHeldCurrFrame & BTN_CROSS) != 0, "every AI slot accelerates on a clear straight");
		CTR_TEST_CHECK_EQ(pad.stickLX, 128, "a centered kart follows a straight without steering");
		CTR_TEST_CHECK_EQ(s_drivers[i].speedApprox, 0, "the controller never assigns vehicle speed");
		CTR_TEST_CHECK_EQ(s_drivers[i].posCurr.z, 500 * 256, "the controller never assigns vehicle position");
	}
	CTR_TEST_CHECK(memcmp(&s_pads, &originalPads, sizeof(s_pads)) == 0, "AI does not borrow or overwrite any human input port");
	// The following fixtures vary presets inside one synthetic race; explicit
	// per-racer abilities are tested separately below.
	for (int i = 0; i < RACE_FIELD_CONFIG_MAX_RACERS; i++)
	{
		s_drivers[i].drivingAI.abilitiesReady = false;
	}
	CTR_TEST_SECTION("Nearby route choices prefer reachable boosts without granting them");
	CTR_TEST_CHECK_EQ(VehAIManoeuvre_PadReward(0), 0, "a line without a pad cannot recover a higher cost");
	CTR_TEST_CHECK_EQ(VehAIManoeuvre_PadReward(COLL_STEP_TRIGGER_TURBO_PAD), MANOEUVRE_NORMAL_PAD_REWARD,
	                  "the normal pad can still improve a close score");
	CTR_TEST_CHECK_EQ(VehAIManoeuvre_PadReward(COLL_STEP_TRIGGER_TURBO_PAD_MASK), MANOEUVRE_PAD_REWARD,
	                  "visiting both pad types rewards only the stronger pad");
	struct NavFrame padRoute[8];
	memcpy(padRoute, route, sizeof(route));
	padRoute[2].flags = 1;
	for (int i = 0; i < len(padRoute); i++)
	{
		padRoute[i].pos.x = 100;
	}
	sdata->NavPath_ptrHeader[1] = &header;
	sdata->NavPath_ptrNavFrameArray[1] = padRoute;
	struct Driver *routeDriver = &s_drivers[1];
	routeDriver->collisionFlags = DRIVER_COLL_FLAG_GROUNDED;
	s_tracker.timer = VehAI_Skill()->reactionTicks * 4 + 12 - 7;
	VehAIRouteChoice currentRoute = {route, 0, 8, 1, 0, 0};
	CTR_TEST_CHECK(VehAI_ChooseRoute(routeDriver, currentRoute, (Vec3){0, 0, 500}).path == 0, "a recorded boost alone is not evidence of a real pad");
	s_boostFixture = true;
	VehAIRouteChoice padChoice = VehAI_ChooseRoute(routeDriver, currentRoute, (Vec3){0, 0, 500});
	CTR_TEST_CHECK(padChoice.path == 1, "a reachable boost-pad approach can replace the original recorded line");
	s_corridorBlocked = true;
	CTR_TEST_CHECK(VehAI_ChooseRoute(routeDriver, currentRoute, (Vec3){0, 0, 500}).path == 0, "a tempting pad across a wall cannot trigger a route change");
	s_corridorBlocked = false;
	CTR_TEST_CHECK(routeDriver->reserves == 0 && routeDriver->posCurr.z == 500 * 256, "route selection changes intent only, never position or boost");
	s_boostFixture = false;
	sdata->NavPath_ptrHeader[1] = NULL;
	sdata->NavPath_ptrNavFrameArray[1] = NULL;
	CTR_TEST_CHECK_EQ(VehAI_GetInput(&s_drivers[0]).buttonsHeldCurrFrame, BTN_CIRCLE, "human buttons pass through unchanged");
	VehAI_RunStage(&s_tracker, DRIVER_FUNC_UPDATE);
	CTR_TEST_CHECK_EQ(s_stages[0], 0, "the AI scheduler does not tick the human twice");
	for (int i = 1; i < RACE_FIELD_CONFIG_MAX_RACERS; i++)
	{
		CTR_TEST_CHECK_EQ(s_stages[i], 1, "each AI receives exactly one shared physics update");
	}
	CTR_TEST_SECTION("Race position does not change the controller's inputs");
	struct NavFrame sparse[4] = {0};
	sparse[1].pos.z = 2000;
	sparse[2].pos = (SVec3){2000, 0, 2000};
	sparse[3].pos.x = 2000;
	float along = 0, routeHeight = 0;
	int segment = VehAI_FindSegment(sparse, 4, 0, 3, (Vec3){0, 0, 900}, 1, false, -1, &along, &routeHeight);
	Vec3 aim = VehAI_LookAhead(sparse, 4, segment, along + 500);
	CTR_TEST_CHECK(segment == 0 && aim.z == 1400, "a long recorded segment targets ahead of the kart rather than back toward its old sample");
	segment = VehAI_FindSegment(sparse, 4, 0, 3, (Vec3){100, 0, 0}, 1, false, -1, &along, &routeHeight);
	aim = VehAI_LookAhead(sparse, 4, segment, along + 500);
	CTR_TEST_CHECK(segment == 3 && aim.x == 0 && aim.z == 400, "projected progress crosses the loop seam in the forward direction");
	for (int i = 0; i < 4; i++)
	{
		sparse[i].flags = VEH_AI_NAV_RECOVERY;
	}
	CTR_TEST_CHECK(VehAI_FindSegment(sparse, 4, 0, 3, (Vec3){0}, 1, true, -1, &along, &routeHeight) == -1,
	               "a rejoin search rejects recorded fall/recovery excursions");
	// A real retail gap uses -16000 as the kill plane, not the flying kart's Y.
	for (int i = 0; i < 4; i++)
	{
		sparse[i].flags = 0;
	}
	sparse[0].pos = (SVec3){0, 1000, 0};
	sparse[1].pos = (SVec3){0, -16000, 1000};
	sparse[2].pos = (SVec3){0, -16000, 2000};
	sparse[3].pos = (SVec3){0, 500, 3000};
	sparse[1].flags = sparse[2].flags = VEH_AI_NAV_KILLPLANE;
	segment = VehAI_FindSegment(sparse, 4, 0, 2, (Vec3){0, 900, 1400}, 1, false, -1, &along, &routeHeight);
	aim = VehAI_LookAhead(sparse, 4, segment, along + 500);
	CTR_TEST_CHECK(segment == 1 && aim.z == 1900, "a flying kart follows the gap forward instead of turning back toward the ramp's height");
	struct Level checkpointLevel = {.cnt_restart_points = 120};
	s_tracker.level1 = &checkpointLevel;
	for (int i = 0; i < 4; i++)
	{
		sparse[i] = (struct NavFrame){0};
	}
	sparse[0].pos = (SVec3){0, 0, 0};
	sparse[1].pos = (SVec3){0, 0, 1000};
	sparse[2].pos = (SVec3){200, 0, 1000};
	sparse[3].pos = (SVec3){200, 0, 0};
	sparse[0].goBackCount = sparse[1].goBackCount = 27;
	sparse[2].goBackCount = sparse[3].goBackCount = 83;
	segment = VehAI_FindSegment(sparse, 4, 0, 2, (Vec3){0, 0, 500}, 1, true, 83, &along, &routeHeight);
	CTR_TEST_CHECK_EQ(segment, 2, "recovery rejects an adjacent opposing lane from an earlier part of the lap");
	sparse[0].goBackCount = sparse[1].goBackCount = 118;
	segment = VehAI_FindSegment(sparse, 4, 0, 2, (Vec3){0, 0, 500}, 1, true, 1, &along, &routeHeight);
	CTR_TEST_CHECK_EQ(segment, 0, "recovery checkpoint proximity wraps across the finish line");
	s_tracker.level1 = NULL;
	struct Driver *d = &s_drivers[15];
	struct GamepadBuffer before = VehAI_GetInput(d);
	d->driverRank = 15;
	s_drivers[0].posCurr.z = 9000 * 256;
	VehAI_UpdateAll(&s_tracker);
	struct GamepadBuffer after = VehAI_GetInput(d);
	CTR_TEST_CHECK_EQ(after.buttonsHeldCurrFrame, before.buttonsHeldCurrFrame, "trailing the human grants no extra accelerator or boost");
	CTR_TEST_CHECK_EQ(after.stickLX, before.stickLX, "race rank does not change steering");


	CTR_TEST_SECTION("A fall onto a lower valid floor rejoins at the matching elevation");
	for (int i = 0; i < 6; i++)
	{
		route[i].pos.y = 400;
	}
	d->collisionFlags = DRIVER_COLL_FLAG_GROUNDED;
	VehAI_UpdateAll(&s_tracker);
	CTR_TEST_CHECK(d->botData.botNavFrame >= &route[6], "a grounded kart below a ledge aims for the nearby lower route");
	CTR_TEST_CHECK_EQ(d->posCurr.y, 0, "rejoining never lifts the kart or changes its physical position");
	for (int i = 0; i < len(route); i++)
	{
		route[i].pos.y = 0;
	}
	VehAI_Reset(d);
	CTR_TEST_SECTION("Item use requests consume real inventory through the normal input path");
	s_tracker.timer = 96 - (d->driverID * VEH_AI_ITEM_PHASE_STEP) % 96;
	CTR_TEST_CHECK(!VehAI_ItemAction(d, 0, 0, false), "a racer without a pickup cannot request a free item");
	d->heldItemID = HELD_ITEM_TURBO;
	CTR_TEST_CHECK(VehAI_ItemAction(d, 0, 0, false), "an earned turbo can be activated on a straight");
	CTR_TEST_CHECK(!VehAI_ItemAction(d, 500, 500, false), "a turbo is held through a sharp corner");
	d->heldItemID = HELD_ITEM_TURBO_3X;
	CTR_TEST_CHECK(VehAI_ItemAction(d, 0, 0, false) && !VehAI_ItemAction(d, 500, 500, false), "triple turbos wait for safe straights");
	d->heldItemID = HELD_ITEM_WUMPA_DRIP;
	d->numWumpas = 3;
	CTR_TEST_CHECK(VehAI_ItemAction(d, 0, 0, false), "fruit refill starts when fruit is missing");
	d->numWumpas = 10;
	CTR_TEST_CHECK(!VehAI_ItemAction(d, 0, 0, false), "hold the refill at ten fruit");
	d->numWumpas = 0;
	d->heldItemID = HELD_ITEM_MISSILE_1X;
	CTR_TEST_CHECK(!VehAI_ItemAction(d, 0, 0, false), "an offensive item waits for a nearby target");
	s_drivers[0].posCurr.z = d->posCurr.z + 1000 * 256;
	CTR_TEST_CHECK(VehAI_ItemAction(d, 0, 0, false), "a missile uses a nearby racer ahead as a target");
	CTR_TEST_CHECK_EQ(d->heldItemID, HELD_ITEM_MISSILE_1X, "planning neither grants nor consumes inventory itself");
	s_drivers[0].posCurr.z = d->posCurr.z + 2050 * 256;
	d->drivingAI.style = (VehAIStyle){.enabled=true,.aggression=10,.patience=90,.risk=10};
	CTR_TEST_CHECK(!VehAI_ItemAction(d, 0, 0, false), "a patient racer waits for a close shot");
	const VehAIItemPolicy learningPolicy = VehAIItem_Policy(40, 0);
	const VehAIItemPolicy expertPolicy = VehAIItem_Policy(90, 0);
	CTR_TEST_CHECK(learningPolicy.interval == 26 && expertPolicy.interval == 14 && learningPolicy.chance == 74 && expertPolicy.chance == 94 &&
	               learningPolicy.lead == 2 && expertPolicy.lead == 4,
	               "individual item judgement changes shot timing and target lead");
	const VehAIAbilities accurate = {.items = 90, .traffic = 60};
	const VehAIStyle fighter = {.enabled = true, .defence = 15, .awareness = 80, .composure = 60};
	VehAIStyle defender = fighter;
	defender.defence = 96;
	const VehAIItemSkills first = VehAIItem_Skills(accurate, &fighter);
	const VehAIItemSkills second = VehAIItem_Skills(accurate, &defender);
	CTR_TEST_CHECK(first.aim == second.aim && VehAIItem_Warning(second) > VehAIItem_Warning(first) &&
	               VehAIItem_Reaction(second) < VehAIItem_Reaction(first), "defensive reactions vary at identical aim");
	const VehAIItemSkills weakShot = VehAIItem_Skills((VehAIAbilities){.items = 20}, &defender);
	CTR_TEST_CHECK(weakShot.aim < second.aim && VehAIItem_Guard(weakShot) == VehAIItem_Guard(second),
	               "a driver can have excellent defence and poor aim");
	const float cautious = VehAIStyle_ContactWeight(d);
	const int safeChance = VehAIStyle_ShortcutChance(d,70);
	d->drivingAI.style.shortcutIntent = 47;
	CTR_TEST_CHECK(VehAIStyle_ShortcutChance(d, 95) == 47 && VehAIStyle_ShortcutChance(d, 0) == 0,
	               "a League racer can prefer the main road while a disabled shortcut remains disabled");
	d->drivingAI.style = (VehAIStyle){.enabled=true,.aggression=95,.patience=5,.risk=90,.revenge=90,.rivalSlot=1,.rivalry=80};
	CTR_TEST_CHECK(VehAI_ItemAction(d, 0, 0, false) && VehAIStyle_ContactWeight(d) < cautious &&
	               VehAIStyle_ShortcutChance(d,70) > safeChance, "bold racers commit earlier to shots, racing gaps and shortcuts");
	d->drivingAI.revengeTicks = 5;
	d->drivingAI.lastAttacker = 2;
	CTR_TEST_CHECK(VehAIStyle_TargetScore(d,0,100) < 100 && VehAIStyle_TargetScore(d,1,100) < 100 &&
	               VehAIStyle_TargetScore(d,2,100) == 100, "rival and recent attacker affect visible target priority");
	s_drivers[0].posCurr.z = d->posCurr.z + 1000 * 256;
	d->raceItems.clouds[0].center = (SVec3){d->posCurr.x >> 8, d->posCurr.y >> 8, (d->posCurr.z >> 8) + 500};
	d->raceItems.clouds[0].remainingMS = 100;
	CTR_TEST_CHECK(!VehAI_ItemAction(d, 0, 0, false), "AI cannot lock a target through smoke");
	memset(&d->raceItems, 0, sizeof(d->raceItems));
	s_shotBlocked = true;
	CTR_TEST_CHECK(!VehAI_ItemAction(d, 0, 0, false), "missiles wait for a visible target instead of firing through walls");
	d->drivingAI.style = (VehAIStyle){0};
	d->drivingAI.lastAttacker = d->drivingAI.revengeTicks = 0;
	s_shotBlocked = false;
	d->clockReceive = 1000;
	CTR_TEST_CHECK(!VehAI_ItemAction(d, 0, 0, false), "AI respects the configured Clock weapon restriction");
	g_config.allowWeaponsDuringClock = true;
	CTR_TEST_CHECK(VehAI_ItemAction(d, 0, 0, false), "allowing Clock weapons applies to AI inventory as well");
	d->clockReceive = 0;
	d->kartState = KS_DRIFTING;
	CTR_TEST_CHECK(VehAI_ItemAction(d, 0, 0, false), "item strategy can find a shot during a powerslide");
	d->kartState = KS_NORMAL;
	struct Instance bubble = {0};
	d->instBubbleHold = &bubble;
	CTR_TEST_CHECK(!VehAI_ItemAction(d, 0, 0, true), "an incoming missile makes the racer keep its protective shield");
	CTR_TEST_CHECK(VehAI_ItemAction(d, 0, 0, false), "an active shield can be fired at a clear nearby target");
	d->instBubbleHold = NULL;
	d->heldItemID = HELD_ITEM_BOMB_1X;
	s_drivers[0].posCurr.z = d->posCurr.z - 500 * 256;
	s_drivers[0].posPrev = s_drivers[0].posCurr;
	CTR_TEST_CHECK(VehAI_ItemAction(d, 0, 0, false) == (BTN_CIRCLE | BTN_DOWN), "a rear bomb uses the actual backwards-fire input");
	d->heldItemID = HELD_ITEM_SMOKE;
	CTR_TEST_CHECK(VehAI_ItemAction(d, 0, 0, false) == BTN_CIRCLE, "smoke defends against a pursuer");
	d->heldItemID = HELD_ITEM_MISSILE_1X;
	s_tracker.timer++;
	s_tracker.timer = 1 - (d->driverID * VEH_AI_ITEM_PHASE_STEP) % VehAI_Skill()->itemInterval + VehAI_Skill()->itemInterval;
	CTR_TEST_CHECK(!VehAI_UseItem(d, 0, 0, NULL), "item requests are staggered and rate limited");
	d->heldItemID = HELD_ITEM_NONE;
	CTR_TEST_SECTION("Damage recovery uses the shared state machine, not a stale timer");
	d->NoInputTimer = 100;
	VehAI_UpdateAll(&s_tracker);
	CTR_TEST_CHECK((VehAI_GetInput(d).buttonsHeldCurrFrame & BTN_CROSS) != 0, "normal driving resumes even if a previous hit left an unused timer");

	CTR_TEST_SECTION("Ramp takeoffs use the normal hop and preserve airborne momentum");
	VehAI_Reset(d);
	d->speedApprox = 12000;
	d->collisionFlags = DRIVER_COLL_FLAG_GROUNDED;
	route[1].specialBits = VEH_AI_NAV_RAMP;
	const u32 previousMode = s_tracker.gameMode1;
	s_tracker.gameMode1 |= ARCADE_MODE;
	s_tracker.arcadeDifficulty = ARCADE_DIFFICULTY_ULTRA_HARD;
	d->drivingAI.personaSeed = 1235;
	d->drivingAI.skillBias = 0;
	d->drivingAI.slideCooldown = 120;
	VehAI_Update(d);
	CTR_TEST_CHECK(!(VehAI_GetInput(d).buttonsTapped & BTN_L1), "a ramp marker alone cannot trigger a premature takeoff");
	s_rampLip = true;
	d->posCurr.z += 60 * 256;
	VehAI_Update(d);
	CTR_TEST_CHECK(VehAI_GetInput(d).buttonsTapped & BTN_L1, "the real ramp lip requests a normal shoulder hop");
	CTR_TEST_CHECK_EQ(d->speedApprox, 12000, "ramp planning cannot grant speed");
	d->kartState = KS_DRIFTING;
	d->multDrift = 1;
	d->normalVecUP.y = 4096;
	d->drivingAI.slideGoal = 3;
	d->drivingAI.previousHeld = BTN_L1;
	d->drivingAI.held = BTN_CROSS | BTN_L1;
	const Vec3 crestRoad = VehAI_Position(d);
	CTR_TEST_CHECK(!VehAI_RampHop(d, true, crestRoad, 20, 1, 0) && (d->drivingAI.held & BTN_L1),
	               "a useful slide stays held over a small crest with a clear landing");
	CTR_TEST_CHECK(VehAI_RampHop(d, true, crestRoad, 20, 1, 200) && !(d->drivingAI.held & BTN_L1),
	               "a large height change takes priority over continuing a slide");
	d->kartState = KS_NORMAL;
	d->const_SacredFireSpeed = 14000;
	d->fireSpeedCap = 20000;
	d->reserves = 960;
	CTR_TEST_CHECK(VehAI_RampHop(d, true, crestRoad, 20, 1, 200), "a marked ramp retains takeoff handling even while preserving super-pad fire");
	d->const_SacredFireSpeed = d->fireSpeedCap = d->reserves = 0;
	s_rampLip = false;
	d->collisionFlags = 0;
	d->jump_CoyoteTimerMS = 80;
	d->drivingAI.held = 0;
	route[1].specialBits = 0;
	d->posCurr.z += 60 * 256;
	VehAI_Update(d);
	CTR_TEST_CHECK(VehAI_GetInput(d).buttonsTapped & BTN_L1, "an unmarked edge can use the real coyote takeoff window");
	d->drivingAI.held = 0;
	d->jump_ForcedMS = 64;
	d->posCurr.z += 60 * 256;
	VehAI_Update(d);
	CTR_TEST_CHECK(!(VehAI_GetInput(d).buttonsTapped & BTN_L1), "an existing hop is not mistaken for rolling off a ramp");
	d->jump_ForcedMS = 0;
	d->posCurr.x += 700 * 256;
	d->drivingAI.held = 0;
	CTR_TEST_CHECK(!VehAI_RampHop(d, true, (Vec3){0}, 0, 1, 0), "falling off the driving route does not request a risky edge hop");
	d->posCurr.x -= 700 * 256;
	d->jump_CoyoteTimerMS = 0;
	d->angle = 2048;
	VehAI_Update(d);
	CTR_TEST_CHECK(!(VehAI_GetInput(d).buttonsHeldCurrFrame & BTN_SQUARE), "airborne route corrections do not brake away the jump's momentum");
	d->angle = 0;
	d->speedApprox = 0;
	d->collisionFlags = DRIVER_COLL_FLAG_GROUNDED;
	d->posCurr.z = 500 * 256;
	s_tracker.gameMode1 = previousMode;
	CTR_TEST_SECTION("Repeated reversals try the other steering lock only after the same exit fails twice");
	VehAI_Reset(d);
	VehAI_RecoverySteering(d, 123, true);
	CTR_TEST_CHECK_EQ(d->drivingAI.recoverySteer, 255, "the first attempt follows the aim error");
	VehAI_RecoverySteering(d, 123, true);
	CTR_TEST_CHECK_EQ(d->drivingAI.recoverySteer, 255, "the normal manoeuvre gets a second chance");
	VehAI_RecoverySteering(d, 123, true);
	CTR_TEST_CHECK_EQ(d->drivingAI.recoverySteer, 1, "the third try escapes the repeated turn");
	VehAI_RecoverySteering(d, 123, true);
	CTR_TEST_CHECK_EQ(d->drivingAI.recoverySteer, 255, "continued blockage alternates steering");
	VehAI_RecoverySteering(d, 123, false);
	CTR_TEST_CHECK_EQ(d->drivingAI.recoverySteer, 255, "the ordinary route keeps its recovery rule");
	d->drivingAI.recoverySector = d->checkpoint.currentIndex + 1;
	VehAI_UpdateAll(&s_tracker);
	CTR_TEST_CHECK_EQ(d->drivingAI.recoveryAttempts, 2, "straddling the same wall at zero speed preserves the turnaround");
	d->drivingAI.recoverySector = d->checkpoint.currentIndex + 2;
	VehAI_UpdateAll(&s_tracker);
	CTR_TEST_CHECK_EQ(d->drivingAI.recoveryAttempts, 0, "new road sectors clear the retry state");
	{
		struct Driver clear = *d;
		clear.const_Speed_ClassStat = 13000;
		clear.speedApprox = 11500;
		clear.drivingAI.recoveryAttempts = 2;
		clear.drivingAI.recoverySector = clear.checkpoint.currentIndex + 1;
		VehAI_Update(&clear);
		CTR_TEST_CHECK_EQ(clear.drivingAI.recoveryAttempts, 0, "moving freely into the next sector clears retries");
	}

	CTR_TEST_SECTION("A rail bounce between nominal paths is not distance gained");
	{
		struct Driver blocked = *d;
		VehAI_Reset(&blocked);
		blocked.speedApprox = 1600;
		blocked.drivingAI.located = true;
		blocked.drivingAI.progressPath = 1;
		blocked.drivingAI.noProgressTicks = 18;
		VehAI_Update(&blocked);
		CTR_TEST_CHECK(blocked.drivingAI.noProgressTicks > 18 && blocked.drivingAI.progressPath == 1,
		               "slow path oscillation preserves the previous progress anchor");
		blocked.speedApprox = blocked.const_Speed_ClassStat;
		VehAI_Update(&blocked);
		CTR_TEST_CHECK(!blocked.drivingAI.noProgressTicks && blocked.drivingAI.progressPath == 0,
		               "once moving, a real change of path resets the recovery timer");
	}

	CTR_TEST_SECTION("A rail blocking the forward line needs a different escape angle on retries");
	{
		struct Driver pinned = *d;
		VehAI_Reset(&pinned);
		pinned.speedApprox = 0;
		pinned.drivingAI.recoveryAttempts = 2;
		pinned.drivingAI.recoverySector = pinned.checkpoint.currentIndex;
		pinned.drivingAI.recoverySteer = 255;
		VehAI_Update(&pinned);
		CTR_TEST_CHECK((pinned.drivingAI.held & (BTN_CROSS | BTN_SQUARE)) == BTN_CROSS && pinned.drivingAI.steer == 1,
		               "a pinned kart accelerates with opposite steering after two attempts");
		CTR_TEST_CHECK(pinned.posCurr.z == d->posCurr.z && pinned.posCurr.x == d->posCurr.x && pinned.speedApprox == 0,
		               "the recovery issues controls without moving the driver");
	}

	CTR_TEST_SECTION("A blocked kart hops, then reverses with a committed steering direction");
	VehAI_Reset(d);
	bool sawHop = false;
	for (int tick = 0; tick < VEH_AI_STUCK_TICKS + 2; tick++)
	{
		VehAI_UpdateAll(&s_tracker);
		sawHop |= (VehAI_GetInput(d).buttonsTapped & BTN_L1) != 0;
	}
	CTR_TEST_CHECK(sawHop, "recovery can use the same hop input as a player");
	CTR_TEST_CHECK(d->drivingAI.reverseTicks > 0, "continued blockage starts a bounded reverse maneuver");
	CTR_TEST_CHECK_EQ(VehAI_GetInput(d).stickLY, 255, "reverse uses the normal controller's reverse direction");
	CTR_TEST_CHECK(d->drivingAI.recoverySteer == 1 || d->drivingAI.recoverySteer == 255,
	               "reverse commits a turning direction instead of retracing the blocked approach");
	CTR_TEST_CHECK_EQ(VehAI_GetInput(d).stickLX, VEH_AI_STICK_CENTER, "reverse first backs clear before applying its committed turn");
	d->drivingAI.stuckTicks = 13;
	d->drivingAI.reverseTicks = VEH_AI_REVERSE_TICKS - 16;
	VehAI_UpdateAll(&s_tracker);
	CTR_TEST_CHECK(!d->drivingAI.reverseTicks && !d->drivingAI.stuckTicks && !d->drivingAI.noProgressTicks,
	               "a blocked reverse ends early and gets a fresh forward attempt");
	VehAI_Reset(d);
	for (int tick = 0; tick < VEH_AI_NO_PROGRESS_TICKS + 2; tick++)
	{
		d->posCurr.x = (tick & 1 ? 80 : -80) * 256;
		VehAI_Update(d);
	}
	CTR_TEST_CHECK(d->drivingAI.reverseTicks > 0, "moving sideways without advancing the route still triggers a recovery maneuver");
	d->posCurr.x = 0;

	CTR_TEST_SECTION("Off-line turbo approaches require a clear landing");
	struct NavFrame rejoinPad[2] = {0};
	rejoinPad[0].pos.x=rejoinPad[1].pos.x=100;
	rejoinPad[1].pos.z=1400;
	const Vec3 fromSide = {600,0,0}, centre = {100,0,0};
	s_boostFixture=true;
	CTR_TEST_CHECK(VehAI_RejoinRoom(rejoinPad,2,0,0,fromSide,95,centre).z==1000,
	               "a lateral recovery lines up along the turbo instead of crossing it sideways");
	s_exitBlocked=true;
	CTR_TEST_CHECK(VehAI_RejoinRoom(rejoinPad,2,0,0,fromSide,95,centre).z==95,
	               "a closed corridor cancels the longer approach");
	s_exitBlocked=s_boostFixture=false;
	CTR_TEST_CHECK(VehAI_RejoinRoom(rejoinPad,2,0,0,fromSide,95,centre).z==95,
	               "an ordinary rejoin does not extend the approach");

	CTR_TEST_SECTION("Room rejoin through a broken rail");
	const Vec3 dropExit = {100,-1490,600};
	CTR_TEST_CHECK(VehAI_OpenDrop(fromSide,centre,dropExit), "an open drop keeps the forward landing target");
	CTR_TEST_CHECK(!VehAI_OpenDrop(fromSide,centre,(Vec3){100,-100,600}), "ordinary gradients use the normal corridor");
	s_shotBlocked=true;
	CTR_TEST_CHECK(!VehAI_OpenDrop(fromSide,centre,dropExit), "a rail still blocks the exit");
	s_shotBlocked=false;

	CTR_TEST_SECTION("A room rail can block the escape in both directions");
	const int priorLevel = s_tracker.levelID;
	s_tracker.levelID = NATIVE_TRACK_CUSTOM_ID_BASE;
	VehAI_Reset(d);
	d->drivingAI.reverseTicks = 36;
	for (int tick=0; tick<36; tick++) { VehAI_Update(d); }
	CTR_TEST_CHECK(!d->drivingAI.reverseTicks && !d->drivingAI.stuckTicks,
	               "time spent reversing against a rail does not queue another reverse");
	for (int tick=0; tick<10; tick++)
	{
		VehAI_Update(d);
		CTR_TEST_CHECK(!d->drivingAI.reverseTicks && (VehAI_GetInput(d).buttonsHeldCurrFrame & BTN_CROSS),
		               "the kart gets a forward attempt after a blocked reverse");
	}
	s_tracker.levelID = priorLevel;

	CTR_TEST_SECTION("Powerslides use ordinary shoulder inputs and the real meter");
	VehAI_Reset(d);
	s_tracker.gameMode1 = ARCADE_MODE;
	s_tracker.arcadeDifficulty = ARCADE_DIFFICULTY_ULTRA_HARD;
	d->drivingAI.skillBias = 0;
	d->kartState = KS_NORMAL;
	d->speedApprox = 12000;
	d->collisionFlags = DRIVER_COLL_FLAG_GROUNDED;
	d->actionsFlagSet = 0;
	d->drivingAI.held = BTN_CROSS;
	VehAI_PowerSlide(d, 140, 180, 0, NULL);
	CTR_TEST_CHECK((d->drivingAI.held & BTN_L1) != 0, "a suitable grounded curve starts a real hop");
	CTR_TEST_CHECK_EQ(d->kartState, KS_NORMAL, "the controller cannot put a kart directly into drift state");
	d->drivingAI.slideHopTicks = d->drivingAI.slideCooldown = 0;
	d->drivingAI.held = BTN_CROSS;
	d->jump_CooldownMS = 128;
	VehAI_PowerSlide(d, 140, 180, 0, NULL);
	CTR_TEST_CHECK(!(d->drivingAI.held & BTN_L1) && !d->drivingAI.slideHopTicks,
	               "a jump cooldown cannot create a phantom slide entry that holds the shoulder without hopping");
	d->jump_CooldownMS = 0;
	d->drivingAI.slideHopTicks = d->drivingAI.slideCooldown = 0;
	d->drivingAI.held = BTN_CROSS;
	VehAI_PowerSlide(d, 140, -480, 0, NULL);
	CTR_TEST_CHECK((d->drivingAI.held & BTN_L1) && d->drivingAI.slideHopTicks > 0,
	               "a clear current turn can start a slide before a tight opposite bend without hopping the wrong way");
	d->drivingAI.held = BTN_CROSS;
	VehAI_PowerSlide(d, 40, 180, 0, NULL);
	CTR_TEST_CHECK(abs(VehPhysJoystick_GetStrengthAbsolute(d->drivingAI.steer, 256, NULL)) > 128,
	               "a controlled entry hop still exceeds the real nonlinear stick threshold for landing into a slide");
	d->kartState = KS_DRIFTING;
	d->buttonUsedToStartDrift = BTN_L1;
	d->const_turboLowRoomWarning = 10;
	d->turbo_MeterRoomLeft = 500;
	d->reserves = 123;
	d->drivingAI.held = BTN_CROSS;
	VehAI_PowerSlide(d, 100, 150, 0, NULL);
	CTR_TEST_CHECK(!(d->drivingAI.held & BTN_R1), "an unready drift meter does not receive a boost tap");
	d->turbo_MeterRoomLeft = 32;
	VehAI_PowerSlide(d, 100, 150, 0, NULL);
	CTR_TEST_CHECK((d->drivingAI.held & (BTN_L1 | BTN_R1)) == (BTN_L1 | BTN_R1), "a ready meter keeps the slide and taps the opposite shoulder");
	CTR_TEST_CHECK_EQ(d->reserves, 123, "planning never grants turbo reserves");
	CTR_TEST_CHECK_EQ(d->turbo_MeterRoomLeft, 32, "planning never changes the real drift meter");
	d->reserves = 0;
	d->turbo_MeterRoomLeft = 240;
	d->drivingAI.held = BTN_CROSS;
	d->drivingAI.previousHeld = BTN_L1;
	VehAI_PowerSlide(d, 15, 150, 0, NULL);
	CTR_TEST_CHECK(!(d->drivingAI.held & BTN_R1), "a small heading error alone does not waste a safe slide's reserve charge");
	d->reserves = 220;
	d->turbo_MeterRoomLeft = 240;
	CTR_TEST_CHECK(VehAI_BoostReady(d, VehAI_Skill(), 15, 150, 0, false) == 84,
	               "reserve protection waits until near expiry instead of banking the weakest possible boost immediately");
	{
		struct Driver racer = *d;
		racer.drivingAI.abilitiesReady = true;
		racer.drivingAI.abilities.powerslide = 100;
		racer.drivingAI.style.enabled = false;
		racer.const_SacredFireSpeed = 14000;
		racer.fireSpeedCap = 12000;
		racer.reserves = 1600;
		racer.KartStates.Drifting.numBoostsSuccess = 0;
		CTR_TEST_CHECK_EQ(VehAI_BoostReady(&racer, VehAI_Skill(), 15, 150, 0, true), 32,
		                  "the first boost still banks reserves");
		racer.KartStates.Drifting.numBoostsSuccess = 1;
		CTR_TEST_CHECK_EQ(VehAI_BoostReady(&racer, VehAI_Skill(), 15, 150, 0, true), 128,
		                  "charge can tap earlier once the first boost is banked");
		CTR_TEST_CHECK_EQ(VehAI_BoostReady(&racer, VehAI_Skill(), 15, 150, 0, false), 32,
		                  "the default strategy retains its usual timing");
		CTR_TEST_CHECK(racer.reserves == 1600 && racer.fireSpeedCap == 12000 && racer.turbo_MeterRoomLeft == 240,
		               "planning changes no fire, reserves or meter state");
	}
	{
		struct Driver racer = *d;
		const VehAIRoadPlan plan = {.guided = true, .firePlan = FIRE_SUSTAIN};
		racer.const_SingleTurboSpeed = 9500;
		racer.const_SacredFireSpeed = 14000;
		racer.fireSpeedCap = 12000;
		racer.reserves = 64;
		racer.drivingAI.held = BTN_CROSS;
		racer.drivingAI.previousHeld = BTN_CROSS | BTN_L1;
		racer.drivingAI.slideGoal = 3;
		racer.KartStates.Drifting.numBoostsAttempted = 1;
		VehAI_PowerSlide(&racer, 15, 150, 0, &plan);
		CTR_TEST_CHECK((racer.drivingAI.held & (BTN_L1 | BTN_R1)) == (BTN_L1 | BTN_R1),
		               "the sustain plan can cash a ready slide before fire expires");
		CTR_TEST_CHECK(racer.reserves == 64 && racer.fireSpeedCap == 12000 && racer.turbo_MeterRoomLeft == 240,
		               "fire protection leaves charge, speed cap and meter to the real physics");
		racer.drivingAI.held = BTN_CROSS;
		racer.turbo_MeterRoomLeft = 500;
		VehAI_PowerSlide(&racer, 15, 150, 0, &plan);
		CTR_TEST_CHECK(!(racer.drivingAI.held & BTN_R1), "an expiring chain still requires a valid boost window");
		const VehAIRoadPlan carry = {.landing = LANDING_CARRY};
		racer.drivingAI.abilitiesReady = true;
		racer.drivingAI.abilities.powerslide = 100;
		racer.drivingAI.style.enabled = false;
		racer.fireSpeedCap = racer.const_SacredFireSpeed;
		racer.reserves = 160;
		racer.drivingAI.held = BTN_CROSS;
		VehAI_PowerSlide(&racer, 15, 150, 0, &carry);
		CTR_TEST_CHECK(!(racer.drivingAI.held & BTN_R1), "protecting Sacred Fire cannot bypass the boost window");
		racer.drivingAI.held = BTN_CROSS;
		racer.turbo_MeterRoomLeft = 240;
		VehAI_PowerSlide(&racer, 15, 150, 0, &carry);
		CTR_TEST_CHECK((racer.drivingAI.held & (BTN_L1 | BTN_R1)) == (BTN_L1 | BTN_R1),
		               "an expert can protect Sacred Fire with the opposite shoulder");
		CTR_TEST_CHECK(racer.reserves == 160 && racer.fireSpeedCap == 14000 && racer.turbo_MeterRoomLeft == 240,
		               "the landing strategy can only request inputs");
		racer.drivingAI.abilities.turning = 100;
		racer.drivingAI.held = BTN_CROSS | BTN_L1;
		racer.drivingAI.steer = 128;
		racer.multDrift = 1024;
		racer.reserves = 1920;
		racer.kartState = KS_DRIFTING;
		VehAIRoadPlan approach = {.entryMode = ENTRY_TURN, .active = true, .committed = true};
		const Vec3 origin = {0}, crest = {50, 150, 600};
		VehAI_CornerEntry(&racer, &approach, origin, crest, crest, 50, -400, 16000, true);
		CTR_TEST_CHECK((racer.drivingAI.held & BTN_L1) && racer.drivingAI.steer == 128,
		               "steering anticipation never interrupts a committed jump");
		approach.committed = false;
		racer.jump_LandingBoost = 128;
		racer.jumpMeter = 160;
		const Vec3 flat = {50, -45, 600};
		VehAI_CornerEntry(&racer, &approach, origin, flat, flat, 50, -400, 16000, false);
		CTR_TEST_CHECK((racer.drivingAI.held & BTN_L1) && racer.drivingAI.steer == 128,
		               "a short hop over flat road preserves the existing steering");
		racer.jump_LandingBoost = 0;
		racer.jumpMeter = 0;
		VehAI_CornerEntry(&racer, &approach, origin, crest, crest, 50, -400, 16000, true);
		CTR_TEST_CHECK(!(racer.drivingAI.held & BTN_L1) && racer.drivingAI.steer == 255,
		               "a crest reversal releases the previous drift and steers into the new bend");
		CTR_TEST_CHECK(racer.reserves == 1920 && racer.multDrift == 1024 && racer.fireSpeedCap == 14000,
		               "turn anticipation does not change charge, yaw or fire");

		// The next arc reverses. Only the ordinary controller inputs may change.
		racer.angle = 0;
		racer.posCurr.x = 12000 * 256;
		racer.drivingAI.held = BTN_CROSS | BTN_L1;
		racer.drivingAI.steer = 128;
		approach.momentum = MOMENTUM_CARRY;
		const Vec3 beyond = {-600,150,900};
		approach.saveHop = true;
		VehAI_LinkTurns(&racer,&approach,origin,crest,beyond,50,-600,16000);
		CTR_TEST_CHECK(racer.drivingAI.steer == 128 && (racer.drivingAI.held & BTN_L1), "planned hops keep their inputs");
		approach.saveHop = false;
		VehAI_LinkTurns(&racer,&approach,origin,crest,beyond,50,-600,16000);
		CTR_TEST_CHECK(racer.drivingAI.steer == 255 && racer.drivingAI.held == BTN_CROSS, "a funded reversal releases the old shoulder");
		CTR_TEST_CHECK(racer.reserves == 1920 && racer.multDrift == 1024 && racer.fireSpeedCap == 14000 && racer.angle == 0,
		               "linked turn steering cannot change the vehicle state");

		CTR_TEST_CHECK(VehAIRoad_TimedCorner(MOMENTUM_CARRY, 65) == MOMENTUM_CARRY &&
		               VehAIRoad_TimedCorner(MOMENTUM_ROLL, 90) == MOMENTUM_NORMAL &&
		               VehAIRoad_TimedCorner(MOMENTUM_EXIT, 90) == MOMENTUM_NORMAL &&
		               VehAIRoad_TimedCorner(MOMENTUM_ROUND, 90) == MOMENTUM_NORMAL &&
		               VehAIRoad_TimedCorner(MOMENTUM_ROUND, 92) == MOMENTUM_ROUND,
		               "new corner strategies require timing skill while old decisions stay available");
		const Vec3 apex = {0, 0, 600}, straight = {0, 0, 1200};
		struct Driver rolling = {.kartState = KS_NORMAL, .speedApprox = 12800, .reserves = 640,
		                         .const_Speed_ClassStat = 13400, .const_TurnRate = 24};
		rolling.posCurr.x = 12000 * 256;
		VehAIRoadPlan turn = {.active = true, .guided = true, .momentum = MOMENTUM_ROLL};
		CTR_TEST_CHECK(VehAI_RollBend(&rolling, &turn, origin, apex, straight, 250, 375, 12800),
		               "a supported turn permits coasting without clearing reserves");
		s_corridorBlocked = true;
		CTR_TEST_CHECK(!VehAI_RollBend(&rolling, &turn, origin, apex, straight, 250, 375, 12800),
		               "no coasting past a blocked trajectory");
		s_corridorBlocked = false;
		turn.saveHop = true;
		CTR_TEST_CHECK(!VehAI_RollBend(&rolling, &turn, origin, apex, straight, 250, 375, 12800),
		               "launch decisions win over ordinary bends");
		turn.saveHop = false;
		rolling.reserves = 0;
		CTR_TEST_CHECK(!VehAI_RollBend(&rolling, &turn, origin, apex, straight, 250, 375, 12800),
		               "coasting needs a real bank");
		turn.momentum = MOMENTUM_EXIT;
		CTR_TEST_CHECK(VehAI_RollBend(&rolling, &turn, origin, apex, straight, 250, 375, 12800) &&
		               !VehAI_RollBend(&rolling, &turn, origin, apex, beyond, 250, 375, 12800),
		               "a low-speed exit requires an aligned next section");
		CTR_TEST_CHECK(!rolling.reserves && rolling.speedApprox == 12800, "exit advice cannot accelerate the kart");
	}
	d->reserves = 123;
	d->turbo_MeterRoomLeft = 240;
	d->drivingAI.previousHeld = BTN_CROSS | BTN_L1;
	d->drivingAI.held = BTN_CROSS;
	VehAI_PowerSlide(d, -170, 150, 0, NULL);
	CTR_TEST_CHECK(d->drivingAI.held & BTN_R1, "Ultra Hard banks a valid earlier boost before it must end a slide");
	d->turbo_MeterRoomLeft = 320;
	d->drivingAI.held = BTN_CROSS;
	VehAI_PowerSlide(d, -170, 150, 0, NULL);
	CTR_TEST_CHECK(!(d->drivingAI.held & BTN_R1), "early timing still rejects the exact invalid edge of the real boost window");
	d->turbo_MeterRoomLeft = 32;
	d->KartStates.Drifting.numBoostsAttempted = 3;
	d->drivingAI.held = BTN_CROSS;
	VehAI_PowerSlide(d, 100, 150, 0, NULL);
	CTR_TEST_CHECK(!(d->drivingAI.held & (BTN_L1 | BTN_R1)), "after three attempts the slide releases instead of forcing extra boosts");
	d->KartStates.Drifting.numBoostsAttempted = 0;
	d->drivingAI.held = BTN_CROSS | BTN_SQUARE;
	VehAI_PowerSlide(d, 100, 150, 0, NULL);
	CTR_TEST_CHECK(!(d->drivingAI.held & BTN_L1), "braking cancels the slide safely");
	d->drivingAI.held = BTN_CROSS;
	d->drivingAI.slideCheckTicks = 0;
	s_corridorBlocked = true;
	VehAI_PowerSlide(d, 100, 150, 0, NULL);
	CTR_TEST_CHECK(!(d->drivingAI.held & BTN_L1), "even Ultra Hard abandons a boost chain when its projected corridor is blocked");
	d->kartState = KS_NORMAL;
	d->drivingAI.slideCooldown = 0;
	d->drivingAI.previousHeld = BTN_CROSS;
	d->drivingAI.held = BTN_CROSS;
	VehAI_PowerSlide(d, 100, 150, 0, NULL);
	CTR_TEST_CHECK(!(d->drivingAI.held & BTN_L1), "a high slide preference cannot start a slide through a blocked corridor");
	s_corridorBlocked = false;
	d->multDrift = 14 * 256;
	d->const_SteerVel_DriftSwitchWay = -10;
	d->const_SteerVel_DriftStandard = 22;
	d->const_TurnRate = 26;
	d->const_DriftSpinRateAccel = 512;
	d->const_DriftSpinRateDecel = 512;
	CTR_TEST_CHECK(VehAI_DriftSteer(d, 0) > 128, "a left slide countersteers on a straight instead of continually turning inward");
	d->multDrift = -14 * 256;
	CTR_TEST_CHECK(VehAI_DriftSteer(d, 0) < 128, "countersteering also works for a right slide");
	VehAI_Reset(d);
	d->const_SacredFireSpeed = 14000;
	d->fireSpeedCap = 20000;
	d->reserves = 960;
	CTR_TEST_CHECK(VehAI_KeepSuperFire(d), "super-pad fire is preserved while useful reserves remain");
	d->stepFlagSet |= COLL_STEP_TRIGGER_SUPER_TURBO_PAD;
	CTR_TEST_CHECK(!VehAI_KeepSuperFire(d), "boosting while still on a super pad can safely build its reserves");
	d->stepFlagSet &= ~COLL_STEP_TRIGGER_SUPER_TURBO_PAD;
	d->const_SacredFireSpeed = d->fireSpeedCap = 0;
	d->reserves = 123;
	CTR_TEST_SECTION("Recovery changes route intent without changing physical state");
	s_tracker.gameMode1 = ARCADE_MODE;
	s_tracker.arcadeDifficulty = ARCADE_DIFFICULTY_NORMAL;
	d->speedApprox = d->const_Speed_ClassStat;
	CTR_TEST_CHECK(!VehAI_NeedsBrake(d, 250, 100), "ordinary steering corrections retain the accelerator");
	CTR_TEST_CHECK(!VehAI_NeedsBrake(d, 0, 700), "an upcoming tight bend does not brake a still-aligned approach");
	CTR_TEST_CHECK(VehAI_NeedsBrake(d, 600, 500), "a fast kart badly misaligned with a tight turn still brakes");
	s_tracker.arcadeDifficulty = ARCADE_DIFFICULTY_ULTRA_HARD;
	CTR_TEST_CHECK(!strcmp(VehAI_DifficultyName(), "ULTRA HARD"), "arcade menu difficulty selects the controller skill");
	d->kartState = KS_DRIFTING;
	d->multDrift = 1;
	d->buttonUsedToStartDrift = BTN_L1;
	d->KartStates.Drifting.numBoostsAttempted = 3;
	d->drivingAI.held = BTN_CROSS;
	VehAI_PowerSlide(d, 80, 100, 0, NULL);
	CTR_TEST_CHECK(!(d->drivingAI.held & (BTN_L1 | BTN_R1)), "a completed triple boost releases the shoulder before chaining");
	d->kartState = KS_NORMAL;
	d->drivingAI.previousHeld = BTN_CROSS;
	VehAI_PowerSlide(d, 80, 100, 0, NULL);
	VehAI_PowerSlide(d, 80, 100, 0, NULL);
	CTR_TEST_CHECK(d->drivingAI.held & BTN_L1, "Ultra Hard can hop into its next slide after two normal ticks");
	CTR_TEST_CHECK_EQ(d->reserves, 123, "chaining requests leave real reserves untouched");
	s_tracker.gameMode1 = ADVENTURE_MODE;
	sdata->advDifficulty = DIFFICULTY_EASY;
	CTR_TEST_CHECK(!strcmp(VehAI_DifficultyName(), "EASY"), "Adventure uses its chosen skill without loss-based adjustment");
	sdata->advDifficulty = DIFFICULTY_NORMAL;
	VehAI_Reset(d);
	struct NavFrame alternate[8];
	memcpy(alternate, route, sizeof(alternate));
	for (int i = 0; i < len(alternate); i++)
	{
		alternate[i].pos.x += 100;
	}
	sdata->NavPath_ptrHeader[1] = &header;
	sdata->NavPath_ptrNavFrameArray[1] = alternate;
	d->kartState = KS_NORMAL;
	d->collisionFlags = DRIVER_COLL_FLAG_GROUNDED;
	VehAI_Reset(d);
	route[3].flags = VEH_AI_NAV_RECOVERY;
	VehAI_Update(d);
	CTR_TEST_CHECK_EQ(d->botData.botPath, 1, "a kart changes line before reaching a recorded crash/rescue excursion");
	CTR_TEST_CHECK_EQ(d->posCurr.z, 500 * 256, "avoiding a recorded crash only changes route intent");
	route[3].flags = 0;
	d->botData.botPath = 0;
	d->botData.botNavFrame = &route[1];
	VehAI_Reset(d);
	d->kartState = KS_MASK_GRABBED;
	d->drivingAI.located = true;
	const Vec3 rescuedPosition = d->posCurr;
	const int rescuedCheckpoint = d->checkpoint.currentIndex;
	VehAI_Update(d);
	CTR_TEST_CHECK_EQ(d->botData.botPath, 1, "ordinary mask rescue retries the next available authored line");
	VehAI_Update(d);
	CTR_TEST_CHECK_EQ(d->botData.botPath, 1, "the line changes only once during the rescue");
	CTR_TEST_CHECK(!memcmp(&rescuedPosition, &d->posCurr, sizeof(rescuedPosition)) && d->checkpoint.currentIndex == rescuedCheckpoint,
	               "recovery planning leaves both position and checkpoint to normal rescue physics");
	d->kartState = KS_NORMAL;
	d->botData.botPath = 0;
	d->botData.botNavFrame = &route[1];
	VehAI_Reset(d);
	CTR_TEST_SECTION("Countdown and rescue suppress driving input");
	s_tracker.trafficLightsTimer = 100;
	VehAI_UpdateAll(&s_tracker);
	CTR_TEST_CHECK_EQ(VehAI_GetInput(d).buttonsHeldCurrFrame, 0, "the controller waits for the race to start");
	s_tracker.trafficLightsTimer = 0;
	d->kartState = KS_MASK_GRABBED;
	VehAI_UpdateAll(&s_tracker);
	CTR_TEST_CHECK_EQ(VehAI_GetInput(d).buttonsHeldCurrFrame, 0, "rescue is left to the ordinary vehicle state machine");
	CTR_TEST_CHECK(!d->drivingAI.located, "rescue requests a fresh route position on landing");
	CTR_TEST_SECTION("Skilled countdown revving uses input without granting a boost");
	s_tracker.gameMode1 = ARCADE_MODE;
	s_tracker.arcadeDifficulty = ARCADE_DIFFICULTY_ULTRA_HARD;
	s_tracker.trafficLightsTimer = 1000;
	d->kartState = KS_ENGINE_REVVING;
	memset(&d->KartStates, 0, sizeof(d->KartStates));
	d->const_AccelSpeed_ClassStat = 12000;
	d->const_SacredFireSpeed = 6000;
	d->KartStates.RevEngine.boostMeter = 14000;
	const VehAIAbilities savedAbilities = d->drivingAI.abilities;
	const bool savedReady = d->drivingAI.abilitiesReady;
	VehAI_SetAbilities(d, (VehAIAbilities){.boostTiming = 100});
	const int countdownReserves = d->reserves;
	const Vec3 countdownPosition = d->posCurr;
	VehAI_UpdateAll(&s_tracker);
	CTR_TEST_CHECK_EQ(VehAI_GetInput(d).buttonsHeldCurrFrame, BTN_CROSS, "a skilled racer charges the ordinary countdown rev meter");
	d->KartStates.RevEngine.fireLevel = 13000;
	d->KartStates.RevEngine.chargeState = REV_ENGINE_CHARGE_ACTIVE;
	CTR_TEST_CHECK_EQ(VehAI_CountdownInput(d), 0, "release above the acceleration mark lets normal rev physics grow the next charge");
	d->KartStates.RevEngine.chargeState = REV_ENGINE_CHARGE_RELEASED_ABOVE_ACCEL;
	CTR_TEST_CHECK_EQ(VehAI_CountdownInput(d), 0, "the racer waits for the released meter to decay rather than interrupting it");
	d->KartStates.RevEngine.chargeState = REV_ENGINE_CHARGE_IDLE;
	d->KartStates.RevEngine.boostMeter = 18000;
	CTR_TEST_CHECK_EQ(VehAI_CountdownInput(d), BTN_CROSS, "a fully built meter is charged for the start");
	d->KartStates.RevEngine.overRevTimerMS = 160;
	CTR_TEST_CHECK_EQ(VehAI_CountdownInput(d), 0, "the racer releases before an over-rev locks the meter");
	s_tracker.arcadeDifficulty = ARCADE_DIFFICULTY_EASY;
	CTR_TEST_CHECK_EQ(VehAI_CountdownInput(d), 0, "Easy does not inherit the expert start technique");
	CTR_TEST_CHECK(d->reserves == countdownReserves && !memcmp(&d->posCurr, &countdownPosition, sizeof(Vec3)),
	               "countdown decisions cannot write reserves or move the kart");
	s_tracker.trafficLightsTimer = 0;
	CTR_TEST_SECTION("Rev opportunities scale with difficulty and individual skills");
	const enum DifficultyLevel revTiers[] = {DIFFICULTY_EASY, DIFFICULTY_NORMAL, DIFFICULTY_HARD, DIFFICULTY_SUPER_HARD, DIFFICULTY_ULTRA_HARD};
	for (int rescue = 0; rescue < 2; ++rescue)
	{
		int previous = -1;
		for (int tier = 0; tier < len(revTiers); ++tier)
		{
			const int low = VehAI_RevChance(revTiers[tier], 0, rescue);
			const int high = VehAI_RevChance(revTiers[tier], 100, rescue);
			CTR_TEST_CHECK(low > previous && (tier ? high > low : high == 0), "a higher tier increases rev intent and Easy never attempts it");
			previous = high;
		}
		CTR_TEST_CHECK_EQ(previous, 100, "perfect trial timing always attempts the boost");
	}
	CTR_TEST_SECTION("Rescue rejoin uses the accelerator and normal rev meter");
	s_tracker.arcadeDifficulty = ARCADE_DIFFICULTY_ULTRA_HARD;
	d->KartStates.RevEngine.boolMaskGrab = true;
	d->KartStates.RevEngine.overRevTimerMS = 0;
	d->KartStates.RevEngine.fireLevel = 0;
	d->posCurr.y = d->quadBlockHeight + VEH_STUCK_REV_MASK_RELEASE_HEIGHT + 12 * VEH_STUCK_REV_MASK_DESCENT_STEP;
	VehAI_UpdateAll(&s_tracker);
	CTR_TEST_CHECK_EQ(VehAI_GetInput(d).buttonsHeldCurrFrame, 0, "leave time between the first rev and the final press");
	d->posCurr.y -= 8 * VEH_STUCK_REV_MASK_DESCENT_STEP;
	const int descent = d->posCurr.y;
	VehAI_UpdateAll(&s_tracker);
	CTR_TEST_CHECK_EQ(VehAI_GetInput(d).buttonsHeldCurrFrame, BTN_CROSS, "an expert recharges before the mask lets go");
	CTR_TEST_CHECK(d->reserves == countdownReserves && d->posCurr.y == descent && !d->KartStates.RevEngine.fireLevel,
	               "recovery input grants no boost, revs or movement");
	d->KartStates.RevEngine.releaseCooldownTimerMS = 32;
	CTR_TEST_CHECK_EQ(VehAI_RestartInput(d), 0, "respect the release cooldown");
	d->KartStates.RevEngine.releaseCooldownTimerMS = 0;
	s_tracker.arcadeDifficulty = ARCADE_DIFFICULTY_EASY;
	CTR_TEST_CHECK_EQ(VehAI_RestartInput(d), 0, "a beginner does not copy expert timing");
	d->KartStates.RevEngine.boolMaskGrab = false;
	d->posCurr = countdownPosition;
	d->drivingAI.abilities = savedAbilities;
	d->drivingAI.abilitiesReady = savedReady;
	d->kartState = KS_NORMAL;
	CTR_TEST_SECTION("Difficulty bands and private race personalities");
	s_tracker.gameMode1 = ARCADE_MODE;
	const int levels[] = {ARCADE_DIFFICULTY_EASY, ARCADE_DIFFICULTY_NORMAL, ARCADE_DIFFICULTY_HARD, ARCADE_DIFFICULTY_SUPER_HARD, ARCADE_DIFFICULTY_ULTRA_HARD};
	for (int level = 0; level < len(levels); level++)
	{
		s_tracker.arcadeDifficulty = levels[level];
		int attempts = 0, triples = 0;
		d->drivingAI.decisionRng = 123456;
		for (int trial = 0; trial < 2000; trial++)
		{
			d->drivingAI.skillBias = trial % 9 - 4;
			if (VehAI_ChooseSlide(d, VehAI_Skill()))
			{
				attempts++;
				triples += d->drivingAI.slideGoal == 3;
			}
		}
		if (level == 0)
		{
			CTR_TEST_CHECK_EQ(attempts, 0, "even the strongest Easy personality never plans a powerslide");
		}
		if (level == 2)
		{
			CTR_TEST_CHECK(attempts > 1900 && triples > attempts * 9 / 10, "Hard inherits the former Ultra Hard slide opportunities and chain goals");
		}
		if (level == 4)
		{
			CTR_TEST_CHECK(attempts > 1900 && triples > attempts * 9 / 10, "Ultra Hard strongly favors chained triple boosts throughout its small skill band");
		}
	}
	CTR_TEST_SECTION("League technique separates slide choices without touching vehicle state");
	struct Driver learner = {0}, veteran = {0}, arcade = {0};
	learner.drivingAI.style = (VehAIStyle){.enabled=true, .slideGap=48, .patience=50};
	veteran.drivingAI.style = (VehAIStyle){.enabled=true, .patience=50};
	arcade.drivingAI.style.slideGap = 48;
	learner.drivingAI.decisionRng = veteran.drivingAI.decisionRng = arcade.drivingAI.decisionRng = 12345;
	learner.drivingAI.abilities.boostTiming = veteran.drivingAI.abilities.boostTiming = 90;
	int begun = 0, chained = 0;
	bool unchanged = true;
	for (int i=0; i<2000; ++i)
	{
		if (VehAI_ChooseSlide(&learner,VehAI_Skill()))
		{
			begun++;
			chained += learner.drivingAI.slideGoal == 3;
		}
		bool top = VehAI_ChooseSlide(&veteran,VehAI_Skill());
		bool normal = VehAI_ChooseSlide(&arcade,VehAI_Skill());
		unchanged &= top && normal && veteran.drivingAI.slideGoal == 3 && arcade.drivingAI.slideGoal == 3 &&
		             veteran.drivingAI.decisionRng == arcade.drivingAI.decisionRng;
	}
	CTR_TEST_CHECK(unchanged, "elite and ordinary decisions retain their previous opportunities and random stream");
	CTR_TEST_CHECK(begun > 900 && begun < 1650 && chained > 0 && chained < begun / 2,
	               "a developing racer recognises fewer openings and requests shorter chains");
	CTR_TEST_CHECK(VehAIStyle_BoostWindow(&learner,8) > VehAIStyle_BoostWindow(&veteran,8) &&
	               VehAIStyle_BoostWindow(&learner,85) < 100 && VehAIStyle_BoostWindow(&arcade,8) == 8,
	               "developing racers vary charge depth within the legal boost window");
	CTR_TEST_CHECK(!learner.reserves && !learner.speedApprox && !veteran.reserves && !veteran.speedApprox,
	               "no free speed or reserves during planning");
	CTR_TEST_SECTION("TNT escape uses repeated normal hop presses with difficulty-dependent reactions");
	struct Instance carriedTnt = {0};
	int hops[5] = {0};
	for (int level = 0; level < len(levels); level++)
	{
		s_tracker.arcadeDifficulty = levels[level];
		for (int trial = 0; trial < 100; trial++)
		{
			VehAI_Reset(d);
			d->drivingAI.personaSeed = trial + 1;
			d->drivingAI.decisionRng = trial + 1100;
			d->drivingAI.skillBias = trial % 9 - 4;
			d->instTntRecv = &carriedTnt;
			d->kartState = KS_NORMAL;
			d->collisionFlags = DRIVER_COLL_FLAG_GROUNDED;
			d->NoInputTimer = d->jump_CooldownMS = 0;
			for (int tick = 0; tick < 90; tick++)
			{
				d->drivingAI.previousHeld = d->drivingAI.held;
				d->drivingAI.held = BTN_CROSS;
				VehAI_RemoveTnt(d);
				if (VehAI_GetInput(d).buttonsTapped & BTN_L1)
				{
					hops[level]++;
				}
			}
			CTR_TEST_CHECK(d->instTntRecv == &carriedTnt, "input planning never removes TNT or changes its countdown");
		}
	}
	for (int level = 1; level < len(levels); level++)
	{
		CTR_TEST_CHECK(hops[level] > hops[level - 1], "higher skills react sooner and miss fewer hop opportunities");
	}
	d->instTntRecv = NULL;
	CTR_TEST_CHECK(!VehAI_RemoveTnt(d) && !d->drivingAI.tntReactionTicks && !d->drivingAI.tntTapCooldown,
	               "normal slide planning resumes immediately after the real TNT object detaches");
	d->instTntRecv = &carriedTnt;
	d->kartState = KS_DRIFTING;
	d->drivingAI.held = BTN_CROSS | BTN_L1;
	VehAI_RemoveTnt(d);
	CTR_TEST_CHECK(!(d->drivingAI.held & (BTN_L1 | BTN_R1)), "a carried TNT takes priority over a held powerslide");
	d->instTntRecv = NULL;
	d->kartState = KS_NORMAL;
	d->instTntRecv = &carriedTnt;
	d->NoInputTimer = 1000;
	d->drivingAI.tntReactionTicks = 100;
	bool attemptedHop = false;
	for (int tick = 0; tick < 30; tick++)
	{
		d->drivingAI.previousHeld = d->drivingAI.held;
		d->drivingAI.held = BTN_CROSS;
		VehAI_RemoveTnt(d);
		attemptedHop |= (VehAI_GetInput(d).buttonsTapped & BTN_L1) != 0;
	}
	CTR_TEST_CHECK(attemptedHop, "a stale damage timer cannot block hops after the normal driving state has resumed");
	d->NoInputTimer = 0;
	d->instTntRecv = NULL;
	d->drivingAI.personaSeed = 0;
	VehAI_InitPersonality(d);
	u32 seed = d->drivingAI.personaSeed, sequence = d->drivingAI.decisionRng;
	int bias = d->drivingAI.skillBias;
	VehAI_Reset(d);
	VehAI_InitPersonality(d);
	CTR_TEST_CHECK(d->drivingAI.personaSeed == seed && d->drivingAI.skillBias == bias && d->drivingAI.decisionRng == sequence,
	               "ordinary resets preserve personality and its random sequence");
	CTR_TEST_CHECK(abs(bias) <= 4, "race personalities stay inside the selected difficulty band");
	d->drivingAI.abilitiesReady = false;
	for (int level = 0; level < len(levels); level++)
	{
		s_tracker.arcadeDifficulty = levels[level];
		bool varied = false, late = false;
		for (int trial = 0; trial < 200; trial++)
		{
			d->drivingAI.judgementTicks = 0;
			VehAI_Judgement(d, VehAI_Skill());
			varied |= d->drivingAI.lineBias != 0;
			late |= d->drivingAI.reactionDelay >= 4;
			CTR_TEST_CHECK(abs(d->drivingAI.lineBias) <= 2 * (VehAI_Skill()->lineError + 4), "line errors stay bounded inside each difficulty");
		}
		CTR_TEST_CHECK(varied, "every difficulty can choose a less exact line");
		if (level < 4)
		{
			CTR_TEST_CHECK(late, "occasional late decisions vary driving even within one race personality");
		}
	}
	s_tracker.arcadeDifficulty = ARCADE_DIFFICULTY_EASY;
	d->kartState = KS_DRIFTING;
	d->drivingAI.held = BTN_CROSS | BTN_L1 | BTN_R1;
	VehAI_PowerSlide(d, 100, 100, 0, NULL);
	CTR_TEST_CHECK(!(d->drivingAI.held & (BTN_L1 | BTN_R1)), "Easy releases an incidental landing slide without requesting a boost");

	CTR_TEST_SECTION("Short lip recovery requires a supported landing and exit");
	{
		struct QuadBlock floor = {.quadFlags = QUADBLOCK_FLAG_GROUND};
		struct Driver test = {.underDriver = &floor, .velocity = {0, 0, 64 * 256}};
		const struct Driver snapshot = test;
		const Vec3 from = {0}, to = {0, 0, 800};
		s_corridorBlocked = s_exitBlocked = s_trafficFixture = false;
		s_roadHalfWidth = 0;
		s_rampLip = false;
		CTR_TEST_CHECK(!VehAI_GapHop(&test, from, to), "flat pavement does not invite a rescue hop");
		s_rampLip = true;
		CTR_TEST_CHECK(VehAI_GapHop(&test, from, to), "a nearby lip and a supported exit allow a player hop");
		s_exitBlocked = true;
		CTR_TEST_CHECK(!VehAI_GapHop(&test, from, to), "a clear landing with a blocked runout still rejects the hop");
		s_exitBlocked = false;
		floor.quadFlags |= QUADBLOCK_FLAG_LOW_GRAVITY;
		CTR_TEST_CHECK(!VehAI_GapHop(&test, from, to), "low gravity cannot use the short-hop estimate");
		CTR_TEST_CHECK(!memcmp(&test, &snapshot, sizeof(test)), "the estimate never moves or accelerates the kart");
		s_rampLip = false;
	}

	CTR_TEST_SECTION("Passing intent checks space and yields when blocked");
	s_tracker.arcadeDifficulty = ARCADE_DIFFICULTY_HARD;
	VehAI_Reset(d);
	s_trafficFixture = true;
	s_corridorBlocked = false;
	const int savedSpeed = d->speedApprox, savedReserves = d->reserves;
	VehAI_PlanTraffic(d, (Vec3){0}, (Vec3){0, 0, 600}, (Vec3){0}, (Vec3){0, 0, 1200}, true, VehAI_Skill());
	CTR_TEST_CHECK(d->drivingAI.tactic == VEH_AI_PASS && d->drivingAI.laneTarget != 0, "a slower racer initiates a pass on a checked clear side");
	int side = d->drivingAI.laneTarget;
	for (int tick = 0; tick < 10; tick++)
	{
		VehAI_PlanTraffic(d, (Vec3){0}, (Vec3){0, 0, 600}, (Vec3){0}, (Vec3){0, 0, 1200}, true, VehAI_Skill());
	}
	CTR_TEST_CHECK_EQ(d->drivingAI.laneTarget, side, "passing commitment prevents left-right indecision");
	VehAI_Reset(d);
	s_corridorBlocked = true;
	VehAI_PlanTraffic(d, (Vec3){0}, (Vec3){0, 0, 600}, (Vec3){0}, (Vec3){0, 0, 1200}, true, VehAI_Skill());
	CTR_TEST_CHECK(d->drivingAI.tactic == VEH_AI_YIELD && d->drivingAI.yieldAction == VEH_AI_BRAKE && !d->drivingAI.laneTarget,
	               "no usable passing space requests braking instead of crossing a wall");
	const Vec3 climb = {0, 80, 600};
	CTR_TEST_CHECK_EQ(VehAI_YieldInput(d, (Vec3){0}, climb, 0, 0), BTN_SQUARE, "an immediate obstruction retains braking on a climb");
	d->kartState = KS_NORMAL;
	d->drivingAI.stuckTicks = 15;
	CTR_TEST_CHECK_EQ(VehAI_YieldInput(d, (Vec3){0}, climb, 0, 0), BTN_SQUARE, "stalled kart still respects a blocked road");
	s_corridorBlocked = false;
	CTR_TEST_CHECK_EQ(VehAI_YieldInput(d, (Vec3){0}, climb, 0, 0), BTN_CROSS, "a stalled kart can pull away after a clear probe");
	s_exitBlocked = true;
	VehAI_Reset(d);
	d->kartState = KS_NORMAL;
	VehAI_PlanTraffic(d, (Vec3){0}, climb, (Vec3){0}, (Vec3){0, 140, 1200}, true, VehAI_Skill());
	CTR_TEST_CHECK_EQ(d->drivingAI.yieldAction, VEH_AI_COAST, "a blocked later exit requests coasting");
	CTR_TEST_CHECK_EQ(VehAI_YieldInput(d, (Vec3){0}, climb, 0, 0), BTN_CROSS, "a stopped kart pulls away on a clear uphill approach");
	CTR_TEST_CHECK_EQ(VehAI_YieldInput(d, (Vec3){0}, climb, VEH_AI_COAST_SPEED, 0), 0, "the uphill approach still coasts at speed");
	CTR_TEST_CHECK_EQ(VehAI_YieldInput(d, (Vec3){0}, (Vec3){0, 0, 600}, 0, 0), 0, "flat road coasting is unchanged");
	s_corridorBlocked = true;
	CTR_TEST_CHECK_EQ(VehAI_YieldInput(d, (Vec3){0}, climb, 0, 0), 0, "a newly blocked approach cancels the pull-away");
	s_exitBlocked = false;
	CTR_TEST_CHECK(d->speedApprox == savedSpeed && d->reserves == savedReserves, "tactical decisions cannot assign speed or reserves");
	s_trafficFixture = s_corridorBlocked = false;
	VehAI_Reset(d);
	d->kartState = KS_DRIFTING;
	d->angle = 882;
	d->multDrift = -14 * 256;
	VehAI_PlanTraffic(d, (Vec3){-1291, 506, 4487}, (Vec3){-494, 506, 4551}, (Vec3){-1291, 506, 4487}, (Vec3){303, 506, 4615}, true, VehAI_Skill());
	CTR_TEST_CHECK(abs(d->drivingAI.laneTarget) < 80, "an open bridge keeps its exit ahead instead of moving the target sideways to follow drift yaw");
	CTR_TEST_SECTION("Local paths use connected road space instead of returning to a recorded lane");
	s_trafficFixture = s_corridorBlocked = false;
	VehAI_Reset(d);
	d->kartState = KS_NORMAL;
	d->angle = 0;
	VehAI_PlanTraffic(d, (Vec3){240, 0, 0}, (Vec3){0, 0, 600}, (Vec3){0}, (Vec3){0, 0, 1200}, true, VehAI_Skill());
	CTR_TEST_CHECK(d->drivingAI.laneTarget > 100, "a clear wide approach can stay away from the recorded centre line");
	VehAI_Reset(d);
	s_roadHalfWidth = 100;
	VehAI_PlanTraffic(d, (Vec3){240, 0, 0}, (Vec3){0, 0, 600}, (Vec3){0}, (Vec3){0, 0, 1200}, true, VehAI_Skill());
	CTR_TEST_CHECK(abs(d->drivingAI.laneTarget) <= s_roadHalfWidth, "a narrowing road rejects a preferred wide approach");
	VehAI_Reset(d);
	s_roadHalfWidth = 0;
	s_exitBlocked = true;
	VehAI_PlanTraffic(d, (Vec3){240, 0, 0}, (Vec3){0, 0, 600}, (Vec3){0}, (Vec3){0, 0, 1200}, true, VehAI_Skill());
	CTR_TEST_CHECK(!d->drivingAI.laneTarget, "a locally open pocket without a connected exit is not selected as a corner cut");
	s_exitBlocked = false;
	VehAI_Reset(d);
	s_boostFixture = true;
	VehAI_PlanTraffic(d, (Vec3){0}, (Vec3){0, 0, 600}, (Vec3){0}, (Vec3){0, 0, 1200}, true, VehAI_Skill());
	CTR_TEST_CHECK(d->drivingAI.laneTarget >= 80, "an unrecorded boost pad can attract a safe local approach");
	s_boostFixture = false;
	CTR_TEST_CHECK(d->speedApprox == savedSpeed && d->reserves == savedReserves, "local path planning changes intentions, never physics or reserve rewards");
	for (int i = 0; i < RACE_FIELD_CONFIG_MAX_RACERS; i++)
	{
		free(s_instances[i]);
	}
	TestRoadNetwork();
	TestAbilitiesAndGuide();
	TestManoeuvrePlanner();
	TestExpertJumpLinks();
	TestCornerChoices();
	d->drivingAI.style = (VehAIStyle){.enabled=true,.aggression=88};
	VehAI_ResetForSpawn(d, false);
	CTR_TEST_CHECK(d->drivingAI.style.enabled && d->drivingAI.style.aggression == 88, "a rescue retains league style");
	VehAI_ResetForSpawn(d, true);
	CTR_TEST_CHECK(!d->drivingAI.style.enabled && !d->drivingAI.abilitiesReady, "a fresh grid never inherits another driver's skills");
	TestWeaponJudgement();
	TestRacecraft();
	return CtrTest_Summary();
}
