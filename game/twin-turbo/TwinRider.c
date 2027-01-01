// Low-poly accessory in the same local space as a racing model. A single
// bracket mounts to the kart. It has no independent physics or collision proxy.
typedef struct
{
    PreviewPoint vertex[TWIN_RIG_POINTS];
    PreviewFace face[TWIN_RIG_FACES];
    int points,faces;
} TwinRig;
static u32 Twin_Shade(u32 rgb,int light)
{
    unsigned r=(rgb>>16)&255,g=(rgb>>8)&255,b=rgb&255;
    return r*light/256 | ((g*light/256)<<8) | ((b*light/256)<<16);
}
static void Twin_Box(TwinRig *rig,float x,float y,float z,float w,float h,float d,u32 paint)
{
    static const u8 sides[][5]={{0,1,3,2,192},{4,6,7,5,211},{0,2,6,4,167},
        {1,5,7,3,208},{2,3,7,6,255},{0,4,5,1,119}};
    const int first=rig->points;
    if (first+8>len(rig->vertex) || rig->faces+12>len(rig->face)) { return; }
    for (int k=0;k<8;k++)
    {
        rig->vertex[rig->points++]=(PreviewPoint){x+(k&1?.5f:-.5f)*w,y+(k&2?.5f:-.5f)*h,z+(k&4?.5f:-.5f)*d};
    }
    for (int k=0;k<len(sides);k++)
    {
        const u8 *face=sides[k];
        for (int j=0;j<2;j++)
        {
            PreviewFace *triangle=&rig->face[rig->faces++];
            triangle->key=0;
            triangle->solid=true;
            for (int corner=0;corner<3;corner++)
            {
                triangle->corner[corner]=(PreviewCorner){.vertex=first+face[corner ? j+corner : 0],
                    .color=Twin_Shade(paint,face[4])};
            }
        }
    }
}

// A rigid part between two local anchors.
static void Twin_Rod(TwinRig *rig,PreviewPoint a,PreviewPoint b,float edge,u32 paint)
{
    float x=b.x-a.x,y=b.y-a.y,z=b.z-a.z;
    const float span=sqrtf(x*x+z*z), length=sqrtf(span*span+y*y);
    if (span<.001f) { return; }
    int base=rig->points;
    Twin_Box(rig,0,0,0,edge,edge,length,paint);
    const float c=z/span,s=x/span;
    const float rise=y/length,run=span/length;
    for (int i=base;i<rig->points;i++)
    {
        PreviewPoint v=rig->vertex[i];
        float distance=v.z*run-v.y*rise;
        rig->vertex[i]=(PreviewPoint){(a.x+b.x)*.5f+c*v.x+s*distance,
            (a.y+b.y)*.5f+run*v.y+rise*v.z,(a.z+b.z)*.5f-s*v.x+c*distance};
    }
}

typedef struct
{
    float z,yaw,lift,body;
} TwinMount;

static TwinMount Twin_Placement(const TwinTeam *t)
{
    const TwinBase base=Twin_Base();
    int pivot=t->pivot;
    if (t->look.steady)
    {
        const struct Driver *d=GAME_TRACKER->drivers[0];
        if (d) { pivot=TwinRules_LookPivot(&t->look,pivot,d->angle-t->lastYaw); }
    }
    return (TwinMount){
        .z=base.pivot*.001f,
        .lift=base.lift*.001f,
        .body=base.body*.001f,
        .yaw=pivot*(6.2831853f/4096.f)
    };
}

// The body and seat share the centreline even when the axle stays forward.
// The swivel rotates only its grip, seat and footrest. Bodywork, tyres,
// lights, pipes and the front of the kart always stay with the chassis.
static void Twin_Mesh(TwinRig *rig,const TwinMesh *mesh,u32 key,float z,float lift,float yaw)
{
    const int first=rig->points;
    if (first+mesh->pointCount>len(rig->vertex) || rig->faces+mesh->faceCount>len(rig->face)) { return; }
    const float c=cosf(yaw),s=sinf(yaw);
    for (int j=0;j<mesh->pointCount;j++)
    {
        const TwinPoint *v=&mesh->points[j];
        float y=lift+v->y*.001f;
        rig->vertex[rig->points++]=(PreviewPoint){(v->x*c+v->z*s)*.001f,y,z+(v->z*c-v->x*s)*.001f};
    }
    for (int j=0;j<mesh->faceCount;j++)
    {
        PreviewFace *f=&rig->face[rig->faces++];
        *f=mesh->faces[j];
        f->key=key;
        for (int k=0;k<3;k++) { f->corner[k].vertex+=first; }
    }
}

// The authored barrel mouths reach .976 metres. The tracer starts at
// the front of the flash in the same coordinate system as the rider.
#define TWIN_GUN_X (-.607f)
#define TWIN_GUN_Y (.085f)
#define TWIN_GUN_Z (1.045f)

