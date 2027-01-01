#include <common.h>

// Spatially shared PVS lists must convert idempotently: a reference can be
// visited by several surfaces, while every entry must end in the same form.
typedef void *LevInstDefLink CTR_MAY_ALIAS;
CTR_STATIC_ASSERT(offsetof(struct InstDef, ptrInstance) == offsetof(struct Instance, instDef));

static inline void *LevInstDef_Peer(const void *record)
{
	return (void *)CTR_ReadU32AlignedLE((const u8 *)record + offsetof(struct InstDef, ptrInstance));
}

static bool LevInstDef_IsDefinition(const void *record)
{
	const struct Level *level = GAME_TRACKER->level1;
	uintptr_t address = (uintptr_t)record;
	uintptr_t first = (uintptr_t)level->ptrInstDefs;
	return address >= first && address - first < (size_t)level->numInstances * sizeof(struct InstDef) &&
	       (address - first) % sizeof(struct InstDef) == 0;
}


void LevInstDef_UnPack(struct mesh_info *ptr_mesh_info)
{
	struct QuadBlock *qbCurr;
	struct QuadBlock *qbEnd;
	LevInstDefLink *visInstSrc;
	struct Level *level1;

	qbCurr = ptr_mesh_info->ptrQuadBlockArray;
	qbEnd = qbCurr + ptr_mesh_info->numQuadBlock;

	// loop through all quadblocks
	for (; qbCurr < qbEnd; qbCurr++)
	{
		if ((qbCurr->pvs != 0) && (qbCurr->pvs->visInstSrc != 0))
		{
			// loop through all instance pointers visible on quadblock
			for (visInstSrc = (LevInstDefLink *)qbCurr->pvs->visInstSrc; visInstSrc[0] != NULL; visInstSrc++)
			{
				if (LevInstDef_IsDefinition(visInstSrc[0])) { visInstSrc[0] = LevInstDef_Peer(visInstSrc[0]); }
			}
		}
	}

	level1 = GAME_TRACKER->level1;
	visInstSrc = (LevInstDefLink *)level1->ptrInstDefPtrArray;

	if (visInstSrc != NULL)
	{
		// loop through all instDef pointers in the LEV
		for (; visInstSrc[0] != 0; visInstSrc++)
		{
			if (LevInstDef_IsDefinition(visInstSrc[0])) { visInstSrc[0] = LevInstDef_Peer(visInstSrc[0]); }
		}
	}
}


void LevInstDef_RePack(struct mesh_info *ptr_mesh_info, b32 boolAdvHub)
{
	struct QuadBlock *qbCurr;
	struct QuadBlock *qbEnd;
	LevInstDefLink *visInstSrc;
	struct Level *level1;
	struct Thread *th;

	qbCurr = ptr_mesh_info->ptrQuadBlockArray;
	qbEnd = qbCurr + ptr_mesh_info->numQuadBlock;

	// loop through all quadblocks
	for (; qbCurr < qbEnd; qbCurr++)
	{
		if ((qbCurr->pvs != 0) && (qbCurr->pvs->visInstSrc != 0))
		{
			// loop through all instance pointers visible on quadblock
			for (visInstSrc = (LevInstDefLink *)qbCurr->pvs->visInstSrc; visInstSrc[0] != NULL; visInstSrc++)
			{
				if (!LevInstDef_IsDefinition(visInstSrc[0])) { visInstSrc[0] = LevInstDef_Peer(visInstSrc[0]); }
			}
		}
	}

	level1 = GAME_TRACKER->level1;
	visInstSrc = (LevInstDefLink *)level1->ptrInstDefPtrArray;

	if (visInstSrc != NULL)
	{
		// loop through all instDef pointers in the LEV
		for (; visInstSrc[0] != NULL; visInstSrc++)
		{
			// The level-wide list may alias a surface list already repacked above.
			// Its adventure cleanup still owns every instance exactly once.
			struct Instance *inst = LevInstDef_IsDefinition(visInstSrc[0]) ?
				LevInstDef_Peer(visInstSrc[0]) : visInstSrc[0];
			struct InstDef *instDef = inst->instDef;

			// if on adv hub
			if (boolAdvHub != 0)
			{
				th = inst->thread;
				if (th != 0)
				{
					th->flags |= THREAD_FLAG_DEAD;
				}

				// Return the level-owned instance to the free pool.
				LIST_AddFront(&GAME_TRACKER->JitPools.instance.free, (struct Item *)inst);
			}

			// go back to instDef
			visInstSrc[0] = instDef;
		}
	}

	PROC_CheckAllForDead();
}
