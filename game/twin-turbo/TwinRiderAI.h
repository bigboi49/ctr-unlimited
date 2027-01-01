#ifndef CTR_TWIN_RIDER_AI_H
#define CTR_TWIN_RIDER_AI_H

#include "TwinRules.h"
#include <game/Vehicle/VehAIItems.h>

// A rear seat gets a separate Arcade draw. Read the original 1..100 scores
// before the driver controller maps them to steering and drift thresholds.
typedef struct
{
    VehAIRaceProfile profile;
    int scan, trigger, rethink, service, equipment, error, lob;
    int bend, leanDelay, straight, lastFruit;
    bool follow, committed;
    int shotsOffered, minesOffered, lobsOffered, repairsOffered;
} TwinRiderAI;

static inline int TwinAI_Clamp(int value,int low,int high)
{
    return value<low ? low : value>high ? high : value;
}
static inline int TwinAI_Guard(const VehAIRaceProfile *p)
{
    const VehAIRaceSkills *s=&p->skills;
    return VehAIItem_Guard((VehAIItemSkills){s->talent.items,s->defence,s->awareness,s->composure});
}
// Observation intervals are in game time (960 ticks/s). One estimate lasts
// until the next look, including while the gun turns and a rival changes lane.
static inline int TwinAI_ScanTime(const VehAIRaceProfile *p)
{
    return 150+(100-p->skills.awareness)*5;
}
static inline int TwinAI_SettleTime(const VehAIRaceProfile *p)
{
    return 78+2*(100-p->skills.composure)+(100-p->skills.talent.items);
}
static inline int TwinAI_Spread(const VehAIRaceProfile *p,bool pressured)
{
    const VehAIRaceSkills *s=&p->skills;
    // Stick error in 4096ths of a turn. A shaky aim is held across a burst.
    const int uncertainty=100-s->talent.items;
    // Leave some stick imprecision even for experts in a tight pack.
    return 118+uncertainty/2+uncertainty*uncertainty/26+(100-s->talent.consistency)/2+
           (pressured ? 100-s->composure : 0);
}
// At bumper distance a target can traverse a large angle during the
// passenger's reaction time. Inexperienced gunners wait for more space.
static inline int TwinAI_TrackingDistance(const VehAIRaceProfile *p)
{
    return 185+(100-p->skills.awareness)*2;
}
static inline int TwinAI_EquipmentReview(const VehAIRaceProfile *p)
{
    // A fast scan should never roll the same scarce fruit every 150 ms.
    return TWIN_SECOND*2+40*(100-p->skills.awareness);
}
// Limited stick correction from the next observation. A hard direction
// change in the middle of a burst should leave time to dodge trailing rounds.
static inline int TwinAI_Correction(const VehAIRaceProfile *p,int delta)
{
    const int response=22+(p->skills.awareness+2*p->skills.composure)/6;
    return TwinAI_Clamp(delta*response/100,-192,192);
}
static inline int TwinAI_ShotChance(const VehAIRaceProfile *p)
{
    const VehAIRaceSkills *s=&p->skills;
    return TwinAI_Clamp(7+(4*s->talent.items+2*s->awareness)/10+
                        (p->aggression-50)/8+(50-p->patience)/12,5,85);
}
static inline int TwinAI_BurstSpacing(const VehAIRaceProfile *p)
{
    // Deliberation after a burst applies only to the bot's trigger choice.
    // It can still switch to fruit equipment or lean at any time.
    return 5*TWIN_SECOND/2+9*(100-p->skills.talent.items)+
           10*(p->patience-p->aggression);
}
static inline int TwinAI_MineChance(const VehAIRaceProfile *p)
{
    const VehAIRaceSkills *s=&p->skills;
    return TwinAI_Clamp(4+(3*s->awareness+2*s->defence+s->talent.items)/10+
                        (p->aggression-50)/9,4,84);
}
static inline int TwinAI_LobChance(const VehAIRaceProfile *p,bool hot)
{
    const VehAIRaceSkills *s=&p->skills;
    return TwinAI_Clamp(3+(3*s->talent.items+s->awareness+s->composure)/10+
                        (p->risk-50)/8+(hot ? p->adaptability/5 : 0),3,85);
}
static inline int TwinAI_RepairChance(const VehAIRaceProfile *p,int hp)
{
    const int urgency=hp<=25 ? 16 : 0;
    return TwinAI_Clamp(3+(5*TwinAI_Guard(p)+2*p->skills.recovery)/10+
                        (p->patience-p->risk)/9+urgency,4,96);
}
static inline bool TwinAI_SaveFruit(const VehAIRaceProfile *p,const TwinMeter *m,int cost)
{
    if (m->fruit>=cost+TWIN_PATCH_COST) { return false; }
    // More cautious passengers budget two fruit for the next wrench use
    // even before they start losing health. A second pickup frees the excess.
    const int caution=p->patience-p->risk+2*(p->skills.defence-p->skills.talent.items);
    return caution>=22 || m->hp<18+TwinAI_Guard(p)*2/5+caution/6;
}
static inline int TwinAI_LeanChance(const VehAIRaceProfile *p)
{
    const VehAIRaceSkills *s=&p->skills;
    return (s->talent.powerslide+2*s->talent.boostTiming+s->awareness+1)/4;
}
#endif
