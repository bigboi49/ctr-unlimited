// Rear-seat decisions produce the same buttons and stick goals as Twin_Control.
// The driver, item roulette and passenger each retain their own random stream.
#include "TwinRiderAI.h"

void Twin_AssignPassengers(const struct GameTracker *game)
{
    VehAIRaceProfile *seats[RACE_FIELD_CONFIG_MAX_RACERS];
    int count=0;
    for (int i=0;i<len(game->drivers);++i)
    {
        const struct Driver *d=game->drivers[i];
        if (!d || (Twin_HumanRider(d) && !NativeLaunch_Get()->validationSplit)) { continue; }
        seats[count++]=&g_twin.teams[i].ai.profile;
    }
    // Salt a copy of the event stream. Slot zero gets exactly the same draw
    // when a person is driving and there is no AI driver profile to borrow.
    u32 rng=sdata->raceOpponents.seed ^ 0x68bc21ebu;
    VehAI_DrawArcadeProfiles(seats,count,&rng,VehAI_CurrentDifficulty());
    for (int i=0;i<len(game->drivers);++i)
    {
        TwinTeam *t=&g_twin.teams[i];
        const VehAIRaceProfile *p=&t->ai.profile;
        if (!p->seed) { continue; }
        t->seed^=p->seed;
        t->ai.scan=TWIN_SECOND/2+TwinAI_ScanTime(p)+(int)(VehAI_NextRandom(&t->seed)%TWIN_SECOND);
    }
}

static void TwinAI_Interrupt(TwinTeam *t,bool busy)
{
    TwinRiderAI *a=&t->ai;
    a->committed=false;
    a->lob=0;
    // The Clock can silence weapons without interrupting a bend.
    if (busy) { a->follow=false; a->bend=0; }
    t->aiTarget=-1;
    a->scan=TwinAI_ScanTime(&a->profile);
}

static bool TwinAI_Roll(TwinTeam *t,int percent)
{
    return (int)(VehAI_NextRandom(&t->seed)%100)<percent;
}

// A passenger chooses a side once per bend. Neither shooting nor rechecking
// a rival should give extra rolls at the cooperative boost.
static void TwinAI_Lean(TwinTeam *t,TwinInput *in,int dt)
{
    TwinRiderAI *a=&t->ai;
    if (!in->steer)
    {
        a->straight+=dt;
        if (a->straight>=TWIN_BEND_RESET) { a->bend=0; }
        return;
    }
    a->straight=0;
    if (a->bend!=in->steer)
    {
        a->bend=in->steer;
        const int timing=TwinAI_LeanChance(&a->profile);
        a->follow=TwinAI_Roll(t,timing);
        a->leanDelay=(100-timing)*2;
    }
    a->leanDelay=TwinRules_Down(a->leanDelay,dt);
    if (a->follow && !a->leanDelay) { in->lean=a->bend; }
}

typedef struct
{
    const struct Driver *rival;
    int x,z,range,direction;
} TwinObservation;

// Only sample visible rivals at the passenger's observation rate. Favour a
// stable line of fire over swinging around every time a kart brushes past.
static TwinObservation TwinAI_Look(const struct Driver *d,TwinTeam *t)
{
    const VehAIRaceProfile *p=&t->ai.profile;
    const Vec3 pos=VehAI_Position(d);
    int score=TWIN_RANGE+320;
    TwinObservation seen={0};
    for (int i=0;i<len(GAME_TRACKER->drivers);i++)
    {
        const struct Driver *r=GAME_TRACKER->drivers[i];
        const TwinMeter *other=&g_twin.teams[i].meter;
        if (!Twin_Rival(d,r) || other->recovering || (r->actionsFlagSet&ACTION_MASK_WEAPON)) { continue; }
        const Vec3 q=VehAI_Position(r);
        const int x=q.x-pos.x,z=q.z-pos.z;
        if (abs(x)>TWIN_RANGE || abs(z)>TWIN_RANGE || abs(q.y-pos.y)>560) { continue; }
        const int range=(int)sqrtf((float)(x*x+z*z));
        if (range>TWIN_RANGE || range<48) { continue; }
        const int bearing=ratan2(x,z);
        const int turn=abs(VehAI_AngleDelta(bearing,d->angle+t->pivot));
        const int swing=turn*(155-p->skills.awareness)/160;
        const int preferred=TwinAI_TrackingDistance(p);
        const int crowded=range<preferred ? (preferred-range)*2/3 : 0;
        const int vulnerable=(TWIN_MAX_HP-other->hp)*p->skills.awareness/32;
        const int value=range+crowded+swing-vulnerable-(i==t->aiTarget?310:0);
        if (value>=score || !Twin_Visible(d,r)) { continue; }
        score=value;
        seen=(TwinObservation){r,x,z,range,VehAI_AngleDelta(bearing,d->angle)};
    }
    return seen;
}

