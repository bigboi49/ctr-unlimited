#ifndef CTR_TWIN_RULES_H
#define CTR_TWIN_RULES_H

#include <stdbool.h>

// Native event time has 960 ticks per second. All abilities use that clock,
// including at 60 Hz presentation, when paused and on a slow frame.
enum
{
    TWIN_SECOND = 960, TWIN_MAX_HP = 100, TWIN_FRUIT_LIMIT = 10, TWIN_START_FRUIT = 3,
    TWIN_MINE_COST = 2, TWIN_THROW_COST = 3, TWIN_PATCH_COST = 2,
    TWIN_PATCH = 2*TWIN_SECOND, TWIN_PATCH_HP = 25, TWIN_REGEN_RATE = 20,
    TWIN_LEAN = 432, TWIN_BEND_RESET = 240, TWIN_BEND_RESERVES = 240,
    TWIN_SLIDE_RESERVES = 144, TWIN_TRIPLE_RESERVES = 336,
    TWIN_SHIELD = 40, TWIN_BLUE_SHIELD = 60, TWIN_GRACE = 480,
    TWIN_RATE = TWIN_SECOND/10, TWIN_BURST_SIZE = 6, TWIN_HOT = 2*TWIN_BURST_SIZE,
    TWIN_COOL = 2*TWIN_SECOND, TWIN_ACCURACY = 4, TWIN_BONUS_DAMAGE = 2,
    TWIN_GUN_LIMIT = 16, TWIN_GUN_WINDOW = 2*TWIN_SECOND,
    TWIN_ARC_STEPS = 16, TWIN_ARC_LIMIT = TWIN_ARC_STEPS+3,
    TWIN_FULL_TURN = 4096, TWIN_REAR = TWIN_FULL_TURN/2, TWIN_AIM_DEADZONE = 16,
    TWIN_AIM_HORIZONTAL = 2688, TWIN_AIM_VERTICAL = 1248, TWIN_AIM_FILTER = 32,
    TWIN_AIM_DOWN = 82, TWIN_AIM_LOW = -420, TWIN_AIM_HIGH = 340, TWIN_AIM_PIVOT = 180
};
// Keep source IDs independent from tuning. A red beaker and a mine deal
// the same damage but interact differently with queued items and hit stats.
enum TwinDamage
{
    TWIN_NONE, TWIN_BULLET, TWIN_ACCURATE_ROUND, TWIN_LIGHT, TWIN_ORB_PASS,
    TWIN_RED, TWIN_MINE, TWIN_GRENADE, TWIN_MISSILE, TWIN_BOMB, TWIN_TNT,
    TWIN_NITRO, TWIN_ORB
};
static inline int TwinRules_Damage(enum TwinDamage source)
{
    switch (source)
    {
        case TWIN_BULLET: return 1;
        case TWIN_ACCURATE_ROUND: return 1+TWIN_BONUS_DAMAGE;
        case TWIN_LIGHT: return 15;
        case TWIN_ORB_PASS: return 20;
        case TWIN_RED:
        case TWIN_MINE: return 25;
        case TWIN_GRENADE: return 30;
        case TWIN_MISSILE: return 35;
        case TWIN_BOMB: return 40;
        case TWIN_TNT: return 45;
        case TWIN_NITRO:
        case TWIN_ORB: return 50;
        default: return 0;
    }
}
enum TwinBody { TWIN_FACTORY, TWIN_STACKS, TWIN_WING, TWIN_DECK, TWIN_BODIES };
enum TwinAction { TWIN_IDLE, TWIN_DENT, TWIN_BREAK, TWIN_GUARD, TWIN_ABSORB,
    TWIN_BOOST, TWIN_DUO, TWIN_PATCHED,
    TWIN_EMPTY, TWIN_MINED, TWIN_THROWN, TWIN_KO, TWIN_BLOCKED };

typedef struct
{
    int hp, fruit, regen, grace, patchTime, shield, shieldMax;
    int bend, leanTime, straight, steer, chain, lastAction, feedback, hurt, earned, fruitFlash;
    int heat, overheat, nextShot, burstLeft, hitSlot, burstHits, heatDecay;
    int incoming, incomingTime, hitMark;
    bool rear, aiming, recovering, correct, bendUsed;
} TwinMeter;

