#ifndef VEH_AI_MANOEUVRE_H
#define VEH_AI_MANOEUVRE_H
#include "VehAIRoad.h"

typedef struct
{
	bool active, brake, hopTurn;
	int speedLimit;
} VehAIManoeuvrePlan;

void VehAIManoeuvre_SetEnabled(bool enabled);
bool VehAIManoeuvre_IsEnabled(void);

// Read the resolved driver's stats, including selected/custom engines. Returns
// guidance only; all movement, collision and turbo awards stay in player physics.
VehAIManoeuvrePlan VehAIManoeuvre_Update(struct Driver *driver, Vec3 position, float lookahead, VehAIRoadPlan *road);
bool VehAI_ExitClear(const struct Driver *driver, const VehAIRoadPlan *plan);
bool VehAIManoeuvre_ExitBrake(const struct Driver *driver, Vec3 position, Vec3 start, Vec3 end, int clearance);
int VehAIManoeuvre_Steer(const struct Driver *driver, Vec3 position, Vec3 target);
#endif
