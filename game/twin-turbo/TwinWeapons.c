// Shared by the human and automated seats. Game-space positions use
// the native track coordinates, including the shift out of vehicle physics.
enum
{
    TWIN_RANGE=2688, TWIN_RADIUS=83, TWIN_AIM_HEIGHT=88, TWIN_BLAST_RADIUS=265,
    TWIN_SHORT_LOB=650, TWIN_LONG_LOB=2360,
    TWIN_THROW_MAX=TWIN_SECOND, TWIN_ARC_PERIOD=42, TWIN_MINE_LIFE=12*TWIN_SECOND
};

static Vec3 Twin_Offset(Vec3 pos,int yaw,int forward,int side,int height)
{
    const int x=MATH_Sin(yaw),z=MATH_Cos(yaw);
    pos.x+=(x*forward-z*side)>>12;
    pos.z+=(z*forward+x*side)>>12;
    pos.y+=height;
    return pos;
}
static bool Twin_Rival(const struct Driver *self,const struct Driver *other)
{
    return other && other!=self && other->instSelf && other->kartState!=KS_MASK_GRABBED &&
        !(other->instSelf->flags&HIDE_MODEL) && !(other->actionsFlagSet&ACTION_RACE_FINISHED);
}
bool Twin_Visible(const struct Driver *self,const struct Driver *other)
{
    if (!Twin_Rival(self,other) || other->invisibleTimer>0) { return false; }
    const Vec3 a=VehAI_Position(self), b=VehAI_Position(other);
    if (s_aiWorldSmokeCount && VehAIWorld_SmokeHides(self,b)) { return false; }
    return VehAIWorld_ClearShot(a,b) && VehAIWorld_ClearShot(b,a);
}
static bool Twin_Trace(Vec3 from,Vec3 to,Vec3 *result)
{
    struct ScratchpadStruct hit;
    if (!VehAIWorld_InBounds(from) || !VehAIWorld_InBounds(to))
    {
        *result=from;
        return true;
    }
    if (VehAIWorld_Probe(from,to,QUADBLOCK_FLAG_GROUND|QUADBLOCK_FLAG_COLLISION_SURFACE,&hit))
    {
        const SVec3 point=hit.Union.QuadBlockColl.hitPos;
        *result=(Vec3){point.x,point.y,point.z};
        return true;
    }
    *result=to;
    return false;
}

// The local gun and camera share a ray. A target within the kart-width
// allowance changes the hit indication without moving the player's view.
// Automated riders keep their existing horizontal aim and hill compensation.
static int Twin_Sight(const struct Driver *d,TwinTeam *team,bool manual)
{
    const TwinAimLine line=Twin_AimLine(d,team);
    const Vec3 pos=VehAI_Position(d);
    const Vec3 base=Twin_Offset(pos,line.yaw,0,0,TWIN_AIM_HEIGHT);
    int best=-1, range=TWIN_RANGE;
    for (int i=0;i<len(GAME_TRACKER->drivers);i++)
    {
        const struct Driver *r=GAME_TRACKER->drivers[i];
        if (!Twin_Rival(d,r)) { continue; }
        Vec3 p=VehAI_Position(r);
        const int x=p.x-pos.x,z=p.z-pos.z;
        const int along=(line.step.x*x+line.step.z*z)>>12;
        const int lateral=abs((line.step.x*z-line.step.z*x)>>12);
        if (along<32 || along>range || lateral>TWIN_RADIUS+along/65) { continue; }
        if (manual)
        {
            const int height=line.origin.y+line.step.y*along/4096;
            if (abs(p.y+TWIN_AIM_HEIGHT-height)>TWIN_RADIUS+along/65) { continue; }
        }
        else if (abs(p.y-pos.y)>160+along/3) { continue; }
        if (!Twin_Visible(d,r)) { continue; }
        best=i;
        range=along;
        team->sight=p;
        team->sight.y+=TWIN_AIM_HEIGHT;
    }
    if (manual)
    {
        const Vec3 end=Twin_AimPoint(&line,range);
        if (Twin_Trace(line.origin,end,&team->sight)) { best=-1; }
    }
    else if (best<0)
    {
        const Vec3 end=Twin_Offset(base,line.yaw,TWIN_RANGE,0,0);
        Twin_Trace(base,end,&team->sight);
    }
    // A narrow door can clear the camera but cover the side-mounted barrel.
    const Vec3 muzzle=Twin_MuzzlePoint(d);
    Vec3 clip;
    if (Twin_Trace(base,muzzle,&clip) || Twin_Trace(muzzle,team->sight,&clip))
    {
        team->sight=clip;
        return -1;
    }
    return best;
}

