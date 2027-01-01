#include <common.h>
#include <platform/graphics/native_presentation.h>
#include <platform/native_launch.h>
#include <platform/native_perf.h>
#include <platform/native_pgxp.h>
#include <platform/custom-tracks/native_track_registry.h>
#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>

// Presentation history only: never read by game logic or serialized as state.
// Exact owner/mesh/ordinal keys prevent painter-order changes from connecting
// unrelated triangles. A missed frame, camera cut or LOD change snaps cleanly.
enum
{
	PRESENT_HISTORY_BITS = 19,
	PRESENT_HISTORY_COUNT = 1 << PRESENT_HISTORY_BITS
};
typedef struct
{
	u64 key;
	u32 frame;
	float current[4], previous[4];
} PresentationHistory;
static PresentationHistory s_presentHistory[PRESENT_HISTORY_COUNT];
static u32 s_presentFrame;
static bool s_presentActive;
static u32 s_presentOwner, s_presentMesh, s_presentOrdinal;
static const struct Level *s_presentLevel;
enum { PRESENT_CAMERAS = 2, PRESENT_LAYERS = 2 };
static SVec3 s_presentCamera[PRESENT_CAMERAS];
static SVec3 s_presentRotation[PRESENT_CAMERAS];
static unsigned s_presentMatched, s_presentVertices;
static int s_presentVBlank;
// Level tessellation and near clipping change vertex counts every tick. Reproject
// those vertices through the previous camera instead of matching draw ordinals.
enum
{
	PRESENT_LEVEL_KEY = 1,
	PRESENT_SKY_KEY = 2
};
typedef struct { float x, y, z, offset; } PresentationPlane;
enum { PRESENT_SIDES = 4 };
typedef struct
{
	u32 frame;
	PresentationPlane sides[PRESENT_SIDES], oldSides[PRESENT_SIDES];
	double rotation[9], translation[3];
	float delta[3][4], center[2], previousCenter[2], focal, previousFocal;
	bool valid;
} PresentationView;
// Split buckets and their clipped triangles can alternate cameras before
// the GPU consumes them. Carry the view in the vertex key, not draw order.
static PresentationView s_presentViews[PRESENT_CAMERAS * PRESENT_LAYERS];
static u64 s_presentStaticKey;
typedef struct
{
	struct PushBuffer current, previous;
	u32 frame;
	bool valid;
} PresentationCulling;
static PresentationCulling s_presentCulling[PRESENT_CAMERAS];
static int s_presentPlayers;

void NativePresentation_CaptureCullingView(const struct PushBuffer *pb)
{
	if (!s_presentActive || (unsigned)pb->cameraID >= PRESENT_CAMERAS)
	{
		return;
	}
	PresentationCulling *view = &s_presentCulling[pb->cameraID];
	if (view->frame != s_presentFrame)
	{
		view->valid = view->frame != 0 && view->frame + 1 == s_presentFrame;
		view->previous = view->current;
		view->current = *pb;
		view->frame = s_presentFrame;
	}
}

const struct PushBuffer *NativePresentation_PreviousCullingView(const struct PushBuffer *pb)
{
	if (!s_presentActive || (unsigned)pb->cameraID >= PRESENT_CAMERAS)
	{
		return NULL;
	}
	const PresentationCulling *view = &s_presentCulling[pb->cameraID];
	return view->valid && view->frame == s_presentFrame ? &view->previous : NULL;
}

int NativePresentation_VBlankTarget(int phase)
{
	return s_presentVBlank + phase;
}

bool NativePresentation_Active(void)
{
	return s_presentActive;
}
u32 NativePresentation_Generation(void)
{
	return s_presentFrame;
}
void NativePresentation_Invalidate(void)
{
	s_presentFrame += 2;
	s_presentOwner = 0;
	s_presentStaticKey = 0;
}

