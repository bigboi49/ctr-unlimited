// Runs once per active team and simulation tick. No passenger action injects
// steering, brakes or item buttons into the driver's input.
#include "TwinWeapons.c"

typedef struct
{
    int lean,steer;
    bool repair,gun,mine,grenade,release;
} TwinInput;

bool Twin_HumanRider(const struct Driver *d)
{
    return g_twin.racing && !d->driverID && (g_twin.crew==TWIN_RIDE || g_twin.crew==TWIN_LOCAL) &&
           !SpectatorRace_Active(GAME_TRACKER);
}

static void Twin_Control(TwinTeam *team,TwinInput *input,int yawChange,int dt)
{
    const struct GamepadBuffer *p=&GAMEPADS->gamepad[g_twin.crew==TWIN_LOCAL?1:0];
    const unsigned held=p->buttonsHeldCurrFrame,tap=p->buttonsTapped;
    const int rx=p->stickRX-128,ry=p->stickRY-128;
    TwinLook *look=&team->look;
    input->lean=(held&BTN_LEFT || p->stickLX<78)?-1:(held&BTN_RIGHT || p->stickLX>178)?1:0;
    input->repair=(held&BTN_SQUARE)!=0;
    input->gun=(held&BTN_R2)!=0;
    input->mine=(tap&BTN_CIRCLE)!=0;
    input->grenade=(held&BTN_L2)!=0;
    input->release=!input->grenade && team->meter.aiming;

    // Keep the world bearing while tracking or firing. On release the
    // swivel stays where the rider left it relative to the kart.
    if (look->steady)
    {
        team->pivot=TwinRules_LookPivot(look,team->pivot,yawChange);
        team->aimGoal=team->pivot;
    }
    const bool stick=TwinRules_Deflected(rx) || TwinRules_Deflected(ry);
    // A keyboard or single-stick passenger needs to adjust elevation too.
    // Use the same response curve, and keep unmodified directions for leaning.
    const int vertical=(held&BTN_UP || p->stickLY<78)?-1:(held&BTN_DOWN || p->stickLY>178)?1:0;
    const bool trim=!stick && (held&BTN_L1) && (input->lean || vertical);
    const int x=trim ? input->lean*78 : rx;
    const int y=trim ? vertical*78 : ry;
    const bool manual=stick || trim;
    if (trim) { input->lean=0; }
    bool preset=false;
    if ((tap&BTN_TRIANGLE) || (!manual && (tap&BTN_L1)))
    {
        team->aimGoal=(tap&BTN_TRIANGLE) ? 0 : TWIN_REAR;
        TwinRules_Level(look);
        preset=true;
    }
    TwinRules_LookVertical(look,preset ? 0 : y,dt);
    const int heading=TwinRules_LookHorizontal(look,team->pivot,preset ? 0 : x,dt);
    if (!preset && manual) { team->aimGoal=heading; }
    team->pivot=TwinRules_Turn(team->pivot,team->aimGoal,dt);
    look->steady=team->pivot==team->aimGoal && !preset &&
        (manual || input->gun || team->meter.burstLeft || input->grenade || input->release);
}

static void Twin_RearAlert(struct Driver *d,TwinTeam *team)
{
    team->rearWarn=0;
    if (d->driverID) { return; }
    struct Thread *t=RB_GetThread_ClosestTracker(d);
    if (!t || !t->inst || !t->inst->model || t->inst->model->id!=DYNAMIC_ROCKET) { return; }
    Vec3 from=VehAI_Position(d);
    int x=t->inst->matrix.t[0]-from.x,z=t->inst->matrix.t[2]-from.z;
    int fx=MATH_Sin(d->angle),fz=MATH_Cos(d->angle);
    if (abs(x)>1500 || abs(z)>1500 || x*fx+z*fz>0) { return; }
    const int distance=x*x+z*z;
    const int side=(fx*z-fz*x)>>12;
    team->warningSide=side<-60?-1:side>60?1:0;
    team->rearWarn=distance<235*235?3:distance<600*600?2:1;
}


static void Twin_AddReserves(struct Driver *d,TwinTeam *team,int amount)
{
    // Passengers can sustain a driver's existing fire, never light it
    // from a standstill, raise the tier or restore a brake-cancelled fire.
    if (amount<=0 || d->reserves<=0 || team->meter.recovering) { return; }
    int total=d->reserves+amount;
    VehFire_SetReserves(d,total>INT16_MAX?INT16_MAX:total);
    team->meter.earned=TWIN_SECOND*2/5;
    ++team->boosts;
    if (!d->driverID)
    {
        UI_NitroGauge_PulseReserves(d);
        if (amount==TWIN_BEND_RESERVES) { OtherFX_Play(HOWL_SFX_WUMPA_PICKUP,1); }
    }
}
void Twin_Slide(struct Driver *d,int index)
{
    TwinTeam *team=&g_twin.teams[d->driverID];
    const int award=TwinRules_Slide(&team->meter,index);
    if (award)
    {
        Twin_AddReserves(d,team,award);
        ++team->syncs;
        TwinRules_Feedback(&team->meter,award>TWIN_SLIDE_RESERVES?TWIN_DUO:TWIN_BOOST);
    }
}

#include "TwinRiderAI.c"

