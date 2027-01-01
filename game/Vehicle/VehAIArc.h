#ifndef VEH_AI_ARC_H
#define VEH_AI_ARC_H
#include <common.h>

// Sparse aims for a practised sequence. Progress is horizontal distance,
// not elapsed time. Drivers still choose their own turns, hops and boosts.
typedef struct
{
	SVec3 position;
	float distance;
	u16 sight;
	s16 hopLead;
} VehAIArcPoint;

typedef struct
{
	SVec3 position;
	u16 after, heading, width, tolerance, speed, reserves;
} VehAIArcGate;

typedef struct
{
	const VehAIArcPoint *points;
	const VehAIArcGate *gate;
	u16 first, last, width, speed, reserves, branch;
	u8 count, approach, exit;
	bool narrow;
	bool shortcut;
	bool engines[NUM_CLASSES];
	u8 airTurn;
	struct
	{
		u8 begin, end;
		u16 target;
		s8 direction;
		u16 carryBank, carryAngle;
	} charge;
	struct
	{
		u8 begin, end;
		bool shortDrift;
	} hops;
	// Optional learned approach envelope, measured relative to the first
	// road tangent. A miss keeps the ordinary, recoverable planner.
	struct
	{
		s16 minOffset, maxOffset, minHeading, maxHeading;
		u16 maxSpeed, maxBank;
	} entry;
	struct { u16 width, clearance, lead; } patrol;
	u16 jumpEdge; // Optional reviewed flight, one-based in this network.
	u16 exitClearance; // Usable half-width past the exit tangent. Zero keeps the current approach.
} VehAIArc;

typedef struct
{
	u16 link, minSpeed;
	u8 engines;
	SVec3 takeoff;
	u8 coastTicks; // Optional allowance on a long downhill approach.
	u8 exitTicks; // Lead the change of heading into a sharp landing turn.
	bool hangTime; // Consider the charged landing before a long run-up.
	u8 precision; // Percent of lateral variation replaced by the practised aim.
	s8 lane; // Desired position within the surveyed gate, -100..100.
} VehAIRoadJumpCue;

// A short, engine-specific stretch where practice found a useful
// change of driving rhythm. Values are preferences for the normal
// steering and shoulder-button decisions, never a recording of inputs.
typedef struct VehAISectorCue
{
	u16 first, last, maxBank;
	u8 engines, tapTicks, retryTicks, crest;
	s8 sightPercent;
} VehAISectorCue;

const VehAISectorCue *VehAIRoad_SectorCue(const struct Driver *driver);

// A read-only overlay for practice. One layout for the whole field, or one
// per driver for quick comparisons before validating a complete approach.
typedef struct
{
	const VehAIArc *arcs;
	const VehAIRoadJumpCue *jumps;
	const VehAISectorCue *sectors;
	int arcCount, jumpCount, sectorCount;
} VehAIPractice;

bool VehAIRoad_Practice(const VehAIPractice *options, int count);
#endif