void NativePresentation_BeginFrame(struct GameTracker *game)
{
	s_presentFrame++;
	s_presentVBlank = Platform_GetVBlankCount();
	const int players = game->numPlyrCurrGame;
	const bool split = players == 2 && game->drivers[1] && !(game->gameMode1 & (BATTLE_MODE | CRYSTAL_CHALLENGE));
	s_presentActive = g_config.race60fps && g_config.pgxpMode == PGXP_MODE_PERSPECTIVE && (players == 1 || split) &&
	                  game->level1 && game->drivers[0] && sdata->Loading.stage == LOAD_IDLE && !sdata->ptrActiveMenu &&
	                  !(game->gameMode1 & (MAIN_MENU | LOADING | GAME_CUTSCENE | ADVENTURE_ARENA | END_OF_RACE | START_OF_RACE | PAUSE_ALL));
	bool cut = s_presentLevel != game->level1 || players != s_presentPlayers;
	for (int i = 0; i < (split ? 2 : 1); ++i)
	{
		const SVec3 camera = game->pushBuffer[i].pos;
		const SVec3 rotation = game->pushBuffer[i].rot;
		const int yawDelta = ((rotation.y - s_presentRotation[i].y + 2048) & 4095) - 2048;
		cut |= abs(camera.x - s_presentCamera[i].x) > 1024 || abs(camera.y - s_presentCamera[i].y) > 1024 ||
		       abs(camera.z - s_presentCamera[i].z) > 1024 || abs(yawDelta) > 512;
		s_presentCamera[i] = camera;
		s_presentRotation[i] = rotation;
	}
	if (cut)
	{
		// Skip a generation; old history is now inadmissible without clearing MBs.
		s_presentFrame++;
	}
	s_presentLevel = game->level1;
	s_presentPlayers = players;
	s_presentOwner = 0;
	s_presentStaticKey = 0;
	s_presentVertices = s_presentMatched = 0;
}

void NativePresentation_BeginObject(const void *owner, const void *mesh)
{
	s_presentStaticKey = 0;
	s_presentOwner = (u32)(uintptr_t)owner;
	s_presentMesh = (u32)(uintptr_t)mesh;
	s_presentOrdinal = 0;
}
void NativePresentation_EndObject(void)
{
	s_presentOwner = 0;
	s_presentStaticKey = 0;
}

// The BSP only rejects whole leaves. Test individual ground blocks against
// the same perspective transform before the expensive nine-vertex projection
// and subdivision. A block must miss the SAME side at both presentations.
static void NativePresentation_LevelPlanes(PresentationView *view, const double *r, const double *t)
{
	memcpy(view->oldSides, view->sides, sizeof(view->sides));
	for (int i = 0; i < PRESENT_SIDES; ++i)
	{
		const int axis = i / 2;
		const double sign = (i & 1) ? -1.0 : 1.0;
		// Leave twelve logical pixels and a world-space margin for fixed
		// point rounding, generated midpoints and near-plane intersections.
		const double slope = (view->center[axis] + 12.0) / view->focal;
		const double *row = r + axis * 3;
		view->sides[i] = (PresentationPlane){
		    (float)(sign * row[0] + slope * r[6]), (float)(sign * row[1] + slope * r[7]),
		    (float)(sign * row[2] + slope * r[8]), (float)(sign * t[axis] + slope * t[2] + 48.0)};
	}
}

static inline bool NativePresentation_BoxMisses(const PresentationPlane *p, const struct BoundingBox *b)
{
	const float farthest = p->x * (p->x < 0 ? b->min.x : b->max.x) +
	                       p->y * (p->y < 0 ? b->min.y : b->max.y) +
	                       p->z * (p->z < 0 ? b->min.z : b->max.z);
	return farthest + p->offset < 0;
}

bool NativePresentation_LevelBoxOutside(const struct PushBuffer *pb, const struct BoundingBox *box)
{
	if (!s_presentActive || (unsigned)pb->cameraID >= PRESENT_CAMERAS ||
	    s_presentStaticKey != pb->cameraID * PRESENT_LAYERS + PRESENT_LEVEL_KEY)
	{
		return false;
	}
	const PresentationView *v = &s_presentViews[pb->cameraID * PRESENT_LAYERS];
	if (!v->valid || v->frame != s_presentFrame || v->previousFocal <= 0) { return false; }
	for (int i = 0; i < PRESENT_SIDES; ++i)
	{
		if (NativePresentation_BoxMisses(&v->sides[i], box) &&
		    NativePresentation_BoxMisses(&v->oldSides[i], box)) { return true; }
	}
	return false;
}