// Short one-shots already in the disc sound bank. Use a separate sample
// for each role so a new round never cuts off confirmation of the last one.
// Recycle a repeat within ten frames. Engine, item and boost voices stay free.
enum
{
    TWIN_SFX_SHOT=0x10, TWIN_SFX_DISTANT=0x15, TWIN_SFX_HIT=0x63,
    TWIN_SFX_ARMOUR=0x3c, TWIN_SFX_SHIELD=0x6f, TWIN_SFX_TOOL=0x02
};
static void Twin_Sfx(int cue,int pan,int pitch,int volume)
{
    OtherFX_Play_LowLevel(cue,1,HowlSfx_Pack(pan,pitch,volume,0));
}
static int Twin_Pan(int worldAngle,const struct Driver *local)
{
    int yaw=local->angle;
    if (g_twin.crew==TWIN_RIDE) { yaw+=g_twin.teams[0].pivot; }
    return HOWL_SFX_LR_CENTER-(MATH_Sin(worldAngle-yaw)*72>>12);
}
void Twin_Impact(struct Driver *d,const struct Driver *attacker,bool gun,bool blocked)
{
    TwinTeam *victim=&g_twin.teams[d->driverID];
    victim->blocked=blocked;
    victim->impact=TWIN_SECOND*3/10;
    victim->directed=attacker && attacker!=d;
    if (victim->directed)
    {
        const Vec3 a=VehAI_Position(attacker),p=VehAI_Position(d);
        victim->hitBearing=ratan2(a.x-p.x,a.z-p.z);
    }
    if (!d->driverID && !victim->hitAudio && (gun || blocked))
    {
        const int pan=victim->directed?Twin_Pan(victim->hitBearing,d):HOWL_SFX_LR_CENTER;
        Twin_Sfx(blocked?TWIN_SFX_SHIELD:TWIN_SFX_ARMOUR,pan,blocked?167:148,blocked?130:138);
        victim->hitAudio=TWIN_SECOND/6;
    }
    if (gun && attacker)
    {
        TwinTeam *source=&g_twin.teams[attacker->driverID];
        source->shotHit=true;
        source->shotBlocked=blocked;
        source->meter.hitMark=TWIN_SECOND*3/20;
        if (!attacker->driverID && !source->pingAudio)
        {
            Twin_Sfx(blocked?TWIN_SFX_SHIELD:TWIN_SFX_HIT,HOWL_SFX_LR_CENTER,blocked?205:155,blocked?96:85);
            source->pingAudio=TWIN_SECOND/6;
        }
    }
}
static void Twin_Gun(struct Driver *d,TwinTeam *t)
{
    TwinMeter *m=&t->meter;
    t->bullets++;
    if (m->burstLeft==TWIN_BURST_SIZE-1) { ++t->bursts; }
    if (m->overheat) { ++t->overheats; }
    t->muzzle=TWIN_RATE;
    t->shotHit=false;
    t->traceStart=Twin_MuzzlePoint(d);
    t->traceEnd=t->sight;
    if (t->target>=0)
    {
        struct Driver *victim=GAME_TRACKER->drivers[t->target];
        // Geometric contact can still be absorbed, capped or ignored during recovery.
        const Vec3 a=VehAI_Position(d),b=VehAI_Position(victim);
        const int x=b.x-a.x,z=b.z-a.z;
        ++t->contacts;
        if (x*x+z*z<(TWIN_RANGE/3)*(TWIN_RANGE/3)) { ++t->closeContacts; }
        if (t->aiTarget>=0 && t->target!=t->aiTarget) { ++t->strayContacts; }
        const int count=TwinRules_RoundDamage(m,t->target);
        Twin_ItemHit(victim,2,d,VEH_PICK_REASON_BOMB,count==1?TWIN_BULLET:TWIN_ACCURATE_ROUND);
    }
    if (!d->driverID)
    {
        static const int pitches[TWIN_BURST_SIZE]={188,202,193,183,197,191};
        Twin_Sfx(TWIN_SFX_SHOT,HOWL_SFX_LR_CENTER,pitches[m->burstLeft],m->burstLeft==5?177:141);
    }
    else if (!g_twin.nearAudio)
    {
        // Only a nearby attacker gets a quieter, panned rattle. At most one
        // such voice for the whole field, however many crews are firing.
        const struct Driver *local=GAME_TRACKER->drivers[0];
        if (!local || local->actionsFlagSet&ACTION_RACE_FINISHED) { return; }
        const Vec3 a=VehAI_Position(d),p=VehAI_Position(local);
        const int x=a.x-p.x,z=a.z-p.z;
        if (abs(x)<1000 && abs(z)<1000 && x*x+z*z<1000000 && Twin_Visible(local,d))
        {
            Twin_Sfx(TWIN_SFX_DISTANT,Twin_Pan(ratan2(x,z),local),162,65-(x*x+z*z)/25000);
            g_twin.nearAudio=TWIN_SECOND/7;
        }
    }
}