static bool TwinAI_Repair(TwinTeam *t)
{
    TwinRiderAI *a=&t->ai;
    const VehAIRaceProfile *p=&a->profile;
    const TwinMeter *m=&t->meter;
    if (m->fruit<TWIN_PATCH_COST || a->service || m->hp>36+TwinAI_Guard(p)*2/5) { return false; }
    // Enough passive regeneration remains to make a late repair wasteful.
    if (m->recovering && m->hp>20) { return false; }
    a->service=TWIN_SECOND*3+(int)(VehAI_NextRandom(&t->seed)%TWIN_SECOND);
    ++a->repairsOffered;
    return TwinAI_Roll(t,TwinAI_RepairChance(p,m->hp));
}

static bool TwinAI_Mine(const struct Driver *d,TwinTeam *t,TwinObservation seen)
{
    const VehAIRaceProfile *p=&t->ai.profile;
    if (t->meter.fruit<TWIN_MINE_COST || !(d->actionsFlagSet&ACTION_TOUCH_GROUND) ||
        seen.range<300 || seen.range>1220 || abs(seen.direction)<1670 ||
        TwinAI_SaveFruit(p,&t->meter,TWIN_MINE_COST)) { return false; }
    t->ai.equipment=TwinAI_EquipmentReview(p);
    ++t->ai.minesOffered;
    return TwinAI_Roll(t,TwinAI_MineChance(p));
}

// Estimate range at release and let the target move during flight. The same
// fixed arc, collision probes and charge input apply to both humans and bots.
static bool TwinAI_Lob(const struct Driver *d,TwinTeam *t,TwinObservation seen,int dt)
{
    TwinRiderAI *a=&t->ai;
    const VehAIRaceProfile *p=&a->profile;
    const TwinMeter *m=&t->meter;
    if (m->fruit<TWIN_THROW_COST || TwinAI_SaveFruit(p,m,TWIN_THROW_COST)) { return false; }
    const Vec3 v=VehAIMotion_Step(seen.rival),w=VehAIMotion_Step(d);
    const int flight=TWIN_ARC_PERIOD*TWIN_ARC_STEPS;
    const int lead=55+(p->skills.talent.items+p->skills.awareness)*45/200;
    int hold=0,yaw=0;
    for (int pass=0;pass<2;pass++)
    {
        const int x=seen.x+((v.x-w.x)*hold+v.x*flight)*lead/(dt*100);
        const int z=seen.z+((v.z-w.z)*hold+v.z*flight)*lead/(dt*100);
        if (abs(x)>TWIN_LONG_LOB || abs(z)>TWIN_LONG_LOB) { return false; }
        const int range=(int)sqrtf((float)(x*x+z*z));
        if (range<TWIN_SHORT_LOB || range>TWIN_LONG_LOB) { return false; }
        hold=TWIN_THROW_MAX*(range-TWIN_SHORT_LOB)/(TWIN_LONG_LOB-TWIN_SHORT_LOB);
        yaw=ratan2(x,z)-d->angle+a->error;
    }
    // A short lob cannot traverse the seat through half a turn before release.
    if (abs(VehAI_AngleDelta(yaw,t->pivot))>6*(hold+dt)) { return false; }
    a->equipment=TwinAI_EquipmentReview(p);
    ++a->lobsOffered;
    if (!TwinAI_Roll(t,TwinAI_LobChance(p,m->overheat || m->heat>=TWIN_BURST_SIZE))) { return false; }
    const int error=((int)(VehAI_NextRandom(&t->seed)%201)-100)*(100-p->skills.talent.items)/45;
    t->aimGoal=yaw&(TWIN_FULL_TURN-1);
    a->lob=TwinAI_Clamp(hold+error,dt,TWIN_THROW_MAX);
    return true;
}

