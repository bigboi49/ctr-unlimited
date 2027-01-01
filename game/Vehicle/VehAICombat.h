#ifndef VEH_AI_COMBAT_H
#define VEH_AI_COMBAT_H

#include "VehAIItems.h"
#include "VehAIRoad.h"

// Frame-local decisions shared by the driving planner and item controls.
// The caller supplies the difficulty preset. No career or course dependency.
bool VehAI_TrafficWithin(const struct Driver *driver, int radius);
bool VehAI_CanBreakGate(const struct Driver *driver);
u32 VehAICombat_Decide(struct Driver *driver, int headingError, int corner, const VehAIRoadPlan *roadPlan,
                       VehAIItemPolicy preset, bool *waitingForFruit);

#endif