static inline TwinMeter TwinRules_Fresh(void)
{
    return (TwinMeter){.hp=TWIN_MAX_HP,.fruit=TWIN_START_FRUIT,.hitSlot=-1};
}
static inline int TwinRules_Down(int timer,int dt) { return timer>dt ? timer-dt : 0; }
static inline void TwinRules_Feedback(TwinMeter *m,enum TwinAction action)
{
    m->lastAction=action;
    m->feedback=TWIN_SECOND*3/4;
}
static inline int TwinRules_Turn(int angle,int target,int dt)
{
    int delta=((target-angle+TWIN_REAR)&(TWIN_FULL_TURN-1))-TWIN_REAR;
    int step=dt*6;
    if (delta>step) { delta=step; }
    if (delta< -step) { delta=-step; }
    return (angle+delta)&(TWIN_FULL_TURN-1);
}
// The garage has button-driven presets. They never drive the seat in a race.
static inline int TwinRules_Pivot(int angle,int lean,bool rear,bool aiming,int dt)
{
    int target=rear ? TWIN_REAR+lean*415/1024 : -lean*(aiming?760:166)/1024;
    return TwinRules_Turn(angle,target,dt);
}
// Stick offsets are signed bytes. Carry fractional angle units so a light
// touch still moves at low speed, and stop on release without trailing drift.
typedef struct { int rate, fraction; } TwinLookAxis;
typedef struct
{
    TwinLookAxis horizontal, vertical;
    int elevation;
    bool steady, levelling, silenced;
} TwinLook;

