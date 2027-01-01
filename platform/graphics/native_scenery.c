#include <common.h>
#include <platform.h>
#include <platform/graphics/native_scenery.h>
#include <platform/native_pgxp.h>
#include <platform/native_model_textures.h>
#include "game/RenderBucket/RenderBucket_ModelDepth.h"
#include <math.h>
#include <stdlib.h>
#include <platform/graphics/native_presentation.h>

enum { SCENERY_MAX_TRIANGLES = 511, SCENERY_CACHE_SIZE = 256 };
typedef struct { float x, y, z, u, v, r, g, b; float previousX, previousY, previousZ, mist; } SceneryVertex;

static int Scenery_ClipNear(const SceneryVertex *input, SceneryVertex *output, float nearZ)
{
    int count = 0;
    for (int i = 0; i < 3; i++)
    {
        const SceneryVertex *a = &input[i], *b = &input[(i + 1) % 3];
        const bool inside = a->z >= nearZ;
        if (inside) { output[count++] = *a; }
        if (inside != (b->z >= nearZ))
        {
            const float t = (nearZ - a->z) / (b->z - a->z);
            SceneryVertex *v = &output[count++];
            *v = (SceneryVertex){a->x+(b->x-a->x)*t, a->y+(b->y-a->y)*t, nearZ,
                a->u+(b->u-a->u)*t, a->v+(b->v-a->v)*t,
                a->r+(b->r-a->r)*t, a->g+(b->g-a->g)*t, a->b+(b->b-a->b)*t,
                a->previousX+(b->previousX-a->previousX)*t, a->previousY+(b->previousY-a->previousY)*t,
                a->previousZ+(b->previousZ-a->previousZ)*t, a->mist+(b->mist-a->mist)*t};
        }
    }
    return count;
}

typedef struct { float x, y, z; } SceneryPoint;

static inline SceneryPoint Scenery_Unpack(const u8 *source, const struct ModelFrame *frame)
{
    // Preserve the export format's packed origin arithmetic and X/Z/Y stream.
    const u32 origin = (u16)(frame->pos.x & 0x7fff) | ((u32)(u16)frame->pos.y << 16);
    const u32 packed = ((((u32)source[0] | ((u32)source[2] << 16)) + origin) << 2) & 0xfff8ffff;
    const float x = (s16)packed, y = (s16)(packed >> 16), z = (s16)((frame->pos.z + source[1]) * 4);
    return (SceneryPoint){x,y,z};
}

static SceneryPoint Scenery_Transform(const u8 *source, const struct ModelFrame *frame, const MATRIX *matrix)
{
    const SceneryPoint p=Scenery_Unpack(source,frame);
    const float x=p.x, y=p.y, z=p.z;
    SceneryPoint result;
    result.x = matrix->t[0] + (matrix->m[0][0]*x + matrix->m[0][1]*y + matrix->m[0][2]*z) / 4096.0f;
    result.y = matrix->t[1] + (matrix->m[1][0]*x + matrix->m[1][1]*y + matrix->m[1][2]*z) / 4096.0f;
    result.z = matrix->t[2] + (matrix->m[2][0]*x + matrix->m[2][1]*y + matrix->m[2][2]*z) / 4096.0f;
    return result;
}

// ctr_track.add_model encodes static terrain on a common 127/16 unit
// lattice. Transform in camera-relative world space before rounding. The
// retail MVP rounds a different translation per chunk and its packed Y
// decoder drops the low bit, opening cracks across shared pavement edges.
typedef struct { SceneryPoint base; float view[3][3]; } SceneryGrid;

static bool Scenery_PrepareGrid(SceneryGrid *grid, const struct InstDrawPerPlayer *draw,
                                const struct Instance *inst, int shift)
{
    if (!inst || draw->mh->numAnimations || draw->mh->scale.x!=32512 ||
        draw->mh->scale.y!=32512 || draw->mh->scale.z!=32512) { return false; }
    const struct PushBuffer *pb=draw->pushBuffer;
    const struct ModelFrame *frame=draw->ptrCurrFrame;
    const int scale=32512>>(2-shift);
    for (int i=0; i<3; i++)
    {
        for (int j=0; j<3; j++)
        {
            if (draw->m3x3.m[i][j]!=(i==j ? scale : 0)) { return false; }
            grid->view[i][j]=pb->matrix_ViewProj.m[i][j]*((1<<shift)/4096.f);
        }
    }
    grid->base.x=(inst->matrix.t[0]-pb->pos.x)+frame->pos.x*7.9375f;
    grid->base.y=(inst->matrix.t[1]-pb->pos.y)+frame->pos.y*7.9375f;
    grid->base.z=(inst->matrix.t[2]-pb->pos.z)+frame->pos.z*7.9375f;
    return true;
}

static inline SceneryPoint Scenery_GridTransform(const u8 *source, const SceneryGrid *grid)
{
    const float x=grid->base.x+source[0]*7.9375f;
    const float y=grid->base.y+source[2]*7.9375f;
    const float z=grid->base.z+source[1]*7.9375f;
    const float (*m)[3]=grid->view;
    SceneryPoint v;
    v.x=m[0][0]*x+m[0][1]*y+m[0][2]*z;
    v.y=m[1][0]*x+m[1][1]*y+m[1][2]*z;
    v.z=m[2][0]*x+m[2][1]*y+m[2][2]*z;
    return v;
}

// Unused fourth corner of a static triangle carries the exporter's motion
// tag. Its first three UVs address one tile inside a repeated 2x2 atlas patch.
enum { SCENE_POOL = 1, SCENE_FALL, SCENE_FOAM, SCENE_FIRE, SCENE_GLOW, SCENE_ALTAR, SCENE_EFFECT_COUNT = 9 };
typedef struct { int u,v; float r,g,b; } SceneryEffect;
static SceneryEffect s_effects[SCENE_EFFECT_COUNT];
static unsigned s_flameFrame, s_sceneryClock;

void NativeScenery_SetClock(int milliseconds, unsigned stage)
{
    const unsigned ms=milliseconds > 0 ? (unsigned)milliseconds : 0;
    s_sceneryClock=ms;
    s_flameFrame=(ms/65u)&15u;
    const float t=ms*.001f;
    const float pulse=.5f+.5f*sinf(t*2.6f);
    const float fire=.89f+.12f*sinf(t*10)+.09f*sinf(t*17.3f);
    const float glow=.95f+.06f*pulse+.035f*stage;
    s_effects[SCENE_POOL]=(SceneryEffect){(ms/116)%64,(ms/227)%64,glow,glow,glow};
    s_effects[SCENE_FALL]=(SceneryEffect){(ms/26)%64,0,glow,glow,glow};
    s_effects[SCENE_FOAM]=(SceneryEffect){(ms/62)%64,(ms/103)%64,glow,glow,glow};
    s_effects[SCENE_FIRE]=(SceneryEffect){0,0,fire,fire,fire};
    s_effects[SCENE_GLOW]=(SceneryEffect){0,0,fire*.94f,fire*.94f,fire*.94f};
    for (unsigned k=0;k<3;k++)
    {
        float magic=stage>k ? .18f+.24f*pulse : 0;
        s_effects[SCENE_ALTAR+k]=(SceneryEffect){0,0,1+magic*.65f,1+magic*.33f,1+magic*1.8f};
    }
}

static NativeSceneryTriangle *s_sceneryTriangles;
static u32 s_sceneryTriangleCount, s_sceneryTriangleCapacity;
const NativeSceneryTriangle *NativeScenery_GetTriangle(u32 index)
{
    return index < s_sceneryTriangleCount ? &s_sceneryTriangles[index] : NULL;
}
// One packet per uninterrupted run of triangles in a world
// depth bin. Later insertions prepend, just as AddPrim would. A different
// OT head (including an intervening sprite) always starts a fresh run.
typedef struct { const u32 *entry; NativeSceneryPacket *packet; u32 token; } SceneryBatch;
static SceneryBatch s_worldBatches[RB_WORLD_LAST_OT_BUCKET+1];
// Per-kart slots are independent of the world OT. A hash collision only
// starts another packet because we verify the exact OT head before reuse.
enum { RACER_BATCH_SLOTS = 512 };
static SceneryBatch s_racerBatches[RACER_BATCH_SLOTS];

