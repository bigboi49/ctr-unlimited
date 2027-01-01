#include <shared/ctr_test.h>
#include <common.h>
#include <math.h>
int rsin(int angle) { return (int)(sinf(angle * (6.28318530718f / 4096)) * 4096); }
int rcos(int angle) { return (int)(cosf(angle * (6.28318530718f / 4096)) * 4096); }
#include <game/Vehicle/VehAIWorld.h>
struct sData sdata_static;
struct Data data;
NativeConfig g_config;
static struct GameTracker tracker;
static struct Level level;
static struct mesh_info mesh;
static int floorHalfWidth = 1000;
static bool wall;
static int floorSlope, floorCrest = 32767, floorEnd = 32767;
static bool floorGap;
static bool detectBuriedStart;
static u32 padFlags;
static int s_floorQueries;
static struct QuadBlock terrainQuad;

void COLL_SearchBSP_CallbackQUADBLK(const SVec3 *to, const SVec3 *from, struct ScratchpadStruct *sps, s32 radius)
{
	(void)radius;
	CTR_TEST_CHECK(!(sps->Union.QuadBlockColl.searchFlags & COLL_SEARCH_TEST_INSTANCES), "planning cannot invoke pickup or damage callbacks");
	if (sps->Union.QuadBlockColl.quadFlagsWanted == QUADBLOCK_FLAG_TRIGGER)
	{
		CTR_TEST_CHECK(!(sps->Union.QuadBlockColl.quadFlagsIgnored & QUADBLOCK_FLAG_TRIGGER), "pad queries actually admit trigger geometry");
		sps->collision.stepFlags = from->y >= 0 && to->y <= 0 ? padFlags : 0;
		return;
	}
	if (from->x == to->x && from->z == to->z)
	{
		s_floorQueries++;
		const int height = (from->z < floorCrest ? from->z : floorCrest) * floorSlope / 4096;
		sps->boolDidTouchQuadblock = from->y >= height && to->y <= height && abs(from->x) < floorHalfWidth && from->z < floorEnd;
		if (floorGap && from->z > 200 && from->z < 400)
		{
			sps->boolDidTouchQuadblock = false;
		}
		sps->Union.QuadBlockColl.hitPos = (SVec3){from->x, height, from->z};
		sps->hit.ptrQuadblock = &terrainQuad;
		sps->hit.plane.normal.y = 4096;
		sps->hit.plane.normal.z = from->z < floorCrest ? -floorSlope : 0;
	}
	else
	{
		sps->boolDidTouchQuadblock = (wall && from->z < 400 && to->z >= 400) || (detectBuriedStart && from->y < 0);
	}
}
#include <platform/custom-tracks/native_track_hazards.c>
#include <game/Vehicle/VehCalc.c>
int Chaos_GravityForDriver(const struct Driver *driver)
{
	return driver->const_Gravity;
}
int Chaos_JumpForceForDriver(const struct Driver *driver, int force)
{
	(void)driver;
	return force;
}
void COLL_SearchBSP_RoadProbe(const SVec3 *top, const SVec3 *bottom, struct ScratchpadStruct *probe, u32 generation)
{
	CTR_TEST_CHECK(generation > 0, "road probes need an active decision pass");
	COLL_SearchBSP_CallbackQUADBLK(top, bottom, probe, 0);
}
#include <game/Vehicle/VehAIWorld.c>

