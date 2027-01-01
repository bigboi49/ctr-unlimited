#ifndef VEH_AI_ROAD_H
#define VEH_AI_ROAD_H
#include <common.h>

// Learned preferences influence decisions, never the physical kart.
enum VehAIRoadTechnique { ROAD_STANDARD, ROAD_SEQUENCE, ROAD_SWEEP, ROAD_CHARGE };

// Practised reserve management for this engine. Zero keeps the previous inputs.
enum VehAIFirePlan
{
	FIRE_STANDARD, FIRE_LIFT, FIRE_HOP, FIRE_SUSTAIN, FIRE_LAUNCH
};

// Reviewed air turns use ordinary hop, steer, stick and brake inputs.
enum VehAIAirTurn { AI_AIR_NONE, AI_AIR_EARLY, AI_AIR_TIGHT, AI_AIR_SWITCHBACK };

// Normal keeps the previous pursuit and braking decisions.
enum VehAIEntryMode
{
	ENTRY_NORMAL, ENTRY_TURN, ENTRY_APEX, ENTRY_COUNT
};

// Practice selects one optional exit response per engine.
enum VehAIExitMode { AI_EXIT_NORMAL, AI_EXIT_HOLD, AI_EXIT_GAS, AI_EXIT_TAP, AI_EXIT_COUNT };

// Responses at an active fork and a curved flight of steps.
enum VehAIForkMode { AI_FORK_NORMAL, AI_FORK_RELEASE, AI_FORK_TAP, AI_FORK_BOTH, AI_FORK_COUNT };
enum VehAIStepMode { AI_STEP_NORMAL, AI_STEP_LEAD, AI_STEP_CLOSE, AI_STEP_COUNT };

enum VehAIDescentMode { AI_DESCENT_NORMAL, AI_DESCENT_BANK, AI_DESCENT_PROTECT, AI_DESCENT_COUNT };
enum VehAIStairPhase { STAIR_NONE, STAIR_APPROACH, STAIR_LEFT, STAIR_RIGHT, STAIR_EXIT, STAIR_COUNT };

// Offline practice chooses a response per connected group of bends.
enum VehAIMomentum { MOMENTUM_NORMAL, MOMENTUM_LEAD, MOMENTUM_CARRY, MOMENTUM_ROLL, MOMENTUM_EXIT, MOMENTUM_ROUND, MOMENTUM_COUNT };

enum VehAIReserveMode
{
	RESERVE_DEFAULT, RESERVE_COAST, RESERVE_BANK, RESERVE_LINK, RESERVE_GUARD, RESERVE_TOUCH, RESERVE_COUNT
};

// Independent of steering. An engine can keep its practised line while
// changing only when it presses the opposite shoulder during a drift.
enum VehAIBoostTiming
{
	BOOST_TIMING_STANDARD, BOOST_TIMING_RESTART, BOOST_TIMING_CHAIN, BOOST_TIMING_BANK, BOOST_TIMING_BRIDGE
};

// A practised landing preference for this engine. Zero keeps the original inputs.
enum VehAILandingStyle
{
	LANDING_NORMAL, LANDING_CARRY, LANDING_SETTLE, LANDING_COUNT
};

enum VehAISequence
{
	SEQ_DEFAULT, SEQ_BANK, SEQ_SWEEP, SEQ_APEX, SEQ_LINK, SEQ_RUNOUT, SEQ_CARRY, SEQ_SETUP
};

typedef struct
{
	enum VehAISequence sequence;
	enum VehAILandingStyle landing;
	enum VehAIFirePlan firePlan;
	enum VehAIRoadTechnique technique;
	bool active, committed, hop, preserveSpeed, brake, allowSlide, wait, breakable;
	Vec3 road, target, further, interaction;
	bool guided;
	int previewBend;
	float previewDistance;
	bool manoeuvres, preparing, referenceAllowed, saveHop, runUp;
	int slideWindowTicks;
	int landingTurn;
	bool bankDrift; // Keep the original hop held for a steep shortcut exit.
	enum VehAIAirTurn airTurn;
	// A positive target enables a reviewed stretch of reserve building.
	int chargeTarget, chargeDirection;
	u16 carryBank, carryAngle; // Optional minimum bank and maximum steering demand for this charge window.
	float chargeDistance;
	bool linkedHop;
	enum VehAIEntryMode entryMode;
	enum VehAIExitMode exitMode;
	enum VehAIStairPhase stair;
	enum VehAIMomentum momentum;
	u16 trafficRange;
	enum VehAIReserveMode reserveMode;
	enum VehAIBoostTiming boostTiming;
	int reserveTarget;
	int airCarryThreshold;
	bool topUp;
	Vec3 launchDirection;
	int pathCount;
	Vec3 path[VEH_AI_MANOEUVRE_POINTS];
	const struct VehAISectorCue *sector;
} VehAIRoadPlan;

enum VehAIEntryMode VehAIRoad_Entry(unsigned engine);
enum VehAIForkMode VehAIRoad_Fork(unsigned engine);
void VehAIRoad_Budget(const struct Driver *driver, VehAIRoadPlan *plan);

enum VehAIShortcutCheck
{
	VEH_AI_SHORTCUT_UNCHECKED, VEH_AI_SHORTCUT_POLICY, VEH_AI_SHORTCUT_ROUTE,
	VEH_AI_SHORTCUT_SPEED, VEH_AI_SHORTCUT_HEIGHT, VEH_AI_SHORTCUT_READY
};
int VehAIRoad_ShortcutCheck(const struct Driver *driver);

// Immutable geometry/flow tables shared by the whole field. Driver decisions
// live in drivingAI and are captured by the existing driver-pool snapshots.
// Process-level comparison preference; the road network always remains active.
void VehAIRoad_SetGuideEnabled(bool enabled);
void VehAIRoad_BeginFrame(const struct GameTracker *game);
float VehAIRoad_SightFactor(unsigned engine, int fallback);
bool VehAIRoad_HasNetwork(void);
bool VehAIRoad_HasInteraction(void);
int VehAIRoad_ShortcutCount(int level, bool includeGates);
VehAIRoadPlan VehAIRoad_Plan(struct Driver *driver, Vec3 position, float lookahead, int skill, bool canBreakGate);
bool VehAIRoad_Pivot(struct Driver *driver, Vec3 position, const VehAIRoadPlan *plan);
// Adjust an unconstrained steering target in place and report whether the kart is on sloping ice.
bool VehAIRoad_IceLine(const struct Driver *driver, const VehAIRoadPlan *plan, Vec3 position, bool onPlan, Vec3 *target);
int VehAIRoad_SlideArc(const struct Driver *driver, const VehAIRoadPlan *plan, Vec3 position);
void VehAIRoad_Cancel(struct Driver *driver);
bool VehAIRoad_CornerLine(const struct Driver *driver, Vec3 position, float distance, Vec3 *points, int count);
bool VehAIRoad_Reference(const struct Driver *driver, Vec3 position, float distance, Vec3 *points, int count);
#endif
