#include <shared/ctr_test.h>
#include <common.h>
#include <platform/native_launch.h>
#include <math.h>
struct sData sdata_static;
static struct GameTracker tracker;
static struct Driver drivers[RACE_FIELD_CONFIG_MAX_RACERS];
static struct Level level;
static struct NativeLaunchOptions options;
static bool wallHit, cameraOnly;
const struct NativeLaunchOptions *NativeLaunch_Get(void)
{
	return &options;
}
int ratan2(int y, int x)
{
	return (int)(atan2((double)y, (double)x) * 4096.0 / 6.28318530718);
}
void COLL_SearchBSP_CallbackQUADBLK(const SVec3 *to, const SVec3 *from, struct ScratchpadStruct *probe, s32 radius)
{
	(void)to;
	(void)from;
	(void)radius;
	CTR_TEST_CHECK(!(probe->Union.QuadBlockColl.searchFlags & COLL_SEARCH_TEST_INSTANCES), "camera probes cannot trigger items or damage");
	probe->boolDidTouchQuadblock = wallHit || (cameraOnly &&
	    (probe->Union.QuadBlockColl.quadFlagsWanted & QUADBLOCK_FLAG_CAMERA_SEARCH));
	probe->Union.QuadBlockColl.hitPos = (SVec3){from->x, from->y + 100, from->z - 200};
}
#include <game/CAM/CAM_Spectator.c>

