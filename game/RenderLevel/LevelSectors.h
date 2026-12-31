#ifndef CTR_LEVEL_SECTORS_H
#define CTR_LEVEL_SECTORS_H

#include "LevelFaces.h"
#include "ViewProjection.h"
#include <platform/native_task.h>

struct LevelSurfaceResult
{
	u16 farthest;
	bool first, second, outside, generated;
};

struct LevelSectorResult
{
	struct LevelSurfaceResult surface;
	struct LevelSurfaceResult faces[len(sDrawLevelOvr1PGridFaceIndices)];
	u16 depth[len(((struct QuadBlock *)0)->index)];
	u16 minimum;
	bool gridPrepared;
	const struct LevelFarGrid *dynamicGrid;
};

struct LevelSectorJob
{
	struct LevelSurfaceView view;
	size_t count;
	const struct LevelMesh *mesh;
	const struct LevVertex *vertices;
	MATRIX matrix;
	int threshold, bspThreshold;
	int fadeEnd, transitionMin;
	struct LevelFarGrid *transitions;
	struct CameraProjection projection;
	int width, height, lens;
	struct LevelSectorResult *results;
};

static inline s64 LevelSectors_Depth(const MATRIX *matrix, const SVec3 *v)
{
	const s16 *row = matrix->m[2];
	const s64 z = (s64)row[0] * v->x + (s64)row[1] * v->y + (s64)row[2] * v->z;
	return matrix->t[2] + (z >> 12);
}

static inline struct LevelSurfaceResult LevelSectors_Face(const struct LevelSurface *surface, int face,
                                                           const struct LevVertex *vertices, const u16 *indices,
                                                           const double *eye, const u16 *depth, bool both)
{
	const int *corners = sDrawLevelOvr1PGridFaceIndices[face];
	const SVec3 *anchor = &vertices[indices[corners[1]]].pos;
	struct LevelSurfaceResult result = {
		.first = both || LevelSurface_Front(surface->gridNormal[face][0], eye, anchor),
		.second = both || LevelSurface_Front(surface->gridNormal[face][1], eye, anchor),
	};
	for (int i = 0; i < 4; i++)
	{
		if (depth[corners[i]] > result.farthest)
		{
			result.farthest = depth[corners[i]];
		}
	}
	return result;
}

static inline u16 LevelSectors_GridDepth(s64 depth)
{
	return depth > 0 && depth <= UINT16_MAX ? (u16)depth : 0;
}

static inline bool LevelSectors_NeedsGrid(struct LevelSurfaceResult result, enum LevelRepeat repeat)
{
	return !result.outside && (!result.farthest || repeat == LEVEL_REPEAT_GRID ||
	                           (repeat != LEVEL_REPEAT_NONE && result.first != result.second));
}

static inline bool LevelSectors_FarGrid(const struct LevelSectorJob *job, const struct LevelFarGrid *grid,
                                       struct LevelSectorResult *result, bool both);

static inline struct LevelSurfaceResult LevelSectors_Project(const struct LevelSectorJob *job, size_t number, struct LevelSectorResult *grid)
{
	const struct LevelSurface *surface = &job->mesh->surfaces[number];
	const struct LevelSurfaceView *view = &job->view;
	if (LevelSurface_Outside(surface, view))
	{
		return (struct LevelSurfaceResult){.outside = true};
	}

	const u16 *indices = job->mesh->indices[number];
	int farthest = 0;
	bool coarse = true;
	const bool detailed = grid && surface->directGrid;
	struct LevelSurfaceResult result = {0};
	u16 minimum = UINT16_MAX;
	for (int i = 0; i < 4; i++)
	{
		const s64 depth = LevelSectors_Depth(&job->matrix, &job->vertices[indices[i]].pos);
		if (detailed)
		{
			grid->depth[i] = LevelSectors_GridDepth(depth);
			if (grid->depth[i] < minimum) { minimum = grid->depth[i]; }
		}
		if (depth < job->threshold || depth <= 0)
		{
			if (!detailed) { return result; }
			coarse = false;
		}
		if (depth > farthest) { farthest = depth > UINT16_MAX ? UINT16_MAX : (int)depth; }
	}
	if (coarse)
	{
		const SVec3 *anchor = &job->vertices[indices[1]].pos;
		result.farthest = farthest;
		result.first = surface->doubleSided || LevelSurface_Front(surface->normal[0], view->eye, anchor);
		result.second = surface->doubleSided || LevelSurface_Front(surface->normal[1], view->eye, anchor);
	}
	if (!detailed) { return result; }
	// Extended draw distance keeps BSP grids beyond the rectangle LOD.
	grid->gridPrepared = minimum <= job->bspThreshold || LevelSectors_NeedsGrid(result, surface->repeat);
	if (!grid->gridPrepared) { return result; }
	grid->minimum = minimum;
	for (int i = 4; i < (int)len(grid->depth); i++)
	{
		const s64 depth = LevelSectors_Depth(&job->matrix, &job->vertices[indices[i]].pos);
		grid->depth[i] = LevelSectors_GridDepth(depth);
		if (grid->depth[i] < grid->minimum) { grid->minimum = grid->depth[i]; }
		if (!grid->minimum) { return result; }
	}
	// A block drawn through the full-dynamic list only consumes one pose.
	// A BSP request for the original grid can still use the authored depths.
	const bool faded = grid->minimum >= job->fadeEnd;
	if ((faded || (job->transitions && grid->minimum >= job->transitionMin)) &&
	    job->mesh->farGrids && job->mesh->farGrids[number].enabled && job->projection.source &&
	    LevelSectors_NeedsGrid(result, surface->repeat))
	{
		const struct LevelFarGrid *pose = &job->mesh->farGrids[number];
		if (!faded)
		{
			LevelMesh_Transition(&job->transitions[number], pose, job->vertices, indices, grid->depth, job->fadeEnd);
			pose = &job->transitions[number];
		}
		if (LevelSectors_FarGrid(job, pose, grid, surface->doubleSided))
		{
			grid->dynamicGrid = pose;
			return result;
		}
	}
	for (int i = 0; i < (int)len(grid->faces); i++)
	{
		grid->faces[i] = LevelSectors_Face(surface, i, job->vertices, indices, view->eye, grid->depth, surface->doubleSided);
	}
	return result;
}

