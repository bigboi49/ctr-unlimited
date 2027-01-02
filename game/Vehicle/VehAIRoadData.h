#ifndef VEH_AI_ROAD_DATA_H
#define VEH_AI_ROAD_DATA_H

#include "VehAIRoad.h"
#include "VehAIArc.h"

// Internal planner data, shared with the offline track pack exporter.
enum { ROAD_ARC_DISABLED_HOP = -32768, ROAD_CORNER_REJOIN = 1050 };

typedef struct
{
	u16 quad, checkpoint, first, count;
	SVec3 center, corners[4];
	bool optional;
	u8 terrain, sourceCheckpoint;
} VehAIRoadArea;
typedef struct
{
	u16 to, kind, source;
	SVec3 a, b;
	u16 width, marginA, marginB, minSpeed, runup, launchWindow;
	SVec3 launch;
	bool launchAtGate;
	u8 approachWidth;
	u16 approachAngle;
	u8 airTurnMask, lateTurnMask, previewMask, coastTicks, exitTicks;
	bool hangTime;
	u8 precision;
	s8 lane;
	u8 runInMask;
} VehAIRoadEdge;

typedef struct
{
	SVec3 position;
	u16 checkpoint;
	bool connected, stayDown;
} VehAIRacingPoint;
typedef struct
{
	const VehAIRacingPoint *points;
	const u16 *anchors;
	int count, rejoin;
} VehAIRoadCurve;

// Practised together so a line that needs a particular approach to fire
// cannot inherit an unrelated brake or hop choice at the same corner.
typedef struct
{
	u8 line, fire;
} VehAIRoadPace;

enum VehAILine
{
	LINE_STANDARD, LINE_FLOW, LINE_ARC, LINE_COUNT
};
typedef struct
{
	u16 index;
	s16 angle;
} VehAIRoadHairpin;
typedef struct
{
	const u16 *entries;
	int entryCount;
	u16 joins[2], gates[2];
	u32 costs[2];
	u8 preferred; // Zero uses geometry. Practice can nominate gate 1 or 2.
} VehAIRoadSplit;
typedef struct
{
	u16 quad, area, middle;
	SVec3 mouth;
	bool step;
} VehAIRoadReturn;
typedef struct
{
	int level, numAreas, numEdges, quadCount, vertexCount, checkpointCount;
	const VehAIRoadArea *areas;
	const VehAIRoadEdge *edges;
	const u16 *flow, *jumpApproach, *rampApproach, *goals;
	const u8 *distance;
	int jumpFirst, jumpLast, rampFirst, rampLast, gate;
	const u16 (*extraJumps)[2];
	int extraJumpCount;
	bool terrainAware, manoeuvres;
	SVec3 gateAnchor;
	const VehAIRacingPoint *guide;
	const u16 *guideAnchors;
	int guideCount;
	const VehAIRacingPoint *cornerGuide;
	const u16 *cornerAnchors;
	int cornerCount, sideExitCount;
	const VehAIRoadReturn *returns;
	int returnCount;
	const VehAIRoadHairpin *hairpins;
	int hairpinCount;
	bool staggered;
	u8 technique[NUM_CLASSES];
	bool earlyCrest[NUM_CLASSES];
	bool carryRamps; // Practised alignment through mandatory gaps.
	s8 sight[NUM_CLASSES]; // Practised steering distance offset, in thousandths.
	const u8 (*sequences)[NUM_CLASSES];
	VehAIRoadCurve lines[LINE_COUNT];
	u8 lineByEngine[NUM_CLASSES];
	u8 fireByEngine[NUM_CLASSES];
	u8 landingByEngine[NUM_CLASSES];
	u8 reserveMode[NUM_CLASSES];
	u8 boostTiming[NUM_CLASSES];
	u8 airCarry[NUM_CLASSES], dropHop[NUM_CLASSES];
	u8 entryMode[NUM_CLASSES];
	u8 exitMode[NUM_CLASSES];
	u8 forkMode[NUM_CLASSES];
	u8 stepMode[NUM_CLASSES];
	u8 descentMode[NUM_CLASSES];
	const u8 *descent;
	const u8 (*momentum)[NUM_CLASSES];
	u16 trafficRange;
	const u8 *reserveTicks;
	const u8 *engineReserveTicks[NUM_CLASSES];
	const u8 *topUpMask;
	const VehAIRoadPace (*sections)[NUM_CLASSES];
	const VehAIRoadSplit *splits;
	int splitCount;
	const VehAIArc *arcs;
	u8 arcCount;
	const VehAIRoadJumpCue *jumpCues;
	u16 jumpCueCount;
	const VehAISectorCue *sectors;
	u16 sectorCount;
	u8 flowPlanes; // Zero keeps the original four navigation modes.
} VehAIRoadNetwork;

#endif