int main(void)
{
	sdata->gGT = &tracker;
	tracker.numPlyrCurrGame = 1;
	tracker.level1 = &level;
	tracker.gameMode1 = ARCADE_MODE;
	for (int i = 0; i < len(drivers); i++)
	{
		tracker.drivers[i] = &drivers[i];
		drivers[i].driverID = i;
	}
	struct CameraDC *cam = &tracker.cameraDC[0];
	cam->driverToFollow = &drivers[0];
	CAM_Spectator_Reset();
	CTR_TEST_CHECK(CAM_Spectator_Target() == NULL, "ordinary races retain the player camera");
	cam->driverToFollow = &drivers[3];
	CAM_Spectator_Update(cam);
	CTR_TEST_CHECK(cam->driverToFollow == &drivers[3], "disabled spectating leaves other camera owners alone");
	options.spectate = true;
	CAM_Spectator_Reset();
	CAM_Spectator_Update(cam);
	CTR_TEST_CHECK(cam->driverToFollow == &drivers[1], "spectator launch starts behind an AI");
	const struct Driver unchanged = drivers[1];
	tracker.elapsedEventTime = SPECTATOR_SWITCH_MS;
	CAM_Spectator_Update(cam);
	CTR_TEST_CHECK(cam->driverToFollow == &drivers[2], "automatic mode rotates targets after ten seconds");
	CAM_Spectator_Command(SPECTATOR_PREVIOUS);
	CAM_Spectator_Update(cam);
	CTR_TEST_CHECK(cam->driverToFollow == &drivers[1] && !CAM_Spectator_Automatic(), "manual selection holds that racer");
	CAM_Spectator_Command(SPECTATOR_PREVIOUS);
	CAM_Spectator_Update(cam);
	CTR_TEST_CHECK(cam->driverToFollow == &drivers[15], "previous wraps across all sixteen racer slots safely");
	tracker.drivers[14] = NULL;
	CAM_Spectator_Command(SPECTATOR_PREVIOUS);
	CAM_Spectator_Update(cam);
	CTR_TEST_CHECK(cam->driverToFollow == &drivers[13], "missing racer slots are skipped");
	tracker.elapsedEventTime += 30000;
	CAM_Spectator_Update(cam);
	CTR_TEST_CHECK(cam->driverToFollow == &drivers[13], "held camera does not auto-switch later");
	CAM_Spectator_Command(SPECTATOR_TOGGLE);
	CAM_Spectator_Update(cam);
	CTR_TEST_CHECK(cam->driverToFollow == &drivers[0] && CAM_Spectator_Target() == NULL, "return restores the local camera");
	CTR_TEST_CHECK(!memcmp(&drivers[1], &unchanged, sizeof(unchanged)), "camera control never mutates racer physics");
	cam->driverToFollow = &drivers[9];
	cam->flags |= SPECTATOR_CAMERA_OWNED;
	CAM_Spectator_Update(cam);
	CTR_TEST_CHECK(cam->driverToFollow == &drivers[0] && !(cam->flags & SPECTATOR_CAMERA_OWNED),
	               "restoring a watched camera after spectating is disabled returns ownership to the player");
	CAM_Spectator_Command(SPECTATOR_TOGGLE);
	CAM_Spectator_Command(SPECTATOR_AUTO);
	CAM_Spectator_Update(cam);
	struct Driver *pausedTarget = cam->driverToFollow;
	tracker.gameMode1 |= PAUSE_ALL;
	tracker.elapsedEventTime += SPECTATOR_SWITCH_MS;
	CAM_Spectator_Update(cam);
	CTR_TEST_CHECK(cam->driverToFollow == pausedTarget, "pausing suppresses automatic camera cuts");
	tracker.gameMode1 &= ~PAUSE_ALL;
	tracker.gameMode1 |= END_OF_RACE;
	CAM_Spectator_Update(cam);
	CTR_TEST_CHECK(cam->driverToFollow == &drivers[0] && !(cam->flags & SPECTATOR_CAMERA_OWNED),
	               "the race-end transition returns the camera to its local player");
	cam->driverToFollow = &drivers[3];
	CAM_Spectator_Update(cam);
	CTR_TEST_CHECK(cam->driverToFollow == &drivers[3], "after release the race-end camera owner is left alone");
	tracker.gameMode1 &= ~END_OF_RACE;
	tracker.numPlyrCurrGame = 2;
	CTR_TEST_CHECK(!CAM_Spectator_Command(SPECTATOR_TOGGLE), "split-screen ownership is preserved");
	tracker.numPlyrCurrGame = 1;
	tracker.gameMode1 = MAIN_MENU;
	CTR_TEST_CHECK(!CAM_Spectator_Command(SPECTATOR_TOGGLE), "menus cannot activate a stale race camera");

	CTR_TEST_SECTION("AI-only events retain a viewport but no player kart");
	tracker.spectatorRace = true;
	tracker.gameMode1 = ARCADE_MODE;
	CTR_TEST_CHECK(SpectatorRace_Active(&tracker), "ordinary Arcade supports AI-only events");
	CTR_TEST_CHECK(!SpectatorRace_TrialRules(&tracker), "ordinary spectator races retain pickups and traffic");
	tracker.trialFieldSeed = 15;
	CTR_TEST_CHECK(SpectatorRace_TrialField(&tracker) && SpectatorRace_TrialRules(&tracker), "a time trial field is explicitly selected");
	tracker.gameMode2 |= CUP_ANY_KIND;
	CTR_TEST_CHECK(!SpectatorRace_TrialRules(&tracker), "cup races cannot inherit field rules");
	tracker.gameMode2 &= ~CUP_ANY_KIND;
	tracker.spectatorRace = false;
	CTR_TEST_CHECK(!SpectatorRace_TrialRules(&tracker), "human races cannot inherit field rules");
	tracker.gameMode1 = TIME_TRIAL;
	CTR_TEST_CHECK(SpectatorRace_TrialRules(&tracker) && !SpectatorRace_TrialField(&tracker), "ordinary solo trial rules still apply");
	tracker.gameMode1 = ARCADE_MODE;
	tracker.spectatorRace = true;
	tracker.trialFieldSeed = 0;
	tracker.gameMode1 |= RELIC_RACE;
	CTR_TEST_CHECK(!SpectatorRace_Active(&tracker), "relic challenges cannot inherit spectator event rules");
	tracker.gameMode1 = ARCADE_MODE;
	for (int i = 0; i < len(drivers); i++)
	{
		drivers[i].actionsFlagSet = ACTION_RACE_FINISHED;
	}
	drivers[15].actionsFlagSet = 0;
	CTR_TEST_CHECK(!SpectatorRace_AllFinished(&tracker), "slot zero finishing does not end a spectator race ahead of the last AI");
	drivers[15].actionsFlagSet = ACTION_RACE_FINISHED;
	CTR_TEST_CHECK(SpectatorRace_AllFinished(&tracker), "spectator completion waits for every admitted racer");
	for (int i = 0; i < len(drivers); i++)
	{
		drivers[i].actionsFlagSet = 0;
		drivers[i].driverRank = i;
	}
	s_spectator.viewChosen = false;
	CAM_Spectator_Reset();
	CTR_TEST_CHECK(CAM_Spectator_View() == SPECTATOR_PACK, "AI-only races start with a wide pack camera");
	CAM_Spectator_Command(SPECTATOR_NEXT);
	CAM_Spectator_Command(SPECTATOR_PREVIOUS);
	CTR_TEST_CHECK(CAM_Spectator_Target() == &drivers[0], "slot zero is an ordinary selectable AI in spectator events");
	CAM_Spectator_Command(SPECTATOR_TOGGLE);
	CTR_TEST_CHECK(CAM_Spectator_Target() != NULL && CAM_Spectator_View() == SPECTATOR_LEADERS, "Tab changes view rather than enabling an unattended player");
	CTR_TEST_SECTION("Group framing and stable cluster selection");
	tracker.drivers[14] = &drivers[14];
	for (int i = 0; i < len(drivers); i++)
	{
		drivers[i].posCurr = (Vec3){i * 4000 * 256, 0, 0};
		drivers[i].angle = 0;
	}
	drivers[2].posCurr = (Vec3){400 * 256, 0, 0};
	drivers[3].posCurr = (Vec3){-400 * 256, 0, 0};
	drivers[4].posCurr = (Vec3){100 * 256, 3000 * 256, 0};
	cam->pushBuffer = &tracker.pushBuffer[0];
	CAM_Spectator_Update(cam);
	CAM_Spectator_ApplyGroup(cam);
	CTR_TEST_CHECK(CAM_Spectator_Target() == &drivers[0] && CAM_Spectator_GroupCount() == 3,
	               "leaders view frames nearby leaders and excludes a different floor");
	CTR_TEST_CHECK(cam->pushBuffer->pos.y > 380 && hypotf(cam->pushBuffer->pos.x, cam->pushBuffer->pos.z) < 1500,
	               "group framing is closer while still fitting the nearby pack");
	CTR_TEST_CHECK(abs(cam->pushBuffer->pos.x) > 400 || cam->pushBuffer->pos.z > 0, "the director can choose a side or front view instead of always trailing");
	const Vec3 before = drivers[0].posCurr;
	CAM_Spectator_Command(SPECTATOR_VIEW);
	CAM_Spectator_Update(cam);
	CAM_Spectator_ApplyGroup(cam);
	CTR_TEST_CHECK(CAM_Spectator_GroupCount() == 3, "pack view finds the dense cluster instead of an isolated racer");
	CTR_TEST_CHECK(!memcmp(&before, &drivers[0].posCurr, sizeof(before)), "group framing never moves racers");
	struct mesh_info mesh = {.numBspNodes = 32, .numQuadBlock = 32};
	level.ptr_mesh_info = &mesh;
	int leaves = 0, faces = 0;
	struct VisMem visibility = {0};
	visibility.visLeafList[0] = &leaves;
	visibility.visFaceList[0] = &faces;
	struct Instance *instances[] = {NULL};
	level.ptrInstDefPtrArray = (struct InstDef **)instances;
	CAM_Spectator_ApplyVisibility(cam, &visibility, &level);
	CTR_TEST_CHECK(leaves == -1 && faces == -1 && cam->visInstSrc == instances, "wide cameras admit track geometry and scenery outside the anchor kart's PVS");
	struct QuadBlock blocks[32] = {0};
	int firstMask = 1, secondMask = 4;
	struct PVS firstPvs = {.visFaceSrc = &firstMask}, secondPvs = {.visFaceSrc = &secondMask};
	blocks[0].pvs = &firstPvs;
	blocks[1].pvs = &secondPvs;
	mesh.ptrQuadBlockArray = blocks;
	CAM_Spectator_Reset();
	CAM_Spectator_ApplyVisibility(cam, &visibility, &level);
	CTR_TEST_CHECK(faces == 5, "wide cameras union authored visibility without exposing hidden collision faces");
	firstMask = secondMask = 0;
	CAM_Spectator_Reset();
	CAM_Spectator_ApplyVisibility(cam, &visibility, &level);
	CTR_TEST_CHECK(faces == 0 && leaves == -1, "a new collision-only room track stays invisible to the terrain renderer");
	CTR_TEST_SECTION("Imported room visibility follows both ends of a wide shot");
	struct Instance firstProp={0}, sharedProp={0}, lastProp={0};
	struct Instance *roadSet[]={&firstProp,&sharedProp,NULL}, *eyeSet[]={&sharedProp,&lastProp,NULL};
	firstPvs.visInstSrc=roadSet;
	secondPvs.visInstSrc=eyeSet;
	cam->driverToFollow->underDriver=&blocks[0];
	tracker.levelID=NATIVE_TRACK_CUSTOM_ID_BASE;
	blocks[1].bbox.min=blocks[1].bbox.max=cam->pushBuffer->pos;
	CAM_Spectator_ApplyVisibility(cam,&visibility,&level);
	CTR_TEST_CHECK(cam->visInstSrc && cam->visInstSrc[0]==&firstProp && cam->visInstSrc[1]==&sharedProp &&
	               cam->visInstSrc[2]==&lastProp && !cam->visInstSrc[3], "shared objects render only once");
	const SVec3 savedEye = cam->pushBuffer->pos;
	blocks[0].bbox.min = blocks[0].bbox.max = (SVec3){-3000,0,0};
	blocks[1].bbox.min = blocks[1].bbox.max = (SVec3){0,0,0};
	blocks[1].quadFlags = QUADBLOCK_FLAG_GROUND;
	cam->pushBuffer->pos = (SVec3){0,780,138};
	CAM_Spectator_ApplyVisibility(cam,&visibility,&level);
	CTR_TEST_CHECK(cam->visInstSrc != instances && cam->visInstSrc[2] == &lastProp,
	               "an elevated pack view above the approach retains the two local lists");
	blocks[1].quadFlags |= QUADBLOCK_FLAG_KILL_PLANE;
	CAM_Spectator_ApplyVisibility(cam,&visibility,&level);
	CTR_TEST_CHECK(cam->visInstSrc == instances, "a rescue surface cannot extend the elevated range");
	blocks[1].quadFlags = QUADBLOCK_FLAG_GROUND;
	cam->pushBuffer->pos = (SVec3){751,0,0};
	CAM_Spectator_ApplyVisibility(cam,&visibility,&level);
	CTR_TEST_CHECK(cam->visInstSrc == instances, "extra camera height does not expand horizontal reach");
	cam->pushBuffer->pos = (SVec3){0,876,0};
	CAM_Spectator_ApplyVisibility(cam,&visibility,&level);
	CTR_TEST_CHECK(cam->visInstSrc == instances, "distant overhead shots still have the full fallback");
	cam->pushBuffer->pos = savedEye;
	cam->driverToFollow->underDriver=NULL;
	CAM_Spectator_ApplyVisibility(cam,&visibility,&level);
	CTR_TEST_CHECK(cam->visInstSrc==instances,"an airborne focus with no known floor keeps the wide fallback");
	cameraOnly = true;
	const SVec3 belowCeiling = {0,0,0}, aboveCeiling = {0,800,0};
	CTR_TEST_CHECK(Spectator_ClipEye(belowCeiling,aboveCeiling).y == 90,
	               "a workshop ceiling can pull in the camera without solid kart collision");
	tracker.levelID=0;
	CTR_TEST_CHECK(Spectator_ClipEye(belowCeiling,aboveCeiling).y == 800,
	               "retail pack views keep the original probe flags");
	cameraOnly = false;
	wallHit = true;
	CAM_Spectator_ApplyGroup(cam);
	CTR_TEST_CHECK(cam->pushBuffer->pos.z == -180, "camera pulls in before the first blocking surface");
	CAM_Spectator_Command(SPECTATOR_VIEW);
	leaves = faces = 123;
	CAM_Spectator_ApplyVisibility(cam, &visibility, &level);
	CTR_TEST_CHECK(leaves == 123 && faces == 123, "chase mode retains normal track visibility");
	return CtrTest_Summary();
}