void NativeScenery_EndFrame(void)
{
    s_sceneryTriangleCount=0;
    memset(s_worldBatches,0,sizeof(s_worldBatches));
    memset(s_racerBatches,0,sizeof(s_racerBatches));
}

static bool Scenery_Reserve(u32 count)
{
    enum { MAX_TRIANGLES=1048576 };
    if (count>MAX_TRIANGLES-s_sceneryTriangleCount) { return false; }
    u32 needed=s_sceneryTriangleCount+count;
    if (needed<=s_sceneryTriangleCapacity) { return true; }
    u32 capacity=s_sceneryTriangleCapacity ? s_sceneryTriangleCapacity : 4096;
    while (capacity<needed) { capacity*=2; }
    NativeSceneryTriangle *pool=realloc(s_sceneryTriangles,capacity*sizeof(*pool));
    if (!pool) { return false; }
    s_sceneryTriangles=pool;
    s_sceneryTriangleCapacity=capacity;
    return true;
}

static float Scenery_FlatDot(const s16 *p, const float *axis)
{
    return (p[0]*axis[0]+p[1]*axis[1]+p[2]*axis[2])*(1.0f/NATIVE_FLAT_SCALE);
}

// The pool is frame-local. Fill the returned run before reserving another.
NativeSceneryTriangle *NativeScenery_MenuBatch(u32 count,bool textured,struct PrimMem *memory,u32 *ot)
{
    if (!count || !memory || !ot ||
        (char *)memory->cursor+sizeof(NativeSceneryPacket)>=(char *)memory->guardEnd ||
        !Scenery_Reserve(count)) { return NULL; }
    const u32 first=s_sceneryTriangleCount;
    s_sceneryTriangleCount+=count;
    NativeSceneryTriangle *run=s_sceneryTriangles+first;
    memset(run,0,count*sizeof(*run));
    for (u32 i=1;i<count;i++) { run[i].nextInBatch=first+i; }
    NativeSceneryPacket *p=memory->cursor;
    p->code=(u32)(textured ? 0xf0 : NATIVE_FLAT_PACKET)<<24;
    p->index=s_sceneryTriangleCount-1;
    CTR_GPU_WriteTagWord(p,0x02000000);
    AddPrim(ot,p);
    memory->cursor=p+1;
    return run;
}

// No mesh pointers enter the OT. The ordinary per-frame pool owns every
// projected vertex, including through capture of a second presentation.
bool NativeScenery_DrawFlat(const NativeFlatFace *faces, u32 count, const NativeFlatView *view,
                             struct PrimMem *memory, u32 *ot)
{
    if (!faces || !view) { return false; }
    NativeSceneryTriangle *run=NativeScenery_MenuBatch(count,false,memory,ot);
    if (!run) { return false; }
    for (u32 i=0;i<count;i++)
    {
        NativeSceneryTriangle *t=run+i;
        const NativeFlatFace *f=&faces[i];
        for (int j=0;j<3;j++)
        {
            const s16 *pos=f->xyz+j*3;
            GrVertex *v=&t->vertices[j];
            v->x=view->x+Scenery_FlatDot(pos,view->right);
            v->y=view->y+Scenery_FlatDot(pos,view->down);
            // Undo the scenery shader's reciprocal depth mapping so the
            // orthographic plane remains linear across each triangle.
            float z=Scenery_FlatDot(pos,view->toward);
            v->sceneryDepth=32.0f/(1.0f+z);
            v->bright=1;
            v->r=f->rgb[0]; v->g=f->rgb[1]; v->b=f->rgb[2]; v->a=255;
        }
    }
    return true;
}

// Shared positions can have different UVs, colours and effects. Cache only
// the projection. Clipped intersections still project independently.
typedef struct { float x, y, oldX, oldY, oldZ; unsigned outside; } SceneryProjection;

static inline unsigned Scenery_Edges(const struct PushBuffer *pb, float x, float y)
{
    return (x<0) | ((x>pb->rect.w)<<1) | ((y<0)<<2) | ((y>pb->rect.h)<<3);
}

static inline SceneryProjection Scenery_ProjectPair(const SceneryPoint *v, const SceneryPoint *prior,
                                                const struct PushBuffer *pb,
                                                const struct PushBuffer *previous, float nearZ, bool interpolate)
{
    if (v->z<nearZ) { return (SceneryProjection){0}; }
    const float scale=pb->distanceToScreen_PREV/v->z;
    const float x=(pb->rect.w>>1)+v->x*scale;
    const float y=(pb->rect.h>>1)+v->y*scale;
    SceneryProjection out={x,y,x,y,v->z,Scenery_Edges(pb,x,y)};
    if (previous && prior->z>=nearZ)
    {
        const float prev=previous->distanceToScreen_PREV/prior->z;
        out.oldX=(previous->rect.w>>1)+prior->x*prev;
        out.oldY=(previous->rect.h>>1)+prior->y*prev;
        out.oldZ=prior->z;
        if (interpolate) { out.outside &= Scenery_Edges(previous,out.oldX,out.oldY); }
    }
    return out;
}

static inline SceneryProjection Scenery_Project(const SceneryVertex *v, const struct PushBuffer *pb,
                                                const struct PushBuffer *previous, float nearZ, bool interpolate)
{
    const SceneryPoint now={v->x,v->y,v->z}, prior={v->previousX,v->previousY,v->previousZ};
    return Scenery_ProjectPair(&now,&prior,pb,previous,nearZ,interpolate);
}

// Each slot stores position data only. Neighbouring faces
// can use different palette entries, UVs, height fog and lighting.
typedef struct
{
    SceneryPoint point, previous;
    SceneryProjection screen;
    u32 fog;
    bool fogReady;
} SceneryCorner;

static inline SceneryVertex Scenery_Expand(const SceneryCorner *corner)
{
    return (SceneryVertex){.x=corner->point.x, .y=corner->point.y, .z=corner->point.z,
                           .previousX=corner->previous.x, .previousY=corner->previous.y, .previousZ=corner->previous.z};
}

static inline u32 Scenery_DistanceFog(float x, float z, const struct NativeSkyBlend *environment,
                                       float startSquared, float inverseScale)
{
    const float radius2=x*x + z*z;
    if (radius2<=startSquared) { return 0; }
    return NativeTrackEnvironment_Fog(environment,sqrtf(radius2)*inverseScale);
}

static inline NativeSceneryTriangle *Scenery_BeginTriangle(struct PrimMem *memory, const struct TextureLayout *texture,
                                                            bool racer)
{
    if ((char *)memory->cursor+sizeof(NativeSceneryPacket)>=(char *)memory->guardEnd || !Scenery_Reserve(1))
    {
        return NULL;
    }
    NativeSceneryTriangle *triangle=&s_sceneryTriangles[s_sceneryTriangleCount];
    const u32 *words=(const u32 *)texture;
    triangle->racer=racer;
    triangle->tpage=(u16)(words[1]>>16);
    triangle->clut=(u16)(words[0]>>16);
    triangle->semiTrans=(words[1]&0x00600000)!=0x00600000;
    triangle->nextInBatch=0;
    triangle->mesh=0;
    triangle->points=0;
    return triangle;
}