void NativePresentation_BeginStatic(const struct PushBuffer *pb, bool sky)
{
	NativePresentation_EndObject();
	if (!s_presentActive || (unsigned)pb->cameraID >= PRESENT_CAMERAS)
	{
		return;
	}
	s_presentStaticKey = pb->cameraID * PRESENT_LAYERS + (sky ? PRESENT_SKY_KEY : PRESENT_LEVEL_KEY);
	PresentationView *view = &s_presentViews[s_presentStaticKey - PRESENT_LEVEL_KEY];
	if (view->frame == s_presentFrame)
	{
		// Re-entering a viewport for another bucket must not advance its history.
		return;
	}
	double r[9], t[3], inverse[9];
	if (sky)
	{
		// DrawSky loads the rounded rotation and clears translation.
		for (int i = 0; i < 9; i++)
		{
			r[i] = pb->matrix_ViewProj.m[i / 3][i % 3];
		}
		for (int i = 0; i < 3; i++)
		{
			t[i] = 0;
		}
	}
	else
	{
		NativePgxp_GetTransform(&pb->matrix_ViewProj, &pb->matrix_ViewProj.m[0][0], pb->matrix_ViewProj.t, r, t);
	}
	for (int i = 0; i < 9; i++)
	{
		r[i] /= 4096.0;
	}
	// The view includes aspect scaling; transpose alone is not its inverse.
	inverse[0] = r[4] * r[8] - r[5] * r[7];
	inverse[1] = r[2] * r[7] - r[1] * r[8];
	inverse[2] = r[1] * r[5] - r[2] * r[4];
	inverse[3] = r[5] * r[6] - r[3] * r[8];
	inverse[4] = r[0] * r[8] - r[2] * r[6];
	inverse[5] = r[2] * r[3] - r[0] * r[5];
	inverse[6] = r[3] * r[7] - r[4] * r[6];
	inverse[7] = r[1] * r[6] - r[0] * r[7];
	inverse[8] = r[0] * r[4] - r[1] * r[3];
	const double determinant = r[0] * inverse[0] + r[1] * inverse[3] + r[2] * inverse[6];
	view->valid = view->frame + 1 == s_presentFrame && fabs(determinant) > 0.000001 && pb->distanceToScreen_PREV > 0;
	if (view->valid)
	{
		for (int i = 0; i < 9; i++)
		{
			inverse[i] /= determinant;
		}
		for (int row = 0; row < 3; row++)
		{
			for (int col = 0; col < 3; col++)
			{
				double value = 0;
				for (int k = 0; k < 3; k++)
				{
					value += view->rotation[row * 3 + k] * inverse[k * 3 + col];
				}
				view->delta[row][col] = (float)value;
			}
			view->delta[row][3] = (float)(view->translation[row] - view->delta[row][0] * t[0] - view->delta[row][1] * t[1] - view->delta[row][2] * t[2]);
		}
	}
	view->previousCenter[0] = view->center[0];
	view->previousCenter[1] = view->center[1];
	view->previousFocal = view->focal;
	view->center[0] = pb->rect.w / 2;
	view->center[1] = pb->rect.h / 2;
	view->focal = pb->distanceToScreen_PREV;
	if (!sky && view->focal > 0) { NativePresentation_LevelPlanes(view, r, t); }
	memcpy(view->rotation, r, sizeof(r));
	memcpy(view->translation, t, sizeof(t));
	view->frame = s_presentFrame;
}

