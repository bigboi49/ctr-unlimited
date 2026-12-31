#ifndef RENDERBUCKET_MODEL_PROJECTION_H
#define RENDERBUCKET_MODEL_PROJECTION_H

#include <math.h>
#include <platform/native_pgxp.h>
#include "RenderPose.h"
#include "RenderMatrix.h"
#include "../CameraView.h"

// Project each UI model around its own origin. Adding tx/tz * localZ to
// localX makes the screen offset independent of vertex depth after division.
static void RenderBucket_CenterUIProjection(MATRIX *mvp, double *rotation, const double *translation)
{
	if (mvp->t[2] <= 0 || (mvp->t[0] == 0 && mvp->t[1] == 0 &&
	                       (!rotation || (translation[0] == 0 && translation[1] == 0))))
	{
		return;
	}
	for (int axis = 0; axis < 2; axis++)
	{
		const double offset = (double)mvp->t[axis] / mvp->t[2];
		const double precise = rotation && translation[2] > 0 ? translation[axis] / translation[2] : offset;
		for (int col = 0; col < 3; col++)
		{
			const int value = mvp->m[axis][col] + (int)round(offset * mvp->m[2][col]);
			mvp->m[axis][col] = value < INT16_MIN ? INT16_MIN : value > INT16_MAX ? INT16_MAX : value;
			if (rotation)
			{
				rotation[axis * 3 + col] += precise * rotation[6 + col];
			}
		}
	}
}

// Exact counterpart of GetViewPosition + AdjustViewPositionForMvp.
// viewDepth must be the original depth, before the retail translation shifts.
static void RenderBucket_StoreMvpTranslationPrecise(struct PushBuffer *pb, const struct RenderPose *pose, struct InstDrawPerPlayer *idpp, int viewDepth,
                                                     const struct CameraProjection *projection, double result[3])
{
	if (!projection && !NATIVE_PGXP_ACTIVE())
	{
		return;
	}

	double view[9], unused[3], rotation[9];
	float cameraPos[3];

	if (!projection)
	{
		NativePgxp_GetPosition(&pb->pos, &pb->pos.x, cameraPos);
		NativePgxp_GetTransform(&pb->matrix_ViewProj, &pb->matrix_ViewProj.m[0][0], pb->matrix_ViewProj.t, view, unused);
	}

	if (pose->flags & SCREENSPACE_INSTANCE)
	{
		for (int i = 0; i < 3; i++)
		{
			result[i] = pose->matrix.t[i] + (double)pose->translationFraction[i] / FP_ONE;
		}
	}
	else
	{
		NativeProjection_ModelViewTranslation(projection ? projection->rotation : view, pose->matrix.t, pose->translationFraction,
		                                &pb->pos.x, projection ? projection->pose.precisePosition : cameraPos, result);
	}

	// Mirror RenderBucket_AdjustViewPositionForMvp: near instances are shifted up
	// to the full-scale model matrix, and DRAW_HUGE shifts them back down.
	if (RenderMatrix_ModelShift(viewDepth))
	{
		result[0] *= MODEL_COORD_SCALE;
		result[1] *= MODEL_COORD_SCALE;
		result[2] *= MODEL_COORD_SCALE;
	}
	if ((pose->flags & DRAW_HUGE) != 0)
	{
		result[0] *= 0.25;
		result[1] *= 0.25;
		result[2] *= 0.25;
	}

	if (projection)
	{
		// Native retains the translation in the queued model projection.
		return;
	}

	for (int i = 0; i < 9; i++)
	{
		rotation[i] = (&idpp->mvp.m[0][0])[i];
	}
	NativePgxp_SetTransform(&idpp->mvp, &idpp->mvp.m[0][0], idpp->mvp.t, rotation, result);
	NativeProjection_LoadTransform(&idpp->mvp, &idpp->mvp.m[0][0], idpp->mvp.t, 4);
}

// Building the rotation replaces the transform cache entry. Retain the
// fractional translation so Execute can reload it after queuing other models.
static void RenderBucket_StoreMvpRotationPrecise(struct InstDrawPerPlayer *idpp, const double *rotation, const double *translation)
{
	MATRIX *mvp = &idpp->mvp;
	NativePgxp_SetTransform(mvp, &mvp->m[0][0], mvp->t, rotation, translation);
	NativeProjection_LoadTransform(mvp, &mvp->m[0][0], mvp->t, 0);
}

#endif
