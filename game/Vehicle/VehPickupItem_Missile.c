#include "VehCommon.h"

enum
{
	MISSILE_TARGET_DRIVER_COUNT = RACE_FIELD_CONFIG_MAX_RACERS,
	MISSILE_TARGET_DISTANCE_SENTINEL = 0x7fffffff,
	MISSILE_TARGET_POS_SHIFT = 8,
	MISSILE_TARGET_GTE_RTPS_OVERFLOW = 0x40000,
	MISSILE_TARGET_SCREEN_LEFT = 0x1f,
	MISSILE_TARGET_SCREEN_RIGHT_MARGIN = 0x1e,
	MISSILE_TARGET_SCREEN_TOP = 0x15,
	MISSILE_TARGET_SCREEN_BOTTOM_MARGIN = 0x14,
};

struct Driver *VehPickupItem_MissileGetTargetDriver(struct Driver *driver)
{
	SVec3 rotation;
	MATRIX matrix;
	MATRIX inverseMatrix;
	SVec3 candidatePosition;
	struct MissileProjection
	{
		s32 screenPosition;
		volatile s32 gteFlag;
	} projection;
	s32 *screenPositionPtr;
	struct Driver *target;
	s32 closestDistance;
	s32 i;

	target = NULL;
	closestDistance = MISSILE_TARGET_DISTANCE_SENTINEL;
	struct GameTracker *gGT = GAME_TRACKER;
	// Extra bots project from the kart, with the full-screen rectangle as bounds.
	struct PushBuffer *viewport = driver->driverID < len(gGT->pushBuffer) ? &gGT->pushBuffer[driver->driverID] : &gGT->pushBuffer_UI;
	const bool human = driver->instSelf->thread->modelIndex == DYNAMIC_PLAYER;
	enum { GTE_OFX = 24, GTE_OFY = 25, GTE_H = 26 };
	const u32 offsetX = CFC2(GTE_OFX);
	const u32 offsetY = CFC2(GTE_OFY);
	const u32 lens = CFC2(GTE_H);

	if (human)
	{
		// Native rendering can leave the GTE configured for a different viewport.
		PushBuffer_SetPsyqGeom(viewport);
		CTR_GteSetRotMatrix(&viewport->matrix_ViewProj);
		CTR_GteSetTransMatrix(&viewport->matrix_ViewProj);
	}
	else
	{
		rotation.x = (u16)driver->rotCurr.x;
		rotation.y = (u16)driver->rotCurr.y;
		rotation.z = (u16)driver->rotCurr.z;

		ConvertRotToMatrix(&matrix, &rotation);
		matrix.t[0] = CTR_MipsSra(driver->posCurr.x, MISSILE_TARGET_POS_SHIFT);
		matrix.t[1] = CTR_MipsSra(driver->posCurr.y, MISSILE_TARGET_POS_SHIFT);
		matrix.t[2] = CTR_MipsSra(driver->posCurr.z, MISSILE_TARGET_POS_SHIFT);

		MATH_HitboxMatrix(&inverseMatrix, &matrix);

		CTR_GteSetRotMatrix(&matrix);
		CTR_GteSetTransMatrix(&matrix);
	}

	i = 0;
	screenPositionPtr = &projection.screenPosition;
	do
	{
		struct Driver *candidate = GAME_TRACKER->drivers[i];
		s32 dx;
		s32 dz;
		s32 distance;
		s16 screenX;
		s16 screenY;

		if (candidate == NULL)
		{
			continue;
		}
		if (candidate == driver)
		{
			continue;
		}
		if (candidate->kartState == KS_MASK_GRABBED)
		{
			continue;
		}

		if (((GAME_TRACKER->gameMode1 & BATTLE_MODE) != 0) && (candidate->BattleHUD.teamID == driver->BattleHUD.teamID))
		{
			continue;
		}

		if (!VehPickupItem_IsTargetable(candidate))
		{
			continue;
		}

		candidatePosition.x = (u16)candidate->instSelf->matrix.t[0];
		candidatePosition.y = (u16)candidate->instSelf->matrix.t[1];
		candidatePosition.z = (u16)candidate->instSelf->matrix.t[2];

		MTC2(CTR_PackS16Pair(candidatePosition.x, candidatePosition.y), 0);
		MTC2((s32)candidatePosition.z, 1);
		CTR_PSX_GTE_PIPELINE_DELAY();
		gte_rtps();
		CTR_PSX_STORE_COP2_WORD(screenPositionPtr, 14);

		{
			register u32 flagValue CTR_PSX_REGISTER("$12");

			flagValue = CFC2(31);
			CTR_PSX_GTE_READ_DELAY();
			projection.gteFlag = flagValue;
		}

		if ((projection.gteFlag & MISSILE_TARGET_GTE_RTPS_OVERFLOW) != 0)
		{
			continue;
		}

		screenX = (s16)projection.screenPosition;
		if (screenX < MISSILE_TARGET_SCREEN_LEFT)
		{
			continue;
		}
		if (screenX >= viewport->rect.w - MISSILE_TARGET_SCREEN_RIGHT_MARGIN)
		{
			continue;
		}

		screenY = (s16)CTR_ReadU16LE((const u8 *)screenPositionPtr + sizeof(u16));
		if (screenY < MISSILE_TARGET_SCREEN_TOP)
		{
			continue;
		}
		if (screenY >= viewport->rect.h - MISSILE_TARGET_SCREEN_BOTTOM_MARGIN)
		{
			continue;
		}

		dx = CTR_MipsSra(CTR_MipsSubLo(candidate->posCurr.x, driver->posCurr.x), MISSILE_TARGET_POS_SHIFT);
		dz = CTR_MipsSra(CTR_MipsSubLo(candidate->posCurr.z, driver->posCurr.z), MISSILE_TARGET_POS_SHIFT);
		distance = CTR_MipsAddLo(CTR_MipsMulLo(dx, dx), CTR_MipsMulLo(dz, dz));
		if (distance < closestDistance)
		{
			closestDistance = distance;
			target = candidate;
		}
	} while (++i < MISSILE_TARGET_DRIVER_COUNT);

	if (human)
	{
		CTC2(offsetX, GTE_OFX);
		CTC2(offsetY, GTE_OFY);
		CTC2(lens, GTE_H);
	}
	return target;
}