static void NativePresentation_Reproject(GrVertex *v, const PresentationView *view, bool countMatch)
{
	if (!view->valid || view->frame != s_presentFrame)
	{
		return;
	}
	const float point[3] = {(v->x - view->center[0]) * v->w / view->focal, (v->y - view->center[1]) * v->w / view->focal, v->w};
	float previous[3];
	for (int row = 0; row < 3; row++)
	{
		previous[row] = view->delta[row][0] * point[0] + view->delta[row][1] * point[1] + view->delta[row][2] * point[2] + view->delta[row][3];
	}
	if (previous[2] <= 0)
	{
		return;
	}
	v->previousX = view->previousCenter[0] + previous[0] * view->previousFocal / previous[2];
	v->previousY = view->previousCenter[1] + previous[1] * view->previousFocal / previous[2];
	v->previousW = previous[2];
	if (v->sceneryDepth > 0)
	{
		v->previousDepth = v->sceneryDepth * previous[2] / v->w;
	}
	if (countMatch && (v->previousX != v->x || v->previousY != v->y))
	{
		s_presentMatched++;
	}
}
bool NativePresentation_KeepPackedPolygon(const u32 *points, int count, int width, int height)
{
	const int marginX = s_presentActive ? NATIVE_PRESENTATION_MOTION_X : 0;
	const int marginY = s_presentActive ? NATIVE_PRESENTATION_MOTION_Y : 0;
	bool left = true, right = true, top = true, bottom = true;
	for (int i = 0; i < count; i++)
	{
		const int x = (s16)points[i], y = (s16)(points[i] >> 16);
		left &= x < -marginX;
		right &= x > width + marginX;
		top &= y < -marginY;
		bottom &= y > height + marginY;
	}
	return !(left || right || top || bottom);
}

bool NativePresentation_KeepStaticPolygon(const float projected[][3], int count, int width, int height)
{
	if (!s_presentActive || !s_presentStaticKey)
	{
		return false;
	}
	const PresentationView *view = &s_presentViews[s_presentStaticKey - PRESENT_LEVEL_KEY];
	if (!view->valid || view->frame != s_presentFrame)
	{
		return false;
	}
	bool left = true, right = true, top = true, bottom = true;
	for (int i = 0; i < count; i++)
	{
		GrVertex v = {.x = projected[i][0],
		              .y = projected[i][1],
		              .w = projected[i][2],
		              .previousX = projected[i][0],
		              .previousY = projected[i][1],
		              .previousW = projected[i][2]};
		NativePresentation_Reproject(&v, view, false);
		// Keep the swept bounds, not just either endpoint's visibility: the
		// intermediate presentation can cross the viewport between them.
		left &= v.x < 0 && v.previousX < 0;
		right &= v.x > width && v.previousX > width;
		top &= v.y < 0 && v.previousY < 0;
		bottom &= v.y > height && v.previousY > height;
	}
	return !(left || right || top || bottom);
}

u64 NativePresentation_VertexKey(void)
{
	if (s_presentActive && s_presentStaticKey)
	{
		return s_presentStaticKey;
	}
	if (!s_presentActive || !s_presentOwner)
	{
		return 0;
	}
	return ((u64)s_presentOwner << 32) | (s_presentMesh ^ (++s_presentOrdinal * 2654435761u));
}

void NativePresentation_ApplyVertex(GrVertex *v, u64 key)
{
	v->previousX = v->x;
	v->previousY = v->y;
	v->previousW = v->w;
	v->previousDepth = v->sceneryDepth;
	if (!s_presentActive || !key || v->w <= 0)
	{
		return;
	}
	s_presentVertices++;
	if (key <= len(s_presentViews))
	{
		NativePresentation_Reproject(v, &s_presentViews[key - PRESENT_LEVEL_KEY], true);
		return;
	}
	u32 hash = (u32)key ^ (u32)(key >> 32);
	hash ^= hash >> 16;
	hash *= 0x7feb352d;
	hash ^= hash >> 15;
	PresentationHistory *h = NULL, *available = NULL;
	for (u32 probe = 0; probe < 16; probe++)
	{
		PresentationHistory *candidate = &s_presentHistory[(hash + probe) & (PRESENT_HISTORY_COUNT - 1)];
		if (candidate->key == key)
		{
			h = candidate;
			break;
		}
		if (!available && candidate->frame + 1 < s_presentFrame)
		{
			available = candidate;
		}
		if (!candidate->key)
		{
			break;
		}
	}
	if (!h)
	{
		h = available;
	}
	if (!h)
	{
		return;
	}
	const bool same = h->key == key;
	if (!same || h->frame != s_presentFrame)
	{
		bool recent = same && h->frame + 1 == s_presentFrame && h->current[2] > 0 && fabsf(h->current[0] - v->x) < NATIVE_PRESENTATION_MOTION_X &&
		              fabsf(h->current[1] - v->y) < NATIVE_PRESENTATION_MOTION_Y && h->current[2] < v->w * 4 && v->w < h->current[2] * 4;
		if (recent)
		{
			memcpy(h->previous, h->current, sizeof(h->previous));
		}
		else
		{
			h->previous[0] = v->x;
			h->previous[1] = v->y;
			h->previous[2] = v->w;
			h->previous[3] = v->sceneryDepth;
		}
		h->key = key;
		h->frame = s_presentFrame;
		h->current[0] = v->x;
		h->current[1] = v->y;
		h->current[2] = v->w;
		h->current[3] = v->sceneryDepth;
	}
	v->previousX = h->previous[0];
	v->previousY = h->previous[1];
	v->previousW = h->previous[2];
	v->previousDepth = h->previous[3];
	if (v->previousX != v->x || v->previousY != v->y)
	{
		s_presentMatched++;
	}
}