static inline bool TwinRules_Deflected(int axis)
{
    return axis>TWIN_AIM_DEADZONE || axis< -TWIN_AIM_DEADZONE;
}
static inline int TwinRules_LookStep(TwinLookAxis *axis,int input,int maximum,int dt)
{
    if (dt<=0) { return 0; }
    if (!TwinRules_Deflected(input))
    {
        *axis=(TwinLookAxis){0};
        return 0;
    }
    enum { TRAVEL=127-TWIN_AIM_DEADZONE };
    int magnitude=(input<0 ? -input : input)-TWIN_AIM_DEADZONE;
    if (magnitude>TRAVEL) { magnitude=TRAVEL; }
    int speed=maximum*magnitude*(TRAVEL+3*magnitude)/(4*TRAVEL*TRAVEL);
    if (input<0) { speed=-speed; }
    if ((axis->rate<0)!=(speed<0)) { *axis=(TwinLookAxis){0}; }
    // Short response filter. An intentional reversal cancels the old direction.
    int error=speed-axis->rate;
    int step=error*dt/(TWIN_AIM_FILTER+dt);
    axis->rate=step ? axis->rate+step : speed;
    axis->fraction+=axis->rate*dt;
    int turn=axis->fraction/TWIN_SECOND;
    axis->fraction-=turn*TWIN_SECOND;
    return turn;
}
static inline int TwinRules_LookPitch(const TwinLook *look)
{
    return look->elevation-TWIN_AIM_DOWN;
}
static inline void TwinRules_Level(TwinLook *look)
{
    look->horizontal=look->vertical=(TwinLookAxis){0};
    look->levelling=true;
}
static inline void TwinRules_LookVertical(TwinLook *look,int input,int dt)
{
    if (TwinRules_Deflected(input)) { look->levelling=false; }
    if (look->levelling)
    {
        const int amount=dt*2;
        if (look->elevation>amount) { look->elevation-=amount; }
        else if (look->elevation< -amount) { look->elevation+=amount; }
        else { look->elevation=0; look->levelling=false; }
        return;
    }
    // Controller up is negative. Positive elevation looks up in world space.
    look->elevation+=TwinRules_LookStep(&look->vertical,-input,TWIN_AIM_VERTICAL,dt);
    if (TwinRules_LookPitch(look)>TWIN_AIM_HIGH)
    { look->elevation=TWIN_AIM_DOWN+TWIN_AIM_HIGH; }
    if (TwinRules_LookPitch(look)<TWIN_AIM_LOW)
    { look->elevation=TWIN_AIM_DOWN+TWIN_AIM_LOW; }
}
static inline int TwinRules_LookHorizontal(TwinLook *look,int angle,int input,int dt)
{
    // Positive kart angles turn left. The screen's right is always negative yaw.
    return (angle-TwinRules_LookStep(&look->horizontal,input,TWIN_AIM_HORIZONTAL,dt))&(TWIN_FULL_TURN-1);
}
static inline int TwinRules_LookPivot(const TwinLook *look,int pivot,int yawChange)
{
    // Driver physics runs between the weapon tick and the passenger camera.
    return (pivot-(look->steady ? yawChange : 0))&(TWIN_FULL_TURN-1);
}
static inline bool TwinRules_SightReady(const TwinLook *look,const TwinMeter *m)
{
    return !look->silenced && !m->recovering && !m->patchTime && !m->overheat;
}
static inline void TwinRules_Fruit(TwinMeter *m,int amount)
{
    if (amount<=0 || m->fruit==TWIN_FRUIT_LIMIT) { return; }
    m->fruit+=amount;
    if (m->fruit>TWIN_FRUIT_LIMIT) { m->fruit=TWIN_FRUIT_LIMIT; }
    m->fruitFlash=TWIN_SECOND/3;
}
static inline bool TwinRules_Spend(TwinMeter *m,int cost)
{
    if (m->fruit<cost) { TwinRules_Feedback(m,TWIN_EMPTY); return false; }
    m->fruit-=cost;
    return true;
}
static inline void TwinRules_Heal(TwinMeter *m,int hp)
{
    m->hp+=hp;
    if (m->hp>=TWIN_MAX_HP)
    {
        m->hp=TWIN_MAX_HP;
        m->recovering=false;
        m->regen=0;
        m->patchTime=0;
    }
}
static inline void TwinRules_Shield(TwinMeter *m,bool juiced)
{
    m->shieldMax=m->shield=juiced?TWIN_BLUE_SHIELD:TWIN_SHIELD;
}
// Detaching the actual bubble (expiry, throw or ram) drops its remaining
// strength. A later pickup starts fresh even if the fruit count has changed.
static inline void TwinRules_NoShield(TwinMeter *m)
{
    m->shieldMax=m->shield=0;
}
static inline int TwinRules_Speed(const TwinMeter *m,int speed)
{
    if (!m->recovering || speed<=0) { return speed; }
    return speed*(8500+15*m->hp)/10000;
}
// One shared ceiling for gunfire from the whole pack. A bullet can take
// the final HP. It never gives protection against a hit from a real item.
static inline enum TwinAction TwinRules_Hit(TwinMeter *m,int damage,bool gun)
{
    if (damage<=0 || m->recovering || m->grace) { return TWIN_GUARD; }
    if (gun)
    {
        if (damage>TWIN_GUN_LIMIT-m->incoming) { damage=TWIN_GUN_LIMIT-m->incoming; }
        if (!damage) { return TWIN_GUARD; }
        if (!m->incomingTime) { m->incomingTime=TWIN_GUN_WINDOW; }
        m->incoming+=damage;
    }
    else { m->grace=TWIN_GRACE; }
    // Apply the pack's gun limit once, before either health pool. A single
    // hit can break a bubble and deal its excess to the kart in one step.
    if (m->shield>0)
    {
        const int blocked=m->shield<damage?m->shield:damage;
        m->shield-=blocked;
        damage-=blocked;
        if (!damage) { return TWIN_ABSORB; }
    }
    if (!gun) { m->patchTime=0; }
    m->hurt=TWIN_SECOND/4;
    m->hp=TwinRules_Down(m->hp,damage);
    if (m->hp)
    {
        if (!gun) { TwinRules_Feedback(m,TWIN_DENT); }
        return TWIN_DENT;
    }
    m->recovering=true;
    m->regen=m->patchTime=m->burstLeft=m->chain=0;
    m->aiming=false;
    TwinRules_Feedback(m,TWIN_BREAK);
    return TWIN_BREAK;
}
static inline void TwinRules_Tick(TwinMeter *m,int dt,bool busy)
{
    m->grace=TwinRules_Down(m->grace,dt);
    m->feedback=TwinRules_Down(m->feedback,dt);
    m->hurt=TwinRules_Down(m->hurt,dt);
    m->hitMark=TwinRules_Down(m->hitMark,dt);
    m->earned=TwinRules_Down(m->earned,dt);
    m->fruitFlash=TwinRules_Down(m->fruitFlash,dt);
    m->incomingTime=TwinRules_Down(m->incomingTime,dt);
    if (!m->incomingTime) { m->incoming=0; }
    if (m->overheat)
    {
        m->overheat=TwinRules_Down(m->overheat,dt);
        if (!m->overheat) { m->heat=0; }
    }
    else if (!m->burstLeft && m->heat)
    {
        m->heatDecay+=dt;
        if (m->heatDecay>=TWIN_SECOND/3)
        {
            m->heatDecay=0;
            m->heat--;
        }
    }
    m->nextShot=TwinRules_Down(m->nextShot,dt);
    if (busy)
    {
        m->patchTime=m->burstLeft=m->chain=0;
        m->aiming=false;
    }
    else if (m->recovering)
    {
        m->regen+=dt*TWIN_REGEN_RATE;
        TwinRules_Heal(m,m->regen/TWIN_SECOND);
        m->regen%=TWIN_SECOND;
    }
}
static inline bool TwinRules_Patch(TwinMeter *m,bool held,int dt)
{
    if (!held || m->hp==TWIN_MAX_HP || m->fruit<TWIN_PATCH_COST)
    {
        m->patchTime=0;
        return false;
    }
    m->patchTime+=dt;
    if (m->patchTime<TWIN_PATCH) { return false; }
    m->patchTime=0;
    TwinRules_Spend(m,TWIN_PATCH_COST);
    TwinRules_Heal(m,TWIN_PATCH_HP);
    TwinRules_Feedback(m,TWIN_PATCHED);
    return true;
}
static inline int TwinRules_Lean(TwinMeter *m,int turn,int input,int dt)
{
    m->steer=turn;
    m->correct=turn && input==turn;
    if (!turn)
    {
        m->straight+=dt;
        if (m->straight>=TWIN_BEND_RESET) { m->bend=0; }
    }
    else
    {
        m->straight=0;
        if (turn!=m->bend)
        {
            m->bend=turn;
            m->bendUsed=false;
            m->leanTime=0;
        }
    }
    if (!m->correct) { m->leanTime=0; return 0; }
    if (m->bendUsed) { return 0; }
    m->leanTime+=dt;
    if (m->leanTime<TWIN_LEAN) { return 0; }
    m->bendUsed=true;
    return TWIN_BEND_RESERVES;
}
static inline int TwinRules_Slide(TwinMeter *m,int index)
{
    if (index==0) { m->chain=0; }
    if (!m->correct || m->recovering) { m->chain=0; return 0; }
    m->chain++;
    return TWIN_SLIDE_RESERVES+(m->chain==3 && index==2 ? TWIN_TRIPLE_RESERVES : 0);
}
static inline bool TwinRules_Fire(TwinMeter *m,bool held)
{
    if (m->overheat || m->nextShot || m->patchTime || m->recovering) { return false; }
    if (!m->burstLeft)
    {
        if (!held) { return false; }
        m->burstLeft=TWIN_BURST_SIZE;
        m->hitSlot=-1;
        m->burstHits=0;
    }
    m->nextShot=TWIN_RATE;
    m->burstLeft--;
    m->heatDecay=0;
    if (++m->heat>=TWIN_HOT)
    {
        m->burstLeft=0;
        m->overheat=TWIN_COOL;
    }
    return true;
}
static inline int TwinRules_RoundDamage(TwinMeter *m,int slot)
{
    if (m->hitSlot!=slot) { m->burstHits=0; m->hitSlot=slot; }
    return 1+(++m->burstHits==TWIN_ACCURACY?TWIN_BONUS_DAMAGE:0);
}
#endif
