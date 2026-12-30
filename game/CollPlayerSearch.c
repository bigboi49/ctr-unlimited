#include <common.h>
#include <ctr_scratchpad.h>
#include "CollHitbox.h"

internal s32 CollMoved_PlayerSearch_StepVelocity(s32 velocity, s32 elapsedTimeMS, s32 multiplier)
{
	return CTR_MipsSra(CTR_MipsMulLo(CTR_MipsSra(CTR_MipsMulLo(velocity, elapsedTimeMS), 5), multiplier), 12);
}

internal void CollMoved_PlayerSearch_SetBBoxAxis(struct ScratchpadStruct *sps, s32 axis, s16 current, s16 next)
{
	s16 radius = sps->Input1.hitRadius;
	s32 minCurrent = CTR_MipsSubLo(current, radius);
	s32 minNext = CTR_MipsSubLo(next, radius);
	s32 maxCurrent = CTR_MipsAddLo(current, radius);
	s32 maxNext = CTR_MipsAddLo(next, radius);

	CTR_VECTOR_DATA(&(sps->bbox.min))[axis] = (minNext < minCurrent) ? minNext : minCurrent;
	CTR_VECTOR_DATA(&(sps->bbox.max))[axis] = (maxCurrent < maxNext) ? maxNext : maxCurrent;
}

internal int CollMoved_PlayerSearch_RunHitboxLInC(struct ScratchpadStruct *sps, struct Thread *t)
{
	struct BSP *bsp = sps->bspHitbox;
	struct Instance *linCInstance;
	s16 modelID;

	if ((bsp->flag & BSP_HITBOX_COLLIDABLE) != 0)
	{
		struct InstDef *instDef = bsp->data.hitbox.instDef;
		if (instDef == NULL)
		{
			return 1;
		}

		linCInstance = instDef->ptrInstance;
		if (linCInstance == NULL)
		{
			return 1;
		}

		if ((linCInstance->flags & DRAW_COLLISION_MASK) == 0)
		{
			return 1;
		}

		modelID = instDef->modelID;
	}
	else
	{
		if ((bsp->flag & BSP_HITBOX_LINC_USES_INSTDEF) == 0)
		{
			return 1;
		}

		struct InstDef *instDef = bsp->data.hitbox.instDef;
		if (instDef == NULL)
		{
			return 1;
		}

		// Retail passes the InstDef pointer for these hitboxes, not ptrInstance.
		linCInstance = (struct Instance *)instDef;
		modelID = instDef->model->id;
	}

	struct MetaDataMODEL *meta = COLL_LevModelMeta(modelID);
	if ((meta != NULL) && (meta->LInC != NULL))
	{
		return meta->LInC(linCInstance, t, sps);
	}

	return 1;
}

internal bool CollMoved_PlayerSearch_StoreHitbox(struct ScratchpadStruct *sps)
{
	if (sps->numBspHitboxesHit >= COLL_HITBOX_CAPACITY)
	{
		return false;
	}
	sps->bspHitboxesHit[sps->numBspHitboxesHit++] = sps->bspHitbox;
	return true;
}

internal s32 CollMoved_RemainingStep(s32 multiplier, s32 fraction)
{
	if (fraction <= 0)
	{
		return multiplier;
	}
	return CTR_MipsSubLo(multiplier, CTR_MipsSra(CTR_MipsMulLo(multiplier, fraction), 12));
}

internal bool CollMoved_SameVector(Vec3 a, Vec3 b)
{
	return a.x == b.x && a.y == b.y && a.z == b.z;
}