static void TestPickupSeeking(void)
{
	CTR_TEST_SECTION("Pickup intent observes live inventory and availability without awarding rewards");
	struct Model model = {.id = PU_FRUIT_CRATE};
	struct Instance inst = {.model = &model, .scale = {4096, 4096, 4096}};
	inst.matrix.t[0] = 240;
	inst.matrix.t[1] = 70;
	inst.matrix.t[2] = 1000;
	struct InstDef definition = {.modelID = PU_FRUIT_CRATE, .ptrInstance = &inst};
	level.ptrInstDefs = &definition;
	level.numInstances = 1;
	struct Driver driver = {.heldItemID = HELD_ITEM_NONE, .kartState = KS_NORMAL, .collisionFlags = DRIVER_COLL_FLAG_GROUNDED};
	const Vec3 path[] = {{0}, {0, 0, 500}, {0, 0, 1000}, {0, 0, 1500}, {0, 0, 2000}};
	Vec3 curve[5];
	VehAIWorld_BeginFrame(&tracker);
	VehAIPickup pickup = VehAIWorld_Pickup(&driver, path, len(path));
	CTR_TEST_CHECK(pickup.instance == &inst, "idle Wumpa crates are observed even without a collision thread");
	tracker.spectatorRace = true;
	tracker.numPlyrCurrGame = 1;
	tracker.gameMode1 = ARCADE_MODE;
	tracker.trialFieldSeed = 1;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(!VehAIWorld_Pickup(&driver, path, len(path)).instance, "a ghost field ignores all pickups");
	tracker.trialFieldSeed = 0;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_PickupCurve(pickup, path, len(path), curve) && curve[2].x == 240 && curve[0].x == 0 && curve[4].x == 0,
	               "the pickup candidate approaches gradually and returns to its original exit");
	CTR_TEST_CHECK(VehAIWorld_PickupReward(&driver, pickup, curve, len(curve)) > 0 && !VehAIWorld_PickupReward(&driver, pickup, path, len(path)),
	               "only a path actually crossing the pickup volume receives a reward");
	struct Driver before = driver;
	VehAIWorld_Pickup(&driver, path, len(path));
	CTR_TEST_CHECK(!memcmp(&before, &driver, sizeof(driver)) && inst.scale.x == 4096, "observing pickups changes neither kart state nor crate state");
	driver.numWumpas = DRIVER_WUMPA_JUICED_COUNT;
	CTR_TEST_CHECK(!VehAIWorld_Pickup(&driver, path, len(path)).instance, "ten Wumpa removes the incentive to detour for more");
	driver.numWumpas--;
	CTR_TEST_CHECK(VehAIWorld_Pickup(&driver, path, len(path)).instance, "the final fruit still has value");
	tracker.drivers[0] = &driver;
	driver.raceItems.clouds[0] = (struct RaceSmokeCloud){.center = {120, 70, 500}, .remainingMS = 3000, .durationMS = VEH_SMOKE_NORMAL_MS};
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(!VehAIWorld_Pickup(&driver, path, len(path)).instance, "do not cut across a lane toward a fruit hidden by smoke");
	driver.raceItems.clouds[0].remainingMS = 0;
	tracker.drivers[0] = NULL;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_Pickup(&driver, path, len(path)).instance, "a visible fruit returns to consideration");
	driver.PickupWumpaHUD.numCollected = 1;
	CTR_TEST_CHECK(!VehAIWorld_Pickup(&driver, path, len(path)).instance, "fruit already collected and pending its HUD delay is not sought twice");
	driver.PickupWumpaHUD.numCollected = 0;
	model.id = PU_RANDOM_CRATE;
	driver.heldItemID = HELD_ITEM_BOMB_1X;
	CTR_TEST_CHECK(!VehAIWorld_Pickup(&driver, path, len(path)).instance, "a held weapon prevents seeking another item crate");
	driver.noItemTimer = 12;
	CTR_TEST_CHECK(VehAIWorld_Pickup(&driver, path, len(path)).instance, "a spent item still fading on the HUD can be replaced");
	driver.numHeldItems = 1;
	CTR_TEST_CHECK(!VehAIWorld_Pickup(&driver, path, len(path)).instance, "one remaining charge still occupies the slot");
	driver.numHeldItems = driver.noItemTimer = 0;
	driver.posPrev.z = -60 * 256;
	CTR_TEST_CHECK(!VehAIWorld_BoxAhead(&driver), "a box in the other lane is not a replacement");
	inst.matrix.t[0] = 100;
	CTR_TEST_CHECK(VehAIWorld_BoxAhead(&driver), "a visible available replacement on the approach can justify a trap");
	wall = true;
	CTR_TEST_CHECK(!VehAIWorld_BoxAhead(&driver), "a wall prevents planning around an unseen replacement");
	model.id = PU_FRUIT_CRATE;
	CTR_TEST_CHECK(!VehAIWorld_FruitAhead(&driver, 2, 20), "a fruit behind a wall is not a juicing opportunity");
	wall = false;
	CTR_TEST_CHECK(!VehAIWorld_BoxAhead(&driver) && VehAIWorld_FruitAhead(&driver, 2, 20), "wait for a visible crate even with a weapon held");
	CTR_TEST_CHECK(!VehAIWorld_FruitAhead(&driver, 2, 6) && !VehAIWorld_FruitAhead(&driver, 6, 20), "do not wait for a distant or speculative upgrade");
	model.id = PU_WUMPA_FRUIT;
	CTR_TEST_CHECK(VehAIWorld_FruitAhead(&driver, 1, 20) && !VehAIWorld_FruitAhead(&driver, 2, 20), "single fruit only closes the last gap");
	inst.scale.x = 0;
	CTR_TEST_CHECK(!VehAIWorld_FruitAhead(&driver, 1, 20), "a rival can take the last fruit first");
	inst.scale.x = 4096;
	model.id = PU_RANDOM_CRATE;
	driver.posPrev.z = 0;
	inst.matrix.t[0] = 240;
	driver.heldItemID = HELD_ITEM_NONE;
	driver.itemRollTimer = 30;
	CTR_TEST_CHECK(!VehAIWorld_Pickup(&driver, path, len(path)).instance, "a running roulette is not an empty inventory");
	driver.itemRollTimer = 0;
	driver.clockReceive = 100;
	CTR_TEST_CHECK(!VehAIWorld_Pickup(&driver, path, len(path)).instance, "a clock with weapons disabled suppresses item seeking");
	g_config.allowWeaponsDuringClock = true;
	CTR_TEST_CHECK(VehAIWorld_Pickup(&driver, path, len(path)).instance, "the clock option allows the same pickup opportunity as the player");
	driver.clockReceive = 0;
	inst.scale.x = 0;
	CTR_TEST_CHECK(!VehAIWorld_PickupReward(&driver, pickup, curve, len(curve)), "another racer breaking the crate invalidates a cached observation immediately");
	inst.scale.x = 2048;
	CTR_TEST_CHECK(!VehAIWorld_Pickup(&driver, path, len(path)).instance, "a growing crate is not yet collectable");
	inst.scale.x = 4096;
	struct Crate crate = {.cooldown = 2};
	struct Thread thread = {.inst = &inst, .object = &crate};
	inst.thread = &thread;
	CTR_TEST_CHECK(!VehAIWorld_Pickup(&driver, path, len(path)).instance, "a visible crate with remaining cooldown is unavailable");
	crate.cooldown = 0;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_Pickup(&driver, path, len(path)).instance, "a respawned crate becomes a target again");
	inst.matrix.t[0] = 800;
	CTR_TEST_CHECK(!VehAIWorld_Pickup(&driver, path, len(path)).instance, "large lateral detours are rejected before geometry work");
	inst.matrix.t[0] = 240;
	inst.matrix.t[1] = 600;
	CTR_TEST_CHECK(!VehAIWorld_Pickup(&driver, path, len(path)).instance, "pickups on another floor do not attract the racer");
	inst.matrix.t[1] = 70;
	driver.collisionFlags = 0;
	CTR_TEST_CHECK(!VehAIWorld_Pickup(&driver, path, len(path)).instance, "airborne racers retain their landing instead of seeking pickups");
	driver.collisionFlags = DRIVER_COLL_FLAG_GROUNDED;
	tracker.gameMode1 = TIME_TRIAL;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(!VehAIWorld_Pickup(&driver, path, len(path)).instance, "time trials never seek pickup detours");
	tracker.gameMode1 = 0;
	level.ptrInstDefs = NULL;
	level.numInstances = 0;
	g_config.allowWeaponsDuringClock = false;
	VehAIWorld_BeginFrame(&tracker);
}

