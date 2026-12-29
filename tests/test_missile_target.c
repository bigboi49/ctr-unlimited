#include <shared/ctr_test.h>
#include <common.h>

NativeConfig g_config;
struct sData sdata_static;

#include "platform/native_pgxp.c"
#include "platform/native_gte_core.c"
#include "platform/native_inline_c.c"
#include "game/Vehicle/VehPickupItem_Missile.c"

bool VehPickupItem_IsTargetable(const struct Driver *driver)
{
	return driver->invisibleTimer == 0;
}

void PushBuffer_SetPsyqGeom(struct PushBuffer *pb)
{
	gte_SetGeomOffset(pb->rect.w / 2, pb->rect.h / 2);
	gte_SetGeomScreen(pb->distanceToScreen_PREV);
}

void ConvertRotToMatrix(MATRIX *matrix, const SVec3 *rotation)
{
	*matrix = (MATRIX){0};
	(void)rotation;
	CTR_TEST_CHECK(false, "human shooter uses the camera");
}

void MATH_HitboxMatrix(MATRIX *output, MATRIX *input)
{
	(void)output;
	(void)input;
}

int main(void)
{
	static struct GameTracker tracker;
	static struct Driver drivers[2];
	static struct Instance instances[2];
	static struct Thread threads[2];
	sdata->gGT = &tracker;
	tracker.gameMode1 = ARCADE_MODE;
	for (int i = 0; i < 2; i++)
	{
		tracker.drivers[i] = &drivers[i];
		drivers[i].driverID = i;
		drivers[i].instSelf = &instances[i];
		instances[i].thread = &threads[i];
		threads[i].modelIndex = DYNAMIC_PLAYER;
	}
	struct PushBuffer *pb = &tracker.pushBuffer[1];
	pb->rect.w = 512;
	pb->rect.h = 120;
	pb->distanceToScreen_PREV = 256;
	for (int i = 0; i < 3; i++)
	{
		pb->matrix_ViewProj.m[i][i] = FP_ONE;
	}
	instances[0].matrix.t[2] = 1024;
	gte_SetGeomOffset(256, 120);
	gte_SetGeomScreen(320);
	CTR_TEST_CHECK(VehPickupItem_MissileGetTargetDriver(&drivers[1]) == &drivers[0], "P2 locks onto P1 in split screen");
	CTR_TEST_CHECK(C2_OFY == 120 << 16 && C2_H == 320, "previous projection restored");
	pb->rect.w = 256;
	CTR_TEST_CHECK(VehPickupItem_MissileGetTargetDriver(&drivers[1]) == &drivers[0], "quarter-screen viewport");
	instances[0].matrix.t[0] = 512;
	CTR_TEST_CHECK(!VehPickupItem_MissileGetTargetDriver(&drivers[1]), "outside the shooter's viewport");
	instances[0].matrix.t[0] = 0;
	pb->rect.w = 512;
	threads[0].modelIndex = DYNAMIC_ROBOT_CAR;
	drivers[0].actionsFlagSet = ACTION_BOT;
	CTR_TEST_CHECK(VehPickupItem_MissileGetTargetDriver(&drivers[1]) == &drivers[0], "same position with a bot");
	instances[0].matrix.t[2] = -1024;
	CTR_TEST_CHECK(!VehPickupItem_MissileGetTargetDriver(&drivers[1]), "behind the camera");
	instances[0].matrix.t[2] = 1024;
	tracker.gameMode1 = BATTLE_MODE;
	CTR_TEST_CHECK(!VehPickupItem_MissileGetTargetDriver(&drivers[1]), "battle teammate");
	drivers[0].BattleHUD.teamID = 1;
	CTR_TEST_CHECK(VehPickupItem_MissileGetTargetDriver(&drivers[1]) == &drivers[0], "battle opponent");
	return CtrTest_Summary();
}