void COLL_MOVED_PlayerSearch(struct Thread *t, struct Driver *d)
{
	struct GameTracker *gGT = sdata->gGT;
	struct ScratchpadStruct *sps = CTR_SCRATCHPAD_PTR(struct ScratchpadStruct, 0x108);
	s32 multiplier = COLL_FRACTION_ONE;
	s16 hitRadius = Chaos_PlayerSweepRadius(d, (s16)VehPhysForce_ScaleValue(d, COLL_MOVED_PLAYER_HIT_RADIUS));

	sps->Input1.hitRadius = hitRadius;
	sps->Input1.hitRadiusSquared = hitRadius * hitRadius;
	sps->Union.QuadBlockColl.hitRadius = hitRadius;
	sps->Union.QuadBlockColl.hitRadiusSquared = hitRadius * hitRadius;
	sps->Union.QuadBlockColl.quadFlagsWanted = QUADBLOCK_FLAG_GROUND | QUADBLOCK_FLAG_COLLISION_SURFACE;
	sps->Union.QuadBlockColl.quadFlagsIgnored = 0;
	sps->Union.QuadBlockColl.searchFlags = COLL_SEARCH_TEST_INSTANCES;
	sps->ptr_mesh_info = gGT->level1->ptr_mesh_info;

	sps->Union.QuadBlockColl.searchFlags = COLL_SEARCH_TEST_INSTANCES | COLL_SearchLodFlag();

	sps->numBspHitboxesHit = 0;
	sps->Input1.modelID = DYNAMIC_PLAYER;
	sps->collision.stepFlags = 0;

	COLL_MOVED_FindScrub(NULL, 0, sps);

	// A callback can reuse the scratchpad, so bound retries independently of its hit count.
	enum { MAX_IMPACTS = 15, MAX_SWEEPS = MAX_IMPACTS + COLL_HITBOX_CAPACITY };
	int impacts = 0;
	for (int sweep = 0; sweep < MAX_SWEEPS && impacts < MAX_IMPACTS; sweep++)
	{
		Vec3 velocity = {
		    .x = CollMoved_PlayerSearch_StepVelocity(d->velocity.x, gGT->elapsedTimeMS, multiplier),
		    .y = CollMoved_PlayerSearch_StepVelocity(d->velocity.y, gGT->elapsedTimeMS, multiplier),
		    .z = CollMoved_PlayerSearch_StepVelocity(d->velocity.z, gGT->elapsedTimeMS, multiplier),
		};

		sps->boolDidTouchQuadblock = 0;
		sps->numTrianglesTested = 0;
		sps->boolDidTouchHitbox = 0;
		sps->resetOnly40 = 0;
		sps->Union.QuadBlockColl.searchFlags |= COLL_SEARCH_TEST_INSTANCES;
		sps->hitFraction = COLL_FRACTION_ONE;

		// Retail uses addu/sra/lhu/sh for these sweep points.
		SVec3 current = {
		    .x = (s16)CTR_MipsAddLo((u16)d->originToCenter.x, CTR_MipsSra(d->posCurr.x, 8)),
		    .y = (s16)CTR_MipsAddLo((u16)d->originToCenter.y, CTR_MipsSra(d->posCurr.y, 8)),
		    .z = (s16)CTR_MipsAddLo((u16)d->originToCenter.z, CTR_MipsSra(d->posCurr.z, 8)),
		};

		SVec3 next = {
		    .x = (s16)CTR_MipsAddLo((u16)d->originToCenter.x, CTR_MipsSra(CTR_MipsAddLo(d->posCurr.x, velocity.x), 8)),
		    .y = (s16)CTR_MipsAddLo((u16)d->originToCenter.y, CTR_MipsSra(CTR_MipsAddLo(d->posCurr.y, velocity.y), 8)),
		    .z = (s16)CTR_MipsAddLo((u16)d->originToCenter.z, CTR_MipsSra(CTR_MipsAddLo(d->posCurr.z, velocity.z), 8)),
		};

		sps->Union.QuadBlockColl.pos = current;
		sps->Input1.pos = next;

		if ((next.x == current.x) && (next.y == current.y) && (next.z == current.z))
		{
			break;
		}

		CollMoved_PlayerSearch_SetBBoxAxis(sps, 0, current.x, next.x);
		CollMoved_PlayerSearch_SetBBoxAxis(sps, 1, current.y, next.y);
		CollMoved_PlayerSearch_SetBBoxAxis(sps, 2, current.z, next.z);

		sps->Union.QuadBlockColl.hitPos = sps->Input1.pos;

		sps->Union.QuadBlockColl.searchFlags = (sps->Union.QuadBlockColl.searchFlags | COLL_SEARCH_TEST_INSTANCES) & ~COLL_SEARCH_REUSE_NORMALS;
		sps->Union.QuadBlockColl.searchFlags = Chaos_PlayerSearchFlags(d, sps->Union.QuadBlockColl.searchFlags);

		if ((gGT->level1 != NULL) && (gGT->level1->ptr_mesh_info != NULL) && (gGT->level1->ptr_mesh_info->bspRoot != NULL))
		{
			COLL_SearchBSP_CallbackPARAM(gGT->level1->ptr_mesh_info->bspRoot, &sps->bbox, COLL_MOVED_BSPLEAF_TestQuadblocks, sps);
		}

		if (sps->boolDidTouchQuadblock != 0)
		{
			d->collisionFlags |= DRIVER_COLL_FLAG_TOUCHED_QUADBLOCK;
		}

		const Vec3 stepStart = d->posCurr;
		if (sps->hitFraction > 0)
		{
			d->posCurr.x = CTR_MipsAddLo(d->posCurr.x, CTR_MipsSra(CTR_MipsMulLo(velocity.x, sps->hitFraction), 12));
			d->posCurr.y = CTR_MipsAddLo(d->posCurr.y, CTR_MipsSra(CTR_MipsMulLo(velocity.y, sps->hitFraction), 12));
			d->posCurr.z = CTR_MipsAddLo(d->posCurr.z, CTR_MipsSra(CTR_MipsMulLo(velocity.z, sps->hitFraction), 12));
		}

		if (sps->boolDidTouchHitbox != 0)
		{
			sps->Union.QuadBlockColl.searchFlags &= ~COLL_SEARCH_REUSE_NORMALS;
			d->collisionFlags &= ~DRIVER_COLL_FLAG_SURFACE_PUSHBACK;

			const Vec3 contact = d->posCurr;
			const Vec3 incoming = d->velocity;
			const s32 fraction = sps->hitFraction;
			s32 hitboxResult = CollMoved_PlayerSearch_RunHitboxLInC(sps, t);
			// LInC can replace the selected hitbox before impact dispatch.
			struct BSP *bspHitbox = sps->bspHitbox;
			u8 hitboxId = Coll_BspHitboxClass(bspHitbox);

			const bool handled = hitboxResult == COLL_HITBOX_HANDLED;
			if (handled || (hitboxId == BSP_HITBOX_CLASS_TOUCH && hitboxResult != COLL_HITBOX_FORCE_SOLID))
			{
				if (!CollMoved_PlayerSearch_StoreHitbox(sps))
				{
					break;
				}
				if (handled)
				{
					impacts++;
					continue;
				}
				// A launch changes the trajectory at contact. Ordinary pickups can
				// retry the original sweep exactly, unless the callback teleported us.
				if (!CollMoved_SameVector(d->velocity, incoming))
				{
					multiplier = CollMoved_RemainingStep(multiplier, fraction);
				}
				else if (CollMoved_SameVector(d->posCurr, contact))
				{
					d->posCurr = stepStart;
				}
				continue;
			}
			else
			{
				COLL_MOVED_FindScrub((struct QuadBlock *)bspHitbox, 0, sps);
				sps->Input1.scrubDepth = (s16)CTR_MipsAddLo((u16)sps->Input1.scrubDepth, COLL_HITBOX_SCRUB_DEPTH_BONUS);

				struct Scrub *scrub = VehAfterColl_GetSurface(hitboxResult == COLL_HITBOX_FORCE_SOLID ? COLL_SCRUB_SOLID : hitboxId);
				hitboxResult = COLL_MOVED_ScrubImpact(d, t, sps, scrub, &d->velocity);

				if (hitboxResult == 0 && !CollMoved_PlayerSearch_StoreHitbox(sps))
				{
					break;
				}

				if (hitboxResult == 2)
				{
					return;
				}
			}
		}
		else
		{
			if (sps->boolDidTouchQuadblock == 0)
			{
				break;
			}

			struct QuadBlock *quad = sps->hit.ptrQuadblock;

			if (((quad->quadFlags & QUADBLOCK_FLAG_KILL_PLANE) != 0) && (gGT->gameMode1 & BATTLE_MODE) == 0)
			{
				d->collisionFlags |= DRIVER_COLL_FLAG_MASK_GRAB_REQUEST;
			}

			COLL_MOVED_FindScrub(quad, sps->hit.triangleID, sps);

			u32 scrubId;
			if ((quad->quadFlags & QUADBLOCK_FLAG_GROUND) == 0)
			{
				scrubId = ((quad->quadFlags & QUADBLOCK_FLAG_REFLECT_SPLIT_LINE_1) == 0) ? 0 : 6;
			}
			else
			{
				if ((quad != d->underDriver) && ((quad->quadFlags & 8) != 0))
				{
					d->underDriver = NULL;
				}

				d->currBlockTouching = quad;
				d->normalVecUP = sps->hit.plane.normal;
				d->AxisAngle1_normalVec = sps->hit.plane.normal;
				d->collisionFlags |= DRIVER_COLL_FLAG_GROUNDED;
				scrubId = 5;
			}

			struct Scrub *scrub = VehAfterColl_GetSurface(scrubId);
			d->collisionFlags |= DRIVER_COLL_FLAG_SURFACE_PUSHBACK;
			d->spsHitPos = sps->hit.hitPos;
			d->spsNormalVec = sps->hit.plane.normal;

			u32 impactResult = COLL_MOVED_ScrubImpact(d, t, sps, scrub, &d->velocity);
			if (impactResult == 2)
			{
				return;
			}

			if (sps->hitFraction > 0)
			{
				multiplier = CollMoved_RemainingStep(multiplier, sps->hitFraction);
				if (multiplier < 100)
				{
					break;
				}
			}

			sps->Union.QuadBlockColl.searchFlags |= COLL_SEARCH_REUSE_NORMALS;
		}
		impacts++;
	}

	d->stepFlagSet = sps->collision.stepFlags;
}