static void TestSmokeCover(void)
{
	CTR_TEST_SECTION("Smoke limits hazard awareness from the real kart, including future route samples");
	struct Driver self = {0}, rival = {0};
	tracker.drivers[0] = &self;
	struct Model model = {.id = STATIC_CRATE_NITRO};
	struct Instance mine = {.model = &model};
	mine.matrix.t[2] = 800;
	struct Thread item = {.inst = &mine};
	tracker.threadBuckets[MINE].thread = &item;
	const Vec3 start = {0}, end = {0, 0, 1000};
	struct RaceSmokeCloud *cloud = &self.raceItems.clouds[0];
	*cloud = (struct RaceSmokeCloud){.center = {0, 70, 400}, .remainingMS = 3000, .durationMS = VEH_SMOKE_NORMAL_MS};
	VehAIWorld_BeginFrame(&tracker);
	VehAIRisk hidden = VehAIWorld_Risk(&self, start, end, 12);
	CTR_TEST_CHECK(!hidden.imminent && hidden.cost == 0, "a concealed mine does not cause an early swerve or brake");
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, (Vec3){0, 0, 650}, end, 12).cost == 0, "sampling past the smoke cannot reveal the mine");
	rival.posCurr.x = 700 * 256;
	CTR_TEST_CHECK(VehAIWorld_Risk(&rival, (Vec3){700, 0, 0}, (Vec3){0, 0, 800}, 12).cost > 0,
	               "another kart looking around the screen can see the same mine");
	cloud->center.y = 700;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, start, end, 12).cost > 0, "smoke on the bridge does not hide ground hazards");
	cloud->center = (SVec3){190, 70, 400};
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, start, end, 12).cost > 0, "a lane outside the normal screen sees the trap");
	cloud->durationMS = VEH_SMOKE_JUICED_MS;
	cloud->center.y = VehSmoke_Height(cloud);
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, start, end, 12).cost == 0, "the juiced radius covers more of the lane");
	cloud->center = (SVec3){0, 91, 750};
	self.posCurr.z = 690 * 256;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, (Vec3){0, 0, 690}, end, 8).imminent, "very close hazards permit a last-second reaction");
	self.posCurr.z = 0;
	cloud->center.z = 400;
	cloud->remainingMS = 0;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, start, end, 12).cost > 0, "the first tick after expiry restores detection");
	tracker.drivers[0] = NULL;
	tracker.threadBuckets[MINE].thread = NULL;
	VehAIWorld_BeginFrame(&tracker);
}

static void TestPatrols(void)
{
	CTR_TEST_SECTION("Moving threats use observed arrival times and forget broken patrols");
	struct Driver self = {0};
	struct Model model = {.id = DYNAMIC_SEAL};
	struct Instance seal = {.model = &model};
	struct Thread moving = {.inst = &seal};
	tracker.threadBuckets[STATIC].thread = &moving;
	seal.matrix.t[0] = 540;
	seal.matrix.t[2] = 400;
	const Vec3 start = {0, 0, 350}, end = {0, 0, 450};
	VehAIWorld_BeginFrame(&tracker);
	tracker.timer++;
	seal.matrix.t[0] = 480;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(!VehAIWorld_Risk(&self, start, end, 2).cost && VehAIWorld_RiskAt(&self, start, end, 7, 2).cost > 0,
	               "the seal reaches a later segment of a curve as the kart gets there");
	const Vec3 patrol[] = {{0,0,0},{0,0,100},{0,0,200},{0,0,300},{0,0,400},{0,0,500}};
	const int offset = VehAIWorld_PatrolLane(&self, patrol, len(patrol), 320, 2, 200);
	CTR_TEST_CHECK(abs(offset) >= 160 && abs(offset) <= 320, "a crossing requires bounded lateral clearance");
	CTR_TEST_CHECK(!VehAIWorld_PatrolLane(&self, patrol, 2, 320, 2, 200),
	               "no adjustment before a crossing enters the horizon");
	const VehAIMotionHistory saved = *VehAIWorld_MotionHistory();
	VehAIWorld_RestoreMotion(&saved);
	CTR_TEST_CHECK(VehAIWorld_MotionHistory()->tick == tracker.timer, "history restore keeps the shared observation tick");
	VehAIMotion history = {0};
	for (int t = 0; t < 64; t++)
	{
		int i = t % 32;
		int x = i < 12 ? i : i < 16 ? 12 : i < 28 ? 28 - i : 0;
		VehAIMotion_Record(&history, (Vec3){x * 30, 0, 400});
	}
	CTR_TEST_CHECK(history.period == 32 && VehAIMotion_Predict(&history, 6).x == 150 &&
	               VehAIMotion_Predict(&history, 21).x == 240, "waits and reversals are learned from a full observed cycle");
	VehAIMotion_Record(&history, (Vec3){3500, 0, 400});
	CTR_TEST_CHECK(!history.period && VehAIMotion_Predict(&history, 6).x == 3500, "a respawn drops the previous patrol");
	tracker.timer += 2;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(!VehAIWorld_RiskAt(&self, start, end, 7, 2).cost, "a missed frame invalidates the old crossing forecast");
	tracker.threadBuckets[STATIC].thread = NULL;
	VehAIWorld_BeginFrame(&tracker);
}

