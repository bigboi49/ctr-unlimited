#include <platform/graphics/native_presentation.h>
// Suites for other owners deliberately run without presentation interpolation.
bool NativePresentation_Active(void) { return false; }
bool NativePresentation_LevelBoxOutside(const struct PushBuffer *pb, const struct BoundingBox *box) { (void)pb; (void)box; return false; }
u32 NativePresentation_Generation(void) { return 0; }
u64 NativePresentation_VertexKey(void) { return 0; }
void NativePresentation_BeginObject(const void *owner,const void *mesh) { (void)owner; (void)mesh; }
void NativePresentation_EndObject(void) {}
void NativePresentation_BeginStatic(const struct PushBuffer *pb,bool sky) { (void)pb; (void)sky; }
void NativePresentation_Invalidate(void) {}
void NativePresentation_ApplyVertex(GrVertex *v,u64 key) { (void)v; (void)key; }
void NativePresentation_Midpoint(GrVertex *v) { (void)v; }

void NativePresentation_CaptureCullingView(const struct PushBuffer *pb) { (void)pb; }
const struct PushBuffer *NativePresentation_PreviousCullingView(const struct PushBuffer *pb) { (void)pb; return 0; }
bool NativePresentation_KeepStaticPolygon(const float projected[][3],int count,int width,int height) { (void)projected; (void)count; (void)width; (void)height; return false; }

bool NativePresentation_KeepPackedPolygon(const u32 *points,int count,int width,int height) { (void)points; (void)count; (void)width; (void)height; return false; }