typedef struct
{
    struct MineWeapon mine;
    int lifetime;
} TwinMine;
CTR_STATIC_ASSERT(sizeof(TwinMine)<=THREAD_MEDIUM_STACK_SIZE-sizeof(struct Item));
static void Twin_MineTick(struct Thread *thread)
{
    TwinMine *trap=thread->object;
    trap->lifetime-=GAME_TRACKER->elapsedTimeMS;
    if (trap->lifetime<=0 || trap->mine.boolDestroyed)
    {
        RB_MinePool_Remove(&trap->mine);
        thread->flags|=THREAD_FLAG_DEAD;
        return;
    }
    RB_GenericMine_ThTick(thread);
}
bool Twin_IsMine(const struct Thread *thread)
{
    return g_twin.racing && thread && thread->funcThTick==Twin_MineTick;
}
static bool Twin_Deploy(struct Driver *d)
{
    const Vec3 a=VehAI_Position(d);
    Vec3 p=Twin_Offset(a,d->angle,-180,0,0);
    if (!VehAIWorld_ClearShot(a,p)) { return false; }
    Vec3 top=p, bottom=p;
    top.y+=110;
    bottom.y-=185;
    struct ScratchpadStruct floor;
    if (!VehAIWorld_Probe(top,bottom,QUADBLOCK_FLAG_GROUND,&floor) || floor.hit.plane.normal.y<1650) { return false; }
    p.y=floor.Union.QuadBlockColl.hitPos.y;
    struct Instance *inst=INSTANCE_BirthWithThread(PU_EXPLOSIVE_CRATE,"crewMine",MEDIUM,MINE,Twin_MineTick,sizeof(TwinMine),NULL);
    if (!inst) { return false; }
    struct Thread *thread=inst->thread;
    thread->funcThDestroy=PROC_DestroyInstance;
    thread->funcThCollide=(void *)RB_Hazard_ThCollide_Generic;
    TwinMine *trap=thread->object;
    *trap=(TwinMine){.lifetime=TWIN_MINE_LIFE};
    trap->mine.instParent=d->instSelf;
    trap->mine.parentSafetyFrames=MINE_PARENT_SAFETY_FRAMES;
    trap->mine.stopFallAtY=(s16)p.y;
    inst->matrix=d->instSelf->matrix;
    inst->matrix.t[0]=p.x;
    inst->matrix.t[1]=p.y;
    inst->matrix.t[2]=p.z;
    inst->scale=(SVec3){0,0,0};
    RB_MinePool_Add(&trap->mine);
    PlaySound3D(SOUND_MINE_DROP,inst);
    return true;
}