// Rotate the housing, barrels, muzzle flash and tracer about the same grip.
// Recoil is cosmetic and must not let a shot clear a wall beside the kart.
typedef struct { float c,s; } TwinGunTilt;
static TwinGunTilt Twin_GunTilt(const TwinTeam *team)
{
    int angle=team->look.elevation;
    return (TwinGunTilt){MATH_Cos(angle)/4096.f,MATH_Sin(angle)/4096.f};
}
static PreviewPoint Twin_TiltPoint(TwinGunTilt tilt,float x,float y,float z)
{
    return (PreviewPoint){x,y*tilt.c+z*tilt.s,z*tilt.c-y*tilt.s};
}

// Use the kart's actual local-to-world transform for the tracer, including
// the raised deck, the rider hand height, rear aim and hills.
Vec3 Twin_MuzzlePoint(const struct Driver *d)
{
    const TwinTeam *team=&g_twin.teams[d->driverID];
    const TwinMount mount=Twin_Placement(team);
    const PreviewPoint tip=Twin_TiltPoint(Twin_GunTilt(team),TWIN_GUN_X,0,TWIN_GUN_Z);
    const float c=cosf(mount.yaw),s=sinf(mount.yaw);
    const struct Instance *inst=d->instSelf;
    const int x=(int)((tip.x*c+tip.z*s)*inst->scale.x/16.f);
    const int z=(int)((mount.z+tip.z*c-tip.x*s)*inst->scale.z/16.f);
    const int y=(int)((mount.lift+s_twinActors[d->driverID].gripHeight+TWIN_GUN_Y+tip.y)*inst->scale.y/16.f);
    const MATRIX *m=&inst->matrix;
    int p[3];
    for (int i=0;i<3;i++)
    {
        p[i]=m->t[i]+((m->m[i][0]*x+m->m[i][1]*y+m->m[i][2]*z)>>12);
    }
    return (Vec3){p[0],p[1],p[2]};
}
static void Twin_Flash(TwinRig *rig,const TwinTeam *team)
{
    // A small 8-triangle star with a hot centre, like the kart's exhaust.
    if (rig->points+9>len(rig->vertex) || rig->faces+8>len(rig->face)) { return; }
    const int start=rig->points;
    const float size=team->muzzle>64?.215f:.139f;
    rig->vertex[rig->points++]=(PreviewPoint){0,0,1.29f};
    for (int i=0;i<8;i++)
    {
        const int angle=i*512+team->bullets*211;
        const float radius=(i&1)?size*.31f:size;
        rig->vertex[rig->points++]=(PreviewPoint){MATH_Sin(angle)*radius/4096.f,MATH_Cos(angle)*radius/4096.f,
                                              (i&1)?1.055f:.954f};
        rig->face[rig->faces++]=(PreviewFace){.corner={
            {.vertex=start,.color=Twin_Shade(0xffffe0,255)},
            {.vertex=start+i+1,.color=Twin_Shade(i&1?0xfff53e:0xff7610,255)},
            {.vertex=start+1+((i+1)&7),.color=Twin_Shade(i&1?0xff7610:0xfff53e,255)}}};
    }
}

static void Twin_MountGun(TwinRig *rig,const TwinTeam *team,TwinMount mount,const TwinActor *actor)
{
    const int first=rig->points;
    const float kick=team->muzzle*.00069f;
    Twin_Mesh(rig,&s_twinGunMount,actor->kartKey,0,0,0);
    const int rotor=rig->points;
    Twin_Mesh(rig,&s_twinGunRotor,actor->kartKey,0,0,0);
    if (team->muzzle>TWIN_RATE/3) { Twin_Flash(rig,team); }
    const float roll=(team->bullets*1.17f-team->muzzle*.0122f);
    const float cs=cosf(roll),sn=sinf(roll);
    const TwinGunTilt tilt=Twin_GunTilt(team);
    const float c=cosf(mount.yaw),s=sinf(mount.yaw);
    for (int i=first;i<rig->points;i++)
    {
        const PreviewPoint v=rig->vertex[i];
        const float x=TWIN_GUN_X+(i>=rotor?v.x*cs+v.y*sn:v.x);
        const float y=i>=rotor?v.y*cs-v.x*sn:v.y;
        const PreviewPoint pt=Twin_TiltPoint(tilt,x,y,v.z-(i>=rotor?kick:0));
        rig->vertex[i]=(PreviewPoint){pt.x*c+pt.z*s,mount.lift+actor->gripHeight+TWIN_GUN_Y+pt.y,
                                      mount.z+pt.z*c-pt.x*s};
    }
}

#include "TwinWrench.c"