// The recursive emitter checks packed coordinates before precise screen edges.
// Only faces wholly outside a precise edge need the integer projection here.
static inline bool LevelSectors_PackedOutside(const struct LevelSectorJob *job, const struct LevelFarGrid *grid,
                                              const u16 *depth, const int *corners)
{
	const u32 window = CTR_PackS16Pair(job->width, job->height);
	u32 packedAnd = UINT32_MAX, packedSubOr = 0;
	for (int k = 0; k < 4; k++)
	{
		const int i = corners[k];
		const SVec3 *v = &grid->integer[i];
		int axis[2];
		for (int j = 0; j < 2; j++)
		{
			const s16 *r = job->matrix.m[j];
			const s64 d = (s64)r[0] * v->x + (s64)r[1] * v->y + (s64)r[2] * v->z;
			axis[j] = job->matrix.t[j] + (d >> 12);
		}
		const double scale = (double)job->lens / depth[i];
		const u32 xy = CTR_PackS16Pair(LevelProjection_Pixel(axis[0], job->width, scale), LevelProjection_Pixel(axis[1], job->height, scale));
		packedAnd &= xy;
		packedSubOr |= xy - window;
	}
	const u32 reject = ~packedSubOr | packedAnd;
	return (s32)reject < 0 || (s16)reject < 0;
}

static inline bool LevelSectors_FarGrid(const struct LevelSectorJob *job, const struct LevelFarGrid *grid,
                                       struct LevelSectorResult *result, bool both)
{
	const int minimum = result->minimum < job->fadeEnd ? job->transitionMin : job->fadeEnd;
	NativeProjectionVertex screen[len(grid->points)];
	u16 depth[len(grid->points)];
	for (size_t i = 0; i < len(grid->points); i++)
	{
		const float *p = grid->points[i].pos;
		depth[i] = i < 4 ? result->depth[i] : LevelSectors_GridDepth(LevelSectors_Depth(&job->matrix, &grid->integer[i]));
		if (depth[i] * 2 <= job->lens || depth[i] < minimum) { return false; }
		double eye[3];
		for (int axis = 0; axis < 3; axis++)
		{
			const double *r = job->projection.rotation + 3 * axis;
			eye[axis] = (r[0] * p[0] + r[1] * p[1] + r[2] * p[2]) / FP_ONE + job->projection.translation[axis];
		}
		if (eye[2] <= 0) { return false; }
		const double scale = job->lens / eye[2];
		screen[i].x = ViewProjection_Axis(job->width, eye[0], scale);
		screen[i].y = ViewProjection_Axis(job->height, eye[1], scale);
		if (fabsf(screen[i].x) > 16384 || fabsf(screen[i].y) > 16384) { return false; }
	}
	for (size_t face = 0; face < len(result->faces); face++)
	{
		const int *c = sDrawLevelOvr1PGridFaceIndices[face];
		struct LevelSurfaceResult *f = &result->faces[face];
		*f = (struct LevelSurfaceResult){0};
		bool left = true, right = true, top = true, bottom = true;
		for (int k = 0; k < 4; k++)
		{
			const NativeProjectionVertex *v = &screen[c[k]];
			left &= v->x < 0;
			right &= v->x >= job->width;
			top &= v->y < 0;
			bottom &= v->y >= job->height;
			if (depth[c[k]] > f->farthest) { f->farthest = depth[c[k]]; }
		}
		f->outside = (left || right || top || bottom) && LevelSectors_PackedOutside(job, grid, depth, c);
		if (!f->outside)
		{
			f->first = both || NativeProjection_Area(&screen[c[0]], &screen[c[1]], &screen[c[2]]) > 0;
			f->second = both || NativeProjection_Area(&screen[c[3]], &screen[c[1]], &screen[c[2]]) < 0;
			f->generated = grid->changed[c[1]] || grid->changed[c[2]] ||
			               (f->first && grid->changed[c[0]]) || (f->second && grid->changed[c[3]]);
		}
	}
	return true;
}

static inline void LevelSectors_PrepareRange(const struct LevelSectorJob *job, size_t start, size_t end)
{
	for (size_t number = start; number < end; number++)
	{
		if (!job->mesh->animated[number])
		{
			struct LevelSectorResult *result = &job->results[number];
			result->gridPrepared = false;
			result->dynamicGrid = NULL;
			result->surface = LevelSectors_Project(job, number, result);
		}
	}
}

static inline bool LevelSectors_Matches(const struct LevelSectorJob *job, const struct LevelSurfaceView *view,
                                        const MATRIX *matrix, int threshold)
{
	return job->threshold == threshold && !memcmp(job->matrix.t, matrix->t, sizeof(matrix->t)) &&
	       !memcmp(job->matrix.m, matrix->m, sizeof(matrix->m)) &&
	       !memcmp(&job->view, view, sizeof(*view));
}

#endif