static inline void Scenery_WriteCorner(GrVertex *out, const SceneryProjection *p, float z,
                                         float inverseScale, const NativeSceneryTriangle *triangle,
                                         u8 u, u8 v, u32 color, u32 fog)
{
    out->x=p->x; out->y=p->y;
    out->w=z; out->sceneryDepth=z*inverseScale;
    out->previousX=p->oldX; out->previousY=p->oldY;
    out->previousW=p->oldZ; out->previousDepth=p->oldZ*inverseScale;
    out->page=triangle->tpage&31; out->clut=triangle->clut;
    out->u=u; out->v=v; out->bright=2; out->dither=0;
    color|=UINT32_C(0xff000000);
    memcpy(&out->r,&color,sizeof(color));
    memset(&out->tcx,0,offsetof(GrVertex,fogRGBA)-offsetof(GrVertex,tcx));
    out->fogRGBA=fog;
}

// The sky follows camera rotation, never translation. The original level
// positions are allowed to extend beyond the 16-bit world and cannot enter
// the kart, minimap, visibility or collision lists.
typedef struct
{
    const struct NativeSkyMesh *mesh;
    u32 generation;
    unsigned ms;
    struct PushBuffer projection;
} ScenerySkyView;

static SceneryPoint Scenery_SkyPoint(const MATRIX *matrix, const struct NativeSkyCorner *p, float c, float s)
{
    const float x=p->x*c+p->z*s, z=p->z*c-p->x*s;
    // Keep this layer behind the full scenery range, even at the edges
    // of a widescreen viewport. w is used for perspective-correct UVs.
    const float k=8.f/4096.f;
    return (SceneryPoint){
        (matrix->m[0][0]*x+matrix->m[0][1]*p->y+matrix->m[0][2]*z)*k,
        (matrix->m[1][0]*x+matrix->m[1][1]*p->y+matrix->m[1][2]*z)*k,
        (matrix->m[2][0]*x+matrix->m[2][1]*p->y+matrix->m[2][2]*z)*k};
}

static float Scenery_SkyAngle(int seconds, unsigned ms)
{
    if (!seconds) { return 0; }
    const unsigned period=(unsigned)abs(seconds)*1000u;
    return (float)(ms%period)*6.28318530718f/(1000.f*seconds);
}

bool NativeScenery_DrawBackdrop(const struct NativeSkyMesh *mesh, const struct PushBuffer *pb, struct PrimMem *memory)
{
    enum { SKY_VIEWS=4, SKY_BUCKET=1022 };
    static ScenerySkyView views[SKY_VIEWS];
    if (!mesh || (unsigned)pb->cameraID>=SKY_VIEWS ||
        (char *)memory->cursor+sizeof(NativeSceneryPacket)>=(char *)memory->guardEnd ||
        !Scenery_Reserve(mesh->count*2)) { return false; }

    ScenerySkyView *last=&views[pb->cameraID];
    const u32 generation=NativePresentation_Generation();
    const bool interpolate=NativePresentation_Active() && last->mesh==mesh && last->generation+1==generation &&
                           last->projection.rect.w==pb->rect.w && last->projection.rect.h==pb->rect.h;
    const struct PushBuffer *prior=interpolate ? &last->projection : pb;
    const struct NativeSkyTriangle *faces=(const void *)(mesh+1);
    const float nearZ=4096.f;
    const u32 start=s_sceneryTriangleCount;
    float c=1,s=0,oldC=1,oldS=0;
    int period=0;
    for (u32 i=0;i<mesh->count;i++)
    {
        const struct NativeSkyTriangle *face=faces+i;
        if (period!=face->orbitSeconds)
        {
            period=face->orbitSeconds;
            const float angle=Scenery_SkyAngle(period,s_sceneryClock);
            const float oldAngle=interpolate ? Scenery_SkyAngle(period,last->ms) : angle;
            c=cosf(angle); s=sinf(angle); oldC=cosf(oldAngle); oldS=sinf(oldAngle);
        }
        SceneryVertex a[3], clipped[4];
        for (int j=0;j<3;j++)
        {
            const struct NativeSkyCorner *p=face->vertex+j;
            const SceneryPoint n=Scenery_SkyPoint(&pb->matrix_ViewProj,p,c,s);
            const SceneryPoint o=interpolate ? Scenery_SkyPoint(&prior->matrix_ViewProj,p,oldC,oldS) : n;
            a[j]=(SceneryVertex){n.x,n.y,n.z,p->u,p->v,p->r,p->g,p->b,o.x,o.y,o.z,0};
        }
        const int count=Scenery_ClipNear(a,clipped,nearZ);
        if (count<3) { continue; }
        SceneryProjection proj[4];
        for (int j=0;j<count;j++)
        {
            proj[j]=Scenery_Project(&clipped[j],pb,prior,nearZ,interpolate);
        }
        for (int j=2;j<count;j++)
        {
            if (proj[0].outside & proj[j-1].outside & proj[j].outside) { continue; }
            const u32 index=s_sceneryTriangleCount++;
            NativeSceneryTriangle *triangle=&s_sceneryTriangles[index];
            triangle->mesh=triangle->points=0;
            triangle->tpage=face->tpage;
            triangle->clut=face->clut;
            triangle->racer=triangle->semiTrans=false;
            triangle->nextInBatch=index>start ? index : 0;
            for (int k=0;k<3;k++)
            {
                const int m=k ? j-2+k : 0;
                const SceneryVertex *v=clipped+m;
                const u32 rgb=(u32)v->r | ((u32)v->g<<8) | ((u32)v->b<<16);
                Scenery_WriteCorner(triangle->vertices+k,proj+m,v->z,1.f,triangle,
                                    (u8)(v->u+.5f),(u8)(v->v+.5f),rgb,0);
            }
        }
    }
    last->generation=generation;
    last->mesh=mesh;
    last->ms=s_sceneryClock;
    last->projection=*pb;
    if (s_sceneryTriangleCount==start) { return false; }
    NativeSceneryPacket *packet=memory->cursor;
    packet->code=0xf0000000;
    packet->index=s_sceneryTriangleCount-1;
    CTR_GPU_WriteTagWord(packet,0x02000000);
    AddPrim(&pb->ptrOT[SKY_BUCKET],packet);
    memory->cursor=packet+1;
    return true;
}

static inline bool Scenery_LinkAtShift(struct InstDrawPerPlayer *draw, struct PrimMem *memory,
                                         NativeSceneryTriangle *triangle,int modelShift)
{
    const struct PushBuffer *pb=draw->pushBuffer;
    const GrVertex *v=triangle->vertices;
    NativeSceneryPacket *p=memory->cursor;
    const u32 indexInPool=s_sceneryTriangleCount++;
    SceneryBatch *batch=NULL;
    u32 *entry;
    if (triangle->racer)
    {
        // Preserve the average-depth ordering of the model and its wheels.
        // QueueDraw has already allocated the per-instance range.
        const unsigned sum=(unsigned)v[0].w+(unsigned)v[1].w+(unsigned)v[2].w;
        int bin=(int)((sum*0x555u)>>(12+modelShift));
        if (bin<draw->depthOffset[0]) { bin=draw->depthOffset[0]; }
        if (bin>draw->depthOffset[1]) { bin=draw->depthOffset[1]; }
        entry=(u32 *)draw->otRangeNormal+bin;
        if (!triangle->semiTrans)
        {
            batch=&s_racerBatches[((uintptr_t)entry/sizeof(*entry)) % RACER_BATCH_SLOTS];
        }
    }
    else
    {
        // World depths are positive after clipping. Truncate just the maximum.
        const float ab=v[0].w>v[1].w ? v[0].w : v[1].w;
        const int depth=(int)(ab>v[2].w ? ab : v[2].w);
        const unsigned index=RenderBucket_WorldSceneryOTIndex(depth,0,0,draw->depthOffset[0]);
        entry=&pb->ptrOT[index];
        // The parser checks the material of each blended face. Sharing
        // this packet preserves exact OT order even across blend changes.
        batch=&s_worldBatches[index];
    }
    if (batch && batch->entry==entry && batch->token && getaddr(entry)==batch->token)
    {
        s_sceneryTriangles[indexInPool].nextInBatch=batch->packet->index+1;
        batch->packet->index=indexInPool;
        return true;
    }
    p->code=0xf0000000;
    p->index=indexInPool;
    CTR_GPU_WriteTagWord(p,0x02000000);
    AddPrim(entry,p);
    if (batch) { *batch=(SceneryBatch){entry,p,getaddr(entry)}; }
    memory->cursor=p+1;
    return true;
}

