static s32 CAM_FollowDriver_TrackPath_MulLo(s32 a, s32 b)
{
	return (s32)(u32)((s64)a * (s64)b);
}

static struct CheckpointNode *CAM_FollowDriver_TrackPath_GetNode(struct CameraDC *cDC, struct CheckpointNode *node, s32 speed)
{
	struct CheckpointNode *nodes = sdata->gGT->level1->ptr_restart_points;
	u8 nodeIndex;

	if (speed > 0)
	{
		nodeIndex = node->nextIndex_backward;
		if ((cDC->flags & CAMERA_FLAG_TRACK_PATH_ALT_BRANCH) != 0 && node->nextIndex_right != 0xff)
		{
			nodeIndex = node->nextIndex_right;
		}
	}
	else
	{
		nodeIndex = node->nextIndex_forward;
		if ((cDC->flags & CAMERA_FLAG_TRACK_PATH_ALT_BRANCH) != 0 && node->nextIndex_left != 0xff)
		{
			nodeIndex = node->nextIndex_left;
		}
	}

	return nodeIndex != UINT8_MAX && nodeIndex < sdata->gGT->level1->cnt_restart_points ? &nodes[nodeIndex] : NULL;
}

static s32 CAM_FollowDriver_TrackPath_Length(struct CheckpointNode *from, struct CheckpointNode *to, s32 *dx, s32 *dy, s32 *dz)
{
	*dx = to->pos.x - from->pos.x;
	*dy = to->pos.y - from->pos.y;
	*dz = to->pos.z - from->pos.z;

	s32 sum = CTR_MipsAddLo(CAM_FollowDriver_TrackPath_MulLo(*dx, *dx), CAM_FollowDriver_TrackPath_MulLo(*dy, *dy));
	return SquareRoot0_stub(CTR_MipsAddLo(sum, CAM_FollowDriver_TrackPath_MulLo(*dz, *dz)));
}

static bool CAM_FollowDriver_TrackPath(struct CameraDC *cDC, SVec3 *pos, s32 speed, bool update, u32 *rotation)
{
	struct CheckpointNode *curr = cDC->trackPathNode;
	struct CheckpointNode *next = CAM_FollowDriver_TrackPath_GetNode(cDC, curr, speed);
	struct CheckpointNode *angleNext;
	s32 pathProgress;
	s32 segmentLength;
	s32 ratio;
	s32 dx;
	s32 dy;
	s32 dz;
	s32 yaw;
	s32 nextYaw;
	s32 yawDelta;

	int remaining = sdata->gGT->level1->cnt_restart_points;
	if (next == NULL)
	{
		return false;
	}
	segmentLength = CAM_FollowDriver_TrackPath_Length(curr, next, &dx, &dy, &dz);

	if ((sdata->gGT->gameMode1 & PAUSE_ALL) != 0)
	{
		pathProgress = 0;
	}
	else if (speed > 0)
	{
		pathProgress = CTR_MipsAddLo(cDC->trackPathProgress, speed);
	}
	else
	{
		pathProgress = CTR_MipsSubLo(cDC->trackPathProgress, speed);
	}

	while (pathProgress >= segmentLength)
	{
		// A cycle of coincident checkpoints never consumes progress.
		if (--remaining <= 0 || segmentLength < 0)
		{
			return false;
		}
		pathProgress = CTR_MipsSubLo(pathProgress, segmentLength);
		curr = next;
		next = CAM_FollowDriver_TrackPath_GetNode(cDC, curr, speed);
		if (next == NULL)
		{
			return false;
		}
		segmentLength = CAM_FollowDriver_TrackPath_Length(curr, next, &dx, &dy, &dz);
	}

	if (update)
	{
		cDC->trackPathProgress = pathProgress;
		cDC->trackPathNode = curr;
	}

	ratio = CTR_MipsDiv(CTR_MipsSll(pathProgress, 12), segmentLength);

	pos->x = curr->pos.x + (s16)((CAM_FollowDriver_TrackPath_MulLo(dx, ratio)) >> 12);
	pos->y = curr->pos.y + (s16)((CAM_FollowDriver_TrackPath_MulLo(dy, ratio)) >> 12) + 0x80;
	pos->z = curr->pos.z + (s16)((CAM_FollowDriver_TrackPath_MulLo(dz, ratio)) >> 12);

	yaw = (s16)ratan2(dx, dz) + 0x800;
	angleNext = CAM_FollowDriver_TrackPath_GetNode(cDC, next, speed);
	if (angleNext == NULL)
	{
		return false;
	}
	nextYaw = (s16)ratan2(angleNext->pos.x - next->pos.x, angleNext->pos.z - next->pos.z) + 0x800;

	yawDelta = (nextYaw - yaw) & 0xfff;
	if (yawDelta >= 0x800)
	{
		yawDelta -= 0x1000;
	}

	*rotation = (yaw + (CAM_FollowDriver_TrackPath_MulLo(yawDelta, ratio) >> 12)) & 0xfff;
	return true;
}

static bool CAM_TrackPathSample(struct CameraDC *camera, SVec3 *pos, SVec3 *ahead, u32 *yaw, u32 *aheadYaw)
{
	enum { LOOKAHEAD = 0xc0 };
	const s32 speed = camera->eorModeData.trackPathSpeed;
	return CAM_FollowDriver_TrackPath(camera, pos, speed, true, yaw) &&
	       CAM_FollowDriver_TrackPath(camera, ahead, speed < 0 ? -LOOKAHEAD : LOOKAHEAD, false, aheadYaw);
}
