#ifndef VEH_AI_WORLD_H
#define VEH_AI_WORLD_H
#include <common.h>

enum VehAITactic
{
	VEH_AI_FOLLOW,
	VEH_AI_PASS,
	VEH_AI_AVOID,
	VEH_AI_YIELD
};
enum VehAIYield
{
	VEH_AI_KEEP_THROTTLE,
	VEH_AI_COAST,
	VEH_AI_BRAKE
};
typedef struct
{
	float cost, contactCost;
	bool imminent, insideHazard, traffic, dangerousContact, incomingShot;
} VehAIRisk;

// Borrowed observation, valid only during the current planning call.
typedef struct
{
	const struct Instance *instance;
	Vec3 position, offset;
	float along, length, value;
} VehAIPickup;

// Read-only planning queries. No collision callbacks, pickups or damage events.
void VehAIWorld_BeginFrame(struct GameTracker *game);
// Read the observations already taken for this tick, without running any AI.
enum { AI_WORLD_MAX_OBSTACLES = 256 };
int VehAIWorld_ObservedPositions(Vec3 *positions);
void VehAIWorld_CacheFloor(bool enabled);
bool VehAIWorld_BoxAhead(const struct Driver *driver);
bool VehAIWorld_FruitAhead(const struct Driver *driver, int missing, int ticks);
bool VehAIWorld_IncomingShot(const struct Driver *driver);
VehAIPickup VehAIWorld_Pickup(const struct Driver *driver, const Vec3 *path, int count);
bool VehAIWorld_PickupCurve(VehAIPickup pickup, const Vec3 *base, int count, Vec3 *curve);
float VehAIWorld_PickupReward(const struct Driver *driver, VehAIPickup pickup, const Vec3 *path, int count);
VehAIRisk VehAIWorld_Risk(const struct Driver *driver, Vec3 start, Vec3 end, int horizonTicks);
VehAIRisk VehAIWorld_RiskAt(const struct Driver *driver, Vec3 start, Vec3 end, int arrivalTicks, int horizonTicks);
int VehAIWorld_PatrolLane(const struct Driver *driver, const Vec3 *line, int count, int width, int spacing, int clearance);
bool VehAIWorld_ClearCorridor(Vec3 start, Vec3 end);
bool VehAIWorld_ClearSlideCorridor(Vec3 start, Vec3 end);
bool VehAIWorld_ClearJump(Vec3 start, Vec3 landing);
bool VehAIWorld_CanMakeJump(const struct Driver *driver, Vec3 takeoff, Vec3 landing);
u32 VehAIWorld_BoostAt(Vec3 point);
bool VehAIWorld_Supports(Vec3 point);
int VehAIWorld_TerrainScale(Vec3 point);
bool VehAIWorld_CanCarryOffroad(const struct Driver *driver, float distance);
bool VehAIWorld_ClearShot(Vec3 start, Vec3 end);
bool VehAIWorld_RampLip(Vec3 position, Vec3 ahead);
bool VehAIWorld_RisingLip(Vec3 position, Vec3 ahead);
#endif
