#ifndef CTR_TWIN_TURBO_H
#define CTR_TWIN_TURBO_H

#include "TwinRules.h"
#include "TwinRiderAI.h"
#include <psx/libgte.h>
#include <character_reference.h>
#include <race_field_limits.h>

struct LOAD_Roster;
struct Driver;
struct Instance;
struct Model;
struct Thread;
struct GameTracker;
struct InstDrawPerPlayer;
struct PrimMem;
struct NativeSkyBlend;

enum TwinCrew { TWIN_OFF, TWIN_LOCAL, TWIN_WITH_AI, TWIN_RIDE };
typedef struct
{
    TwinMeter meter;
    TwinRiderAI ai;
    TwinLook look;
    int clock, lean, pivot, aimGoal, rearWarn, warningSide, lastYaw;
    int uses, dents, breaks, patches, boosts, syncs;
    int bullets, hits, gunKOs, mines, throws, gunDamage, fruitIn;
    // Count actual HP removed separately from the weapon that landed the last shot.
    int lostHP, gunHP, mineHP, grenadeHP;
    int bursts, overheats, contacts, closeContacts, strayContacts;
    int muzzle, throwTime, target, lineCount, aiTarget;
    int mineHits, grenadeHits, repaired, comebacks;
    int shields, absorbed, shieldBreaks, shieldShots;
    int hitBearing, impact, hitAudio, pingAudio, repairSide;
    bool blocked, shotHit, shotBlocked, directed;
    unsigned seed;
    bool yawValid;
    Vec3 traceStart, traceEnd, sight, arc[TWIN_ARC_LIMIT+1];
} TwinTeam;
typedef struct
{
    enum TwinCrew crew;
    enum TwinBody body;
    bool garage, racing, quickGarage, inspect, split;
    int proofFrame,nearAudio;
    TwinTeam teams[RACE_FIELD_CONFIG_MAX_RACERS];
} TwinSession;

extern TwinSession g_twin;
// One racing entry can have two seats, two input devices and two views.
// The render allocation is fixed at level load, before drivers are born.
int Twin_Views(const struct GameTracker *game);
typedef struct { Vec3 origin,step; int yaw,pitch; } TwinAimLine;
TwinAimLine Twin_AimLine(const struct Driver *d,const TwinTeam *team);
Vec3 Twin_AimPoint(const TwinAimLine *line,int distance);
void Twin_PrepareViews(struct GameTracker *game);
static inline int Twin_ViewOwner(int view) { return g_twin.split ? 0 : view; }
static inline int Twin_LocalPads(int ordinary)
{
    return g_twin.crew == TWIN_LOCAL ? 2 : g_twin.crew ? 1 : ordinary;
}
void Twin_Select(enum TwinCrew crew);
void Twin_Quit(void);
void Twin_ChooseRider(struct CharacterReference character);
struct CharacterReference Twin_Rider(int slot);
bool Twin_Eligible(struct CharacterReference character);
void Twin_FilterRoster(struct LOAD_Roster *roster);
bool Twin_Preview(struct CharacterReference driver,const struct Model *model);
void Twin_Start(struct GameTracker *game);
void Twin_AssignPassengers(const struct GameTracker *game);
void Twin_EndGrid(void);
void Twin_SaveProjection(const struct Instance *inst,const struct InstDrawPerPlayer *draw,const MATRIX *projection);
void Twin_DrawAttachment(int slot,struct InstDrawPerPlayer *draw,struct PrimMem *memory,
                         const struct NativeSkyBlend *environment);
void Twin_Impact(struct Driver *victim,const struct Driver *attacker,bool gun,bool blocked);
int Twin_ItemHit(struct Driver *d,int type,struct Driver *attacker,int reason,enum TwinDamage impact);
void Twin_Drive(struct Driver *d);
void Twin_Slide(struct Driver *d,int index);
bool Twin_HumanRider(const struct Driver *d);
bool Twin_IsMine(const struct Thread *thread);
bool Twin_Visible(const struct Driver *observer,const struct Driver *target);
void Twin_Hud(struct GameTracker *game);
float Twin_RiderHeight(void);
Vec3 Twin_MuzzlePoint(const struct Driver *d);
int Twin_Slot(const struct Instance *inst);
const u8 *Twin_OldExhausts(int slot,const struct InstDrawPerPlayer *draw);
// Geometry is measured in millimetres. No simulation contact points change.
typedef struct { int x,y,z; } TwinSocket;
int Twin_AxleHalf(void);
int Twin_AxleZ(void);
int Twin_TailZ(void);
TwinSocket Twin_Exhaust(void);

#endif