static inline bool Scenery_LinkTriangle(struct InstDrawPerPlayer *draw,struct PrimMem *memory,NativeSceneryTriangle *triangle)
{
    return Scenery_LinkAtShift(draw,memory,triangle,RB_MODEL_DEPTH_RETAIL_SHIFT);
}

void NativeScenery_Attach(struct InstDrawPerPlayer *draw,struct PrimMem *memory,
                          const NativeAttachmentPoint *points,u32 pointCount,
                          const NativeAttachmentFace *faces,u32 faceCount,u32 flatKey,
                          NativeAttachmentHistory *history,const struct NativeSkyBlend *environment)
{
    enum { MAX_ATTACHMENT_POINTS=9216 };
    static SceneryCorner projected[MAX_ATTACHMENT_POINTS];
    const struct ModelHeader *h=draw->mh;
    const MATRIX *m=&draw->mvp;
    if (!pointCount || pointCount>MAX_ATTACHMENT_POINTS || !draw->otRangeNormal ||
        !h->scale.x || !h->scale.y || !h->scale.z || !draw->pushBuffer) { return; }
    // Frames store 256000 / header-scale units per metre. QueueDraw
    // already applied model scale, projection shift and instance scale.
    const float sx=250.f/h->scale.x,sy=250.f/h->scale.y,sz=250.f/h->scale.z;
    const struct PushBuffer *pb=draw->pushBuffer;
    const unsigned generation=NativePresentation_Generation();
    const bool cache=history && history->camera && history->capacity>=pointCount;
    const bool prior=cache && history->generation+1==generation && history->width==pb->rect.w &&
        history->height==pb->rect.h && history->focal==pb->distanceToScreen_PREV && NativePresentation_Active();
    for (u32 i=0;i<pointCount;i++)
    {
        float x=points[i].x*sx,y=points[i].y*sy,z=points[i].z*sz;
        SceneryPoint p={
            m->t[0]+m->m[0][0]*x+m->m[0][1]*y+m->m[0][2]*z,
            m->t[1]+m->m[1][0]*x+m->m[1][1]*y+m->m[1][2]*z,
            m->t[2]+m->m[2][0]*x+m->m[2][1]*y+m->m[2][2]*z};
        SceneryPoint prev=p;
        if (prior) { prev=(SceneryPoint){history->camera[i].x,history->camera[i].y,history->camera[i].z}; }
        if (cache) { history->camera[i]=(NativeAttachmentPoint){p.x,p.y,p.z}; }
        projected[i].point=p;
        projected[i].screen=Scenery_ProjectPair(&p,&prev,pb,pb,16.f,prior);
    }
    if (cache)
    {
        history->generation=generation;
        history->width=pb->rect.w;
        history->height=pb->rect.h;
        history->focal=pb->distanceToScreen_PREV;
    }
    for (u32 i=0;i<faceCount;i++)
    {
        const NativeAttachmentFace *f=&faces[i];
        const u32 key=f->key ? f->key : flatKey;
        if (!key) { continue; }
        u32 outside=15;
        for (int j=0;j<3;j++)
        {
            const unsigned k=f->corner[j].vertex;
            if (k>=pointCount || projected[k].point.z<16.f) { outside=15; break; }
            outside&=projected[k].screen.outside;
        }
        if (outside) { continue; }
        if (f->solid)
        {
            // Closed rig parts use inward winding in model space. Do not
            // sort the inside of the backrest over its visible exterior.
            const SceneryProjection a=projected[f->corner[0].vertex].screen;
            const SceneryProjection b=projected[f->corner[1].vertex].screen;
            const SceneryProjection c=projected[f->corner[2].vertex].screen;
            if ((b.x-a.x)*(c.y-a.y) <= (b.y-a.y)*(c.x-a.x)) { continue; }
        }
        struct TextureLayout page={.tpage=(u16)(key>>16),.clut=(u16)key};
        NativeSceneryTriangle *triangle=Scenery_BeginTriangle(memory,&page,true);
        if (!triangle) { return; }
        triangle->semiTrans=false;
        for (int j=0;j<3;j++)
        {
            const NativeAttachmentCorner *corner=&f->corner[j];
            const SceneryCorner *v=&projected[corner->vertex];
            u32 color=corner->color;
            if (environment->tint!=0xffffff) { color=NativeTrackEnvironment_Tint(color,environment->tint); }
            Scenery_WriteCorner(&triangle->vertices[j],&v->screen,v->point.z,1.f,triangle,corner->u,corner->v,color,0);
            if (!f->key) { triangle->vertices[j].bright=1; }
        }
        Scenery_LinkAtShift(draw,memory,triangle,RenderBucket_ModelDepthShift(h,GAME_TRACKER->gameMode1));
    }
}

// Integer attributes stay packed for unmodified, fully projected faces.
// Distance fog is spatial and can be reused until the slot is overwritten.
static inline bool Scenery_SubmitPacked(struct InstDrawPerPlayer *draw, struct PrimMem *memory,
                                        SceneryCorner *const corners[3], const struct TextureLayout *texture,
                                        const u32 *commands, const u32 *palette, const struct NativeSkyBlend *environment,
                                        bool racer, u32 racerColor, float inverseScale, float fogStartSquared)
{
    NativeSceneryTriangle *triangle=Scenery_BeginTriangle(memory,texture,racer);
    if (!triangle) { return false; }
    const u8 *uv=(const u8 *)texture;
    const bool useFog=!racer && environment->fog.end>environment->fog.start;
    const bool useTint=environment->tint!=UINT32_C(0xffffff);
    const unsigned mist=!racer && (texture->v3&0xf0)==0xd0 ? texture->u3|((unsigned)texture->v3<<8) : 0;
    for (int j=0;j<3;++j)
    {
        SceneryCorner *corner=corners[j];
        u32 color=racer ? racerColor : palette[(commands[j]>>9)&127];
        if (useTint) { color=NativeTrackEnvironment_Tint(color,environment->tint); }
        u32 fog=0;
        if (useFog)
        {
            if (!corner->fogReady)
            {
                corner->fog=Scenery_DistanceFog(corner->point.x,corner->point.z,environment,fogStartSquared,inverseScale);
                corner->fogReady=true;
            }
            fog=corner->fog;
        }
        if (mist)
        {
            const u32 strength=((mist>>(j*4))&15u)*17u;
            if (strength>(fog>>24)) { fog=environment->fog.color|(strength<<24); }
        }
        Scenery_WriteCorner(&triangle->vertices[j],&corner->screen,corner->point.z,inverseScale,triangle,
                            uv[j*4],uv[j*4+1],color,fog);
    }
    return Scenery_LinkTriangle(draw,memory,triangle);
}