static void TwinAI_Burst(TwinTeam *t,TwinInput *in,int dt)
{
    TwinRiderAI *a=&t->ai;
    a->trigger=TwinRules_Down(a->trigger,dt);
    // Pull the trigger based on the remembered direction. Never check the
    // true target position again to decide whether a shot would be a miss.
    if (a->trigger || abs(VehAI_AngleDelta(t->aimGoal,t->pivot))>80) { return; }
    in->gun=true;
    a->committed=false;
    const int hesitation=(int)(VehAI_NextRandom(&t->seed)%(TWIN_SECOND*2))-TWIN_SECOND/2;
    a->rethink=TwinAI_BurstSpacing(&a->profile)+hesitation;
}

static void Twin_Assist(const struct Driver *d,TwinTeam *t,TwinInput *in,int dt,bool silenced)
{
    TwinRiderAI *a=&t->ai;
    const VehAIRaceProfile *p=&a->profile;
    const TwinMeter *m=&t->meter;
    if (m->fruit>a->lastFruit) { a->service=a->equipment=0; }
    a->lastFruit=m->fruit;
    a->scan=TwinRules_Down(a->scan,dt);
    a->service=TwinRules_Down(a->service,dt);
    a->equipment=TwinRules_Down(a->equipment,dt);
    a->rethink=TwinRules_Down(a->rethink,dt);
    if (!m->recovering) { TwinAI_Lean(t,in,dt); }
    if (silenced) { return; }
    if (m->patchTime) { in->repair=true; return; }
    if (m->recovering)
    {
        a->committed=false;
        a->lob=0;
        in->repair=TwinAI_Repair(t);
        return;
    }
    if (a->lob)
    {
        if (m->aiming && t->throwTime<a->lob) { in->grenade=true; }
        else { in->release=m->aiming; a->lob=0; }
        return;
    }
    if (a->committed) { TwinAI_Burst(t,in,dt); return; }
    if (a->scan) { return; }
    a->scan=TwinAI_ScanTime(p)+(int)(VehAI_NextRandom(&t->seed)%128);
    if (!m->burstLeft && TwinAI_Repair(t)) { in->repair=true; return; }

    const TwinObservation seen=TwinAI_Look(d,t);
    if (!seen.rival)
    {
        if (!m->burstLeft) { t->aiTarget=-1; }
        return;
    }
    if (m->burstLeft)
    {
        if (t->aiTarget==seen.rival->driverID)
        {
            const int delta=VehAI_AngleDelta(seen.direction+a->error,t->aimGoal);
            t->aimGoal=(t->aimGoal+TwinAI_Correction(p,delta))&(TWIN_FULL_TURN-1);
        }
        return;
    }
    const bool acquired=t->aiTarget!=seen.rival->driverID;
    t->aiTarget=seen.rival->driverID;
    // Let the seat follow a target between volleys. Only readjust the
    // rider's aiming error on acquisition or while setting up a new shot.
    if (acquired || !a->rethink || (!a->equipment && m->fruit>=TWIN_THROW_COST))
    {
        const int spread=TwinAI_Spread(p,t->impact>0);
        a->error=(int)(VehAI_NextRandom(&t->seed)%(2*spread+1))-spread;
    }
    t->aimGoal=(seen.direction+a->error)&(TWIN_FULL_TURN-1);

    if (!a->equipment && TwinAI_Mine(d,t,seen)) { in->mine=true; return; }
    if (!a->equipment && TwinAI_Lob(d,t,seen,dt)) { in->grenade=true; return; }
    if (a->rethink || m->overheat || m->nextShot || seen.range<TwinAI_TrackingDistance(p)) { return; }
    ++a->shotsOffered;
    if (TwinAI_Roll(t,TwinAI_ShotChance(p)))
    {
        a->committed=true;
        a->trigger=TwinAI_SettleTime(p);
    }
}
