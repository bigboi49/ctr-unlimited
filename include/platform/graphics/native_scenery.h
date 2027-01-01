#ifndef CTR_NATIVE_SCENERY_H
#define CTR_NATIVE_SCENERY_H
#include <stdbool.h>
#include <platform/native_renderer_types.h>
#include <platform/custom-tracks/native_track_environment.h>
// Host-only indexed packet. The OT link still uses the registered 24-bit token
// mechanism; full precision geometry lives outside the PS1 primitive arenas.
typedef struct { u32 tag, code, index; } NativeSceneryPacket;
typedef struct { GrVertex vertices[3]; u16 tpage, clut; bool semiTrans, racer; u32 nextInBatch; u32 mesh, points; } NativeSceneryTriangle;
// Stable corner attributes and position indices stay on the GPU. Projected
// points change with the camera and are shared by neighbouring faces.
typedef struct { u32 indexUV, colorMist; } NativeMeshCorner;
typedef struct { float x, y, z, fogLo, px, py, pz, fogHi; } NativeMeshPoint;
typedef struct {
    NativeMeshCorner *corners;
    NativeMeshPoint *points;
    u32 count, capacity, pointCount, pointCapacity, generation, epoch, transient;
} NativeMeshData;
const NativeMeshData *NativeScenery_Mesh(void);
bool NativeScenery_StreamFace(const NativeSceneryTriangle *triangle, u32 *mesh, u32 *points);
void NativeScenery_SetMeshCapacity(u32 corners, u32 points);
const NativeSceneryTriangle *NativeScenery_GetTriangle(u32 index);
void NativeScenery_SetClock(int milliseconds, unsigned stage);
void NativeScenery_EndFrame(void);
struct InstDrawPerPlayer;
struct PrimMem;
struct PushBuffer;
bool NativeScenery_DrawBackdrop(const struct NativeSkyMesh *mesh, const struct PushBuffer *pb, struct PrimMem *memory);
struct Instance;
// Model-space attachments share the host model's view, ordering range and
// visibility. Points are in the same units as the character import tools.
typedef struct { float x,y,z; } NativeAttachmentPoint;
typedef struct { u16 vertex; u8 u,v; u32 color; } NativeAttachmentCorner;
typedef struct { NativeAttachmentCorner corner[3]; u32 key; bool solid; } NativeAttachmentFace;
typedef struct {
    NativeAttachmentPoint *camera;
    unsigned capacity, generation;
    int width,height,focal;
} NativeAttachmentHistory;
void NativeScenery_Attach(struct InstDrawPerPlayer *draw,struct PrimMem *memory,
                          const NativeAttachmentPoint *points,u32 pointCount,
                          const NativeAttachmentFace *faces,u32 faceCount,u32 flatKey,
                          NativeAttachmentHistory *history,const struct NativeSkyBlend *environment);
// Compact, untextured geometry for orthographic previews. Coordinates have
// four fractional bits. Axes include scale and map model units to the UI.
// The toward axis maps the entire visible depth interval into (-1,1).
enum { NATIVE_FLAT_PACKET=0xf1, NATIVE_FLAT_SCALE=16 };
typedef struct { s16 xyz[9]; u8 rgb[3]; } NativeFlatFace;
typedef struct
{
    float x,y;
    float right[3], down[3], toward[3];
} NativeFlatView;
NativeSceneryTriangle *NativeScenery_MenuBatch(u32 count,bool textured,struct PrimMem *memory,u32 *ot);
bool NativeScenery_DrawFlat(const NativeFlatFace *faces, u32 count, const NativeFlatView *view,
                             struct PrimMem *memory, u32 *ot);
/* Host projection for the exporter's static triangle stream. Unsupported
 * models return false before emitting anything and use the ordinary path. */
bool NativeScenery_DrawRacer(struct InstDrawPerPlayer *draw, struct PrimMem *memory, const struct NativeSkyBlend *environment, u32 (*shade)(u32, s16), const u8 *omit);
bool NativeScenery_Draw(struct InstDrawPerPlayer *draw, struct PrimMem *memory, const struct NativeSkyBlend *environment, const struct Instance *inst);
#endif
