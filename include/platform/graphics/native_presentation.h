#ifndef NATIVE_PRESENTATION_H
#define NATIVE_PRESENTATION_H
#include <stdbool.h>
#include <platform/native_renderer_types.h>
struct GameTracker;
struct PushBuffer;
struct BoundingBox;
bool NativePresentation_LevelBoxOutside(const struct PushBuffer *pb, const struct BoundingBox *box);
// Coarse object guards cover the maximum accepted per-tick motion history.
enum
{
	NATIVE_PRESENTATION_MOTION_X = 128,
	NATIVE_PRESENTATION_MOTION_Y = 96
};
void NativePresentation_CaptureCullingView(const struct PushBuffer *pushBuffer);
const struct PushBuffer *NativePresentation_PreviousCullingView(const struct PushBuffer *pushBuffer);
bool NativePresentation_KeepPackedPolygon(const u32 *points, int count, int width, int height);
bool NativePresentation_KeepStaticPolygon(const float projected[][3], int count, int width, int height);
void NativePresentation_BeginStatic(const struct PushBuffer *pushBuffer, bool sky);
void NativePresentation_BeginFrame(struct GameTracker *game);
bool NativePresentation_Active(void);
void NativePresentation_BeginObject(const void *owner, const void *mesh);
void NativePresentation_EndObject(void);
u64 NativePresentation_VertexKey(void);
void NativePresentation_ApplyVertex(GrVertex *vertex, u64 key);
void NativePresentation_Midpoint(GrVertex *vertex);
void NativePresentation_QueueEndpoint(void);
void NativePresentation_Presented(int phase);
int NativePresentation_VBlankTarget(int phase);
u32 NativePresentation_Generation(void);
void NativePresentation_Invalidate(void);
#endif