static void Twin_Equipment(struct Driver *d,TwinTeam *t,TwinInput in,int dt)
{
    TwinMeter *m=&t->meter;
    t->lineCount=0;
    if (in.repair && m->hp<TWIN_MAX_HP && m->fruit<TWIN_PATCH_COST) { TwinRules_Feedback(m,TWIN_EMPTY); }
    const int hp=m->hp;
    int before=m->patchTime;
    bool fixed=TwinRules_Patch(m,in.repair,dt);
    if (m->patchTime && !before)
    {
        // Use the service socket opposite the gun and stay there for the
        // whole repair, even when the player turns the seat mid-stroke.
        t->repairSide=MATH_Sin(t->pivot)*7>MATH_Cos(t->pivot)*10 ? -1:1;
    }
    if (!d->driverID && m->patchTime && m->patchTime/(TWIN_SECOND/2)>before/(TWIN_SECOND/2))
    { Twin_Sfx(TWIN_SFX_TOOL,HOWL_SFX_LR_CENTER,130+(before>>6),64); }
    if (fixed)
    {
        ++t->patches;
        t->repaired+=m->hp-hp;
        if (!d->driverID) { OtherFX_Play(HOWL_SFX_WUMPA_PICKUP,1); }
    }
    if (fixed || m->patchTime || m->recovering)
    {
        m->burstLeft=0;
        m->aiming=false;
        t->throwTime=0;
        return;
    }
    m->aiming=in.grenade && m->fruit>=TWIN_THROW_COST;
    if (in.grenade && !m->aiming) { TwinRules_Feedback(m,TWIN_EMPTY); }
    if (m->aiming)
    {
        m->burstLeft=0;
        t->throwTime+=dt;
        if (t->throwTime>TWIN_THROW_MAX) { t->throwTime=TWIN_THROW_MAX; }
        if (Twin_HumanRider(d)) { Twin_PreviewThrow(d,t); }
        return;
    }
    if (in.release || in.mine)
    {
        int cost=in.release?TWIN_THROW_COST:TWIN_MINE_COST;
        if (m->fruit<cost) { TwinRules_Feedback(m,TWIN_EMPTY); }
        else if (in.release?Twin_Throw(d,t):Twin_Deploy(d))
        {
            TwinRules_Spend(m,cost);
            TwinRules_Feedback(m,in.release?TWIN_THROWN:TWIN_MINED);
            if (in.release) { ++t->throws; }
            else { ++t->mines; }
        }
        else { TwinRules_Feedback(m,TWIN_BLOCKED); }
        t->throwTime=0;
        return;
    }
    t->throwTime=0;
    if (TwinRules_Fire(m,in.gun)) { Twin_Gun(d,t); }
}

void Twin_Drive(struct Driver *d)
{
    const struct GameTracker *g=GAME_TRACKER;
    int dt=g->elapsedTimeMS;
    if (dt<=0 || g->trafficLightsTimer>0 || !g->elapsedEventTime ||
        (d->actionsFlagSet&ACTION_RACE_FINISHED) || Chaos_ShouldFreezeThread(d->instSelf->thread)) { return; }
    TwinTeam *t=&g_twin.teams[d->driverID];
    TwinMeter *m=&t->meter;
    const int delta=t->yawValid?VehAI_AngleDelta(d->angle,t->lastYaw):0;
    t->yawValid=true;
    t->lastYaw=d->angle;
    t->clock=(t->clock+dt)%96000;
    t->muzzle=TwinRules_Down(t->muzzle,dt);
    t->impact=TwinRules_Down(t->impact,dt);
    t->hitAudio=TwinRules_Down(t->hitAudio,dt);
    if (!d->driverID) { g_twin.nearAudio=TwinRules_Down(g_twin.nearAudio,dt); }
    t->pingAudio=TwinRules_Down(t->pingAudio,dt);
    if (!d->instBubbleHold) { TwinRules_NoShield(m); }
    const bool busy=d->kartState!=KS_NORMAL && d->kartState!=KS_DRIFTING && d->kartState!=KS_ANTIVSHIFT;
    const bool hasView=Twin_HumanRider(d);
    const bool human=!t->ai.profile.seed;
    const bool recovering=m->recovering;
    TwinRules_Tick(m,dt,busy);
    if (recovering && !m->recovering) { ++t->comebacks; }
    TwinInput in={0};
    if (!busy && VehAI_ForwardSpeed(d)>1200 && (d->actionsFlagSet&ACTION_TOUCH_GROUND))
    { in.steer=delta>4?-1:delta<-4?1:0; }
    const bool silenced=busy || (d->clockReceive && !g_config.allowWeaponsDuringClock);
    if (human)
    {
        t->look.silenced=silenced;
        Twin_Control(t,&in,delta,dt);
    }
    else
    {
        if (!busy) { Twin_Assist(d,t,&in,dt,silenced); }
        t->pivot=TwinRules_Turn(t->pivot,t->aimGoal,dt);
    }
    t->lean+=((busy?0:in.lean*1024)-t->lean)/4;
    m->rear=MATH_Cos(t->pivot)<0;
    Twin_RearAlert(d,t);
    Twin_AddReserves(d,t,TwinRules_Lean(m,in.steer,in.lean,dt));
    t->target=-1;
    if (hasView || ((in.gun || m->burstLeft) && !m->nextShot && !m->overheat)) { t->target=Twin_Sight(d,t,human && hasView); }
    if (silenced)
    {
        if (!human) { TwinAI_Interrupt(t,busy); }
        m->aiming=false;
        t->lineCount=t->throwTime=m->burstLeft=m->patchTime=0;
        return;
    }
    const bool repairing=m->recovering;
    Twin_Equipment(d,t,in,dt);
    if (repairing && !m->recovering) { ++t->comebacks; }
}