// Intersections and animated materials need the full floating-point attributes.
static bool Scenery_Submit(struct InstDrawPerPlayer *draw, struct PrimMem *memory,
                         const SceneryVertex *a, const SceneryVertex *b, const SceneryVertex *c, const struct TextureLayout *texture,
                         const SceneryProjection projected[3], const struct NativeSkyBlend *environment)
{
    const bool racer=(draw->mh->flags & NATIVE_MODEL_TEXTURE_INDEX16)!=0;
    const float divisor=racer ? 1.0f : (float)(1 << draw->depthOffset[0]);
    const SceneryVertex *vertices[3]={a,b,c};
    NativeSceneryTriangle *triangle=Scenery_BeginTriangle(memory,texture,racer);
    if (!triangle) { return false; }
    const bool luminous=!racer && (texture->v3==0xec || (texture->v3==0xed &&
                            (texture->u3==SCENE_FIRE || texture->u3==SCENE_GLOW)));
    const float start=environment->fog.start*divisor;
    for (int i=0;i<3;i++)
    {
        const SceneryVertex *v=vertices[i];
        const u32 rgb=(u32)v->r | ((u32)v->g<<8) | ((u32)v->b<<16);
        const u32 shaded=luminous || environment->tint == UINT32_C(0xffffff) ? rgb : NativeTrackEnvironment_Tint(rgb,environment->tint);
        u32 fog=0;
        if (!racer && environment->fog.end>environment->fog.start)
        {
            fog=Scenery_DistanceFog(v->x,v->z,environment,start*start,1.f/divisor);
            if (luminous) { fog&=UINT32_C(0xff000000); }
        }
        if (v->mist>0 && !racer)
        {
            const u32 strength=(u32)(v->mist+.5f);
            if (strength>(fog>>24)) { fog=environment->fog.color|(strength<<24); }
        }
        Scenery_WriteCorner(&triangle->vertices[i],&projected[i],v->z,1.f/divisor,triangle,(u8)v->u,(u8)v->v,shaded,fog);
    }
    return Scenery_LinkTriangle(draw,memory,triangle);
}

static bool Scenery_Emit(struct InstDrawPerPlayer *draw, struct PrimMem *memory,
                         const SceneryVertex *a, const SceneryVertex *b, const SceneryVertex *c, const struct TextureLayout *texture,
                         const struct PushBuffer *previousProjection, const struct NativeSkyBlend *environment)
{
    const bool racer=(draw->mh->flags & NATIVE_MODEL_TEXTURE_INDEX16)!=0;
    const float nearZ=racer ? 16.f : 16.f*(1<<draw->depthOffset[0]);
    const bool interpolate=previousProjection && NativePresentation_Active();
    const SceneryProjection projected[3]={
        Scenery_Project(a,draw->pushBuffer,previousProjection,nearZ,interpolate),
        Scenery_Project(b,draw->pushBuffer,previousProjection,nearZ,interpolate),
        Scenery_Project(c,draw->pushBuffer,previousProjection,nearZ,interpolate)};
    if (projected[0].outside & projected[1].outside & projected[2].outside) { return true; }
    return Scenery_Submit(draw,memory,a,b,c,texture,projected,environment);
}

// Static geometry needs one previous transform per chunk, not a hash lookup
// for every triangle corner. Shared and newly-visible corners use that same
// transform, including the interpolated vertices created by near clipping.
// Cache only distinct packed positions. An overflow, camera cut or frame
// change uses the exact matrix fallback, including depth-tier changes.
typedef struct
{
    float center[3], radius[3];
    u8 gridMin[3], gridMax[3];
    const u32 *commands;
    const void *textures;
    int count;
    bool grid;
} SceneryBounds;

// Only static, validated streams can reuse a box. Bound the decoded positions
// rather than the full byte range, which can be much larger than the artwork.
static void Scenery_Measure(SceneryBounds *box, const struct ModelFrame *frame, const u32 *commands, int count)
{
    const u8 *stream = (const u8 *)frame + frame->vertexOffset;
    float low[3] = {32768,32768,32768}, high[3] = {-32768,-32768,-32768};
    memset(box->gridMin, 255, sizeof(box->gridMin));
    memset(box->gridMax, 0, sizeof(box->gridMax));
    for (int i=0; i<count; i++)
    {
        if (commands[i] & 0x04000000) { continue; }
        const SceneryPoint local = Scenery_Unpack(stream, frame);
        // Keep the true X/Y/Z range of the exporter's unrounded grid.
        const u8 packed[3] = {stream[0], stream[2], stream[1]};
        for (int axis = 0; axis < 3; ++axis)
        {
            if (packed[axis] < box->gridMin[axis]) { box->gridMin[axis] = packed[axis]; }
            if (packed[axis] > box->gridMax[axis]) { box->gridMax[axis] = packed[axis]; }
        }
        stream += 3;
        const float point[3] = {local.x, local.y, local.z};
        for (int axis=0; axis<3; axis++)
        {
            if (point[axis] < low[axis]) { low[axis]=point[axis]; }
            if (point[axis] > high[axis]) { high[axis]=point[axis]; }
        }
    }
    for (int axis=0; axis<3; axis++)
    {
        box->center[axis]=(high[axis]+low[axis])*.5f;
        box->radius[axis]=(high[axis]-low[axis])*.5f;
    }
    box->commands=commands;
    box->count=count;
    box->grid=false;
    box->textures=NULL;
}

enum { SCENE_LEFT=1, SCENE_RIGHT=2, SCENE_TOP=4, SCENE_BOTTOM=8, SCENE_BEHIND=16 };
static unsigned Scenery_Outside(const SceneryBounds *box, const MATRIX *matrix, const struct PushBuffer *pb, int shift)
{
    float center[3], radius[3];
    for (int row=0; row<3; row++)
    {
        float offset=0, reach=0;
        for (int axis=0; axis<3; axis++)
        {
            const float m=matrix->m[row][axis];
            offset+=m*box->center[axis];
            reach+=fabsf(m)*box->radius[axis];
        }
        center[row]=matrix->t[row]+offset/4096.f;
        // For a shared grid the retail MVP is only a conservative
        // culling proxy. Allow one Y step plus fixed-point rounding.
        radius[row]=reach/4096.f+(box->grid ? 10.f*(1<<shift) : 1.f);
    }
    const float farZ=center[2]+radius[2], nearZ=16.f*(1<<shift);
    if (farZ<nearZ) { return SCENE_BEHIND; }
    if (center[2]-radius[2]<=nearZ || pb->distanceToScreen_PREV<=0) { return 0; }
    // Pad by two pixels and use the farthest possible depth. Near-plane
    // crossings go through the regular polygon clipper.
    const float units=farZ/pb->distanceToScreen_PREV;
    const float w=units*(pb->rect.w*.5f+2.f), h=units*(pb->rect.h*.5f+2.f);
    unsigned result=0;
    if (center[0]+radius[0]<-w) { result|=SCENE_LEFT; }
    if (center[0]-radius[0]> w) { result|=SCENE_RIGHT; }
    if (center[1]+radius[1]<-h) { result|=SCENE_TOP; }
    if (center[1]-radius[1]> h) { result|=SCENE_BOTTOM; }
    return result;
}

// Test the actual box against the viewport planes in the same space as
// GridTransform. A rotated long strip need not occupy its entire camera-
// aligned box. The support corner maximises the signed distance to each
// plane. Keep a two-pixel border and a camera-space rounding allowance.
static unsigned Scenery_GridOutside(const SceneryBounds *box, const SceneryGrid *grid,
                                    const struct PushBuffer *pb, int shift)
{
    if (pb->distanceToScreen_PREV <= 0) { return 0; }
    const float base[] = {grid->base.x, grid->base.y, grid->base.z};
    float lo[3], hi[3];
    const float (*view)[3] = grid->view;
    float farZ = 0;
    for (int j = 0; j < 3; ++j)
    {
        lo[j] = base[j] + box->gridMin[j] * 7.9375f;
        hi[j] = base[j] + box->gridMax[j] * 7.9375f;
        farZ += view[2][j] * (view[2][j] < 0 ? lo[j] : hi[j]);
    }
    const float slack = (float)(1 << shift);
    if (farZ < 16.f * slack - slack) { return SCENE_BEHIND; }
    unsigned outside = 0;
    for (int axis = 0; axis < 2; ++axis)
    {
        const float extent = axis ? pb->rect.h : pb->rect.w;
        const float slope = (extent * .5f + 2.f) / pb->distanceToScreen_PREV;
        float left = 0, right = 0;
        for (int j = 0; j < 3; ++j)
        {
            const float z = view[2][j] * slope;
            const float a = z + view[axis][j], b = z - view[axis][j];
            left += a * (a < 0 ? lo[j] : hi[j]);
            right += b * (b < 0 ? lo[j] : hi[j]);
        }
        if (left < -slack) { outside |= axis ? SCENE_TOP : SCENE_LEFT; }
        if (right < -slack) { outside |= axis ? SCENE_BOTTOM : SCENE_RIGHT; }
    }
    return outside;
}

