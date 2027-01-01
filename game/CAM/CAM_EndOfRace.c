#include <game/CAM/CAM_DemoCamera.h>
/* Some custom levels omit the end-of-race camera list altogether. */
s16 *CAM_EndOfRace_Cameras(const struct Level *level)
{
	if (level == NULL || level->ptrSpawnType1 == NULL || (level->configFlags & TRACK_NO_END_CAMERAS) ||
	    level->ptrSpawnType1->count <= ST1_CAMERA_EOR)
	{
		return NULL;
	}
	void **pointers = ST1_GETPOINTERS(level->ptrSpawnType1);
	return pointers[ST1_CAMERA_EOR];
}

// The last camera on the checkpoint or on one linked to it; points at the mode, before its data.
s16 *CAM_EndOfRace_FindCamera(const struct Level *level, s16 *cameras, int checkpoint)
{
	s16 *found = NULL;
	s16 *camera = &cameras[1];
	for (int remaining = cameras[0]; remaining != 0; remaining--)
	{
		const int cameraCheckpoint = camera[0];
		const struct CheckpointNode *node = &level->ptr_restart_points[cameraCheckpoint];
		if (checkpoint == cameraCheckpoint || checkpoint == node->nextIndex_forward || checkpoint == node->nextIndex_left ||
		    checkpoint == node->nextIndex_backward || checkpoint == node->nextIndex_right)
		{
			found = &camera[1];
		}
		camera += 2 + data.EndOfRace_Camera_Size[abs(camera[1])] / (int)sizeof(s16);
	}
	return found;
}

void CAM_EndOfRace_Battle(struct CameraDC *cDC, struct Driver *d)
{
	s32 height = data.Spin360_heightOffset_cameraPos[(s32)sdata->gGT->numPlyrCurrGame];
	cDC->transitionTo.pos.x = 0xffe5;
	cDC->transitionTo.pos.y = height;
	cDC->transitionTo.pos.z = 0xc0;
	cDC->flags |= CAMERA_FLAG_BATTLE_END_OF_RACE;
	cDC->transitionBlend = 0;
	cDC->transitionFrame = 60;
	cDC->transitionFrameCount = 60;

	struct PushBuffer *pb = cDC->pushBuffer;
	s32 dx = CTR_MipsSubLo(pb->pos.x, CTR_MipsSra(d->posCurr.x, 8));
	s32 dz = CTR_MipsSubLo(pb->pos.z, CTR_MipsSra(d->posCurr.z, 8));
	cDC->spin360Angle = ratan2(dx, dz);
}

void CAM_EndOfRace(struct CameraDC *cDC, struct Driver *d)
{
	CAM_EndDemoCamera(cDC);
	struct GameTracker *gGT = sdata->gGT;
	if ((gGT->gameMode1 & BATTLE_MODE) == 0 && gGT->numPlyrCurrGame < 3 &&
	    CAM_EndOfRace_Cameras(gGT->level1) != NULL)
	{
		cDC->flags |= CAMERA_FLAG_ARCADE_END_OF_RACE_REQUESTED;
	}
	else
	{
		CAM_EndOfRace_Battle(cDC, d);
	}
}