void NativePresentation_Midpoint(GrVertex *v)
{
	if (v->previousW <= 0 || v->w <= 0)
	{
		return;
	}
	// Interpolate in homogeneous view space, not screen pixels. This preserves
	// perspective and shared edges as the camera approaches a large floor.
	const float sum = v->w + v->previousW;
	v->x = (v->x * v->w + v->previousX * v->previousW) / sum;
	v->y = (v->y * v->w + v->previousY * v->previousW) / sum;
	v->w = sum * .5f;
	if (v->sceneryDepth > 0 && v->previousDepth > 0)
	{
		v->sceneryDepth = (v->sceneryDepth + v->previousDepth) * .5f;
	}
}

// Phase two can reach the display during preparation of the next tick.
static u32 s_endpointFrame, s_endpointVertices, s_endpointMatched;
static SVec3 s_endpointCamera;
static int s_endpointMs;
void NativePresentation_QueueEndpoint(void)
{
	s_endpointFrame = sdata->frameCounter;
	s_endpointVertices = s_presentVertices;
	s_endpointMatched = s_presentMatched;
	s_endpointCamera = s_presentCamera[0];
	s_endpointMs = sdata->gGT->elapsedEventTime;
}

void NativePresentation_Presented(int phase)
{
	static FILE *log;
	static u64 last;
	const struct NativeLaunchOptions *launch = NativeLaunch_Get();
#if defined(CTR_INTERNAL)
	if (launch->frameCheck)
	{
		NativePerf_FrameCheckPresent();
		return;
	}
#endif
	const bool field = launch->spectateOnly && launch->validationPrefix[0] && !launch->validationFast;
	const char *prefix = field ? launch->validationPrefix : launch->benchmarkPrefix;
	if (!prefix[0])
	{
		return;
	}
	if (!log)
	{
		char path[600];
		snprintf(path, sizeof(path), "%s.presents.csv", prefix);
		log = fopen(path, "w");
		if (!log)
		{
			return;
		}
		fprintf(log, "frameCounter,phase,interval_ms,vertices,moving_vertices%s\n", field ? ",race_ms,camera_x,camera_y,camera_z" : "");
	}
	const u64 now = SDL_GetPerformanceCounter();
	fprintf(log, "%u,%d,%.6f,%u,%u", phase == 2 ? s_endpointFrame : sdata->frameCounter, phase,
	        last ? (now - last) * 1000.0 / SDL_GetPerformanceFrequency() : 0.0,
	        phase == 2 ? s_endpointVertices : s_presentVertices, phase == 2 ? s_endpointMatched : s_presentMatched);
	if (field)
	{
		const SVec3 pos = phase == 2 ? s_endpointCamera : s_presentCamera[0];
		const int ms = phase == 2 ? s_endpointMs : sdata->gGT->elapsedEventTime;
		fprintf(log, ",%d,%d,%d,%d", ms, pos.x, pos.y, pos.z);
	}
	fputc('\n',log);
	last = now;
	if (!(sdata->frameCounter % 60))
	{
		fflush(log);
	}
}