enum { SCENERY_POINT_COUNT = 131072 };
static SceneryPoint s_sceneryPoints[2][SCENERY_POINT_COUNT];
static u32 s_pointFrame, s_pointCursor;
typedef struct {
    const void *owner, *model, *frame;
    u32 generation, pointStart, pointCount;
    MATRIX matrix;
    struct PushBuffer projection;
    int projectionShift;
    SceneryGrid grid;
    SceneryBounds bounds;
    u32 mesh, epoch, meshPoints;
} SceneryHistory;
static SceneryHistory s_sceneryHistory[8192];

static NativeMeshData s_mesh;

const NativeMeshData *NativeScenery_Mesh(void) { return &s_mesh; }

void NativeScenery_SetMeshCapacity(u32 corners, u32 points)
{
    free(s_mesh.corners);
    free(s_mesh.points);
    s_mesh=(NativeMeshData){.epoch=s_mesh.epoch+1};
    if (!corners || !points) { return; }
    s_mesh.corners=calloc(corners,sizeof(*s_mesh.corners));
    s_mesh.points=malloc(points*sizeof(*s_mesh.points));
    if (!s_mesh.corners || !s_mesh.points)
    {
        free(s_mesh.corners);
        free(s_mesh.points);
        s_mesh.corners=NULL;
        s_mesh.points=NULL;
        return;
    }
    s_mesh.capacity=corners;
    s_mesh.pointCapacity=points;
}

// Only the immutable exporter stream can retain a topology. A gap in
// visibility never permits reusing a stale pointer after a track load.
// Recycle a full arena at the next update, never between two displays.
static u32 Scenery_MeshRange(SceneryHistory *history, u32 count, const struct InstDrawPerPlayer *draw,
                                const u32 *commands, const u32 *palette)
{
    if (!history || !s_mesh.capacity || count>UINT16_MAX) { return 0; }
    if (history->generation!=s_mesh.generation)
    {
        const bool discontinuity=history->generation!=s_mesh.generation+1;
        s_mesh.generation=history->generation;
        s_mesh.pointCount=0;
        s_mesh.transient=0;
        if (discontinuity || s_mesh.count>s_mesh.capacity*7/8)
        {
            ++s_mesh.epoch;
            s_mesh.count=0;
        }
    }
    if (count>s_mesh.pointCapacity-s_mesh.pointCount) { return 0; }
    if (history->epoch!=s_mesh.epoch || !history->mesh)
    {
        history->mesh=0;
        if (count>s_mesh.capacity-s_mesh.count-s_mesh.transient) { return 0; }
        history->mesh=s_mesh.count+1;
        history->epoch=s_mesh.epoch;
        NativeMeshCorner *out=s_mesh.corners+s_mesh.count;
        u32 slot[SCENERY_CACHE_SIZE]={0}, position=0;
        for (u32 i=0;i<count;i+=3)
        {
            const struct TextureLayout *tex=draw->ptrTexLayout[(commands[i]&0x1ffu)-1];
            const u8 *uv=(const u8 *)tex;
            const u32 mist=(tex->v3&0xf0)==0xd0 ? tex->u3|((u32)tex->v3<<8) : 0;
            for (int j=0;j<3;j++)
            {
                const u32 command=commands[i+j], index=(command>>16)&255;
                if (!(command&0x04000000)) { slot[index]=position++; }
                const u32 m=((mist>>(j*4))&15u)*17u;
                out[i+j].indexUV=(slot[index]<<16)|uv[4*j]|((u32)uv[4*j+1]<<8);
                out[i+j].colorMist=(palette[(command>>9)&127]&0xffffffu)|(m<<24);
            }
        }
        history->meshPoints=position;
        s_mesh.count+=count;
    }
    return history->mesh;
}

// Clipped and animated triangles use the tail of the same storage. Their
// attributes expire each update and never enter a retained mesh range.
bool NativeScenery_StreamFace(const NativeSceneryTriangle *triangle, u32 *mesh, u32 *points)
{
    if (s_mesh.generation!=NativePresentation_Generation() || !s_mesh.count ||
        s_mesh.pointCapacity-s_mesh.pointCount<3 ||
        s_mesh.capacity-s_mesh.count-s_mesh.transient<3) { return false; }
    const GrVertex *v=triangle->vertices;
    unsigned shift=0;
    while (shift<2 && v->sceneryDepth*(1<<shift)!=v->w) { ++shift; }
    for (int j=0;j<3;j++)
    {
        if (v[j].w<=0 || v[j].sceneryDepth*(1<<shift)!=v[j].w ||
            v[j].previousDepth*(1<<shift)!=v[j].previousW || v[j].tcx || v[j].tcy ||
            v[j].a!=255 || v[j].bright!=2) { return false; }
    }
    s_mesh.transient+=3;
    *mesh=s_mesh.capacity-s_mesh.transient+1;
    *points=s_mesh.pointCount|(shift<<24);
    for (unsigned j=0;j<3;j++)
    {
        const u32 rgb=v[j].r|((u32)v[j].g<<8)|((u32)v[j].b<<16);
        s_mesh.corners[*mesh-1+j]=(NativeMeshCorner){(j<<16)|v[j].u|((u32)v[j].v<<8),rgb};
        s_mesh.points[s_mesh.pointCount++]=(NativeMeshPoint){v[j].x,v[j].y,v[j].w,
            (float)(v[j].fogRGBA&65535),v[j].previousX,v[j].previousY,v[j].previousW,(float)(v[j].fogRGBA>>16)};
    }
    return true;
}

static inline bool Scenery_MatchesMesh(u32 mesh,
                                       const struct TextureLayout *texture, const u32 *commands,
                                       const u32 *palette)
{
    const u8 *uv=(const u8 *)texture;
    const NativeMeshCorner *attr=&s_mesh.corners[mesh-1];
    for (int j=0;j<3;j++)
    {
        u32 key=uv[j*4]|((u32)uv[j*4+1]<<8);
        if ((attr[j].indexUV&65535u)!=key || attr[j].colorMist!=(palette[(commands[j]>>9)&127]&0xffffffu)) { return false; }
    }
    return true;
}

static int Scenery_Validate(const struct InstDrawPerPlayer *draw, const u32 *commands, int maxCommands, unsigned mask)
{
    int count = 0;
    bool written[SCENERY_CACHE_SIZE] = {0};
    // Reject strips, animation, color-cache commands and unsupported textures
    // before writing any packets. The regular renderer remains the fallback.
    while (count < maxCommands && commands[count] != 0xffffffff)
    {
        const u32 command = commands[count];
        const int slot = (command >> 16) & 255;
        const u32 flags = command >> 24;
        if ((flags & ~4u) != (count % 3 == 0 ? 0x80u : 0u) || slot < 64 ||
            (command & mask) == 0 || !draw->ptrTexLayout[(command & mask)-1] ||
            ((flags & 4) && !written[slot])) { return 0; }
        written[slot] = true;
        count++;
    }
    if (count == 0 || count % 3 || commands[count] != 0xffffffff) { return 0; }
    return count;
}