int main(void)
{
	g_config.raceBoxEnabled[RACE_BOX_TURBO] = true;
	sdata->gGT = &tracker;
	tracker.level1 = &level;
	level.ptr_mesh_info = &mesh;
	TestPickupSeeking();
	TestSmokeCover();
	TestPatrols();
	struct Driver self = {0}, other = {0};
	tracker.drivers[0] = &self;
	tracker.drivers[1] = &other;
	other.posCurr = (Vec3){0, 0, 400 * 256};
	other.posPrev = other.posCurr;
	Vec3 start = {0}, target = {0, 0, 800};
	VehAIWorld_BeginFrame(&tracker);
	VehAIRisk center = VehAIWorld_Risk(&self, start, target, 12);
	VehAIRisk side = VehAIWorld_Risk(&self, start, (Vec3){320, 0, 800}, 12);
	CTR_TEST_CHECK(center.traffic && center.cost > side.cost, "a slower kart ahead makes passing space preferable");
	CTR_TEST_CHECK(center.cost < 80 && !center.imminent, "kart contact alone cannot veto a slide or a committed jump");
	for (int i = 2; i < len(tracker.drivers); i++)
	{
		tracker.drivers[i] = &other;
	}
	VehAIRisk pack = VehAIWorld_Risk(&self, start, target, 12);
	CTR_TEST_CHECK(pack.traffic && pack.cost <= 60 && !pack.imminent, "a crowded takeoff remains raceable without yielding for the whole field");
	tracker.spectatorRace = true;
	tracker.numPlyrCurrGame = 1;
	tracker.gameMode1 = ARCADE_MODE;
	tracker.trialFieldSeed = 2;
	VehAIWorld_BeginFrame(&tracker);
	const VehAIRisk independent = VehAIWorld_Risk(&self, start, target, 12);
	CTR_TEST_CHECK(!independent.traffic && independent.cost == 0, "coincident rivals have no planning cost in a trial field");
	tracker.trialFieldSeed = 0;
	VehAIWorld_BeginFrame(&tracker);
	for (int i = 2; i < len(tracker.drivers); i++)
	{
		tracker.drivers[i] = NULL;
	}
	other.posPrev.z -= 100 * 256;
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, start, target, 12).cost == 0, "a faster kart pulling away does not cause unnecessary braking");
	other.posPrev = other.posCurr;
	other.posCurr.y = other.posPrev.y = 700 * 256;
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, start, target, 12).cost == 0, "racers on a different floor do not block the lane");
	other.posCurr = (Vec3){-400 * 256, 0, 400 * 256};
	other.posPrev = (Vec3){-440 * 256, 0, 400 * 256};
	CTR_TEST_CHECK(!VehAIWorld_Risk(&self, start, target, 4).cost &&
	               VehAIWorld_RiskAt(&self, start, target, 8, 4).traffic &&
	               !VehAIWorld_RiskAt(&self, start, target, 24, 4).cost, "a crossing is scored at arrival within a bounded preview");
	other.invisibleTimer = 10;
	CTR_TEST_CHECK(!VehAIWorld_RiskAt(&self, start, target, 8, 4).cost, "an invisible rival gives no information about a crossing");
	other.invisibleTimer = 0;
	struct Instance bubble = {0};
	other.instBubbleHold = &bubble;
	CTR_TEST_CHECK(VehAIWorld_RiskAt(&self, start, target, 8, 4).dangerousContact, "an opposing shield raises contact risk");
	self.invincibleTimer = 16;
	CTR_TEST_CHECK(!VehAIWorld_RiskAt(&self, start, target, 8, 4).dangerousContact, "protection changes whether contact is dangerous");
	self.invincibleTimer = 0;
	other.instBubbleHold = NULL;
	tracker.drivers[1] = NULL;
	struct Model model = {.id = PU_EXPLOSIVE_CRATE};
	struct Instance inst = {.model = &model};
	inst.matrix.t[2] = 400;
	struct Thread item = {.inst = &inst};
	tracker.threadBuckets[OTHER].thread = &item;
	model.id = DYNAMIC_BOMB;
	inst.matrix.t[0] = -400;
	VehAIWorld_BeginFrame(&tracker);
	inst.matrix.t[0] += 80;
	tracker.timer++;
	VehAIWorld_BeginFrame(&tracker);
	self.drivingAI.abilities.traffic = 100;
	self.drivingAI.abilities.items = self.drivingAI.abilities.consistency = 100;
	const VehAIRisk crossing = VehAIWorld_Risk(&self, start, target, 8);
	CTR_TEST_CHECK(crossing.incomingShot && crossing.cost && !crossing.imminent,
	               "a moving bomb can change the choice of lane without causing panic braking");
	self.posPrev.z = -100 * 256;
	self.instBubbleHold = &bubble;
	CTR_TEST_CHECK(VehAIWorld_IncomingShot(&self) && !VehAIWorld_Risk(&self, start, target, 8).cost,
	               "a protected driver can hold the shield without steering away from the shot");
	self.instBubbleHold = NULL;
	self.posPrev.z = 0;
	self.instBombThrow = &inst;
	CTR_TEST_CHECK(!VehAIWorld_Risk(&self, start, target, 8).cost, "a driver does not avoid their own remote bomb");
	self.instBombThrow = NULL;
	wall = true;
	CTR_TEST_CHECK(!VehAIWorld_Risk(&self, start, target, 8).cost, "a projectile cannot be seen through a wall");
	wall = false;
	tracker.timer += 2;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(!VehAIWorld_Risk(&self, start, target, 8).incomingShot, "a discontinuity invalidates projectile motion");
	tracker.threadBuckets[OTHER].thread = NULL;

	CTR_TEST_SECTION("An attached bomb is visible without a root bucket");
	struct TrackerWeapon bowling = {0};
	struct Thread kart = {0};
	inst.thread = &item;
	item.object = &bowling;
	item.parentThread = &kart;
	other.instBombThrow = &inst;
	other.posCurr = other.posPrev = (Vec3){0, 0, -1600 * 256};
	tracker.drivers[1] = &other;
	const int previousRadius = g_config.bombExplosionRadiusMultiplier;
	g_config.bombExplosionRadiusMultiplier = 100;
	inst.matrix.t[0] = 270;
	inst.matrix.t[2] = 520;
	self.posPrev.z = -100 * 256;
	tracker.timer += 2;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(!VehAIWorld_IncomingShot(&self), "one sighting cannot establish the trajectory");
	inst.matrix.t[2] -= 40;
	tracker.timer++;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_IncomingShot(&self), "the projected blast is within shield range");
	self.drivingAI.style.enabled = true;
	self.drivingAI.abilities.items = 1;
	CTR_TEST_CHECK(!VehAIWorld_IncomingShot(&self), "weak defence misses an offset blast even with high traffic skill");
	self.drivingAI.style.enabled = false;
	self.drivingAI.abilities.items = 100;
	CTR_TEST_CHECK(!VehAIWorld_Risk(&self, start, target, 8).cost, "an offset bomb does not force a lane change for a speculative blast");
	inst.matrix.t[0] = 0;
	tracker.timer += 2;
	VehAIWorld_BeginFrame(&tracker);
	inst.matrix.t[2] -= 40;
	tracker.timer++;
	VehAIWorld_BeginFrame(&tracker);
	const VehAIRisk direct = VehAIWorld_Risk(&self, start, target, 8);
	CTR_TEST_CHECK(direct.incomingShot && direct.cost > 0 && direct.cost < 80 && !direct.imminent,
	               "an unavoidable shot permits defence without cancelling the launch");
	CTR_TEST_CHECK(!VehAIWorld_Risk(&other, start, target, 8).incomingShot, "the thrower ignores the attached bomb");
	item.flags |= THREAD_FLAG_DEAD;
	tracker.timer++;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(!s_aiWorldObstacleCount, "a dead child thread cannot leave a phantom threat");
	item.flags = 0;
	item.object = NULL;
	item.parentThread = NULL;
	inst.thread = NULL;
	other.instBombThrow = NULL;
	self.posPrev.z = 0;
	tracker.drivers[1] = NULL;
	g_config.bombExplosionRadiusMultiplier = previousRadius;
	tracker.threadBuckets[MINE].thread = &item;
	inst.matrix.t[0] = 0;
	model.id = PU_EXPLOSIVE_CRATE;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, start, target, 12).cost > 0, "dropped Nitro is a real obstacle");
	model.id = STATIC_CRATE_TNT;
	self.instTntRecv = &inst;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, start, target, 12).cost == 0, "a racer does not brake for the TNT carried on its own head");
	CTR_TEST_CHECK(VehAIWorld_Risk(&other, start, target, 12).cost > 0, "other racers still avoid a carried TNT");
	self.instTntRecv = NULL;
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, start, target, 12).cost > 0, "detached TNT immediately becomes a road obstacle again");
	model.id = PU_RANDOM_CRATE;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, start, target, 12).cost == 0, "item pickups remain desirable rather than obstacles");
	model.id = PIRANHA_PLANT;
	inst.matrix = (MATRIX){.m = {{4096, 0, 0}, {0, 4096, 0}, {0, 0, 4096}}};
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, (Vec3){-400, 0, 450}, (Vec3){400, 0, 450}, 12).cost > 0,
	               "the plant's forward bite is avoided beyond the old stem-centred radius");
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, (Vec3){-400, 0, -450}, (Vec3){400, 0, -450}, 12).cost == 0,
	               "plant orientation leaves a route behind the stem available");
	model.id = PU_RANDOM_CRATE;
	inst.matrix.t[2] = 400;
	CTR_TEST_SECTION("Solid scenery uses its real instance hitbox without gameplay callbacks");
	struct Instance scenery = {.flags = DRAW_COLLISION_MASK};
	struct InstDef definition = {.modelID = -1, .ptrInstance = &scenery};
	struct BSP boxes[2] = {0}, leaves[2] = {0};
	boxes[0].flag = 0xff00 | BSP_HITBOX_COLLIDABLE | BSP_HITBOX_CHECK_Y_RANGE;
	boxes[0].box = (struct BoundingBox){.min = {-150, 0, 250}, .max = {150, 500, 550}};
	boxes[0].data.hitbox.center = (SVec3){0, 0, 400};
	boxes[0].data.hitbox.radius = 150;
	boxes[0].data.hitbox.instDef = &definition;
	for (int i = 0; i < 2; i++)
	{
		leaves[i].flag = BSP_NODE_FLAG_LEAF;
		leaves[i].data.leaf.bspHitboxArray = boxes;
	}
	mesh.bspRoot = leaves;
	mesh.numBspNodes = 2;
	self.raceItems.clouds[0] = (struct RaceSmokeCloud){.center = {0, 70, 200}, .remainingMS = 1000, .durationMS = VEH_SMOKE_NORMAL_MS};
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, start, target, 12).cost > 0, "solid scenery remains part of the route through smoke");
	self.raceItems.clouds[0].remainingMS = 0;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, start, target, 12).cost > VehAIWorld_Risk(&self, start, (Vec3){600, 0, 800}, 12).cost,
	               "a solid mushroom makes a clear route around it preferable to driving through its ground polygon");
	CTR_TEST_CHECK_EQ(s_aiWorldObstacleCount, 1, "a shared scenery hitbox is counted once across BSP leaves");
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, (Vec3){-200, 0, 400}, (Vec3){-600, 0, 600}, 12).cost == 0,
	               "a kart already against scenery can steer clear instead of braking forever");
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, (Vec3){-200, 0, 400}, (Vec3){300, 0, 600}, 12).cost > 0,
	               "escaping contact does not permit crossing through the solid prop");
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, (Vec3){0, 800, 0}, (Vec3){0, 800, 800}, 12).cost == 0, "scenery on a lower floor cannot block a bridge above it");
	scenery.flags = 0;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK_EQ(s_aiWorldObstacleCount, 0, "disabled instance collision is not treated as a solid obstacle");
	scenery.flags = DRAW_COLLISION_MASK;
	boxes[0].flag = (BSP_HITBOX_CLASS_TOUCH << 8) | BSP_HITBOX_COLLIDABLE;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK_EQ(s_aiWorldObstacleCount, 0, "touch triggers are not mistaken for solid scenery");
	mesh.bspRoot = NULL;
	mesh.numBspNodes = 0;
	VehAIWorld_BeginFrame(&tracker);
	padFlags = COLL_STEP_TRIGGER_TURBO_PAD;
	data.MetaDataTerrain[TERRAIN_DIRT].speedMultiplier = 140;
	terrainQuad.terrain_type = TERRAIN_DIRT;
	CTR_TEST_CHECK_EQ(VehAIWorld_TerrainScale(start), 140, "route planning sees the actual slowing terrain beneath its candidate");
	CTR_TEST_CHECK_EQ(VehAIWorld_TerrainScale((Vec3){0, 800, 0}), 256, "lower dirt cannot classify an upper route as off road");
	VehAIWorld_CacheFloor(true);
	const int beforeQuery = s_floorQueries;
	CTR_TEST_CHECK_EQ(VehAIWorld_TerrainScale(start), 140, "the first floor probe reads live terrain");
	CTR_TEST_CHECK_EQ(VehAIWorld_TerrainScale(start), 140, "the identical floor probe is safe to reuse");
	CTR_TEST_CHECK_EQ(s_floorQueries, beforeQuery + 1, "the same tyre point incurs one query per pass");
	CTR_TEST_CHECK_EQ(VehAIWorld_TerrainScale((Vec3){0, 800, 0}), 256, "cache distinguishes an overpass from the road below");
	CTR_TEST_CHECK_EQ(s_floorQueries, beforeQuery + 2, "a different elevation needs its own probe");
	VehAIWorld_CacheFloor(false);
	data.MetaDataTerrain[TERRAIN_DIRT].speedMultiplier = 144;
	VehAIWorld_CacheFloor(true);
	CTR_TEST_CHECK_EQ(VehAIWorld_TerrainScale(start), 144, "next decisions do not reuse previous frame terrain");
	VehAIWorld_CacheFloor(false);
	data.MetaDataTerrain[TERRAIN_DIRT].speedMultiplier = 140;
	self.const_Speed_ClassStat = 10000;
	self.speedApprox = 15000;
	self.reserves = 0;
	CTR_TEST_CHECK(!VehAIWorld_CanCarryOffroad(&self, 2000), "high entry speed alone cannot promise a sustained off-road boost");
	self.reserves = 1600;
	CTR_TEST_CHECK(VehAIWorld_CanCarryOffroad(&self, 2000) && !VehAIWorld_CanCarryOffroad(&self, 4000),
	               "the earned reserve budget covers the approach and cut, not an arbitrarily long dirt route");
	self.speedApprox = 5000;
	CTR_TEST_CHECK(!VehAIWorld_CanCarryOffroad(&self, 2000), "reserves without enough current momentum do not admit a shortcut");
	self.speedApprox = 15000;
	self.clockReceive = 1;
	CTR_TEST_CHECK(!VehAIWorld_CanCarryOffroad(&self, 2000), "Clock prevents committing to a boosted off-road route");
	self.clockReceive = self.reserves = 0;
	terrainQuad.terrain_type = TERRAIN_ASPHALT;
	CTR_TEST_CHECK(VehAIWorld_BoostAt(start) == COLL_STEP_TRIGGER_TURBO_PAD, "a normal pad is identified by its actual collision trigger");
	padFlags = COLL_STEP_TRIGGER_SUPER_TURBO_PAD;
	CTR_TEST_CHECK(VehAIWorld_BoostAt(start) == COLL_STEP_TRIGGER_SUPER_TURBO_PAD, "super pads retain their distinct planning value");
	CTR_TEST_CHECK(!VehAIWorld_BoostAt((Vec3){0, 700, 0}), "a pad on a lower floor is not available from a bridge above it");
	CTR_TEST_CHECK(!VehAIWorld_BoostAt((Vec3){40000, 0, 0}), "an out-of-range query cannot invent a pad");
	padFlags = 0;
	s_floorQueries = 0;
	CTR_TEST_CHECK(VehAIWorld_ClearCorridor(start, target), "a clear floor supports a local driving corridor");
	CTR_TEST_CHECK_EQ(s_floorQueries, 5, "one shared centre height and two checks per tyre");
	detectBuriedStart = true;
	CTR_TEST_CHECK(VehAIWorld_ClearCorridor((Vec3){0, -120, 0}, target),
	               "approximate prediction heights are grounded before wall tracing rather than mistaking the road itself for a wall");
	detectBuriedStart = false;
	floorHalfWidth = 250;
	CTR_TEST_CHECK(VehAIWorld_ClearCorridor((Vec3){230, 0, 0}, (Vec3){0, 0, 600}),
	               "a kart already touching the boundary can steer back onto the road without a permanent braking deadlock");
	CTR_TEST_CHECK(!VehAIWorld_ClearCorridor(start, (Vec3){320, 0, 800}), "overtaking cannot put a tyre beyond the floor edge");
	CTR_TEST_CHECK(VehAIWorld_ClearSlideCorridor((Vec3){150, 0, 0}, target), "a kart near the edge can regain wider clearance by steering inward");
	floorHalfWidth = 1000;
	wall = true;
	CTR_TEST_CHECK(!VehAIWorld_ClearShot(start, target), "weapon planning rejects a target behind a wall");
	CTR_TEST_CHECK(!VehAIWorld_ClearCorridor(start, target), "a wall across the approach rejects the candidate");
	wall = false;
	CTR_TEST_CHECK(VehAIWorld_ClearShot(start, target), "a clear line permits a projectile opportunity");
	floorGap = true;
	CTR_TEST_CHECK(!VehAIWorld_ClearCorridor(start, (Vec3){0, 0, 600}) && VehAIWorld_ClearJump(start, (Vec3){0, 0, 600}),
	               "a clear short gap can carry a slide but cannot be treated as continuous ground");
	CTR_TEST_CHECK(!VehAIWorld_ClearJump(start, (Vec3){0, 0, 300}), "continuing an airborne slide still requires a real landing floor");
	floorGap = false;
	CTR_TEST_CHECK(!VehAIWorld_ClearCorridor((Vec3){0, 700, 0}, (Vec3){0, 700, 800}), "a lower road under a bridge cannot make a missing upper floor safe");
	CTR_TEST_SECTION("Takeoff timing reads the actual ramp crest");
	CTR_TEST_CHECK(!VehAIWorld_RampLip(start, (Vec3){0, 0, 100}), "flat ground does not ask for a ramp hop");
	CTR_TEST_CHECK(!VehAIWorld_RisingLip(start, (Vec3){0, 0, 100}), "a shortcut cannot launch early on flat water-bed ground");
	floorSlope = 1024;
	CTR_TEST_CHECK(!VehAIWorld_RampLip(start, (Vec3){0, 0, 100}), "a continuing uphill slope is not its takeoff lip");
	floorCrest = 40;
	CTR_TEST_CHECK(VehAIWorld_RampLip(start, (Vec3){0, 0, 100}), "flattening at the ramp crest creates a timed takeoff opportunity");
	CTR_TEST_CHECK(VehAIWorld_RisingLip(start, (Vec3){0, 0, 100}), "a shortcut launch uses the actual uphill bank crest");
	floorSlope = 0;
	floorEnd = 40;
	CTR_TEST_CHECK(VehAIWorld_RampLip(start, (Vec3){0, 0, 100}), "a ramp ending over a gap also exposes its takeoff lip");
	CTR_TEST_CHECK(!VehAIWorld_RampLip((Vec3){0, 700, 0}, (Vec3){0, 700, 100}), "a distant lower floor cannot invent a takeoff surface");
	floorEnd = floorCrest = 32767;
	CTR_TEST_SECTION("Jump feasibility uses the real impulse, slope and gravity");
	self.const_Gravity = 800;
	self.const_JumpForce = 4596;
	self.speedApprox = 18000;
	CTR_TEST_CHECK(VehAIWorld_CanMakeJump(&self, start, (Vec3){0, 0, 500}), "enough current momentum clears a short level gap");
	CTR_TEST_CHECK(!VehAIWorld_CanMakeJump(&self, start, (Vec3){0, 0, 1500}), "a distant platform is rejected even with a clear line of sight");
	self.speedApprox = 6000;
	CTR_TEST_CHECK(!VehAIWorld_CanMakeJump(&self, start, (Vec3){0, 0, 500}), "the same gap is unsafe after losing speed");
	self.speedApprox = 18000;
	floorSlope = 1024;
	CTR_TEST_CHECK(VehAIWorld_CanMakeJump(&self, start, (Vec3){0, 80, 600}), "an uphill takeoff contributes its normal jump impulse");
	floorSlope = -1024;
	CTR_TEST_CHECK(!VehAIWorld_CanMakeJump(&self, start, (Vec3){0, 80, 600}), "a downhill departure cannot promise the same height");
	floorSlope = 3400;
	self.speedApprox = 13000;
	CTR_TEST_CHECK(!VehAIWorld_CanMakeJump(&self, start, (Vec3){0, -150, 1650}),
	               "steep-ramp speed is projected horizontally instead of counting uphill travel twice");
	floorSlope = 0;
	CTR_TEST_SECTION("Flight forecasts respect the physical speed cap and bounded coyote window");
	floorSlope = 1920;
	floorEnd = 0;
	self.speedApprox = VEH_PHYS_FORCE_MAX_SPEED;
	const struct Driver beforeFlight = self;
	CTR_TEST_CHECK(VehAIWorld_CanMakeJump(&self, (Vec3){0, 70, 150}, (Vec3){0, -300, 2550}),
	               "a recent rising support permits the player's normal delayed hop beyond a turbo-pad lip");
	CTR_TEST_CHECK(!VehAIWorld_CanMakeJump(&self, (Vec3){0, 280, 600}, (Vec3){0, -300, 2550}),
	               "a distant ramp cannot invent a coyote jump after its support window");
	CTR_TEST_CHECK(!memcmp(&self, &beforeFlight, sizeof(self)), "flight prediction cannot change any driver field");
	floorEnd = 32767;
	for (int gap = 1800; gap <= 3300; gap += 300)
	{
		self.speedApprox = VEH_PHYS_FORCE_MAX_SPEED;
		const bool capped = VehAIWorld_CanMakeJump(&self, start, (Vec3){0, -250, gap});
		self.speedApprox = 32000;
		CTR_TEST_CHECK(VehAIWorld_CanMakeJump(&self, start, (Vec3){0, -250, gap}) == capped,
		               "a larger approximate speed cannot grant flight beyond the player's movement cap");
	}
	floorSlope = 0;
	for (int slope = -12000; slope <= 12000; slope += 137)
	{
		for (int cap = 0; cap <= 90; cap += 15)
		{
			int old = VehCalc_FastSqrt((u32)CTR_MipsSra(CTR_MipsAddLo(CTR_MipsMulLo(slope, slope), CTR_MipsMulLo(4596, 4596)), 8), 8) - slope;
			int maximum = cap == 0 ? 0x3700 : cap * 256;
			if (maximum > 0x5000)
			{
				maximum = 0x5000;
			}
			if (old > maximum)
			{
				old = maximum;
			}
			CTR_TEST_CHECK_EQ(VehPhysJump_VerticalSpeed(slope, 4596, cap), old, "shared impulse preserves the original fixed-point result");
		}
	}
	struct
	{
		struct NativeTrackHazards header;
		struct NativeHazardZone zone;
		struct NativeHazardBehavior behavior;
	} hazard = {0};
	hazard.header.zoneCount = 1;
	hazard.zone = (struct NativeHazardZone){.pointCount = 4,
	                                        .sectorCount = 1,
	                                        .warningMs = 1000,
	                                        .activeMs = 1000,
	                                        .restMs = 1000,
	                                        .minY = -100,
	                                        .maxY = 100,
	                                        .points = {{-200, 300}, {200, 300}, {200, 600}, {-200, 600}}};
	tracker.levelID = NATIVE_TRACK_CUSTOM_ID_BASE;
	level.null1 = &hazard.header;
	tracker.elapsedEventTime = 500;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, start, target, 12).cost > 0, "a visible eruption warning influences the route before damage starts");
	VehAIRisk escape = VehAIWorld_Risk(&self, (Vec3){0, 0, 400}, target, 12);
	VehAIRisk stay = VehAIWorld_Risk(&self, (Vec3){0, 0, 400}, (Vec3){0, 0, 500}, 12);
	CTR_TEST_CHECK(escape.insideHazard && escape.cost < stay.cost, "a kart inside poison prefers escaping over stopping in it");
	self.posCurr = (Vec3){0};
	self.raceItems.clouds[0] = (struct RaceSmokeCloud){.center = {0, 70, 150}, .remainingMS = 1500, .durationMS = VEH_SMOKE_NORMAL_MS};
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, start, target, 12).cost == 0, "smoke screens a custom floor warning");
	CTR_TEST_CHECK(!VehAIWorld_Risk(&self, (Vec3){0, 0, 400}, target, 12).insideHazard,
	               "a hypothetical position inside a hidden zone does not give it away");
	self.posCurr.z = 400 * 256;
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, (Vec3){0, 0, 400}, target, 12).insideHazard, "a racer in the actual hazard can steer out");
	self.posCurr.z = 0;
	hazard.zone.behaviorOffset = sizeof(hazard.header) + sizeof(hazard.zone);
	hazard.behavior = (struct NativeHazardBehavior){.kind = NATIVE_HAZARD_CRITTER, .travelMs = 1000};
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, start, target, 12).cost == 0, "hidden creatures do not attract avoidance input");
	hazard.behavior = (struct NativeHazardBehavior){.kind = NATIVE_HAZARD_SLIME, .travelMs = 1000, .movement = {0, 0, 800}};
	self.raceItems.clouds[0].center.z = 750;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, start, (Vec3){0, 0, 1500}, 1).cost == 0, "a moving hazard is hidden at its live location");
	self.raceItems.clouds[0].remainingMS = 0;
	VehAIWorld_BeginFrame(&tracker);
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, start, (Vec3){0, 0, 1500}, 1).cost > 0, "clearing smoke reveals the moving hazard");
	hazard.zone.behaviorOffset = 0;
	tracker.elapsedEventTime = 2500;
	CTR_TEST_CHECK(VehAIWorld_Risk(&self, start, target, 12).cost == 0, "inactive hazard sections remain driveable");
	CTR_TEST_CHECK_EQ(hazard.zone.hitMask, 0, "planning leaves gameplay hazard hit state untouched");
	return CtrTest_Summary();
}