static void Twin_BuildRig(TwinRig *rig,const TwinTeam *team,const TwinActor *a,TwinMount m,bool inspect)
{
    const TwinMeter *meter=&team->meter;
    const u32 trim=0xffb125;
    const float z=m.z;
    if (inspect) { Twin_Mesh(rig,&s_twinNose,a->kartKey,0,0,0); }
    const int lamps=rig->faces;
    Twin_Mesh(rig,&s_twinBodies[g_twin.body],a->kartKey,m.body,0,0);
    // Every tail begins with the three pairs of lens triangles. Their
    // positions are part of the shell, even when viewing the empty kart.
    const u32 lit=meter->recovering ? 0xff6538 : meter->correct ? 0x61ff89 : trim;
    for (int i=0;i<3;i++)
    {
        const u32 color=i*TWIN_MAX_HP<3*meter->hp ? lit : 0x6e2934;
        for (int j=0;j<2;j++)
        {
            PreviewFace *lens=&rig->face[lamps+2*i+j];
            lens->key=0;
            for (int k=0;k<3;k++)
            {
                PreviewCorner *c=&lens->corner[k];
                c->u=c->v=0;
                c->color=Twin_Shade(color,k+j>=2?255:169);
            }
        }
    }
    int seatStart=rig->points;
    Twin_Mesh(rig,&s_twinSeat,a->kartKey,z,m.lift,m.yaw);
    // The grab bar is the last part of the chair, in front of the cushion.
    // Lift its upper ends to meet the original hand position as a rigid pair.
    for (int j=seatStart;j<rig->points;j++)
    {
        const TwinPoint *v=&s_twinSeat.points[j-seatStart];
        if (v->z>490 && v->y>450) { rig->vertex[j].y+=a->gripHeight-.635f; }
    }
    Twin_MountGun(rig,team,m,a);
    if (!inspect && meter->patchTime) { Twin_RepairTool(rig,m,meter->patchTime,team->repairSide,a->kartKey); }
}

// Rest is already fitted by the driver importer. Use one rigid transform for
// every vertex, including tails, hands and legs. No height-dependent bending.
static void Twin_Seat(TwinActor *a,TwinMount mount,int lean)
{
    struct PodiumPreview *p=a->model;
    const float c=cosf(mount.yaw),s=sinf(mount.yaw);
    const float bank=lean*(.082f/1024.f);
    const float cx=cosf(bank),sx=sinf(bank);
    for (int i=0;i<p->vertexCount;i++)
    {
        const PreviewPoint v=p->pose[0][i];
        float x=v.x*c+v.z*s;
        p->screen[i]=(PreviewPoint){x*cx-v.y*sx,mount.lift+v.y*cx+x*sx,mount.z+v.z*c-v.x*s};
    }
}

int Twin_Slot(const struct Instance *inst)
{
    const struct GameTracker *g=GAME_TRACKER;
    const int count=g_twin.garage ? 1 : len(g->drivers);
    for (int i=0;i<count;i++)
    {
        if (g->drivers[i] && g->drivers[i]->instSelf==inst) { return i; }
    }
    return -1;
}

// In water the engine splits the model and view matrices to draw reflections.
// Keep the composed projection used to project the parent kart, per viewport.
void Twin_SaveProjection(const struct Instance *inst,const struct InstDrawPerPlayer *draw,const MATRIX *projection)
{
    const int i=Twin_Slot(inst);
    if (i<0) { return; }
    const int view=draw->pushBuffer==&GAME_TRACKER->pushBuffer[1] ? 1 : 0;
    s_twinActors[i].projection[view]=*projection;
    s_twinActors[i].projected[view]=draw;
}

void Twin_DrawAttachment(int i,struct InstDrawPerPlayer *draw,struct PrimMem *mem,
                         const struct NativeSkyBlend *environment)
{
    if (!g_twin.racing && !g_twin.garage) { return; }
    if (i>=0)
    {
        TwinActor *a=&s_twinActors[i];
        struct PodiumPreview *p=a->model;
        if (!p) { return; }
        TwinTeam *team=&g_twin.teams[i];
        const TwinMount mount=Twin_Placement(team);
        const bool inspect=g_twin.garage && g_twin.inspect;
        const int view=draw->pushBuffer==&GAME_TRACKER->pushBuffer[1] ? 1 : 0;
        struct InstDrawPerPlayer attachment;
        if (a->projected[view]==draw)
        {
            attachment=*draw;
            attachment.mvp=a->projection[view];
            draw=&attachment;
        }
        TwinRig rig;
        rig.points=rig.faces=0;
        Twin_BuildRig(&rig,team,a,mount,inspect);
        // The muzzle and wrench have different topology. Never interpolate
        // a newly deployed tool against stale vertices from the other part.
        if (a->rigCount[view]!=rig.points)
        {
            a->rigCount[view]=rig.points;
            a->rigHistory[view].width=0;
        }
        NativeScenery_Attach(draw,mem,rig.vertex,rig.points,rig.face,rig.faces,a->kartKey,&a->rigHistory[view],environment);
        if (!inspect)
        {
            Twin_Seat(a,mount,g_twin.racing?team->lean:0);
            NativeScenery_Attach(draw,mem,p->screen,p->vertexCount,p->faces,p->faceCount,a->kartKey,&a->history[view],environment);
        }
        return;
    }
}