static bool Scenery_DrawStream(struct InstDrawPerPlayer *draw, struct PrimMem *memory, const struct NativeSkyBlend *environment, bool racer, const struct Instance *inst, u32 (*shade)(u32, s16), const u8 *omit)
{
    if (!NATIVE_PGXP_TEXTURES_ACTIVE() || draw->ptrNextFrame || draw->ptrDeltaArray ||
        (draw->alphaScale != 0 && (!racer || !shade)) || !draw->ptrTexLayout || !draw->ptrCommandList ||
        !draw->ptrColorLayout || !draw->ptrCurrFrame) { return false; }
    const unsigned mask=racer ? 0xffffu : 0x1ffu;
    const int maxCommands=3*(racer ? 65535 : SCENERY_MAX_TRIANGLES);
    const int shift=racer ? 0 : draw->depthOffset[0];
    Platform_SceneryCheckpoint();
    const u32 *commands = (const u32 *)draw->ptrCommandList + 1;
    SceneryGrid grid={0}, previousGrid={0};
    const bool onGrid=!racer && Scenery_PrepareGrid(&grid,draw,inst,shift);
    bool priorGrid=false;
    int count=0;
    MATRIX previousMatrix=draw->mvp;
    SceneryHistory *writeHistory=NULL;
    SceneryHistory *meshHistory=NULL;
    const SceneryPoint *prior=NULL;
    SceneryPoint *current=NULL;
    u32 priorCount=0, position=0;
    bool previousValid=false;
    float previousScale=1.0f;
    struct PushBuffer previousProjection=*draw->pushBuffer;
    if (NativePresentation_Active())
    {
        const u32 generation=NativePresentation_Generation();
        const u32 hash=((u32)(uintptr_t)draw>>2)*2654435761u;
        SceneryHistory *history=NULL, *available=NULL;
        for (u32 i=0;i<16;i++)
        {
            SceneryHistory *slot=&s_sceneryHistory[((hash>>19)+i)&8191];
            if (slot->owner==draw && slot->model==draw->mh) { history=slot; break; }
            if (!available && slot->generation+1<generation) { available=slot; }
            if (!slot->owner) { break; }
        }
        if (!history) { history=available; }
        if (history)
        {
            if (history->owner==draw && history->model==draw->mh && history->generation+1==generation)
            {
                previousValid=true;
                if (history->pointCount && (history->frame==draw->ptrCurrFrame || racer || draw->mh->numAnimations))
                {
                    prior=&s_sceneryPoints[(generation-1)&1][history->pointStart];
                    priorCount=history->pointCount;
                }
                previousMatrix=history->matrix; previousProjection=history->projection;
                previousScale=(float)(1<<shift)/(float)(1<<history->projectionShift);
            }
            if (s_pointFrame != generation)
            {
                s_pointFrame=generation;
                s_pointCursor=0;
            }
            const int priorShift=history->projectionShift;
            const bool fixed = !racer && !draw->mh->numAnimations;
            const bool reuse = fixed && previousValid && history->frame==draw->ptrCurrFrame &&
                history->bounds.commands==commands && history->bounds.grid==onGrid;
            // Only the exporter's immutable terrain stream may skip a second
            // walk through every command. Never reuse across a load, frame gap
            // or layout change. Animated textures still read live UVs below.
            if (onGrid && reuse && history->bounds.textures==draw->ptrTexLayout)
            {
                count=history->bounds.count;
            }
            else
            {
                count=Scenery_Validate(draw,commands,maxCommands,mask);
                if (!count) { return false; }
            }
            if (!reuse || history->bounds.textures!=draw->ptrTexLayout) { history->mesh=0; }
            if (onGrid) { meshHistory=history; }
            priorGrid=previousValid && history->bounds.grid;
            if (priorGrid) { previousGrid=history->grid; }
            if (onGrid) { history->grid=grid; }
            if (!fixed) { history->bounds.commands=NULL; }
            else if (!reuse) { Scenery_Measure(&history->bounds,draw->ptrCurrFrame,commands,count); }
            history->bounds.grid=onGrid;
            history->bounds.textures=draw->ptrTexLayout;
            history->pointCount=0;
            history->frame=draw->ptrCurrFrame;
            if (s_pointCursor+(u32)count<=SCENERY_POINT_COUNT)
            {
                current=&s_sceneryPoints[generation&1][s_pointCursor];
                history->pointStart=s_pointCursor;
                writeHistory=history;
            }
            history->owner=draw; history->model=draw->mh; history->generation=generation;
            history->matrix=draw->mvp; history->projection=*draw->pushBuffer;
            history->projectionShift=shift;
            if (fixed)
            {
                // A skipped batch still records this matrix for re-entry. Its
                // two images must be beyond the same edge before we drop it.
                const bool gridBounds = onGrid && (!previousValid || (priorGrid && reuse));
                const unsigned outside = gridBounds ?
                    Scenery_GridOutside(&history->bounds, &grid, draw->pushBuffer, shift) :
                    Scenery_Outside(&history->bounds, &draw->mvp, draw->pushBuffer, shift);
                if (outside)
                {
                    if (!previousValid) { return true; }
                    const unsigned previousOutside = gridBounds ?
                        Scenery_GridOutside(&history->bounds, &previousGrid, &previousProjection, priorShift) :
                        Scenery_Outside(&history->bounds, &previousMatrix, &previousProjection, priorShift);
                    if (outside & previousOutside) { return true; }
                }
            }
        }
    }
    if (!count)
    {
        count=Scenery_Validate(draw,commands,maxCommands,mask);
        if (!count) { return false; }
    }
    SceneryCorner cache[SCENERY_CACHE_SIZE];
    const bool interpolate=NativePresentation_Active();
    const u8 *stream = (const u8 *)draw->ptrCurrFrame + draw->ptrCurrFrame->vertexOffset;
    const u32 *palette = (const u32 *)draw->ptrColorLayout;
    const u32 racerColor = !racer ? 0 : draw->alphaScale ? shade(palette[0],draw->alphaScale) : palette[0];
    const float nearZ = 16.0f * (1 << shift);
    const float inverseScale=1.f/(1<<shift);
    const float fogStart=environment->fog.start*(1<<shift);
    const u32 mesh=environment->tint==0xffffffu ? Scenery_MeshRange(meshHistory,count,draw,commands,palette) : 0;
    const u32 pointBase=s_mesh.pointCount;
    // The validated static command list has already been translated
    // to position indices. Transform its source points linearly, once.
    static SceneryCorner indexed[3*SCENERY_MAX_TRIANGLES];
    if (mesh)
    {
        position=meshHistory->meshPoints;
        s_mesh.pointCount+=position;
        const bool fogEnabled=environment->fog.end>environment->fog.start;
        for (u32 n=0;n<position;++n,stream+=3)
        {
            SceneryCorner *corner=&indexed[n];
            const SceneryPoint point=Scenery_GridTransform(stream,&grid);
            if (current) { current[n]=point; }
            SceneryPoint prev=point;
            if (n<priorCount) { prev=prior[n]; }
            else if (previousValid)
            {
                prev=priorGrid ? Scenery_GridTransform(stream,&previousGrid) :
                    Scenery_Transform(stream,draw->ptrCurrFrame,&previousMatrix);
            }
            corner->point=point;
            corner->previous=(SceneryPoint){prev.x*previousScale,prev.y*previousScale,prev.z*previousScale};
            corner->screen=Scenery_ProjectPair(&point,&corner->previous,draw->pushBuffer,&previousProjection,nearZ,interpolate);
            const SceneryProjection *p=&corner->screen;
            const u32 fog=fogEnabled ? Scenery_DistanceFog(point.x,point.z,environment,fogStart*fogStart,inverseScale) : 0;
            corner->fog=fog;
            corner->fogReady=true;
            s_mesh.points[pointBase+n]=(NativeMeshPoint){
                p->x,p->y,point.z,(float)(fog&65535),p->oldX,p->oldY,p->oldZ,(float)(fog>>16)};
        }
    }
    for (int i = 0; i < count; i += 3)
    {
        SceneryCorner *corners[3], saved[2];
        if (mesh)
        {
            const NativeMeshCorner *indices=&s_mesh.corners[mesh-1+i];
            for (int j=0;j<3;j++) { corners[j]=&indexed[indices[j].indexUV>>16]; }
        }
        else
        {
            for (int j = 0; j < 3; j++)
            {
                const u32 command = commands[i+j];
                SceneryCorner *corner=&cache[(command>>16)&255];
                if (!(command & 0x04000000))
                {
                    // A stream may rewrite a slot within this face. Keep the
                    // earlier corner stable until we have emitted all three.
                    if (j>0 && corners[0]==corner) { saved[0]=*corner; corners[0]=&saved[0]; }
                    if (j>1 && corners[1]==corner) { saved[1]=*corner; corners[1]=&saved[1]; }
                    const SceneryPoint point=onGrid ? Scenery_GridTransform(stream,&grid) :
                        Scenery_Transform(stream,draw->ptrCurrFrame,&draw->mvp);
                    if (current) { current[position]=point; }
                    SceneryPoint prev=point;
                    if (position<priorCount) { prev=prior[position]; }
                    else if (previousValid)
                    {
                        prev=priorGrid ? Scenery_GridTransform(stream,&previousGrid) :
                            Scenery_Transform(stream,draw->ptrCurrFrame,&previousMatrix);
                    }
                    position++;
                    corner->point=point;
                    corner->previous=(SceneryPoint){prev.x*previousScale,prev.y*previousScale,prev.z*previousScale};
                    corner->screen=Scenery_ProjectPair(&point,&corner->previous,draw->pushBuffer,&previousProjection,nearZ,interpolate);
                    corner->fog=0;
                    corner->fogReady=false;
                    stream += 3;
                }
                corners[j]=corner;
            }
        }
        // Still consume all vertices. Later faces can share their cache slots.
        if (omit && omit[i+2]) { continue; }
        if (corners[0]->screen.outside & corners[1]->screen.outside & corners[2]->screen.outside) { continue; }
        const float az=corners[0]->point.z, bz=corners[1]->point.z, cz=corners[2]->point.z;
        if (az<nearZ && bz<nearZ && cz<nearZ) { continue; }
        const bool inFront=az>=nearZ && bz>=nearZ && cz>=nearZ;
        const struct TextureLayout *texture=draw->ptrTexLayout[(commands[i]&mask)-1];
        if (inFront && (racer || (texture->v3!=0xec && texture->v3!=0xed)))
        {
            // For ordinary resident faces only the OT depth and coverage
            // query need CPU values. Keep mutable layouts on the full path.
            if (mesh && (texture->v3&0xf0)!=0xd0 &&
                Scenery_MatchesMesh(mesh+i,texture,commands+i,palette))
            {
                NativeSceneryTriangle *out=Scenery_BeginTriangle(memory,texture,false);
                if (!out) { return true; }
                out->mesh=mesh+i;
                out->points=pointBase|((u32)shift<<24);
                const u8 *uv=(const u8 *)texture;
                for (int j=0;j<3;j++)
                {
                    GrVertex *v=&out->vertices[j];
                    v->w=corners[j]->point.z;
                    v->u=uv[j*4]; v->v=uv[j*4+1];
                    v->tcx=v->tcy=0;
                }
                Scenery_LinkTriangle(draw,memory,out);
            }
            else if (!Scenery_SubmitPacked(draw,memory,corners,texture,commands+i,palette,environment,
                                          racer,racerColor,inverseScale,fogStart*fogStart)) { return true; }
            continue;
        }
        SceneryVertex triangle[3]={Scenery_Expand(corners[0]),Scenery_Expand(corners[1]),Scenery_Expand(corners[2])}, clipped[4];
        const u8 *uv=(const u8 *)texture;
        for (int j=0; j<3; j++)
        {
            const u32 command=commands[i+j];
            const u32 color = racer ? racerColor : palette[(command >> 9) & 127];
            triangle[j].r = color & 255; triangle[j].g = (color >> 8) & 255; triangle[j].b = (color >> 16) & 255;
            triangle[j].u = uv[j*4]; triangle[j].v = uv[j*4+1];
        }
        // Unused fourth UV pair of static triangles, three 4-bit fog weights.
        if (!racer && (texture->v3 & 0xf0)==0xd0)
        {
            const unsigned code=texture->u3|((unsigned)texture->v3<<8);
            for (int j=0; j<3; j++) { triangle[j].mist=(float)(((code>>(j*4))&15u)*17u); }
        }
        // A 128x128 sheet contains 16 flame frames. Host UV units
        // address four pixels, so each cell spans eight logical units.
        if (!racer && texture->v3==0xec && texture->u3<16)
        {
            const unsigned cell=(s_flameFrame+texture->u3)&15u;
            for (int j=0;j<3;j++)
            {
                triangle[j].u+=(cell&3)*8;
                triangle[j].v+=(cell>>2)*8;
            }
        }
        if (!racer && texture->v3==0xed && texture->u3>0 && texture->u3<SCENE_EFFECT_COUNT)
        {
            const SceneryEffect fx=s_effects[texture->u3];
            for (int j=0;j<3;j++)
            {
                SceneryVertex *p=&triangle[j];
                if (texture->u3<=SCENE_FOAM)
                {
                    // One spare tile in each direction keeps offsets in bounds.
                    p->u+=fx.u;
                    p->v+=fx.v;
                }
                p->r=fminf(255,p->r*fx.r);
                p->g=fminf(255,p->g*fx.g);
                p->b=fminf(255,p->b*fx.b);
            }
        }
        if (inFront)
        {
            const SceneryProjection projected[3]={corners[0]->screen,corners[1]->screen,corners[2]->screen};
            if (!Scenery_Submit(draw,memory,&triangle[0],&triangle[1],&triangle[2],texture,projected,environment)) { return true; }
            continue;
        }
        const int n = Scenery_ClipNear(triangle, clipped, nearZ);
        for (int j = 1; j+1 < n; j++)
        {
            if (!Scenery_Emit(draw, memory, &clipped[0], &clipped[j], &clipped[j+1], texture, &previousProjection, environment)) { return true; }
        }
    }
    if (writeHistory)
    {
        writeHistory->pointCount=position;
        s_pointCursor+=position;
    }
    return true;
}

bool NativeScenery_Draw(struct InstDrawPerPlayer *draw, struct PrimMem *memory, const struct NativeSkyBlend *environment, const struct Instance *inst)
{
    if (!(draw->mh->flags & NATIVE_MODEL_WORLD_SCENERY) || (draw->mh->flags & NATIVE_MODEL_TEXTURE_INDEX16) ||
        draw->depthOffset[0]<0 || draw->depthOffset[0]>2) { return false; }
    return Scenery_DrawStream(draw,memory,environment,false,inst,NULL,NULL);
}

bool NativeScenery_DrawRacer(struct InstDrawPerPlayer *draw, struct PrimMem *memory, const struct NativeSkyBlend *environment, u32 (*shade)(u32, s16), const u8 *omit)
{
    if (!(draw->mh->flags & NATIVE_MODEL_TEXTURE_INDEX16) || (draw->mh->flags & NATIVE_MODEL_WORLD_SCENERY) ||
        !draw->otRangeNormal || draw->depthOffset[1]<draw->depthOffset[0]) { return false; }
    return Scenery_DrawStream(draw,memory,environment,true,NULL,shade,omit);
}