// The preview and live projectile share the same short sequence of swept
// segments. Ground, walls and ceilings can all interrupt the arc.
typedef struct
{
    Vec3 origin;
    int yaw,range;
} TwinLob;
typedef struct
{
    // The shared world observer identifies projectiles by model. Preserve
    // the TrackerWeapon prefix so it never interprets path data as flags.
    struct TrackerWeapon weapon;
    TwinLob path;
    int age;
} TwinGrenade;
CTR_STATIC_ASSERT(sizeof(TwinGrenade)<=THREAD_MEDIUM_STACK_SIZE-sizeof(struct Item));
static Vec3 Twin_Path(const TwinLob *path,int n)
{
    const int y=4*320*n*(TWIN_ARC_STEPS-n)/(TWIN_ARC_STEPS*TWIN_ARC_STEPS)-n*10;
    return Twin_Offset(path->origin,path->yaw,path->range*n/TWIN_ARC_STEPS,0,y);
}
static TwinLob Twin_PlanThrow(const struct Driver *d,const TwinTeam *t)
{
    int yaw=d->angle+t->pivot;
    int range=TWIN_SHORT_LOB+(TWIN_LONG_LOB-TWIN_SHORT_LOB)*t->throwTime/TWIN_THROW_MAX;
    return (TwinLob){Twin_Offset(VehAI_Position(d),yaw,0,0,138),yaw,range};
}
static void Twin_PreviewThrow(const struct Driver *d,TwinTeam *t)
{
    const TwinLob path=Twin_PlanThrow(d,t);
    t->arc[0]=path.origin;
    for (int n=1;n<=TWIN_ARC_LIMIT;n++)
    {
        t->lineCount=n;
        if (Twin_Trace(t->arc[n-1],Twin_Path(&path,n),&t->arc[n])) { break; }
    }
}
static void Twin_GrenadeTick(struct Thread *thread)
{
    TwinGrenade *shot=thread->object;
    struct Instance *inst=thread->inst;
    const Vec3 prev={inst->matrix.t[0],inst->matrix.t[1],inst->matrix.t[2]};
    shot->age+=GAME_TRACKER->elapsedTimeMS;
    if (shot->age>TWIN_ARC_LIMIT*TWIN_ARC_PERIOD) { shot->age=TWIN_ARC_LIMIT*TWIN_ARC_PERIOD; }
    const int segment=shot->age/TWIN_ARC_PERIOD, part=shot->age%TWIN_ARC_PERIOD;
    const Vec3 a=Twin_Path(&shot->path,segment),b=Twin_Path(&shot->path,segment+1);
    Vec3 next={a.x+(b.x-a.x)*part/TWIN_ARC_PERIOD,a.y+(b.y-a.y)*part/TWIN_ARC_PERIOD,
               a.z+(b.z-a.z)*part/TWIN_ARC_PERIOD};
    bool explode=Twin_Trace(prev,next,&next);
    inst->matrix.t[0]=next.x;
    inst->matrix.t[1]=next.y;
    inst->matrix.t[2]=next.z;
    struct Driver *owner=shot->weapon.driverParent;
    if (!explode)
    {
        for (int i=0;i<len(GAME_TRACKER->drivers);i++)
        {
            struct Driver *r=GAME_TRACKER->drivers[i];
            if (!Twin_Rival(owner,r)) { continue; }
            Vec3 p=VehAI_Position(r);
            if (abs(p.x-next.x)<85 && abs(p.y+67-next.y)<90 && abs(p.z-next.z)<85)
            { explode=true; break; }
        }
    }
    if (!explode && segment<TWIN_ARC_LIMIT) { return; }
    if (explode)
    {
        PlaySound3D(HOWL_SFX_TNT_EXPLOSION,inst);
        RB_Burst_InitVisual(inst);
        for (int i=0;i<len(GAME_TRACKER->drivers);i++)
        {
            struct Driver *r=GAME_TRACKER->drivers[i];
            if (!Twin_Rival(owner,r)) { continue; }
            const Vec3 p=VehAI_Position(r);
            int dx=p.x-next.x,dz=p.z-next.z,dy=p.y-next.y;
            if (abs(dx)>TWIN_BLAST_RADIUS || abs(dz)>TWIN_BLAST_RADIUS || abs(dy)>200 ||
                dx*dx+dy*dy+dz*dz>TWIN_BLAST_RADIUS*TWIN_BLAST_RADIUS || !VehAIWorld_ClearShot(next,p)) { continue; }
            Twin_ItemHit(r,2,owner,VEH_PICK_REASON_BOMB,TWIN_GRENADE);
        }
    }
    thread->flags|=THREAD_FLAG_DEAD;
}
static bool Twin_Throw(struct Driver *d,TwinTeam *team)
{
    struct Instance *inst=INSTANCE_BirthWithThread(DYNAMIC_BOMB,"crewLob",MEDIUM,OTHER,Twin_GrenadeTick,sizeof(TwinGrenade),NULL);
    if (!inst) { return false; }
    inst->thread->funcThDestroy=PROC_DestroyInstance;
    TwinGrenade *shot=inst->thread->object;
    *shot=(TwinGrenade){.weapon={.driverParent=d,.instParent=d->instSelf},.path=Twin_PlanThrow(d,team)};
    CTR_MatrixSetRotIdentity(&inst->matrix);
    inst->matrix.t[0]=shot->path.origin.x;
    inst->matrix.t[1]=shot->path.origin.y;
    inst->matrix.t[2]=shot->path.origin.z;
    inst->scale=(SVec3){0xd00,0xd00,0xd00};
    PlaySound3D(SOUND_BOMB_LAUNCH,inst);
    return true;
}
