#include "VehAIRoad.h"
#include <platform/native_launch.h>
#include "VehAIArc.h"
#include <character_defaults.h>
#include <spectator_race.h>
#include "VehAI.h"
#include "VehAIWorld.h"
#include "VehAIManoeuvre.h"
#include "VehPhysForce.h"
#include "VehPhysJump.h"
#include <chaos/chaos.h>
#include <game/231/RB_Teeth.h>
#include <quadblock_vertices.h>
#include <math.h>
#include <string.h>
#include <platform/custom-tracks/native_track_library.h>

enum
{
	ROAD_NONE = 65535,
	ROAD_WALK = 0,
	ROAD_JUMP = 1,
	ROAD_DROP = 2,
	ROAD_RAMP = 3,
	ROAD_GATE = 4,
	ROAD_IDLE = 0,
	ROAD_APPROACH = 1,
	ROAD_FLIGHT = 2,
	ROAD_ALIGN = 3,
	ROAD_INTERACT = 4,
	ROAD_MAX_PORTALS = 32,
	ROAD_DROP_MIN_HEIGHT = 190,
	ROAD_DROP_MAX_HEIGHT = 1180,
	ROAD_DROP_PREVIEW_HEIGHT = 640,
	ROAD_LIP_CLOSE = 205,
	ROAD_LIP_AIM = 500,
	ROAD_LIP_DAMPING = 365,
	ROAD_LIP_RUNUP = 680,
	ROAD_LIP_OFFSET = 465,
	ROAD_DROP_HOP_MIN_SPEED = 12000,
	ROAD_DROP_HOP_ERROR = 410,
	ROAD_DROP_HOP_WIDTH = 420,
	ROAD_LONG_DROP = 1200,
	ROAD_DROP_RECOVERY_ERROR = 576,
	ROAD_RAMP_LATE_STEPS = 4,
	ROAD_RUNWAY_GRACE = 500,
	ROAD_ICE_NEXT_RAMP_TICKS = 18,
	ROAD_ICE_NEXT_RAMP_MAX = 1200,
	ROAD_BANK_COAST = 5,
	ROAD_BANK_MAX_COAST = 18,
	ROAD_JUMP_CUE_RADIUS = 128,
	ROAD_CROSS_EXIT_ANGLE = 260,
	ROAD_CROSS_EXIT_GATES = 4,
	ROAD_CROSS_FLOOR_TOLERANCE = 105,
	ROAD_CROSS_DROP_TOLERANCE = 180,
	ROAD_DROP_BLEND = 350,
	ROAD_DROP_EXIT_LEAD = 580,
	ROAD_COMMIT_DISTANCE = 2300,
	ROAD_DROP_PREVIEW = 1700,
	ROAD_LINK_TIMEOUT = 150,
	ROAD_GATE_COMMIT = 1500,
	ROAD_GATE_HOLD = 650,
	ROAD_GATE_SHOT_GRACE = 36,
	ROAD_PRECISE_LAUNCH_WIDTH = 80,
	ROAD_PRECISE_LAUNCH_ANGLE = 180,
	ROAD_GATE_RECOVERY_TICKS = 8,
	ROAD_RUNUP_PROBE_SPACING = 300,
	ROAD_RUNUP_PROBES = 8,
	ROAD_RUNOUT_MIN = 300,
	ROAD_RUNOUT_LEAD = 180,
	ROAD_CREST_HOP_TICKS = 19,
	ROAD_CREST_HEIGHT_MARGIN = 26, // about 0.4 m below the lip
	ROAD_GUIDE_SEARCH = 8,
	ROAD_GUIDE_SAMPLE_LIMIT = 48,
	ROAD_GUIDE_REJOIN = 700,
	ROAD_CORNER_BLEND = 2400,
	ROAD_CORNER_SPACING = 210, // LINE_SPACING in build_corner_guide.py
	ROAD_CORNER_JUMP_PREVIEW = 4,
	ROAD_GUIDE_PREVIEW_STEP = 400,
	ROAD_GUIDE_PREVIEW_SAMPLES = 8,
	ROAD_SPLIT_REJOIN_PREVIEW = 16,
	ROAD_SPLIT_COMPLETE_WINDOW = 8,
	ROAD_SPLIT_PREVIEW_DISTANCE = 1000,
	ROAD_SPLIT_EXPERT_VARIATION = 12,
	ROAD_SPLIT_VARIATION_STEP = 4,
	ROAD_SPLIT_MAX_DETOUR_PERCENT = 135,
	ROAD_RAMP_PREVIEW_SECTORS = 12,
	ROAD_RAMP_PREVIEW_DISTANCE = 5000,
	ROAD_PAD_APPROACH_STEP = 250,
	ROAD_PAD_APPROACH_SAMPLES = 3,
	ROAD_FALLBACK_GATE_DISTANCE = 700,
};
#include "VehAIRoadData.h"
#ifdef CTR_PACKED_ROADS
#include "VehAIRoadCache.h"
#include <platform/custom-tracks/native_road_pack.h>
#include <platform/native_log.h>
#include <stdlib.h>
#endif

#ifdef CTR_LOCAL_ROADS
#include <unlimited-roads/catalog.inc>
#include <unlimited-roads/custom.inc>
static const VehAIRoadNetwork *s_roadNetwork = &s_road_crash_cove;
#else
static const VehAIRoadNetwork *s_roadNetwork;
#endif
static VehAIPractice s_roadPractice[RACE_FIELD_CONFIG_MAX_RACERS];

static const VehAIPractice *VehAIRoad_PracticeFor(const struct Driver *driver)
{
	static const VehAIPractice empty = {0};
	const unsigned id = driver->driverID;
	return id < len(s_roadPractice) ? &s_roadPractice[id] : &empty;
}

static VehAIRoadPace VehAIRoad_PractisedPace(const struct Driver *driver, unsigned engine)
{
	const unsigned checkpoint = driver->checkpoint.currentIndex;
	if (engine >= NUM_CLASSES)
	{
		return (VehAIRoadPace){LINE_STANDARD, FIRE_STANDARD};
	}
	if (s_roadNetwork->sections && checkpoint < (unsigned)s_roadNetwork->checkpointCount)
	{
		return s_roadNetwork->sections[checkpoint][engine];
	}
	return (VehAIRoadPace){s_roadNetwork->lineByEngine[engine], s_roadNetwork->fireByEngine[engine]};
}

enum VehAIEntryMode VehAIRoad_Entry(unsigned engine)
{
	if (s_roadNetwork && engine < NUM_CLASSES)
	{
		return s_roadNetwork->entryMode[engine];
	}
	return ENTRY_NORMAL;
}

static enum VehAIExitMode VehAIRoad_Exit(unsigned engine)
{
	return s_roadNetwork && engine < NUM_CLASSES ? s_roadNetwork->exitMode[engine] : AI_EXIT_NORMAL;
}

enum VehAIForkMode VehAIRoad_Fork(unsigned engine)
{
	return s_roadNetwork && engine < NUM_CLASSES ? s_roadNetwork->forkMode[engine] : AI_FORK_NORMAL;
}

static enum VehAIStepMode VehAIRoad_Steps(unsigned engine)
{
	return s_roadNetwork && engine < NUM_CLASSES ? s_roadNetwork->stepMode[engine] : AI_STEP_NORMAL;
}

// An approach builds before the dry stretch. A protect-only driver
// leaves the climb alone and commits to the drift only with time in hand.
static enum VehAIStairPhase VehAIRoad_StairPhase(unsigned engine, int node, int reserve)
{
	enum { STAIR_PROTECT_RESERVE = 3500 };
	if (!s_roadNetwork || !s_roadNetwork->descent || engine >= NUM_CLASSES ||
	    node < 0 || node >= s_roadNetwork->numAreas)
	{
		return STAIR_NONE;
	}
	const enum VehAIDescentMode mode = s_roadNetwork->descentMode[engine];
	const enum VehAIStairPhase phase = s_roadNetwork->descent[node];
	if (mode == AI_DESCENT_NORMAL || (mode == AI_DESCENT_PROTECT &&
	    (phase == STAIR_APPROACH || (phase != STAIR_EXIT && reserve < STAIR_PROTECT_RESERVE))))
	{
		return STAIR_NONE;
	}
	return phase;
}

// Delaying a brake or changing the entry radius needs precise boost
// timing. Preserve the established steering strategies at every tier.
static enum VehAIMomentum VehAIRoad_TimedCorner(enum VehAIMomentum mode, int timing)
{
	enum { MIN_CORNER_TIMING = 92 };
	if (timing < MIN_CORNER_TIMING &&
	    (mode == MOMENTUM_ROLL || mode == MOMENTUM_EXIT || mode == MOMENTUM_ROUND))
	{
		return MOMENTUM_NORMAL;
	}
	return mode;
}

// Keep the validation choice consistent on the ground and during landings.
static u8 VehAIRoad_ReserveChoice(unsigned engine)
{
	if (SpectatorRace_TrialField(GAME_TRACKER))
	{
		const int option = NativeLaunch_Get()->trialReserve;
		if (option > 0 && option <= RESERVE_COUNT) return (u8)(option - 1);
	}
	return s_roadNetwork->reserveMode[engine];
}

// The reserve target is an observation from practice. It never enters
// the physics calculations and includes no assumed future boost.
void VehAIRoad_Budget(const struct Driver *driver, VehAIRoadPlan *plan)
{
	plan->reserveMode = RESERVE_DEFAULT;
	plan->reserveTarget = 0;
	plan->boostTiming = BOOST_TIMING_STANDARD;
	plan->airCarryThreshold = 0;
	plan->topUp = false;
	// Charge arcs supply their own steering. They can use the airborne
	// policy even when the general manoeuvre planner is not steering.
	if (plan->active && (plan->chargeTarget || plan->airTurn != AI_AIR_NONE) && s_roadNetwork &&
	    VehAI_ExpertTurn(driver) && VehAI_ExpertSlide(driver) && !driver->drivingAI.rescueTicks)
	{
		const unsigned engine = Character_DriverEngine(driver->driverID);
		if (engine < NUM_CLASSES)
		{
			plan->airCarryThreshold = plan->carryBank ? plan->carryBank : 32 * s_roadNetwork->airCarry[engine];
		}
	}
	const unsigned gate = driver->checkpoint.currentIndex;
	if (!plan->active || !plan->manoeuvres || !s_roadNetwork || !s_roadNetwork->reserveTicks ||
	    gate >= (unsigned)s_roadNetwork->checkpointCount || !VehAI_ExpertTurn(driver) || !VehAI_ExpertSlide(driver) ||
	    plan->breakable || plan->wait || driver->drivingAI.rescueTicks || driver->drivingAI.reverseTicks ||
	    driver->instTntRecv || driver->clockReceive || driver->drivingAI.yieldAction)
	{
		return;
	}
	const unsigned engine = Character_DriverEngine(driver->driverID);
	if (engine < NUM_CLASSES)
	{
		plan->topUp = s_roadNetwork->topUpMask && (s_roadNetwork->topUpMask[gate] & (1u << engine));
		plan->reserveMode = VehAIRoad_ReserveChoice(engine);
		plan->boostTiming = s_roadNetwork->boostTiming[engine];
		if (plan->reserveMode != RESERVE_DEFAULT || plan->boostTiming != BOOST_TIMING_STANDARD)
		{
			const u8 *ticks = s_roadNetwork->engineReserveTicks[engine];
			plan->reserveTarget = 32 * (ticks ? ticks[gate] : s_roadNetwork->reserveTicks[gate]);
		}
	}
}

static bool s_roadGuideEnabled;
// Diagnostic observations only; rebuilt for each driver's decision, not state.
static int s_roadShortcutCheck[RACE_FIELD_CONFIG_MAX_RACERS];
int VehAIRoad_ShortcutCheck(const struct Driver *driver)
{
	return driver->driverID < len(s_roadShortcutCheck) ? s_roadShortcutCheck[driver->driverID] : VEH_AI_SHORTCUT_UNCHECKED;
}
static bool VehAIRoad_Manoeuvres(void)
{
	return s_roadNetwork->manoeuvres && VehAIManoeuvre_IsEnabled();
}
void VehAIRoad_SetGuideEnabled(bool enabled)
{
	s_roadGuideEnabled = enabled;
}
static bool s_roadGateOpen;
static bool s_roadFastTerrain;
static int s_sideExit = ROAD_NONE;
static RBTeethObservation s_roadGate;
static bool s_roadRaceChoices;
static const VehAIRoadSplit *s_roadSplit;
static int s_roadSplitOption;
static bool s_roadSplitGateAtKart, s_roadSplitPassedGate, s_roadSplitJoined;

static void VehAIRoad_StartFlow(void)
{
	s_roadSplitPassedGate = s_roadSplitGateAtKart;
	s_roadSplitJoined = false;
}

// Store only one course at a time. This is also the negative
// lookup cache, so a course without a companion file does no per-tick I/O.
#ifdef CTR_PACKED_ROADS
static unsigned s_roadRevision;
static bool s_roadReported;
static VehAIRoadCache s_packedRoad;
static const VehAIRoadNetwork *VehAIRoad_Packed(int level, const struct NativeTrackMetadata *track)
{
	static unsigned char *contents;
	static int loadedLevel = -2;
	static char identity[128], path[1024];
	const char *id = track ? track->identity : "";
	const char *file = track ? track->levPath : "";
	if (!file || strlen(id) >= sizeof(identity) || strlen(file) >= sizeof(path))
	{
		return NULL;
	}
	if (loadedLevel != level || strcmp(identity, id) != 0 || strcmp(path, file) != 0)
	{
		loadedLevel = level;
		strcpy(identity, id);
		strcpy(path, file);
		s_roadRevision++;
		s_roadReported = false;
		free(contents);
		memset(&s_packedRoad, 0, sizeof(s_packedRoad));
		size_t size;
		contents = track ? NativeRoadPack_Load(identity, path, &size) : NativeRoadPack_LoadOriginal(level, &size);
		if (contents)
		{
			RoadStream stream = {contents, size, 0, false};
			if (!RoadCache_Transfer(&stream, &s_packedRoad) || s_packedRoad.net.level != (track ? -1 : level))
			{
				free(contents);
				contents = NULL;
				memset(&s_packedRoad, 0, sizeof(s_packedRoad));
				Platform_LogWarn("[Track AI] Unsupported plan layout for level %d.\n", level);
			}
		}
	}
	return contents ? &s_packedRoad.net : NULL;
}
#endif

static const VehAIRoadNetwork *VehAIRoad_Network(int level)
{
#if defined(CTR_LOCAL_ROADS) || defined(CTR_PACKED_ROADS)
	// The installed order is mutable. Match the persistent ID, then let
	// BeginFrame verify the actual road mesh before enabling the planner.
	if (level >= NATIVE_TRACK_CUSTOM_ID_BASE)
	{
		const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(NativeTrackLibrary_Current(), level);
		if (track && track->identity)
		{
#ifdef CTR_LOCAL_ROADS
			for (int i = 0; i < len(s_customRoadNetworks); i++)
			{
				if (s_customRoadNetworks[i].identity && strcmp(track->identity, s_customRoadNetworks[i].identity) == 0)
				{
					return s_customRoadNetworks[i].network;
				}
			}
#endif
#ifdef CTR_PACKED_ROADS
			return VehAIRoad_Packed(level, track);
#endif
		}
		return NULL;
	}
#endif
#ifdef CTR_LOCAL_ROADS
	for (int i = 0; i < len(s_roadNetworks); i++)
	{
		if (s_roadNetworks[i]->level == level)
		{
			return s_roadNetworks[i];
		}
	}
#elif defined(CTR_PACKED_ROADS)
	if (level >= DINGO_CANYON && level <= TURBO_TRACK)
	{
		return VehAIRoad_Packed(level, NULL);
	}
#else
	(void)level;
#endif
	return NULL;
}

int VehAIRoad_ShortcutCount(int level, bool includeGates)
{
	const VehAIRoadNetwork *network = VehAIRoad_Network(level);
	if (!network) { return 0; }
	return (network->jumpFirst >= 0) + network->extraJumpCount + (includeGates && network->gate);
}

// A positive value identifies a whole approach, not its current frame or
// polygon. Zero means it is outside all optional jump windows.
static int VehAIRoad_JumpSector(int checkpoint, int preview)
{
	for (int window = -1; window < s_roadNetwork->extraJumpCount; window++)
	{
		const int first = window < 0 ? s_roadNetwork->jumpFirst : s_roadNetwork->extraJumps[window][0];
		const int last = window < 0 ? s_roadNetwork->jumpLast : s_roadNetwork->extraJumps[window][1];
		if (first >= 0 && ((checkpoint >= first && checkpoint <= last) ||
		                  (preview && s_roadNetwork->distance[checkpoint * s_roadNetwork->checkpointCount + first] <= preview)))
		{
			return window + 2;
		}
	}
	return 0;
}

static int VehAIRoad_NextEdge(int mode, int goal, int node)
{
	const VehAIRoadNetwork *network = s_roadNetwork;
	// Dense networks can store one or two unique modes. The compiler
	// compares whole planes before discarding identical upper halves.
	if (network->flowPlanes)
	{
		mode &= network->flowPlanes - 1;
	}
	return network->flow[(mode * network->checkpointCount + goal) * network->numAreas + node];
}

static int VehAIRoad_Flow(int goal, int node)
{
	if (s_sideExit != ROAD_NONE && s_roadNetwork->edges[s_sideExit].source == node)
	{
		return s_sideExit;
	}
	const int mode = (s_roadGateOpen ? 2 : 0) + (s_roadFastTerrain ? 1 : 0);
	if (s_roadSplit)
	{
		const int cp = s_roadNetwork->areas[node].checkpoint;
		const int gate = s_roadSplit->gates[s_roadSplitOption], join = s_roadSplit->joins[s_roadSplitOption];
		const int gateToJoin = s_roadNetwork->distance[gate * s_roadNetwork->checkpointCount + join];
		const int afterJoin = s_roadNetwork->distance[join * s_roadNetwork->checkpointCount + cp];
		const int afterGate = s_roadNetwork->distance[gate * s_roadNetwork->checkpointCount + cp];
		s_roadSplitJoined |= afterJoin < ROAD_SPLIT_REJOIN_PREVIEW;
		s_roadSplitPassedGate |= afterGate <= gateToJoin;
		if (s_roadSplitJoined)
		{
			// Preview continues forward after the rejoin, never toward the old gate.
			goal = s_roadNetwork->goals[cp];
		}
		else
		{
			goal = s_roadSplitPassedGate ? join : gate;
		}
	}
	return VehAIRoad_NextEdge(mode, goal, node);
}

// Eligibility is recomputed, so a load, restart or restored state cannot leave
// a borrowed level pointer or graph allocation alive. Each compiled network
// is only admitted against its matching retail collision layout.
static bool s_roadAvailable;

// Only immutable compiled area indices survive a frame. The level mesh is
// still checked every frame. Oversized networks use the original full scan.
// Index physical floor bounds once per immutable network. Indexing by all
// nearby checkpoints duplicates each floor up to 21 times on a simple loop.
enum
{
	ROAD_CELL_SHIFT = 9,
	ROAD_CELL_COUNT = 1 << (16 - ROAD_CELL_SHIFT),
	ROAD_GRID_SIZE = ROAD_CELL_COUNT * ROAD_CELL_COUNT
};

typedef struct
{
	int x0, z0, x1, z1;
} VehAIRoadBounds;

static const VehAIRoadNetwork *s_locationNetwork;
static u16 s_locationStart[ROAD_GRID_SIZE + 1], s_locationAreas[32768];

static int VehAIRoad_Cell(int coordinate)
{
	if (coordinate <= -32768) { return 0; }
	if (coordinate >= 32767) { return ROAD_CELL_COUNT - 1; }
	return (coordinate + 32768) >> ROAD_CELL_SHIFT;
}

static VehAIRoadBounds VehAIRoad_Cells(const VehAIRoadArea *area)
{
	int x0 = area->corners[0].x, x1 = x0;
	int z0 = area->corners[0].z, z1 = z0;
	for (int i = 1; i < 4; ++i)
	{
		const SVec3 p = area->corners[i];
		if (p.x < x0) { x0 = p.x; }
		if (p.x > x1) { x1 = p.x; }
		if (p.z < z0) { z0 = p.z; }
		if (p.z > z1) { z1 = p.z; }
	}
	// Height accepts two barycentric weights as low as -0.02. Include
	// the whole tolerance plus a rounding unit, including across seams.
	const int dx = (x1 - x0) / 25 + 2, dz = (z1 - z0) / 25 + 2;
	return (VehAIRoadBounds){VehAIRoad_Cell(x0 - dx), VehAIRoad_Cell(z0 - dz),
	                         VehAIRoad_Cell(x1 + dx), VehAIRoad_Cell(z1 + dz)};
}

static bool VehAIRoad_NearCheckpoint(const VehAIRoadNetwork *net, int checkpoint, int sector)
{
	return net->distance[checkpoint * net->checkpointCount + sector] <= 12 ||
	       net->distance[sector * net->checkpointCount + checkpoint] <= 8;
}

static void VehAIRoad_IndexLocations(const VehAIRoadNetwork *net)
{
	static const VehAIRoadNetwork *attempted;
#ifdef CTR_PACKED_ROADS
	static unsigned indexedRevision;
	if (indexedRevision != s_roadRevision)
	{
		attempted = NULL; // A new track can reuse the same cache address.
		indexedRevision = s_roadRevision;
	}
#endif
	if (net == attempted) { return; }
	attempted = net;
	s_locationNetwork = NULL;
	if (net->numAreas > len(s_locationAreas)) { return; }
	memset(s_locationStart, 0, sizeof(s_locationStart));
	int used = 0;
	for (int i = 0; i < net->numAreas; ++i)
	{
		const VehAIRoadBounds cells = VehAIRoad_Cells(&net->areas[i]);
		used += (cells.x1 - cells.x0 + 1) * (cells.z1 - cells.z0 + 1);
		if (used > len(s_locationAreas)) { return; }
		for (int z = cells.z0; z <= cells.z1; ++z)
		{
			for (int x = cells.x0; x <= cells.x1; ++x)
			{
				++s_locationStart[z * ROAD_CELL_COUNT + x];
			}
		}
	}
	for (int cell = 1; cell <= ROAD_GRID_SIZE; ++cell)
	{
		s_locationStart[cell] += s_locationStart[cell - 1];
	}
	// Fill backwards so shared edges resolve in the exact order of a scan.
	for (int i = net->numAreas - 1; i >= 0; --i)
	{
		const VehAIRoadBounds cells = VehAIRoad_Cells(&net->areas[i]);
		for (int z = cells.z0; z <= cells.z1; ++z)
		{
			for (int x = cells.x0; x <= cells.x1; ++x)
			{
				s_locationAreas[--s_locationStart[z * ROAD_CELL_COUNT + x]] = (u16)i;
			}
		}
	}
	s_locationNetwork = net;
}

float VehAIRoad_SightFactor(unsigned engine, int fallback)
{
	if (engine >= NUM_CLASSES) { return 1.0f; }
	const int offset = s_roadAvailable && s_roadNetwork ? s_roadNetwork->sight[engine] : fallback;
	return (1000 + offset) / 1000.0f;
}

bool VehAIRoad_HasNetwork(void)
{
	return s_roadAvailable;
}

bool VehAIRoad_HasInteraction(void)
{
	return s_roadAvailable && s_roadGate.available && !s_roadGate.open;
}

void VehAIRoad_BeginFrame(const struct GameTracker *game)
{
	s_roadSplit = NULL;
	s_roadRaceChoices = !SpectatorRace_TrialRules(game);
	s_sideExit = ROAD_NONE;
	s_roadAvailable = false;
	s_roadGateOpen = false;
	s_roadFastTerrain = false;
	s_roadGate = (RBTeethObservation){0};
	const VehAIRoadNetwork *network = VehAIRoad_Network(game->levelID);
	if (!network || !game->level1 || !game->level1->ptr_mesh_info)
	{
		return;
	}
	const struct mesh_info *mesh = game->level1->ptr_mesh_info;
	s_roadNetwork = network;
	if (mesh->numQuadBlock != network->quadCount || mesh->numVertex != network->vertexCount || game->level1->cnt_restart_points != network->checkpointCount)
	{
		return;
	}
	const int corners[] = {0, 1, 3, 2};
	for (int i = 0; i < s_roadNetwork->numAreas; i++)
	{
		const VehAIRoadArea *area = &s_roadNetwork->areas[i];
		const struct QuadBlock *quad = &mesh->ptrQuadBlockArray[area->quad];
		if (quad->checkpointIndex != area->sourceCheckpoint || !(quad->quadFlags & QUADBLOCK_FLAG_GROUND) ||
		    (quad->quadFlags & (QUADBLOCK_FLAG_KILL_PLANE | QUADBLOCK_FLAG_NO_COLLISION_RESPONSE)))
		{
			return;
		}
		for (int corner = 0; corner < len(corners); corner++)
		{
			const SVec3 actual = mesh->ptrVertexArray[QuadBlock_VertexIndex(quad, corners[corner])].pos;
			const SVec3 expected = area->corners[corner];
			if (actual.x != expected.x || actual.y != expected.y || actual.z != expected.z)
			{
				return;
			}
		}
	}
	VehAIRoad_IndexLocations(network);
	s_roadAvailable = true;
#ifdef CTR_PACKED_ROADS
	if (network == &s_packedRoad.net && !s_roadReported)
	{
		Platform_Log("[Track AI] Activated packed route. Level %d, %d areas, %d arcs, %d splits.\n",
		             game->levelID, network->numAreas, network->arcCount, network->splitCount);
		s_roadReported = true;
	}
#endif
	if (network->gate)
	{
		s_roadGate = RB_Teeth_Observe((Vec3){network->gateAnchor.x, network->gateAnchor.y, network->gateAnchor.z});
		// Model origins may sit on a hinge/post. Aim through the reviewed opening.
		s_roadGate.position = (Vec3){network->gateAnchor.x, network->gateAnchor.y, network->gateAnchor.z};
		s_roadGateOpen = s_roadGate.open;
	}
}

static Vec3 VehAIRoad_Vector(SVec3 point)
{
	return (Vec3){point.x, point.y, point.z};
}
static float VehAIRoad_Distance(Vec3 a, Vec3 b)
{
	return hypotf(a.x - b.x, a.z - b.z);
}
static float VehAIRoad_Cross(Vec3 a, Vec3 b, Vec3 c)
{
	return (float)(b.x - a.x) * (c.z - a.z) - (float)(b.z - a.z) * (c.x - a.x);
}
static Vec3 VehAIRoad_Lerp(Vec3 a, Vec3 b, float t)
{
	return (Vec3){a.x + (int)((b.x - a.x) * t), a.y + (int)((b.y - a.y) * t), a.z + (int)((b.z - a.z) * t)};
}

static bool VehAIRoad_Height(const VehAIRoadArea *area, Vec3 p, float *height)
{
	for (int i = 1; i < 3; i++)
	{
		Vec3 a = VehAIRoad_Vector(area->corners[0]), b = VehAIRoad_Vector(area->corners[i]), c = VehAIRoad_Vector(area->corners[i + 1]);
		const float denominator = VehAIRoad_Cross(a, b, c);
		if (fabsf(denominator) < 1)
		{
			continue;
		}
		const float u = VehAIRoad_Cross(p, b, c) / denominator, v = VehAIRoad_Cross(a, p, c) / denominator;
		if (u >= -.02f && v >= -.02f && u + v <= 1.02f)
		{
			*height = u * a.y + v * b.y + (1 - u - v) * c.y;
			return true;
		}
	}
	return false;
}

static int VehAIRoad_Locate(Vec3 position, int checkpoint)
{
	if (checkpoint < 0 || checkpoint >= s_roadNetwork->checkpointCount)
	{
		return -1;
	}
	int result = -1;
	float best = 1e20f;
	const bool indexed = s_locationNetwork == s_roadNetwork;
	const int cell = VehAIRoad_Cell(position.z) * ROAD_CELL_COUNT + VehAIRoad_Cell(position.x);
	const int first = indexed ? s_locationStart[cell] : 0;
	const int end = indexed ? s_locationStart[cell + 1] : s_roadNetwork->numAreas;
	for (int entry = first; entry < end; entry++)
	{
		const int i = indexed ? s_locationAreas[entry] : entry;
		const VehAIRoadArea *area = &s_roadNetwork->areas[i];
		if (!VehAIRoad_NearCheckpoint(s_roadNetwork, checkpoint, area->checkpoint))
		{
			continue;
		}
		float height;
		if (VehAIRoad_Height(area, position, &height))
		{
			const float distance = fabsf(position.y - height);
			if (distance < best && distance < 650)
			{
				best = distance;
				result = i;
			}
		}
	}
	return result;
}

// Retail forks can begin with unlabelled floor. A kart knocked across
// the divider still reports the old branch until the next marked quad.
// Only accept the actual contacted floor, near a common predecessor.
static int VehAIRoad_BranchFloor(const struct mesh_info *mesh, const struct QuadBlock *floor, Vec3 position, int checkpoint)
{
	const VehAIRoadNetwork *net = s_roadNetwork;
	if (!mesh || !floor || checkpoint < 0 || checkpoint >= net->checkpointCount)
	{
		return -1;
	}
	for (int i = 0; i < net->numAreas; i++)
	{
		const VehAIRoadArea *area = &net->areas[i];
		if (area->sourceCheckpoint != 255 || floor != &mesh->ptrQuadBlockArray[area->quad])
		{
			continue;
		}
		float height;
		if (!VehAIRoad_Height(area, position, &height) || fabsf(height - position.y) > 140)
		{
			return -1;
		}
		for (int cp = 0; cp < net->checkpointCount; cp++)
		{
			const u8 *distance = &net->distance[cp * net->checkpointCount];
			if (distance[checkpoint] <= 4 && distance[area->checkpoint] <= 4)
			{
				return i;
			}
		}
		return -1;
	}
	return -1;
}

static int VehAIRoad_Goal(int checkpoint)
{
	return s_roadNetwork->goals[checkpoint];
}

static bool VehAIRoad_SlowArea(int node)
{
	const int terrain = s_roadNetwork->areas[node].terrain;
	const int scale = terrain < len(data.MetaDataTerrain) ? data.MetaDataTerrain[terrain].speedMultiplier : 256;
	return scale > 0 && scale < 256;
}

static bool VehAIRoad_FastTerrain(const struct Driver *driver, int node, int goal)
{
	if (!s_roadNetwork->terrainAware)
	{
		return false;
	}
	float distance = 0;
	// Even a kart knocked onto dirt must afford the remaining rough route.
	// Otherwise ordinary flow favours rejoining firm ground ahead.
	bool entered = VehAIRoad_SlowArea(node);
	const int mode = (s_roadGateOpen ? 2 : 0) + 1;
	for (int step = 0; step < ROAD_MAX_PORTALS; step++)
	{
		const int next = VehAIRoad_NextEdge(mode, goal, node);
		if (next == ROAD_NONE)
		{
			if (entered && VehAIRoad_SlowArea(node))
			{
				// The current course goal may lie midway through the dirt.
				// Continue budgeting until a real road exit, not just that gate.
				goal = VehAIRoad_Goal(s_roadNetwork->areas[node].checkpoint);
				continue;
			}
			return false;
		}
		const VehAIRoadEdge *edge = &s_roadNetwork->edges[next];
		if (edge->kind == ROAD_GATE && !s_roadGate.open)
		{
			return false;
		}
		if (edge->kind != ROAD_WALK && edge->kind != ROAD_GATE)
		{
			return false;
		}
		distance += VehAIRoad_Distance(VehAIRoad_Vector(s_roadNetwork->areas[node].center), VehAIRoad_Vector(s_roadNetwork->areas[edge->to].center));
		node = edge->to;
		if (entered && !VehAIRoad_SlowArea(node))
		{
			return VehAIWorld_CanCarryOffroad(driver, distance);
		}
		entered |= VehAIRoad_SlowArea(node);
	}
	return false;
}

// Pull a corridor through area portals, keeping tyre clearance at corners.
// This derives a fresh route from the kart's position, not a recorded line.
static int VehAIRoad_Funnel(Vec3 start, Vec3 left[], Vec3 right[], int count, Vec3 output[])
{
	Vec3 apex = start, l = start, r = start;
	int apexIndex = 0, leftIndex = 0, rightIndex = 0, written = 0;
	output[written++] = start;
	for (int i = 0; i < count && written < ROAD_MAX_PORTALS; i++)
	{
		if (VehAIRoad_Cross(apex, r, right[i]) <= 0)
		{
			if (VehAIRoad_Distance(apex, r) < 1 || VehAIRoad_Cross(apex, l, right[i]) > 0)
			{
				r = right[i];
				rightIndex = i;
			}
			else
			{
				output[written++] = l;
				apex = l;
				apexIndex = leftIndex;
				l = r = apex;
				leftIndex = rightIndex = apexIndex;
				i = apexIndex;
				continue;
			}
		}
		if (VehAIRoad_Cross(apex, l, left[i]) >= 0)
		{
			if (VehAIRoad_Distance(apex, l) < 1 || VehAIRoad_Cross(apex, r, left[i]) < 0)
			{
				l = left[i];
				leftIndex = i;
			}
			else
			{
				output[written++] = r;
				apex = r;
				apexIndex = rightIndex;
				l = r = apex;
				leftIndex = rightIndex = apexIndex;
				i = apexIndex;
			}
		}
	}
	if (count && written < ROAD_MAX_PORTALS && VehAIRoad_Distance(output[written - 1], left[count - 1]) >= 1)
	{
		output[written++] = left[count - 1];
	}
	return written;
}

// Share an engine's practised aim between preview and takeoff. Normal road
// connections have no launch cue and do not require a scratch copy.
static const VehAIRoadEdge *VehAIRoad_DriverEdge(const struct Driver *driver, int index, VehAIRoadEdge *scratch)
{
	const VehAIRoadEdge *edge = &s_roadNetwork->edges[index];
	const VehAIPractice *practice = VehAIRoad_PracticeFor(driver);
	if (edge->kind == ROAD_WALK || (!practice->jumpCount && !s_roadNetwork->jumpCueCount) || !VehAI_ExpertTurn(driver))
	{
		return edge;
	}
	const unsigned engine = Character_DriverEngine(driver->driverID);
	for (int i = 0; i < practice->jumpCount + s_roadNetwork->jumpCueCount; i++)
	{
		const VehAIRoadJumpCue *cue = i < practice->jumpCount ? &practice->jumps[i] : &s_roadNetwork->jumpCues[i - practice->jumpCount];
		if (cue->link == index && engine < NUM_CLASSES && (cue->engines & (1u << engine)))
		{
			*scratch = *edge;
			scratch->a = cue->takeoff;
			scratch->minSpeed = cue->minSpeed;
			scratch->coastTicks = cue->coastTicks;
			scratch->exitTicks = cue->exitTicks;
			scratch->hangTime = cue->hangTime;
			scratch->precision = cue->precision;
			scratch->lane = cue->lane;
			return scratch;
		}
	}
	return edge;
}

static int VehAIRoad_Corridor(const struct Driver *driver, int node, int goal, int candidate, Vec3 position, Vec3 output[], int *link)
{
	VehAIRoad_StartFlow();
	Vec3 left[ROAD_MAX_PORTALS], right[ROAD_MAX_PORTALS];
	int count = 0;
	*link = -1;
	for (int step = 0; step < ROAD_MAX_PORTALS - 1; step++)
	{
		const int next = candidate == ROAD_JUMP   ? s_roadNetwork->jumpApproach[node]
		                 : candidate == ROAD_RAMP ? s_roadNetwork->rampApproach[node]
		                                          : VehAIRoad_Flow(goal, node);
		if (next == ROAD_NONE)
		{
			break;
		}
		VehAIRoadEdge approachEdge;
		const VehAIRoadEdge *edge = VehAIRoad_DriverEdge(driver, next, &approachEdge);
		Vec3 a = VehAIRoad_Vector(edge->a), b = VehAIRoad_Vector(edge->b);
		if (edge->kind == ROAD_GATE && !s_roadGate.open)
		{
			*link = next;
			left[count] = right[count] = VehAIRoad_Vector(s_roadNetwork->areas[node].center);
			return VehAIRoad_Funnel(position, left, right, count + 1, output);
		}
		if (edge->kind != ROAD_WALK && edge->kind != ROAD_GATE)
		{
			*link = next;
			if (!VehAIRoad_Manoeuvres() && (edge->kind == ROAD_JUMP || edge->kind == ROAD_RAMP))
			{
				const float length = VehAIRoad_Distance(a, b);
				const float dx = (b.x - a.x) / length, dz = (b.z - a.z) / length;
				const float along = (position.x - a.x) * dx + (position.z - a.z) * dz;
				if (along < -edge->runup)
				{
					a = (Vec3){a.x - (int)(dx * edge->runup), a.y - 20, a.z - (int)(dz * edge->runup)};
				}
				else if (along > 0)
				{
					a = b;
				}
			}
			left[count] = right[count] = a;
			count++;
			return VehAIRoad_Funnel(position, left, right, count, output);
		}
		const float length = VehAIRoad_Distance(a, b);
		const float marginA = fminf(.4f, edge->marginA / fmaxf(1, length));
		const float marginB = fminf(.4f, edge->marginB / fmaxf(1, length));
		Vec3 innerA = VehAIRoad_Lerp(a, b, marginA), innerB = VehAIRoad_Lerp(b, a, marginB);
		const Vec3 from = VehAIRoad_Vector(s_roadNetwork->areas[node].center), to = VehAIRoad_Vector(s_roadNetwork->areas[edge->to].center);
		const bool aLeft = VehAIRoad_Cross(from, to, a) < 0;
		left[count] = aLeft ? innerA : innerB;
		right[count] = aLeft ? innerB : innerA;
		count++;
		node = edge->to;
	}
	left[count] = right[count] = VehAIRoad_Vector(s_roadNetwork->areas[node].center);
	return VehAIRoad_Funnel(position, left, right, count + 1, output);
}

static Vec3 VehAIRoad_Along(Vec3 path[], int count, float distance)
{
	for (int i = 1; i < count; i++)
	{
		const float length = VehAIRoad_Distance(path[i - 1], path[i]);
		if (length > distance)
		{
			return VehAIRoad_Lerp(path[i - 1], path[i], distance / length);
		}
		distance -= length;
	}
	return path[count - 1];
}

static Vec3 VehAIRoad_AlongRoad(Vec3 path[], int count, float distance, int node, int goal, int candidate)
{
	VehAIRoad_StartFlow();
	Vec3 point = VehAIRoad_Along(path, count, distance);
	float best = 1e20f, roadHeight = point.y;
	// A funnel is an XZ corridor. Its long segments must not interpolate the
	// height of a distant hill through the flat road before it.
	for (int step = 0; step < ROAD_MAX_PORTALS; step++)
	{
		float height;
		if (VehAIRoad_Height(&s_roadNetwork->areas[node], point, &height) && fabsf(height - point.y) < best)
		{
			best = fabsf(height - point.y);
			roadHeight = height;
		}
		const int edge = candidate == ROAD_JUMP   ? s_roadNetwork->jumpApproach[node]
		                 : candidate == ROAD_RAMP ? s_roadNetwork->rampApproach[node]
		                                          : VehAIRoad_Flow(goal, node);
		if (edge == ROAD_NONE || (s_roadNetwork->edges[edge].kind != ROAD_WALK && s_roadNetwork->edges[edge].kind != ROAD_GATE))
		{
			break;
		}
		node = s_roadNetwork->edges[edge].to;
	}
	point.y = (int)roadHeight;
	return point;
}

static bool VehAIRoad_ClearRunup(int node, Vec3 position, Vec3 takeoff, int kind)
{
	if (node < 0)
	{
		return false;
	}
	const int goal = VehAIRoad_Goal(s_roadNetwork->areas[node].checkpoint);
	Vec3 path[] = {position, takeoff};
	const float length = VehAIRoad_Distance(position, takeoff);
	const int steps = (int)fmaxf(1, fminf(ROAD_RUNUP_PROBES, ceilf(length / ROAD_RUNUP_PROBE_SPACING)));
	Vec3 previous = position;
	for (int i = 1; i <= steps; i++)
	{
		const Vec3 point = VehAIRoad_AlongRoad(path, 2, length * i / steps, node, goal, kind);
		if (!VehAIWorld_ClearCorridor(previous, point))
		{
			return false;
		}
		previous = point;
	}
	return true;
}

// Some landings lead straight into a different kind of mandatory
// crossing. Look for a ramp after a drop (or the reverse) over at most
// three walk edges. This bounded search runs only on a cancelled link.
static bool VehAIRoad_ChainedCrossing(const VehAIRoadEdge *edge)
{
	if (edge->kind != ROAD_DROP && edge->kind != ROAD_RAMP) { return false; }
	const int nextKind = edge->kind == ROAD_DROP ? ROAD_RAMP : ROAD_DROP;
	int areas[32] = {edge->to};
	int start = 0, end = 1;
	for (int depth = 0; depth <= 3 && start < end; ++depth)
	{
		const int until = end;
		while (start < until)
		{
			const VehAIRoadArea *area = &s_roadNetwork->areas[areas[start++]];
			for (int i = area->first; i < area->first + area->count; ++i)
			{
				const VehAIRoadEdge *candidate = &s_roadNetwork->edges[i];
				if (candidate->kind == nextKind &&
				    VehAIRoad_Distance(VehAIRoad_Vector(edge->b), VehAIRoad_Vector(candidate->a)) < 3000)
				{
					return true;
				}
				if (depth < 3 && candidate->kind == ROAD_WALK && end < len(areas))
				{
					int j = 0;
					while (j < end && areas[j] != candidate->to) { ++j; }
					if (j == end) { areas[end++] = candidate->to; }
				}
			}
		}
	}
	return false;
}

static void VehAIRoad_ReleaseLink(struct Driver *driver, bool landed)
{
	if (driver->drivingAI.arc.flight) { driver->drivingAI.shortcutAborts++; }
	driver->drivingAI.arc = (VehAIArcState){0};
	if (driver->drivingAI.roadPhase)
	{
		if (driver->drivingAI.roadLink > 0 && driver->drivingAI.roadLink <= s_roadNetwork->numEdges &&
		    s_roadNetwork->edges[driver->drivingAI.roadLink - 1].kind == ROAD_JUMP)
		{
			if (landed) { driver->drivingAI.shortcutSuccesses++; }
			else { driver->drivingAI.shortcutAborts++; }
			driver->drivingAI.roadAttemptLap = driver->lapIndex + 1;
		}
		// Cancelling a compulsory crossing (contact, a late touchdown or a
		// reverse) must not disable the next ramp for three seconds. Keep
		// the full retry lockout on optional jumps and interactive gates.
		const int link = driver->drivingAI.roadLink - 1;
		const bool chain = link >= 0 && link < s_roadNetwork->numEdges &&
		                   VehAIRoad_ChainedCrossing(&s_roadNetwork->edges[link]);
		driver->drivingAI.roadCooldown = chain ? 8 : 90;
	}
	driver->drivingAI.roadPhase = ROAD_IDLE;
	driver->drivingAI.roadTicks = driver->drivingAI.roadAirborne = driver->drivingAI.roadLink = 0;
}

void VehAIRoad_Cancel(struct Driver *driver)
{
	VehAIRoad_ReleaseLink(driver, false);
}

static bool VehAIRoad_CanChoose(const struct Driver *driver, int skill, int opportunity)
{
	const int chance = VehAI_ShortcutChance(driver, skill);
	if (chance <= 0 || driver->drivingAI.roadCooldown || driver->drivingAI.roadAttemptLap == driver->lapIndex + 1 ||
	    driver->clockReceive > 0 || driver->instTntRecv || VehAI_ForwardSpeed(driver) < driver->const_Speed_ClassStat * 4 / 5)
	{
		return false;
	}
	u32 judgement = driver->drivingAI.personaSeed ^ ((driver->lapIndex + 1) * 0x85ebca6bu);
	if (opportunity > 1 && VehAI_RaceProfile(driver))
	{
		// Declining one entrance should not skip every other cut this
		// lap. Mix only the window, without consuming the driver's RNG.
		judgement ^= (u32)opportunity * 0x9e3779b9u;
		VehAI_NextRandom(&judgement);
	}
	return (int)(judgement % 100) < chance + driver->drivingAI.skillBias;
}

static bool VehAIRoad_ForwardRamp(int node, Vec3 position)
{
	const int checkpoint = s_roadNetwork->areas[node].checkpoint;
	float distance = 0;
	// The nearest ramp table is undirected along ordinary floor portals. A
	// ramp behind us, or across a later drop, is not the next racing approach.
	for (int step = 0; step < ROAD_MAX_PORTALS; step++)
	{
		const int next = s_roadNetwork->rampApproach[node];
		if (next == ROAD_NONE)
		{
			return false;
		}
		const VehAIRoadEdge *edge = &s_roadNetwork->edges[next];
		const Vec3 target = edge->kind == ROAD_RAMP ? VehAIRoad_Vector(edge->a) : VehAIRoad_Vector(s_roadNetwork->areas[edge->to].center);
		distance += VehAIRoad_Distance(position, target);
		if (distance > ROAD_RAMP_PREVIEW_DISTANCE)
		{
			return false;
		}
		if (edge->kind == ROAD_RAMP)
		{
			return s_roadNetwork->distance[checkpoint * s_roadNetwork->checkpointCount + s_roadNetwork->areas[edge->source].checkpoint] <= ROAD_RAMP_PREVIEW_SECTORS;
		}
		if (edge->kind != ROAD_WALK)
		{
			return false;
		}
		node = edge->to;
		position = target;
	}
	return false;
}

static void VehAIRoad_LinkPoints(const struct Driver *driver, const VehAIRoadEdge *edge, Vec3 *takeoff, Vec3 *landing);

static Vec3 VehAIRoad_LaunchVector(const VehAIRoadEdge *edge, Vec3 takeoff, Vec3 landing)
{
	return edge->launch.x || edge->launch.z ? VehAIRoad_Vector(edge->launch) : (Vec3){landing.x - takeoff.x, 0, landing.z - takeoff.z};
}

static bool VehAIRoad_TurningLaunch(const VehAIRoadEdge *edge, Vec3 takeoff, Vec3 landing)
{
	if (edge->kind != ROAD_JUMP || !edge->launchAtGate || (!edge->launch.x && !edge->launch.z))
	{
		return false;
	}
	const float dot = edge->launch.x * (float)(landing.x - takeoff.x) + edge->launch.z * (float)(landing.z - takeoff.z);
	return dot < .92f * hypotf(edge->launch.x, edge->launch.z) * VehAIRoad_Distance(takeoff, landing);
}

// A direct diagonal to a drop may cross the inside of the preceding
// bend. Aim behind the lip until the kart has turned onto the runway.
// Probe only oblique approaches with a meaningful drop. A straight-line
// route and the normal committed jump plan stay in control otherwise.
static bool VehAIRoad_DropRunIn(Vec3 position, Vec3 takeoff, float dx, float dz, float along,
                               float lateral, Vec3 *target)
{
	enum { MIN_RUN_IN = 300, LEAD = 480 };
	if (along > -MIN_RUN_IN || lateral < MIN_RUN_IN || lateral < -along * .75f ||
	    VehAIWorld_ClearCorridor(position, takeoff))
	{
		return false;
	}
	const float back = fminf(LEAD, -along * .6f);
	const Vec3 entry = {takeoff.x - (int)(dx * back), takeoff.y, takeoff.z - (int)(dz * back)};
	if (!VehAIWorld_ClearCorridor(position, entry))
	{
		return false;
	}
	*target = entry;
	return true;
}

// A launch marker can sit low on a long bank. Follow the actual slope
// until the lip, but never revive a missed gate or a descending landing.
static bool VehAIRoad_RisingRunway(const VehAIRoadEdge *edge, float along, float length,
                                    int rise, int verticalSpeed, float step, int error, float lateral)
{
	// A lower bank can be reached by dropping. Preserve its existing
	// approach. Only extend commitment on a sustained uphill run-up.
	const float minimumGrade = .25f;
	return edge->kind == ROAD_RAMP && !edge->launchAtGate && edge->b.y >= edge->a.y &&
	       along > ROAD_RUNWAY_GRACE && along < length * .5f &&
	       rise >= along * minimumGrade && verticalSpeed > 0 && step > 0 &&
	       error < ROAD_DROP_HOP_ERROR && lateral < ROAD_LIP_OFFSET;
}

// The outside of a bank may launch the kart several travel steps
// before the gate. Request a hop only if support was actually lost
// on the climb and the regular hop window is about to expire.
static bool VehAIRoad_EarlyCrest(const struct Driver *driver, const VehAIRoadEdge *edge, float along, float step,
                                 float observedStep, int error, float lateral, float width)
{
	return edge->kind == ROAD_RAMP && !edge->launchAtGate && edge->b.y > edge->a.y + 90 &&
	       !(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) && driver->velocity.y > 0 &&
	       driver->jump_CoyoteTimerMS > 0 && driver->jump_CoyoteTimerMS <= 64 &&
	       observedStep > 0 && along < -step * 1.5f && along >= -edge->launchWindow - 3 * step &&
	       lateral < width && error < ROAD_DROP_HOP_ERROR;
}

// A kart slowed by an item can use the last supported step and part of
// the ordinary coyote window for extra reach. Never delay a gate jump
// or steer back toward an already passed takeoff point.
static bool VehAIRoad_LateRamp(const struct Driver *driver, const VehAIRoadEdge *edge, int drop,
                               float along, float step, int error, float lateral, float width)
{
	enum { MAX_ERROR = 665, LAST_STEP = 3 };
	const float widthFactor = 1.5f;
	return edge->kind == ROAD_RAMP && !edge->launchAtGate && drop > 0 && driver->kartState == KS_NORMAL &&
	       s_roadNetwork->areas[edge->source].terrain == TERRAIN_ICE && VehAI_ForwardSpeed(driver) < edge->minSpeed &&
	       along >= -edge->launchWindow && along < step * LAST_STEP && error < MAX_ERROR && lateral < width * widthFactor;
}

// After a drop onto a short shelf, the next lip may require a turn
// before touchdown. Aim into the turn only if the lateral speed is still
// too low. Expert drivers already have their own airborne turn plan.
static Vec3 VehAIRoad_SetUpRamp(const struct Driver *driver, const VehAIRoadEdge *next, Vec3 position, Vec3 landing,
                                Vec3 target, float dx, float dz, float remaining)
{
	enum { PREVIEW_TICKS = 42, MIN_STEP = 12, SIDE_LIMIT = 350, LEAD_TICKS = 6, MAX_LEAD = 360 };
	const float minTurn = .5f, minSpeedRatio = .1f;
	if (driver->kartState != KS_NORMAL || VehAI_ExpertTurn(driver))
	{
		return target;
	}
	const float step = VehAI_ForwardSpeed(driver) / 256.f;
	const float turn = (next->launch.x * dz - next->launch.z * dx) / 4096.f;
	const float ahead = VehAIRoad_Distance(landing, VehAIRoad_Vector(next->a));
	if (ahead >= step * PREVIEW_TICKS || fabsf(turn) <= minTurn)
	{
		return target;
	}
	const float offset = (position.x - landing.x) * dz - (position.z - landing.z) * dx;
	const float velocity = (driver->velocity.x * dz - driver->velocity.z * dx) / 256.f;
	const float miss = offset + fmaxf(0, remaining) * velocity / fmaxf(MIN_STEP, step);
	if (turn * velocity < step * minSpeedRatio && turn * miss < SIDE_LIMIT)
	{
		const float lead = fminf(MAX_LEAD, step * LEAD_TICKS) * turn;
		target.x += (int)(dz * lead);
		target.z -= (int)(dx * lead);
	}
	return target;
}

// A fast kart can coast over the first gap in a pair of ramps. Hopping
// again may sail over the short intermediate landing and miss the next lip.
// Require both vertical clearance under the active gravity and lateral aim.
static bool VehAIRoad_CoastRamp(const struct Driver *driver, const VehAIRoadEdge *edge, Vec3 position, Vec3 landing)
{
	enum { LANDING_MARGIN = 50, MAX_MISS = 360 };
	if (edge->kind != ROAD_RAMP || edge->launchAtGate || driver->velocity.y <= 0 ||
	    driver->kartState != KS_NORMAL || !s_roadNetwork->rampApproach)
	{
		return false;
	}
	const int next = s_roadNetwork->rampApproach[edge->to];
	if (next == ROAD_NONE || s_roadNetwork->edges[next].kind != ROAD_RAMP)
	{
		return false;
	}
	// Expert drivers already follow the onward road in flight. On
	// ordinary ground, only change a faster approach to a short gap.
	if (s_roadNetwork->areas[edge->to].terrain != TERRAIN_ICE)
	{
		const float fast = 1.5f;
		if (!edge->minSpeed || VehAI_ForwardSpeed(driver) <= edge->minSpeed * fast || VehAI_ExpertTurn(driver) ||
		    VehAIRoad_Distance(VehAIRoad_Vector(edge->a), VehAIRoad_Vector(edge->b)) >= ROAD_LONG_DROP)
		{
			return false;
		}
	}
	const float vx = driver->velocity.x / 256.f, vz = driver->velocity.z / 256.f;
	const float x = landing.x - position.x, z = landing.z - position.z;
	const float speed = hypotf(vx, vz);
	if (speed < 1)
	{
		return false;
	}
	const float ticks = (vx * x + vz * z) / (speed * speed);
	const float miss = fabsf(vx * z - vz * x) / speed;
	const u16 floor = driver->underDriver ? driver->underDriver->quadFlags : 0;
	const int gravity = VehPhysJump_Gravity(Chaos_GravityForDriver(driver), floor);
	// The kart travels one more supported step before free fall when the
	// wheels are still on the lip. A late coyote decision is airborne now.
	const float flight = driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED ? fmaxf(0, ticks - 1) : ticks;
	const float rise = driver->velocity.y * ticks - gravity * flight * (flight + 1) * .5f;
	const float clearance = position.y - landing.y + rise / 256;
	return gravity > 0 && ticks >= 1 && miss < MAX_MISS && clearance > LANDING_MARGIN;
}

// Aim down the connected exit unless sideways momentum would carry the
// kart wide of the landing. Release the correction before the next turn.
static Vec3 VehAIRoad_LineUpDrop(const struct Driver *driver, Vec3 position, Vec3 landing, Vec3 exit,
                                 float dx, float dz, float remaining, float lookahead)
{
	enum { RELEASE = 220, MIN_FORWARD = 10, WIDE = 300, MIN_OFFSET = 180 };
	if (remaining <= RELEASE || driver->kartState != KS_NORMAL)
	{
		return exit;
	}
	const float forward = (driver->velocity.x * dx + driver->velocity.z * dz) / 256;
	const float side = (driver->velocity.x * dz - driver->velocity.z * dx) / 256;
	const float offset = (position.x - landing.x) * dz - (position.z - landing.z) * dx;
	const float predicted = offset + side * remaining / fmaxf(forward, MIN_FORWARD);
	if (fabsf(predicted) <= WIDE || fabsf(offset) <= MIN_OFFSET || predicted * offset <= 0)
	{
		return exit;
	}
	const float preview = .93f, correction = .86f;
	const float lead = fminf(remaining, lookahead * preview);
	return (Vec3){position.x + (int)(dx * lead - dz * offset * correction), landing.y,
	              position.z + (int)(dz * lead + dx * offset * correction)};
}

static bool VehAIRoad_JumpReachable(const struct Driver *driver, const VehAIRoadEdge *edge, Vec3 takeoff, Vec3 landing)
{
	const Vec3 launch = VehAIRoad_LaunchVector(edge, takeoff, landing);
	const float scale = VehAIRoad_Distance(takeoff, landing) / fmaxf(1, hypotf(launch.x, launch.z));
	// Vertical feasibility uses the actual ramp approach direction; an airborne
	// turn toward the landing must not substitute a different ground slope.
	const Vec3 projected = {takeoff.x + (int)(launch.x * scale), landing.y, takeoff.z + (int)(launch.z * scale)};
	return VehAIWorld_CanMakeJump(driver, takeoff, projected);
}

static bool VehAIRoad_BoostRunup(const VehAIRoadEdge *edge, Vec3 takeoff, Vec3 landing)
{
	if (!edge->launchAtGate)
	{
		return false;
	}
	const Vec3 direction = VehAIRoad_LaunchVector(edge, takeoff, landing);
	const float length = fmaxf(1, hypotf(direction.x, direction.z));
	// An observed continuous super-pad can inform the approach lane before
	// contact. Never assume an unearned powerslide or an unknown future pad.
	for (int sample = 1; sample <= ROAD_PAD_APPROACH_SAMPLES; sample++)
	{
		const float distance = sample * ROAD_PAD_APPROACH_STEP;
		Vec3 point = {takeoff.x - (int)(direction.x * distance / length), takeoff.y,
		              takeoff.z - (int)(direction.z * distance / length)};
		float height;
		if (!VehAIRoad_Height(&s_roadNetwork->areas[edge->source], point, &height))
		{
			return false;
		}
		point.y = (int)height;
		if (!(VehAIWorld_BoostAt(point) & COLL_STEP_TRIGGER_SUPER_TURBO_PAD))
		{
			return false;
		}
	}
	return true;
}

// An ice run-up into an open gap has to be chosen before the kart
// loses steering grip. The validated link supplies its lip, run-up and
// minimum funded speed. A low or interrupted approach stays on the road.
static bool VehAIRoad_FarBank(const VehAIRoadEdge *edge)
{
	return edge->kind == ROAD_JUMP && !edge->launchAtGate && edge->a.y > edge->b.y && edge->runup && VehAIRoad_SlowArea(edge->to);
}

static bool VehAIRoad_CanReachJump(const struct Driver *driver, int node, Vec3 position)
{
	float distance = 0;
	s_roadShortcutCheck[driver->driverID] = VEH_AI_SHORTCUT_ROUTE;
	const int startNode = node;
	const Vec3 startPosition = position;
	bool jumped = false, rough = VehAIRoad_SlowArea(node);
	int goal = VehAIRoad_Goal(s_roadNetwork->areas[node].checkpoint);
	for (int step = 0; step < ROAD_MAX_PORTALS; step++)
	{
		const int next = jumped ? VehAIRoad_Flow(goal, node) : s_roadNetwork->jumpApproach[node];
		if (next == ROAD_NONE)
		{
			return false;
		}
		VehAIRoadEdge approachEdge;
		const VehAIRoadEdge *edge = VehAIRoad_DriverEdge(driver, next, &approachEdge);
		if (edge->kind != ROAD_WALK && edge->kind != ROAD_JUMP)
		{
			return false;
		}
		if (edge->kind == ROAD_JUMP)
		{
			Vec3 takeoff, landing;
			VehAIRoad_LinkPoints(driver, edge, &takeoff, &landing);
			struct Driver forecast = *driver;
			if (VehAIRoad_Manoeuvres())
			{
				// A burst on the approach is not the speed available at the lip.
				// Do not fund a shortcut with a slide boost not yet earned. This
				// includes the same engine, Wumpa and active modifiers as the player.
				float approach = distance + VehAIRoad_Distance(position, takeoff);
				Vec3 corridor[ROAD_MAX_PORTALS];
				int terminal;
				const int count = VehAIRoad_Corridor(driver, startNode, goal, ROAD_JUMP, startPosition, corridor, &terminal);
				if (terminal == next && count > 1)
				{
					// The actual funnel approach, rather than a zigzag through every
					// triangle centre, determines how much reserve time is required.
					approach = 0;
					for (int i = 1; i < count; i++)
					{
						approach += VehAIRoad_Distance(corridor[i - 1], corridor[i]);
					}
				}
				if (VehAI_ExpertTurn(driver) && VehAIRoad_FarBank(edge))
				{
					const float toGate = VehAIRoad_Distance(startPosition, takeoff);
					const int heading = ratan2(takeoff.x - startPosition.x, takeoff.z - startPosition.z);
					const int error = abs(((heading - driver->angle + ANG_PI) & (ANG_TWO_PI - 1)) - ANG_PI);
					// Predict the speed available after the downhill approach.
					// The current reading may still include a preceding jump.
					const int funded = VehPhysGeneral_GetBaseSpeed(&forecast);
					const float gap = VehAIRoad_Distance(takeoff, landing);
					const float ticksToLip = toGate * 256 / fmaxf(1, funded);
					const int coast = edge->coastTicks ? edge->coastTicks : ROAD_BANK_COAST;
					// A downhill crest can finish charging the jump meter just as
					// the kart enters the approach. Budget only the airtime
					// already on the meter and require live fire through the
					// descent. UI_JumpMeter_Update still awards it on contact.
					const bool landingBoost = edge->hangTime && !(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) &&
					                          driver->velocity.y < 0 && driver->jump_LandingBoost >= 640 &&
					                          driver->reserves >= 512 && !driver->clockReceive && !driver->instTntRecv;
					const int available = driver->reserves + (landingBoost ? 960 : 0);
					const float close = landingBoost ? 1.80f : 2.f;
					if (error > 900 || funded < edge->minSpeed || available < 32 * fmaxf(1, ticksToLip - coast) ||
					    toGate < close * gap || toGate > 2.62f * gap || driver->fireSpeedCap < driver->const_SacredFireSpeed ||
					    VehAI_ForwardSpeed(driver) < driver->const_Speed_ClassStat * .8f)
					{
						s_roadShortcutCheck[driver->driverID] = VEH_AI_SHORTCUT_SPEED;
						return false;
					}
					s_roadShortcutCheck[driver->driverID] = VEH_AI_SHORTCUT_READY;
					return true;
				}
				const float ticks = approach / fmaxf(1, VehAI_ForwardSpeed(driver) / 256.0f);
				const bool turn = VehAI_ExpertTurn(driver) && VehAIRoad_TurningLaunch(edge, takeoff, landing);
				if (ticks * 32 >= driver->reserves)
				{
					forecast.reserves = 0;
					forecast.speedApprox = (short)fminf(VehAI_ForwardSpeed(driver), VehPhysGeneral_GetBaseSpeed(&forecast));
					if (turn && driver->reserves)
					{
						// Unfunded time costs speed progressively. Use the same
						// per-tick drive loss as JumpAndFriction on normal terrain.
						const float loss = driver->const_Accel_ClassStat + (s8)driver->accelConst * 32 / 5;
						const float unfunded = ticks - driver->reserves / 32.f;
						forecast.speedApprox = (short)fmaxf(forecast.speedApprox,
						    fminf(32767, VehAI_ForwardSpeed(driver) - unfunded * loss));
					}
				}
				else if (turn)
				{
					const int funded = VehPhysGeneral_GetBaseSpeed(&forecast);
					forecast.speedApprox = (short)fminf(32767, fmaxf(VehAI_ForwardSpeed(driver),
					    fminf(funded, VehAI_ForwardSpeed(driver) + ticks * driver->const_Accel_Reserves)));
				}
			}
			if (VehAIRoad_BoostRunup(edge, takeoff, landing))
			{
				forecast.speedApprox = VEH_PHYS_FORCE_MAX_SPEED;
			}
			if (VehAI_ForwardSpeed(&forecast) < edge->minSpeed)
			{
				s_roadShortcutCheck[driver->driverID] = VEH_AI_SHORTCUT_SPEED;
				return false;
			}
			if (!VehAIRoad_JumpReachable(&forecast, edge, takeoff, landing))
			{
				s_roadShortcutCheck[driver->driverID] = VEH_AI_SHORTCUT_HEIGHT;
				return false;
			}
			s_roadShortcutCheck[driver->driverID] = VEH_AI_SHORTCUT_READY;
			jumped = true;
			goal = VehAIRoad_Goal(s_roadNetwork->areas[edge->to].checkpoint);
		}
		node = edge->to;
		const Vec3 end = VehAIRoad_Vector(s_roadNetwork->areas[node].center);
		distance += VehAIRoad_Distance(position, end);
		position = end;
		rough |= VehAIRoad_SlowArea(node);
		if (jumped && !VehAIRoad_SlowArea(node))
		{
			return !s_roadNetwork->terrainAware || !rough || VehAIWorld_CanCarryOffroad(driver, distance);
		}
	}
	return false;
}

static bool VehAIRoad_LandingArea(int node, const VehAIRoadEdge *link)
{
	if (node < 0)
	{
		return false;
	}
	if (node == link->to)
	{
		return true;
	}
	const VehAIRoadArea *landing = &s_roadNetwork->areas[link->to];
	for (int i = landing->first; i < landing->first + landing->count; i++)
	{
		const VehAIRoadEdge *adjacent = &s_roadNetwork->edges[i];
		if (adjacent->kind == ROAD_WALK && adjacent->to == node)
		{
			return true;
		}
	}
	return false;
}

static bool VehAIRoad_OnLanding(int node, const VehAIRoadEdge *link)
{
	return node >= 0 && (link->kind != ROAD_JUMP || VehAIRoad_LandingArea(node, link));
}

static void VehAIRoad_LinkPoints(const struct Driver *driver, const VehAIRoadEdge *edge, Vec3 *takeoff, Vec3 *landing)
{
	*takeoff = VehAIRoad_Vector(edge->a);
	*landing = VehAIRoad_Vector(edge->b);
	// A stable lane within the reviewed takeoff/landing gate, rather than one
	// identical pixel for the whole field. Never perturb it during flight.
	if (edge->width)
	{
		const u32 retry = driver->drivingAI.rescuePlan < 2 ? 0 : driver->drivingAI.rescuePlan * 0xc2b2ae35u;
		const u32 seed = driver->drivingAI.personaSeed ^ ((driver->lapIndex + 1) * 0x85ebca6bu) ^ retry;
		const int variation = (int)(seed % (2 * edge->width + 1)) - edge->width;
		// A few centimetres on a bank can change the launch slope. The
		// ordinary alternate lane must remain available after repeated
		// rescues, even with an otherwise exact practised aim.
		const float offset = edge->precision && !retry
		    ? (variation * (100 - edge->precision) + edge->width * edge->lane * edge->precision * .01f) * .01f
		    : (float)variation;
		const float length = VehAIRoad_Distance(*takeoff, *landing);
		const int x = (int)((landing->z - takeoff->z) * offset / length);
		const int z = (int)(-(landing->x - takeoff->x) * offset / length);
		takeoff->x += x;
		takeoff->z += z;
		landing->x += x;
		landing->z += z;
	}
	if (!VehAI_ExpertTurn(driver) || !edge->launchAtGate || edge->kind != ROAD_JUMP) return;
	// A bank that launches sideways beside a wall needs room to rise before
	// crossing the wall. Move the aim point along a contour of supported floor.
	const VehAIRoadArea *area = &s_roadNetwork->areas[edge->source];
	const Vec3 a=VehAIRoad_Vector(area->corners[0]), b=VehAIRoad_Vector(area->corners[1]), c=VehAIRoad_Vector(area->corners[2]);
	const float det = VehAIRoad_Cross(a,b,c);
	if (fabsf(det)<1) return;
	const float gx = ((b.y-a.y)*(float)(c.z-a.z)-(c.y-a.y)*(float)(b.z-a.z))/det;
	const float gz = ((c.y-a.y)*(float)(b.x-a.x)-(b.y-a.y)*(float)(c.x-a.x))/det;
	const float grade = hypotf(gx,gz);
	if (grade<.2f) return;
	const Vec3 launch = VehAIRoad_LaunchVector(edge,*takeoff,*landing);
	const float reach = fmaxf(1,hypotf(launch.x,launch.z));
	const float uphill = (launch.x*gx+launch.z*gz)/(grade*reach);
	const float cross = (launch.x*gz-launch.z*gx)/(grade*reach);
	if (uphill<.45f || fabsf(cross)<.22f) return;
	const float sx=copysignf(1,cross)*gz/grade,sz=-copysignf(1,cross)*gx/grade;
	const Vec3 across = {takeoff->x+(int)(sx*260),takeoff->y,takeoff->z+(int)(sz*260)};
	if (VehAIWorld_ClearShot(*takeoff,across)) return;
	const float margin = VehAIRoad_TurningLaunch(edge, *takeoff, *landing) ? 135 : fminf(108,fmaxf(50,(grade-.3f)*215));
	Vec3 shifted = {takeoff->x-(int)(sx*margin),takeoff->y,takeoff->z-(int)(sz*margin)};
	float y;
	if (VehAIRoad_Height(area,shifted,&y))
	{
		shifted.y=(int)y;
		*takeoff=shifted;
	}
}

static VehAIRoadPlan VehAIRoad_Gate(struct Driver *driver, Vec3 position)
{
	// Give an in-flight shot time to arrive. After a miss, rejoin the
	// ordinary route instead of waiting five seconds with no usable item.
	if (!s_roadGate.available || ++driver->drivingAI.roadTicks > ROAD_LINK_TIMEOUT || driver->drivingAI.reverseTicks ||
	    (!s_roadGateOpen && driver->drivingAI.roadTicks > ROAD_GATE_SHOT_GRACE) ||
	    (driver->kartState != KS_NORMAL && driver->kartState != KS_DRIFTING))
	{
		VehAIRoad_Cancel(driver);
		return (VehAIRoadPlan){0};
	}
	if (s_roadGate.open)
	{
		driver->drivingAI.roadPhase = ROAD_IDLE;
		driver->drivingAI.roadLink = driver->drivingAI.roadTicks = 0;
		return (VehAIRoadPlan){0};
	}
	const VehAIRoadEdge *edge = &s_roadNetwork->edges[driver->drivingAI.roadLink - 1];
	const Vec3 approach = VehAIRoad_Vector(s_roadNetwork->areas[edge->source].center);
	const float distance = VehAIRoad_Distance(position, s_roadGate.position);
	const bool contactOpens = (driver->actionsFlagSet & ACTION_MASK_WEAPON) != 0;
	const int toward = (s_roadGate.position.x - position.x) * (s_roadGate.position.x - approach.x) +
	                   (s_roadGate.position.z - position.z) * (s_roadGate.position.z - approach.z);
	if (toward < 0 && !s_roadGate.opening)
	{
		VehAIRoad_Cancel(driver);
		return (VehAIRoadPlan){0};
	}
	return (VehAIRoadPlan){.active = true,
	                       .committed = true,
	                       .breakable = true,
	                       .road = position,
	                       .target = distance < ROAD_GATE_HOLD ? s_roadGate.position : approach,
	                       .further = s_roadGate.position,
	                       .interaction = s_roadGate.position,
	                       .brake = !contactOpens && distance < ROAD_GATE_HOLD && VehAI_ForwardSpeed(driver) > 1500,
	                       .wait = !contactOpens && distance < ROAD_GATE_HOLD && VehAI_ForwardSpeed(driver) <= 1500};
}

static float VehAIRoad_LipCorrection(float miss, float side, float along, bool shallowJump)
{
	if (shallowJump)
	{
		if (along >= -ROAD_LIP_CLOSE)
		{
			return 0;
		}
		return fmaxf(-.75f, fminf(.75f, (miss + 2 * side) / fminf(-ROAD_LIP_DAMPING, along)));
	}
	return fmaxf(-.86f, fminf(.86f, (miss + 5 * side) / along));
}

static VehAIRoadPlan VehAIRoad_Link(struct Driver *driver, Vec3 position, int node, float lookahead, int skill);

static int VehAIRoad_FallbackEdge(const VehAIRoadEdge *missed)
{
	// A rejected optional branch can share its ramp with a required landing.
	// Preserve that landing instead of handing an already airborne kart back
	// to ordinary ground navigation. Only directly connected exits qualify.
	const VehAIRoadArea *source = &s_roadNetwork->areas[missed->source];
	for (int i = source->first; i < source->first + source->count; i++)
	{
		const VehAIRoadEdge *fallback = &s_roadNetwork->edges[i];
		if (fallback->kind != ROAD_RAMP)
		{
			continue;
		}
		const Vec3 originalAxis = VehAIRoad_LaunchVector(missed, VehAIRoad_Vector(missed->a), VehAIRoad_Vector(missed->b));
		const Vec3 fallbackAxis = VehAIRoad_LaunchVector(fallback, VehAIRoad_Vector(fallback->a), VehAIRoad_Vector(fallback->b));
		const float alignment = originalAxis.x * (float)fallbackAxis.x + originalAxis.z * (float)fallbackAxis.z;
		if (VehAIRoad_Distance(VehAIRoad_Vector(missed->a), VehAIRoad_Vector(fallback->a)) < ROAD_FALLBACK_GATE_DISTANCE &&
		    alignment > .8f * hypotf(originalAxis.x, originalAxis.z) * hypotf(fallbackAxis.x, fallbackAxis.z))
		{
			return i;
		}
	}
	return -1;
}

static VehAIRoadPlan VehAIRoad_MissedGate(struct Driver *driver, const VehAIRoadEdge *missed, Vec3 position, int node, float lookahead, int skill)
{
	VehAIRoad_Cancel(driver);
	const int fallback = VehAIRoad_FallbackEdge(missed);
	if (fallback >= 0)
	{
		driver->drivingAI.roadLink = fallback + 1;
		driver->drivingAI.roadPhase = ROAD_APPROACH;
		driver->drivingAI.roadTicks = driver->drivingAI.roadAirborne = 0;
		return VehAIRoad_Link(driver, position, node, lookahead, skill);
	}
	return (VehAIRoadPlan){0};
}

static bool VehAIRoad_IsStep(const VehAIRoadEdge *edge)
{
	const int fall = edge->a.y - edge->b.y;
	return edge->kind == ROAD_DROP && fall > 100 && fall < 560 &&
	       VehAIRoad_Distance(VehAIRoad_Vector(edge->a), VehAIRoad_Vector(edge->b)) < 590;
}

// A step that feeds directly into a compulsory jump may leave only one
// supported tick on the shelf. Aim through the next launch during the
// descent. Never guess a branch or commit to an optional shortcut.
static int VehAIRoad_ShelfRamp(const VehAIRoadEdge *edge)
{
	if (!VehAIRoad_IsStep(edge)) return -1;
	const VehAIRoadArea *shelf = &s_roadNetwork->areas[edge->to];
	if (shelf->count != 1 || shelf->terrain == TERRAIN_ICE) return -1;
	const VehAIRoadEdge *next = &s_roadNetwork->edges[shelf->first];
	if (next->kind != ROAD_RAMP || next->launchAtGate) return -1;
	const Vec3 lip = VehAIRoad_Vector(next->a), end = VehAIRoad_Vector(next->b);
	const Vec3 start = VehAIRoad_Vector(edge->b);
	const float runway = VehAIRoad_Distance(start, lip), gap = VehAIRoad_Distance(lip, end);
	const float forward = (lip.x - start.x) * (float)(end.x - lip.x) + (lip.z - start.z) * (float)(end.z - lip.z);
	return runway < 1000 && gap > 1000 && forward > runway * gap * .6f ? shelf->first : -1;
}

// Predict how far the kart will swing sideways before it can face
// down the shelf. For a constant turn this is radius * (1 - cos(angle)).
// Brake only for an outward miss with room to rebuild launch speed.
static bool VehAIRoad_ShelfBrake(const struct Driver *driver, Vec3 position, Vec3 start, Vec3 exit)
{
	const float span = fmaxf(1, VehAIRoad_Distance(start, exit));
	const float ux = (exit.x - start.x) / span, uz = (exit.z - start.z) / span;
	const float side = (position.x - start.x) * uz - (position.z - start.z) * ux;
	const float outward = (driver->velocity.x * uz - driver->velocity.z * ux) / 256.f;
	const float forward = (driver->velocity.x * ux + driver->velocity.z * uz) / 256.f;
	const float rate = fmaxf(1, driver->const_TurnRate) * (6.28318530718f / ANG_TWO_PI);
	const float sweep = (hypotf(outward, forward) - forward) / rate;
	return fabsf(outward) > 14 && copysignf(1, outward) * side + sweep > 480;
}

static Vec3 VehAIRoad_StepCentre(const VehAIRoadEdge *edge)
{
	const VehAIRoadArea *a = &s_roadNetwork->areas[edge->source];
	const Vec3 lip = VehAIRoad_Vector(edge->a);
	for (int i = a->first; i < a->first + a->count; i++)
	{
		const VehAIRoadEdge *portal = &s_roadNetwork->edges[i];
		if (portal->kind != ROAD_WALK) continue;
		const VehAIRoadArea *b = &s_roadNetwork->areas[portal->to];
		if (b->checkpoint != a->checkpoint) continue;
		for (int j=b->first; j < b->first + b->count; j++)
		{
			const VehAIRoadEdge *side = &s_roadNetwork->edges[j];
			if (!VehAIRoad_IsStep(side) || abs(side->a.y - lip.y) > 48 || abs(side->b.y - edge->b.y) > 48) continue;
			const Vec3 beside = VehAIRoad_Vector(side->a);
			if (VehAIRoad_Distance(lip,beside) < 1024)
			{
				return VehAIRoad_Lerp(lip,beside,.72f);
			}
		}
	}
	return lip;
}

// A series of short, connected drops is one bend, not a succession of
// independent takeoff and landing targets. Keep tracking the exit if real
// momentum carries us across an intermediate step.
static void VehAIRoad_FollowSteps(struct Driver *driver, const VehAIRoadEdge *edge, Vec3 position, int node,
                                  float lookahead, bool grounded, VehAIRoadPlan *plan)
{
	if (!VehAI_ExpertTurn(driver) || !VehAIRoad_IsStep(edge) || s_roadSplit || driver->drivingAI.rescuePlan ||
	    driver->drivingAI.reverseTicks || driver->drivingAI.roadTicks > 90) return;
	Vec3 points[5];
	points[0] = VehAIRoad_StepCentre(edge);
	int count = 1;
	int next = edge->to;
	for (int i=0; i<12 && count<4; i++)
	{
		const int goal = VehAIRoad_Goal(s_roadNetwork->areas[next].checkpoint);
		const int id = VehAIRoad_Flow(goal,next);
		if (id == ROAD_NONE) break;
		const VehAIRoadEdge *step = &s_roadNetwork->edges[id];
		if (step->kind != ROAD_WALK)
		{
			if (!VehAIRoad_IsStep(step)) break;
			const Vec3 lip = VehAIRoad_StepCentre(step);
			const float length = VehAIRoad_Distance(points[count-1],lip);
			if (length < 450 || length > 1850 || lip.y >= points[count-1].y - 64) break;
			points[count++] = lip;
		}
		next = step->to;
	}
	if (count < 2) return;
	// Only resolve an arc when the steps actually turn. A straight run
	// should retain its visible landing lanes (including a recovery lane).
	const Vec3 a0 = VehAIRoad_Vector(edge->a), b0 = VehAIRoad_Vector(edge->b);
	const float lastDir = (points[1].x-points[0].x)*(float)(b0.z-a0.z) - (points[1].z-points[0].z)*(float)(b0.x-a0.x);
	if (fabsf(lastDir) < .17f*VehAIRoad_Distance(a0,b0)*VehAIRoad_Distance(points[0],points[1])) return;
	for (int i=1; i<count-1; i++)
	{
		points[i] = VehAIRoad_Lerp(points[i], VehAIRoad_Lerp(points[i-1],points[i+1],.5f), .45f);
	}
	float nearest=1e20f, along=0, total=0;
	for (int i=1;i<count;i++)
	{
		const Vec3 a=points[i-1], b=points[i];
		const float length = VehAIRoad_Distance(a,b);
		if (length < 200) return;
		const float t = ((position.x-a.x)*(float)(b.x-a.x)+(position.z-a.z)*(float)(b.z-a.z))/(length*length);
		const float w = fminf(1,fmaxf(0,t));
		const float dist = VehAIRoad_Distance(position,VehAIRoad_Lerp(a,b,w));
		if (dist < nearest)
		{
			along=total+length*(i==1 ? fminf(1,t):w);
			nearest=dist;
		}
		total+=length;
	}
	if (along < -2150 || total-along < 230 || (along>0 && nearest>960)) return;
	// Adjust where we aim around the linked descent. Keep the target on the same
	// surveyed arc and test it against the live hazard and angle checks.
	if (VehAI_ExpertSlide(driver))
	{
		const enum VehAIStepMode mode = VehAIRoad_Steps(Character_DriverEngine(driver->driverID));
		if (mode != AI_STEP_NORMAL && !VehAI_CrowdedLanding(driver))
		{
			lookahead *= mode == AI_STEP_LEAD ? 1.2f : .9f;
		}
	}
	const Vec3 target=VehAIRoad_Along(points,count,fmaxf(0,along+lookahead));
	const int aim = abs(((ratan2(target.x-position.x,target.z-position.z)-driver->angle+ANG_PI)&(ANG_TWO_PI-1))-ANG_PI);
	if (aim>980 || VehAIWorld_Risk(driver,position,target,12).cost >= 80) return;
	plan->target = target;
	plan->further = VehAIRoad_Along(points,count,fmaxf(0,along+lookahead+650));
	plan->manoeuvres=true;
	plan->allowSlide=along < -320 && driver->kartState == KS_DRIFTING && aim < 320;
	if (grounded && driver->drivingAI.roadPhase == ROAD_FLIGHT && driver->drivingAI.roadAirborne && node>=0 && along>500)
	{
		driver->drivingAI.roadPhase = ROAD_IDLE;
		driver->drivingAI.roadTicks = driver->drivingAI.roadAirborne = driver->drivingAI.roadLink = 0;
		plan->committed=false;
	}
}

static bool VehAIRoad_SaveLaunchHop(const struct Driver *driver, const VehAIRoadEdge *edge, float along)
{
	// A fixed gap can be shorter than one hop at boosted speed. Keep the
	// shoulders free for a precise launch once a new drift would still be
	// airborne at the lip. An existing slide can still bank its final tap.
	return edge->kind == ROAD_JUMP && edge->launchAtGate && (driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) &&
	       driver->kartState == KS_NORMAL && along < 0 && -along <= VehAI_ForwardSpeed(driver) / 256.0f * ROAD_CREST_HOP_TICKS;
}

static bool VehAIRoad_SaveCrestHop(const struct Driver *driver, Vec3 position, Vec3 takeoff, Vec3 landing, float length, bool atGate)
{
	const int drop = takeoff.y - landing.y;
	if (driver->kartState != KS_NORMAL || drop <= 0 || drop > length * .5f)
	{
		return false;
	}
	const float step = VehAI_ForwardSpeed(driver) / 256.0f;
	// On a rising approach, starting a slide just before the crest can
	// leave the kart falling as it crosses the actual lip. Reserve the hop
	// for a short crossing (up to 1.28 seconds at this speed).
	const float crestTravel = step * (30.0f * 1.28f);
	if (atGate && length <= crestTravel && takeoff.y - position.y > 40)
	{
		return VehAIRoad_Distance(position, takeoff) < step * ROAD_CREST_HOP_TICKS;
	}
	// A slide hop in the last few kart lengths can spend the takeoff
	// before the pad on a long, climbing ramp. Hold the shoulder in
	// reserve if we are already coming at the ramp at racing speed.
	if (!atGate && length > 2000 && takeoff.y - position.y > 100 && step > 45 &&
	    VehAIRoad_Distance(position, takeoff) < step * ROAD_CREST_HOP_TICKS)
	{
		return true;
	}
	// The longer gaps still need their approach boost.
	return length < 1000 && takeoff.y - position.y >= 80 &&
	       VehAIRoad_Distance(position, takeoff) < fminf(2100, step * 28);
}

// A drop that can be rolled at racing speed may be a real jump after
// a spin or mask restart. Estimate coasting reach to the near edge of
// the connected landing, including the gravity of the current surface.
// Ask for a normal hop only when even the near edge is out of reach.
static bool VehAIRoad_ShortOfBank(const struct Driver *driver, const VehAIRoadEdge *edge, Vec3 position,
                                  float dx, float dz, int error, float lateral)
{
	if (driver->kartState != KS_NORMAL || driver->instTntRecv || error > ROAD_DROP_RECOVERY_ERROR ||
	    lateral > ROAD_DROP_HOP_WIDTH || VehAI_ForwardSpeed(driver) <= 0 ||
	    VehAI_ForwardSpeed(driver) > ROAD_DROP_HOP_MIN_SPEED)
	{
		return false;
	}
	const VehAIRoadArea *bank = &s_roadNetwork->areas[edge->to];
	float nearEdge = 1e6f;
	for (int i = 0; i < len(bank->corners); ++i)
	{
		const SVec3 point = bank->corners[i];
		nearEdge = fminf(nearEdge, (point.x - position.x) * dx + (point.z - position.z) * dz);
	}
	const int gravity = VehPhysJump_Gravity(Chaos_GravityForDriver(driver),
	                                       driver->underDriver ? driver->underDriver->quadFlags : 0);
	if (gravity <= 0 || nearEdge <= 0)
	{
		return false;
	}
	const float height = fmaxf(0, position.y - bank->center.y) * 256.f;
	const float vy = driver->velocity.y;
	const float ticks = (vy + sqrtf(vy * vy + 2 * gravity * height)) / gravity;
	return (ticks + 1) * (VehAI_ForwardSpeed(driver) / 256.f) < nearEdge + 120;
}

// A late hop on a modest step can earn landing turbo while leaving room
// for the next turn. Practice supplies a ceiling on the existing bank.
// Required gap jumps still use their normal launch checks.
static bool VehAIRoad_CanBankDrop(const struct Driver *driver, int height, int error, float lateral, unsigned previewMask)
{
	if (height < ROAD_DROP_MIN_HEIGHT || height > ROAD_DROP_MAX_HEIGHT ||
	    error > ROAD_DROP_HOP_ERROR || lateral >= ROAD_DROP_HOP_WIDTH ||
	    driver->kartState != KS_NORMAL || driver->instTntRecv || driver->clockReceive ||
	    driver->drivingAI.rescueTicks || driver->drivingAI.yieldAction ||
	    !VehAI_ExpertTurn(driver) || !VehAI_ExpertSlide(driver) ||
	    VehAI_ForwardSpeed(driver) < ROAD_DROP_HOP_MIN_SPEED)
	{
		return false;
	}
	const unsigned engine = Character_DriverEngine(driver->driverID);
	const int limit = engine < NUM_CLASSES ? s_roadNetwork->dropHop[engine] : 0;
	// The extra airtime on a high drop needs a practised line through
	// the next corner. A short step only needs room to land.
	const bool hasExit = height <= ROAD_DROP_PREVIEW_HEIGHT || (engine < NUM_CLASSES && (previewMask & (1u << engine)));
	return limit && hasExit && driver->reserves <= limit * 32;
}

// A curving jump can land beyond the first few polygons. Measure along
// the chord to the far bank rather than continuing down the launch axis.
// Require support on the far bank at a compatible elevation.
static bool VehAIRoad_CrossedBank(int node, const VehAIRoadEdge *edge, Vec3 position, Vec3 landing)
{
	if (node < 0)
	{
		return false;
	}
	const VehAIRoadArea *road = &s_roadNetwork->areas[node];
	const int destination = s_roadNetwork->areas[edge->to].checkpoint;
	const int steps = s_roadNetwork->distance[destination * s_roadNetwork->checkpointCount + road->checkpoint];
	float height;
	return steps <= ROAD_CROSS_EXIT_GATES && position.y >= landing.y - ROAD_CROSS_DROP_TOLERANCE &&
	       VehAIRoad_Height(road, position, &height) && fabsf(position.y - height) < ROAD_CROSS_FLOOR_TOLERANCE;
}

// A downhill touchdown can pass the target quad before the checkpoint
// changes. Verify a connected exit floor, never a lower path under the gap.
// Only the observation changes. Keep the existing release and cooldown.
static bool VehAIRoad_ExitContact(const VehAIRoadEdge *edge, Vec3 position)
{
	const int destination = s_roadNetwork->areas[edge->to].checkpoint;
	const int node = VehAIRoad_Locate(position, destination);
	if (node < 0) { return false; }
	const VehAIRoadArea *road = &s_roadNetwork->areas[node];
	const u8 *from = s_roadNetwork->distance + destination * s_roadNetwork->checkpointCount;
	float h;
	if (from[road->checkpoint] > ROAD_CROSS_EXIT_GATES ||
	    !VehAIRoad_Height(road, position, &h) || fabsf(position.y - h) >= ROAD_CROSS_FLOOR_TOLERANCE)
	{
		return false;
	}
	if (VehAIRoad_LandingArea(node, edge)) { return true; }
	// A fast downhill jump can touch the second connected floor. It
	// must be a continuous walk across the forward exit, with no jump,
	// one-way drop or unrelated road below the landing counted.
	const VehAIRoadArea *landing = &s_roadNetwork->areas[edge->to];
	for (int i = landing->first; i < landing->first + landing->count; i++)
	{
		const VehAIRoadEdge *first = &s_roadNetwork->edges[i];
		if (first->kind != ROAD_WALK) { continue; }
		const VehAIRoadArea *mid = &s_roadNetwork->areas[first->to];
		if (from[mid->checkpoint] > from[road->checkpoint]) { continue; }
		for (int j = mid->first; j < mid->first + mid->count; j++)
		{
			const VehAIRoadEdge *next = &s_roadNetwork->edges[j];
			if (next->kind == ROAD_WALK && next->to == node) { return true; }
		}
	}
	return false;
}

// A corner or a bump can move us onto the next strip of a broad ramp.
// Use its real lip and corresponding landing instead of steering back across
// the seam or missing the hop while waiting for a gate in the other lane.
static int VehAIRoad_MatchRamp(int selected, int node, Vec3 position)
{
	const VehAIRoadEdge *aim = &s_roadNetwork->edges[selected];
	if (node < 0 || aim->kind != ROAD_RAMP || node == aim->source || aim->precision)
	{
		return selected;
	}
	const VehAIRoadArea *floor = &s_roadNetwork->areas[node];
	if (floor->optional || floor->checkpoint != s_roadNetwork->areas[aim->source].checkpoint)
	{
		return selected;
	}
	bool shared = false;
	int lane = -1;
	for (int i = floor->first; i < floor->first + floor->count; i++)
	{
		const VehAIRoadEdge *other = &s_roadNetwork->edges[i];
		if (other->kind == ROAD_WALK && other->to == aim->source)
		{
			shared = true;
		}
		if (other->kind == ROAD_RAMP && other->launchAtGate == aim->launchAtGate &&
		    !other->precision && abs(other->a.y - aim->a.y) < 90 && abs(other->b.y - aim->b.y) < 100 &&
		    s_roadNetwork->areas[other->to].checkpoint == s_roadNetwork->areas[aim->to].checkpoint &&
		    VehAIRoad_LandingArea(other->to, aim))
		{
			if (lane >= 0)
			{
				return selected;
			}
			lane = i;
		}
	}
	if (!shared || lane < 0)
	{
		return selected;
	}
	const VehAIRoadEdge *other = &s_roadNetwork->edges[lane];
	const float x = aim->b.x - aim->a.x, z = aim->b.z - aim->a.z;
	const float u = other->b.x - other->a.x, v = other->b.z - other->a.z;
	const float length = hypotf(x, z);
	if (x * u + z * v < .95f * length * hypotf(u, v) ||
	    fabsf((other->a.x - aim->a.x) * x + (other->a.z - aim->a.z) * z) > 160 * length)
	{
		return selected;
	}
	const float near = VehAIRoad_Distance(position, VehAIRoad_Vector(other->a));
	return near + 60 < VehAIRoad_Distance(position, VehAIRoad_Vector(aim->a)) ? lane : selected;
}

// Slowing down to align on a raised shoulder can leave too little
// speed to reach the far edge. Keep steering, but stop braking once
// projected takeoff speed falls to the ramp's minimum plus a margin.
// Sideways entries and optional shortcuts keep their usual checks.
static bool VehAIRoad_RampBrake(const struct Driver *driver, const VehAIRoadEdge *edge, int error)
{
	const int speed = VehAI_ForwardSpeed(driver);
	if (speed <= driver->const_Speed_ClassStat / 2)
	{
		return false;
	}
	if (edge->b.y >= edge->a.y && error < 560 && edge->minSpeed)
	{
		return speed * cosf(error * (6.28318530718f / ANG_TWO_PI)) > edge->minSpeed * 1.20f;
	}
	return true;
}

static VehAIRoadPlan VehAIRoad_Link(struct Driver *driver, Vec3 position, int node, float lookahead, int skill)
{
	VehAIRoadPlan plan = {.active = true, .committed = true, .road = position, .manoeuvres = VehAIRoad_Manoeuvres()};
	if (plan.manoeuvres && VehAI_ExpertTurn(driver) && VehAI_ExpertSlide(driver) && !driver->drivingAI.rescueTicks)
	{
		const int engine = Character_DriverEngine(driver->driverID);
		plan.firePlan = VehAIRoad_PractisedPace(driver, engine).fire;
		if ((unsigned)engine < NUM_CLASSES)
		{
			plan.landing = s_roadNetwork->landingByEngine[engine];
			plan.reserveMode = VehAIRoad_ReserveChoice(engine);
		}
	}
	if (driver->drivingAI.roadPhase != ROAD_FLIGHT && (driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED))
	{
		driver->drivingAI.roadLink = 1 + VehAIRoad_MatchRamp(driver->drivingAI.roadLink - 1, node, position);
	}
	VehAIRoadEdge approachEdge;
	const VehAIRoadEdge *edge = VehAIRoad_DriverEdge(driver, driver->drivingAI.roadLink - 1, &approachEdge);
	Vec3 takeoff, landing;
	VehAIRoad_LinkPoints(driver, edge, &takeoff, &landing);
	const float length = VehAIRoad_Distance(takeoff, landing);
	const Vec3 launch = VehAIRoad_LaunchVector(edge, takeoff, landing);
	const float launchLength = fmaxf(1, hypotf(launch.x, launch.z));
	const float dx = launch.x / launchLength, dz = launch.z / launchLength;
	const bool icyLanding = s_roadNetwork->areas[edge->to].terrain == TERRAIN_ICE;
	const int shelfRamp = VehAIRoad_ShelfRamp(edge);
	const float along = (position.x - takeoff.x) * dx + (position.z - takeoff.z) * dz;
	const bool crossBank = VehAI_ExpertTurn(driver) && VehAIRoad_TurningLaunch(edge, takeoff, landing);
	const float landingProgress = ((position.x - takeoff.x) * (float)(landing.x - takeoff.x) +
	                               (position.z - takeoff.z) * (float)(landing.z - takeoff.z)) / length;
	const float lateral = fabsf((position.x - takeoff.x) * dz - (position.z - takeoff.z) * dx);
	const bool grounded = (driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) != 0;
	const int heading = ratan2(launch.x, launch.z);
	const int error = abs(((heading - driver->angle + ANG_PI) & (ANG_TWO_PI - 1)) - ANG_PI);
	driver->drivingAI.roadTicks++;
	if (driver->drivingAI.roadTicks > ROAD_LINK_TIMEOUT || driver->drivingAI.reverseTicks ||
	    (driver->kartState != KS_NORMAL && driver->kartState != KS_DRIFTING && driver->drivingAI.roadPhase != ROAD_FLIGHT) ||
	    (edge->kind == ROAD_JUMP && driver->drivingAI.roadPhase != ROAD_FLIGHT && (driver->clockReceive > 0 || driver->instTntRecv)))
	{
		VehAIRoad_Cancel(driver);
		return (VehAIRoadPlan){0};
	}
	plan.target = edge->kind == ROAD_DROP ? landing : (Vec3){takeoff.x + (int)(dx * length * .25f), takeoff.y, takeoff.z + (int)(dz * length * .25f)};
	if (edge->kind != ROAD_DROP)
	{
		const float lead = fminf(length * .25f, fmaxf(100, VehAI_ForwardSpeed(driver) / 256.0f * 3));
		plan.target = (Vec3){takeoff.x + (int)(dx * lead), takeoff.y, takeoff.z + (int)(dz * lead)};
	}
	plan.further = landing;
	if (edge->kind == ROAD_JUMP && driver->drivingAI.roadPhase != ROAD_FLIGHT && !grounded && driver->jump_CooldownMS > 0 && along > -450 && along < length &&
	    position.y > takeoff.y + 70 && lateral < 350 && error < 360 && VehAI_ForwardSpeed(driver) * cosf(error * (6.28318530718f / ANG_TWO_PI)) >= edge->minSpeed)
	{
		// A real hop/slide may already have launched off the bank. Adopt that
		// flight instead of missing the grounded trigger and steering backward.
		driver->drivingAI.roadPhase = ROAD_FLIGHT;
		driver->drivingAI.roadTicks = 0;
		driver->drivingAI.roadAirborne = 1;
		driver->drivingAI.shortcutAttempts++;
	}
	if (edge->kind == ROAD_RAMP && driver->drivingAI.roadPhase != ROAD_FLIGHT && !grounded && along > -160 && along < length &&
	    position.y > takeoff.y - 400 && error < ANG_PI / 2 && (driver->jump_CooldownMS > 0 || driver->jump_CoyoteTimerMS == 0))
	{
		// A required gap has no ground alternative. If real movement has
		// already launched the kart, retain its landing instead of turning back.
		driver->drivingAI.roadPhase = ROAD_FLIGHT;
		driver->drivingAI.roadTicks = 0;
		driver->drivingAI.roadAirborne = 1;
	}
	// A hop over the preceding crest can briefly look like the actual
	// launch. If the kart touches down on the runway, re-evaluate the lip.
	// The ordinary hop check still requires cooldown and a fresh button.
	if (edge->kind == ROAD_RAMP && grounded && driver->drivingAI.roadPhase == ROAD_FLIGHT &&
	    driver->drivingAI.roadAirborne && along >= -200 && along < fminf(100, length * .2f) &&
	    position.y >= takeoff.y - 120 && error < ANG_PI / 2)
	{
		driver->drivingAI.roadPhase = ROAD_APPROACH;
		driver->drivingAI.roadAirborne = 0;
	}
	// On a low-grip run-up, steer toward a moving lead-in while there is
	// still room to turn. Hold the hop until actual loss of support.
	const bool bank = VehAI_ExpertTurn(driver) && VehAIRoad_FarBank(edge);
	if (bank && driver->drivingAI.roadPhase == ROAD_ALIGN && along > -460)
	{
		driver->drivingAI.roadPhase = ROAD_APPROACH;
	}
	if (bank && driver->drivingAI.roadPhase == ROAD_ALIGN)
	{
		const float lead = fmaxf(0, fminf(edge->runup, (-along - 1100) * .68f));
		const Vec3 stage = {takeoff.x - (int)(dx * lead), takeoff.y, takeoff.z - (int)(dz * lead)};
		plan.target = VehAIRoad_Lerp(position, stage, fminf(1, 485 / fmaxf(1, VehAIRoad_Distance(position, stage))));
		plan.preserveSpeed = true;
		plan.manoeuvres = false;
		return plan;
	}
	if (driver->drivingAI.roadPhase == ROAD_ALIGN)
	{
		// Follow a forward point on the run-up. Chasing its fixed beginning
		// after passing it made every late entrant turn around in the pond.
		const float ahead = fmaxf(-edge->runup, fminf(200, along + lookahead));
		plan.target = (Vec3){takeoff.x + (int)(dx * ahead), takeoff.y - 20, takeoff.z + (int)(dz * ahead)};
		plan.further = takeoff;
		plan.brake = error > 500 && VehAI_ForwardSpeed(driver) > driver->const_Speed_ClassStat;
		plan.saveHop = edge->kind == ROAD_RAMP && VehAIRoad_SaveCrestHop(driver, position, takeoff, landing, length, edge->launchAtGate);
		plan.allowSlide = !plan.saveHop && along < -1000 && error < 350 && lateral < 600;
		if (plan.allowSlide && edge->kind == ROAD_RAMP && VehAI_ExpertTurn(driver) &&
		    driver->underDriver && (driver->underDriver->quadFlags & QUADBLOCK_FLAG_LOW_GRAVITY))
		{
			// A floaty entry hop can overshoot the required launch point even
			// while we are still lining up more than a thousand units away.
			plan.allowSlide = -along > fminf(3600, VehAI_ForwardSpeed(driver) / 256.0f * 58);
		}
		if (VehAIRoad_Manoeuvres() && node >= 0)
		{
			Vec3 approach[ROAD_MAX_PORTALS];
			int approachLink;
			const int goal = VehAIRoad_Goal(s_roadNetwork->areas[node].checkpoint);
			const int count = VehAIRoad_Corridor(driver, node, goal, edge->kind, position, approach, &approachLink);
			if (count >= 2 && approachLink == driver->drivingAI.roadLink - 1)
			{
				// The connected approach can bend before the launch axis. Keep
				// that floor corridor until the kart actually aligns with the lip.
				plan.manoeuvres = plan.preparing = true;
				plan.pathCount = count < VEH_AI_MANOEUVRE_POINTS ? count : VEH_AI_MANOEUVRE_POINTS;
				memcpy(plan.path, approach, plan.pathCount * sizeof(*approach));
				plan.path[plan.pathCount - 1] = (Vec3){takeoff.x - (int)(dx * 180), takeoff.y, takeoff.z - (int)(dz * 180)};
				plan.launchDirection = launch;
				plan.target = VehAIRoad_AlongRoad(approach, count, lookahead, node, goal, edge->kind);
				plan.brake = false;
			}
		}
		if (edge->kind == ROAD_JUMP && VehAIRoad_ClearRunup(node, position, takeoff, edge->kind))
		{
			// A visible, supported run-up needs early steering toward its gate,
			// not a wide ground-corner detour. Bound pursuit to the normal lookahead
			// so a distant gate cannot dilute the correction until it is too late.
			plan.target = VehAIRoad_Lerp(position, takeoff, fminf(1, lookahead / fmaxf(1, VehAIRoad_Distance(position, takeoff))));
			plan.further = takeoff;
			plan.preparing = plan.manoeuvres = false;
			plan.allowSlide = plan.brake = false;
		}
		// On curved run-ups the bearing to the far bank can be misleading
		// until the kart reaches the lip. In carry mode stay on the supported
		// approach and save the final heading correction for the crossing.
		if (!s_roadNetwork->carryRamps && edge->kind == ROAD_RAMP && VehAI_ExpertTurn(driver) &&
		    along > -900 && length > 820 && error > 355 && grounded && lateral < 375)
		{
			plan.target=landing;
			plan.preparing=false;
			plan.manoeuvres=false;
			plan.allowSlide=false;
			plan.brake = VehAIRoad_RampBrake(driver, edge, error);
		}
		if (along > -edge->runup && lateral < 300 && error < 360)
		{
			driver->drivingAI.roadPhase = ROAD_APPROACH;
			plan.preparing = false;
		}
		else if (edge->kind == ROAD_RAMP && along > -300)
		{
			driver->drivingAI.roadPhase = ROAD_APPROACH;
			plan.preparing = false;
		}
		else if (along > -300 || driver->drivingAI.roadTicks > 70)
		{
			VehAIRoad_Cancel(driver);
			return (VehAIRoadPlan){0};
		}
	}
	if (driver->drivingAI.roadPhase == ROAD_APPROACH)
	{
		if (edge->kind == ROAD_RAMP && VehAI_ExpertTurn(driver) && along>-450 && length>820)
		{
			// Aim down the landing lane when crossing the takeoff at an angle.
			plan.target=landing;
			plan.brake = !s_roadNetwork->carryRamps && grounded && error > 375 &&
			             VehAIRoad_RampBrake(driver, edge, error);
		}
		// A reviewed high drop may need steering before the airborne
		// pivot. Keep aiming through the landing, then blend in the first
		// stretch of supported road. Never preview through a second gap.
		const unsigned previewEngine = (edge->previewMask || edge->runInMask) ? Character_DriverEngine(driver->driverID) : NUM_CLASSES;
		const bool preview = edge->kind == ROAD_DROP && previewEngine < NUM_CLASSES && takeoff.y - landing.y > ROAD_DROP_PREVIEW_HEIGHT &&
		                     VehAI_ExpertTurn(driver) && VehAI_ExpertSlide(driver) &&
		                     (edge->previewMask & (1u << previewEngine));
		if (preview && along > -ROAD_DROP_BLEND)
		{
			Vec3 path[ROAD_MAX_PORTALS];
			int link;
			const int goal = VehAIRoad_Goal(s_roadNetwork->areas[edge->to].checkpoint);
			const int count = VehAIRoad_Corridor(driver, edge->to, goal, ROAD_WALK, landing, path, &link);
			if (count >= 2)
			{
				const Vec3 exit = VehAIRoad_Along(path, count, ROAD_DROP_EXIT_LEAD);
				plan.target = VehAIRoad_Lerp(landing, exit, fminf(1, 1 + along / ROAD_DROP_BLEND));
			}
		}
		else if (edge->kind == ROAD_DROP && !preview && along < -160)
		{
			// Reach the lip before aiming at the lower road. A preceding hop
			// must not turn a nearby drop into an airborne corner-cut.
			plan.target = takeoff;
			// A long banked drop needs a straighter run-up than a shallow
			// step. Steer through the lip so the kart can land on the lower
			// road without trying to turn sideways at the last instant.
			if (previewEngine < NUM_CLASSES && (edge->runInMask & (1u << previewEngine)) &&
			    VehAI_ExpertTurn(driver) &&
			    VehAIRoad_DropRunIn(position, takeoff, dx, dz, along, lateral, &plan.target))
			{
				plan.further = takeoff;
			}
			else if (length > 1100 && along > -1150 && lateral < 430 &&
			    takeoff.y > landing.y + 220 && takeoff.y - landing.y < length * .5f)
			{
				// A hop just before a narrow crest can carry the kart outside the
				// ramp before the wheels settle. Aim at the lip itself until the
				// sideways motion stops, then resume leading the landing.
				const float cross = (position.x - takeoff.x) * dz - (position.z - takeoff.z) * dx;
				const float drift = (driver->velocity.x * dz - driver->velocity.z * dx) / 256.f;
				const bool missing = !grounded && VehAI_ExpertTurn(driver) &&
				                     fabsf(cross + drift * (-along / fmaxf(12, VehAI_ForwardSpeed(driver) / 256.f))) > 300;
				const float lead = missing ? 0 : fminf(length, lookahead * .8f);
				plan.target = (Vec3){takeoff.x + (int)(dx * lead), takeoff.y, takeoff.z + (int)(dz * lead)};
			}
			else if (VehAI_ExpertTurn(driver) && grounded && length < 590 &&
			    takeoff.y - landing.y < 550 && lateral < 420 && along > -980)
			{
				// Aim through the step, avoiding a last-moment swerve to the
				// exact centre of a lip when there is a usable landing beyond.
				const float lead = fminf(lookahead * .9f, length);
				plan.target = (Vec3){takeoff.x + (int)(dx * lead), takeoff.y, takeoff.z + (int)(dz * lead)};
			}
		}
		if (shelfRamp >= 0 && grounded && along < -420 && driver->kartState == KS_NORMAL &&
		    VehAI_ForwardSpeed(driver) > 11500)
		{
			const Vec3 exit = VehAIRoad_Vector(s_roadNetwork->edges[shelfRamp].a);
			plan.brake |= VehAIRoad_ShelfBrake(driver, position, VehAIRoad_Vector(edge->a), exit);
		}
		plan.allowSlide = edge->kind == ROAD_JUMP && !crossBank && along < -650 && error < 240;
		if (edge->kind == ROAD_JUMP && along < -edge->launchWindow)
		{
			plan.target = VehAIRoad_Lerp(position, plan.target,
			                            fminf(1, lookahead / fmaxf(1, VehAIRoad_Distance(position, plan.target))));
		}
		// Early takeoffs clear a nearby wall, so a broad bank's lateral tolerance
		// is unsafe: the same gate crossed sideways can already be against it.
		// A practiced takeoff can give the kart more room to finish the turn.
		// This only changes when the driver bails out. Jump reach, the physical
		// gate, collision and confirmation of a supported landing stay the same.
		const bool practised = edge->approachWidth && edge->launchAtGate && VehAI_ExpertTurn(driver);
		const int launchWidth = bank ? 480 : practised ? edge->approachWidth :
		                        crossBank ? 120 : edge->launchAtGate ? ROAD_PRECISE_LAUNCH_WIDTH : 300;
		const int launchAngle = bank ? 540 : practised ? edge->approachAngle :
		                        crossBank ? 250 : edge->launchAtGate ? ROAD_PRECISE_LAUNCH_ANGLE : 300;
		if (edge->kind == ROAD_JUMP && edge->launchAtGate && grounded && along < -edge->launchWindow)
		{
			const float forward = (driver->velocity.x * dx + driver->velocity.z * dz) / 256;
			const float sideways = (driver->velocity.x * dz - driver->velocity.z * dx) / 256;
			const float remaining = -along / fmaxf(1, forward);
			const float intercept = (position.x - takeoff.x) * dz - (position.z - takeoff.z) * dx + sideways * remaining;
			const float steeringReach = VehAI_ExpertTurn(driver) ?
				fminf(120, .5f * fmaxf(0, forward) * (driver->const_TurnRate * .0015339808f) * remaining * fmaxf(0, remaining - 2)) : 0;
			if (remaining < ROAD_GATE_RECOVERY_TICKS && fabsf(intercept) > launchWidth * 1.5f + steeringReach)
			{
				// Reject a missed precise gate while the ordinary floor still
				// leaves room to rejoin. Waiting until the lip turns a safe
				// abandonment into an off-road recovery.
				return VehAIRoad_MissedGate(driver, edge, position, node, lookahead, skill);
			}
		}
		if (edge->kind == ROAD_JUMP && (along > -160 || lateral > 450) &&
		    (lateral > launchWidth || error > launchAngle || driver->clockReceive > 0 || VehAI_ForwardSpeed(driver) < driver->const_Speed_ClassStat / 3))
		{
			return VehAIRoad_MissedGate(driver, edge, position, node, lookahead, skill);
		}
		// Actual forward displacement also handles the retail signed speed
		// field wrapping above 32767 on a super pad. Never change physics state.
		const float observedStep = ((driver->posCurr.x - driver->posPrev.x) * dx + (driver->posCurr.z - driver->posPrev.z) * dz) / 256.0f;
		const float step = fmaxf(12, fmaxf(VehAI_ForwardSpeed(driver) / 256.0f, edge->kind == ROAD_RAMP ? observedStep : 0));
		const bool fallingJump = VehAI_ExpertTurn(driver) && edge->kind == ROAD_JUMP && !edge->launchAtGate && landing.y < takeoff.y;
		// Keep rolling to the true lip on a descending gap. A deep probe can
		// spend a whole tick of usable runway on a marginal landing.
		const float lipLook = fallingJump && landing.y > takeoff.y - length * .25f ? .12f : 1.5f;
		const Vec3 lipProbe = {position.x + (int)(dx * step * lipLook), position.y, position.z + (int)(dz * step * lipLook)};
		const bool lip = landing.y < takeoff.y ? VehAIWorld_RampLip(position, lipProbe) : VehAIWorld_RisingLip(position, lipProbe);
		const bool risingRunway = VehAIRoad_RisingRunway(edge, along, length, position.y - takeoff.y,
		                                               driver->velocity.y, observedStep, error, lateral);
		const bool coyoteLip = !grounded && driver->jump_CoyoteTimerMS > 0 && along >= -step * 1.5f &&
		                       (along < step * (bank ? 7 : ROAD_RAMP_LATE_STEPS) || risingRunway);
		// Fixed collision movement precedes JumpAndFriction in the shared
		// player pipeline. Lead by one travel step so the impulse is requested
		// at the gate instead of after moving another step toward the wall.
		// On a steep bank speedApprox includes the climb. The fixed
		// step before a hop only travels the horizontal component.
		const float travel = VehAI_ExpertTurn(driver) && edge->kind == ROAD_JUMP && observedStep > 12 ? fminf(step, observedStep) : step;
		// On a steep launch, an early tap spends the useful part of the
		// impulse climbing the bank. Centre the input around the lip.
		const bool steep = edge->kind == ROAD_JUMP && edge->launchAtGate && VehAI_ExpertTurn(driver) &&
		                   landing.y - takeoff.y > .45f * length;
		// A little extra lead can catch the crest on a fast climb, but
		// an early hop can also lose height. Use each engine's tested window.
		float leadStep = 1;
		if (steep)
		{
			const unsigned engine = Character_DriverEngine(driver->driverID);
			leadStep = engine < NUM_CLASSES && s_roadNetwork->earlyCrest[engine] ? .75f : .55f;
		}
		// Across a steep bank the downhill side reaches the horizontal
		// gate before climbing high enough. Keep driving up the slope
		// until the chassis is close to the takeoff height. Preserve the
		// normal coyote hop if the wheels already rolled over the lip.
		const bool highEnough = !steep || position.y >= takeoff.y - ROAD_CREST_HEIGHT_MARGIN ||
		                        (coyoteLip && along >= 0);
		const bool atGate = crossBank ? along >= 0 : along >= -travel * leadStep && highEnough;
		float requiredWidth = launchWidth;
		if (edge->kind == ROAD_RAMP)
		{
			const VehAIRoadArea *source = &s_roadNetwork->areas[edge->source];
			for (int corner = 0; corner < len(source->corners); corner++)
			{
				requiredWidth = fmaxf(requiredWidth, fabsf((source->corners[corner].x - takeoff.x) * dz - (source->corners[corner].z - takeoff.z) * dx));
			}
			if (along >= -step)
			{
				plan.target = landing;
			}
		}
		// A low speed recovery on the side of a descending ramp must
		// use the whole runway. Wait for the true lip on that side, then
		// use the same coyote hop available to a player.
		const bool chargeDrop = edge->kind == ROAD_DROP && along >= -step &&
		                        VehAIRoad_CanBankDrop(driver, takeoff.y - landing.y, error, lateral, edge->previewMask);
		const float dropLead = chargeDrop ? .25f * step : step;
		const bool slowRamp = edge->kind == ROAD_RAMP && landing.y < takeoff.y - 320 &&
		                      length > 800 && length < 1400 && step < 34 && !edge->launchAtGate;
		// On an oblique lip the outside wheels can leave the ice before
		// reaching the centre of the gate. Use only the player's remaining
		// coyote window, never relax a shortcut's launch conditions.
		const bool offLip = icyLanding && !grounded && driver->jump_CoyoteTimerMS > 0 && along >= -edge->launchWindow;
		const bool sideRamp = offLip && edge->kind == ROAD_RAMP && !edge->launchAtGate && along < step * ROAD_RAMP_LATE_STEPS &&
		                      lateral < requiredWidth * 2 && error < ANG_PI / 2;
		const bool longDrop = edge->kind == ROAD_DROP && length > ROAD_LONG_DROP &&
		                      takeoff.y - landing.y >= ROAD_DROP_MIN_HEIGHT && takeoff.y - landing.y <= ROAD_DROP_PREVIEW_HEIGHT;
		const bool shortRunway = offLip && longDrop && along < -dropLead && driver->kartState == KS_NORMAL &&
		                         lateral < ROAD_DROP_HOP_WIDTH * 2 && error < ROAD_DROP_RECOVERY_ERROR;
		bool takeoffReady;
		if (slowRamp || bank)
		{
			takeoffReady = coyoteLip && lateral < requiredWidth;
		}
		else if (edge->kind == ROAD_DROP)
		{
			takeoffReady = along >= -dropLead;
		}
		else
		{
			takeoffReady = along > -edge->launchWindow && lateral < requiredWidth &&
			               (edge->launchAtGate ? atGate : lip || coyoteLip);
		}
		if (VehAIRoad_EarlyCrest(driver, edge, along, step, observedStep, error, lateral, requiredWidth))
		{
			plan.target = landing;
			plan.brake = false;
			takeoffReady = true;
		}
		takeoffReady |= sideRamp || shortRunway;
		if (VehAIRoad_LateRamp(driver, edge, takeoff.y - landing.y, along, step, error, lateral, requiredWidth))
		{
			enum { LATE_HOP_MS = 96 };
			takeoffReady = !grounded && driver->jump_CoyoteTimerMS > 0 && driver->jump_CoyoteTimerMS <= LATE_HOP_MS;
			plan.target = landing;
			plan.brake = false;
		}
		const bool canHop = (grounded || driver->jump_CoyoteTimerMS > 0) && driver->jump_CooldownMS == 0 &&
		                    !(driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1));
		if (takeoffReady && (edge->kind == ROAD_DROP || canHop))
		{
			const float projectedSpeed = VehAI_ForwardSpeed(driver) * cosf(error * (6.28318530718f / ANG_TWO_PI));
			// Off the lip there is no longer a safe ground route to abort to.
			// Keep the already approved alignment and take the player's normal
			// coyote hop rather than steering backwards into the gap.
			const bool beyondLip = coyoteLip && VehAI_ExpertTurn(driver) && !edge->launchAtGate &&
			                       landing.y < takeoff.y && along >= -step;
			if (edge->kind == ROAD_JUMP && !beyondLip &&
			    (projectedSpeed < edge->minSpeed || !VehAIRoad_JumpReachable(driver, edge, takeoff, landing)))
			{
				return VehAIRoad_MissedGate(driver, edge, position, node, lookahead, skill);
			}
			// On a long drop the lip can be the first contact after a crest.
			// Take that normal hop window for extra reach. Keep rolling off
			// short steps, and never wait at the edge for the cooldown.
			const bool deepGap = length > ROAD_LONG_DROP && takeoff.y - landing.y > 800;
			// Beginners do not use the practised boost strategy at drops. On
			// a long, shallow gap the road can end before coasting provides
			// enough reach. Request the regular hop while the lip is in range.
			const bool crossGap = !VehAI_ExpertTurn(driver) && longDrop &&
			                      error <= ROAD_DROP_HOP_ERROR && lateral < ROAD_DROP_HOP_WIDTH &&
			                      driver->kartState == KS_NORMAL && !driver->instTntRecv && !driver->drivingAI.yieldAction;
			if (edge->kind == ROAD_DROP)
			{
				const bool shortOfBank = canHop && deepGap && !s_roadNetwork->carryRamps &&
				                         VehAIRoad_ShortOfBank(driver, edge, position, dx, dz, error, lateral);
				plan.hop = canHop && (shortRunway || chargeDrop || crossGap || shortOfBank || (s_roadNetwork->carryRamps && deepGap));
			}
			else
			{
				plan.hop = !VehAIRoad_CoastRamp(driver, edge, position, landing);
			}
			driver->drivingAI.roadPhase = ROAD_FLIGHT;
			driver->drivingAI.roadTicks = 0;
			driver->drivingAI.shortcutAttempts += edge->kind == ROAD_JUMP;
		}
		else if (along > ROAD_RUNWAY_GRACE && !risingRunway)
		{
			VehAIRoad_Cancel(driver);
			return (VehAIRoadPlan){0};
		}
	}
	if (driver->drivingAI.roadPhase == ROAD_FLIGHT)
	{
		driver->drivingAI.roadAirborne |= !grounded;
		Vec3 exitPath[ROAD_MAX_PORTALS];
		int exitLink;
		int exitNode = edge->to;
		Vec3 exitStart = landing;
		if (node >= 0 && along > length * .65f && VehAIRoad_OnLanding(node, edge) &&
		    s_roadNetwork->distance[s_roadNetwork->areas[edge->to].checkpoint * s_roadNetwork->checkpointCount + s_roadNetwork->areas[node].checkpoint] <= 12)
		{
			// Fast ramp flights can pass the nominal landing or a second crest.
			// Continue from the road below the kart; never steer back at a passed
			// takeoff point while waiting for the actual grounded landing.
			exitNode = node;
			exitStart = position;
		}
		const int exitCheckpoint = s_roadNetwork->areas[exitNode].checkpoint;
		const int window = edge->kind == ROAD_RAMP ? VehAIRoad_JumpSector(exitCheckpoint, 0) : 0;
		const bool exitShortcut = window && VehAIRoad_CanChoose(driver, skill, window) &&
		                          VehAIRoad_CanReachJump(driver, exitNode, exitStart);
		const int exitCandidate = exitShortcut ? ROAD_JUMP : ROAD_WALK;
		const int exitGoal = VehAIRoad_Goal(s_roadNetwork->areas[exitNode].checkpoint);
		const int exitCount = VehAIRoad_Corridor(driver, exitNode, exitGoal, exitCandidate, exitStart, exitPath, &exitLink);
		const bool iceDrop = icyLanding && edge->kind == ROAD_DROP;
		const bool nextRamp = iceDrop && exitLink >= 0 && s_roadNetwork->edges[exitLink].kind == ROAD_RAMP;
		if (nextRamp)
		{
			// Set up the next launch before landing on a short ice shelf.
			const float lead = VehAI_ForwardSpeed(driver) / 256.f * ROAD_ICE_NEXT_RAMP_TICKS;
			lookahead = fmaxf(lookahead, fminf(ROAD_ICE_NEXT_RAMP_MAX, lead));
		}
		const Vec3 exit = VehAIRoad_AlongRoad(exitPath, exitCount, lookahead, exitNode, exitGoal, exitCandidate);
		// Aim through the landing into the connected road, not along an
		// unbounded extension of the launch vector (which misses the bridge).
		const bool supportedLanding = VehAIRoad_OnLanding(node, edge);
		const float turnIn = edge->kind == ROAD_DROP ? 1 : edge->kind == ROAD_JUMP && !supportedLanding ? 0 :
		                     fmaxf(0, fminf(1, (landingProgress / length - .35f) * 1.5f));
		plan.target = VehAIRoad_Lerp(landing, exit, turnIn);
		if (iceDrop && !grounded && !supportedLanding)
		{
			plan.target = VehAIRoad_LineUpDrop(driver, position, landing, plan.target, dx, dz, length - along, lookahead);
		}
		const float turnStart = .25f;
		if (nextRamp && !grounded && landingProgress > length * turnStart)
		{
			plan.target = VehAIRoad_SetUpRamp(driver, &s_roadNetwork->edges[exitLink], position, landing, plan.target, dx, dz, length - along);
		}
		if ((edge->launch.x || edge->launch.z) && !supportedLanding)
		{
			// A turning jump follows a bounded curve from the ramp's launch
			// tangent toward supported landing ground. An extended launch ray overshoots
			// the side of narrow landings before lower-turning engines can recover.
			const bool across = VehAI_ExpertTurn(driver) && edge->kind==ROAD_JUMP && edge->launchAtGate &&
			    (dx*(landing.x-takeoff.x)+dz*(landing.z-takeoff.z))<length*.91f;
			const float wing = across ? .1f : .45f;
			const Vec3 c1 = {takeoff.x + (int)(dx * length * wing), takeoff.y, takeoff.z + (int)(dz * length * wing)};
			float runoutHeight;
			const float runoutLength = VehAIRoad_Distance(landing, exit);
			const bool runout = edge->kind == ROAD_JUMP && runoutLength > ROAD_RUNOUT_MIN &&
			                    VehAIRoad_Height(&s_roadNetwork->areas[edge->to], exit, &runoutHeight);
			// A long landing road allows airborne alignment with its exit.
			// A small pillar with an exit on another floor still holds the
			// landing gate until supported; it cannot borrow that missing floor.
			const Vec3 c2 = runout ? (Vec3){landing.x - (int)((exit.x - landing.x) * length * .25f / runoutLength), landing.y,
			                                landing.z - (int)((exit.z - landing.z) * length * .25f / runoutLength)} :
			                        VehAIRoad_Lerp(takeoff, landing, .75f);
			const float ahead = landingProgress + lookahead * (crossBank ? .8f : .7f);
			const float t = fmaxf(0, fminf(1, ahead / length));
			const Vec3 ab = VehAIRoad_Lerp(takeoff, c1, t), bc = VehAIRoad_Lerp(c1, c2, t), cd = VehAIRoad_Lerp(c2, landing, t);
			plan.target = VehAIRoad_Lerp(VehAIRoad_Lerp(ab, bc, t), VehAIRoad_Lerp(bc, cd, t), t);
			if (runout && ahead > length)
			{
				plan.target = VehAIRoad_Lerp(landing, exit, fminf(1, (ahead - length) / runoutLength));
			}
		}
		// Long flights can cross the landing gate while the floor is still
		// below the height search. Look along its connected runout instead
		// of trying to steer back to a gate which is already behind us.
		if (crossBank && !supportedLanding)
		{
			// Lead the change in direction across the ramp, rather than
			// remaining parallel to it after the crest.
			plan.target.x += (int)((landing.x - takeoff.x - dx * length) * 100 / length);
			plan.target.z += (int)((landing.z - takeoff.z - dz * length) * 100 / length);
		}
		// Turn toward the exit of a cross-bank landing before the tyres touch.
		// Retain the gate for the first part of the flight and for small pillars.
		const float bankEntry = length * .8f;
		// A wide turn needs more of the flight for alignment than a
		// tight-turning kart. Lead only the steering preview by the
		// practised time at the current speed. Never move the real
		// landing plane, the safety gate or the hop.
		float previewProgress = landingProgress;
		if (crossBank && edge->exitTicks && !grounded)
		{
			const float step = fmaxf(0, VehAI_ForwardSpeed(driver) / 256.f);
			previewProgress += fminf(.36f * length, edge->exitTicks * step);
		}
		if (crossBank && previewProgress > bankEntry && exitCount > 1 && driver->kartState == KS_NORMAL)
		{
			const int exitHeading = ratan2(exit.x - position.x, exit.z - position.z);
			const int turn = ((exitHeading - driver->angle + ANG_PI) & (ANG_TWO_PI - 1)) - ANG_PI;
			if (abs(turn) > ROAD_CROSS_EXIT_ANGLE)
			{
				plan.airTurn = AI_AIR_EARLY;
				// On a practised early pivot, protecting reserves all the
				// way to impact can force a much longer brake on the ground.
				// Retain throttle for small corrections. The normal air-turn
				// controller still checks speed, curvature and traffic.
				if (edge->exitTicks) { plan.carryAngle = ROAD_CROSS_EXIT_ANGLE; }
			}
		}
		if (crossBank && previewProgress > length * .72f && exitCount > 1)
		{
			const float runout = VehAIRoad_Distance(landing, exit);
			const float dot = (exit.x - landing.x) * (float)(landing.x - takeoff.x) +
			                  (exit.z - landing.z) * (float)(landing.z - takeoff.z);
			if (runout > 350 && dot < .45f * length * runout)
			{
				plan.target = VehAIRoad_Lerp(landing, exit, fminf(1,(previewProgress / length - .72f) * 3.4f));
				const int angle = ratan2(exit.x-position.x,exit.z-position.z);
				const int turn = abs(((angle-driver->angle+ANG_PI)&(ANG_TWO_PI-1))-ANG_PI);
				plan.brake = supportedLanding && turn>620 && VehAI_ForwardSpeed(driver)>13000;
			}
		}
		float overrun = 0;
		if ((icyLanding || VehAI_ExpertTurn(driver)) && !grounded && edge->kind == ROAD_RAMP && !supportedLanding &&
		    landingProgress + lookahead * .95f > length)
		{
			overrun = fmaxf(0, landingProgress - length);
			const float ahead = landingProgress + lookahead * .95f - length;
			const Vec3 runout = VehAIRoad_Along(exitPath, exitCount, ahead);
			if ((runout.x - position.x) * dx + (runout.z - position.z) * dz > 0)
			{
				const float offset = fminf(1, ahead / lookahead);
				const Vec3 forward = {landing.x + (int)(dx * ahead), runout.y, landing.z + (int)(dz * ahead)};
				plan.target = VehAIRoad_Lerp(forward, runout, offset);
			}
			else if (landingProgress >= length && exitCount > 1)
			{
				// The runout bends away sharply. A faster kart can still
				// be airborne beyond the first sample. Follow the next
				// section of road rather than turning back to that sample.
				const Vec3 next = VehAIRoad_Along(exitPath, exitCount, ahead + lookahead);
				if ((next.x - position.x) * dx + (next.z - position.z) * dz > 0)
				{
					plan.target = next;
				}
			}
		}
		// On a descending ramp the exit can turn away before the tyres
		// touch. Blend out of the launch tangent while above the landing
		// instead of snapping to the next corner on first floor contact.
		if (edge->kind == ROAD_RAMP && !edge->launchAtGate && !grounded && VehAI_ExpertTurn(driver) &&
		    !supportedLanding && exitCount > 1 && landingProgress > length * .50f &&
		    takeoff.y - landing.y > ROAD_DROP_PREVIEW_HEIGHT && driver->velocity.y < 0)
		{
			const float forward = (exit.x - landing.x) * dx + (exit.z - landing.z) * dz;
			const float side = fabsf((exit.x - landing.x) * dz - (exit.z - landing.z) * dx);
			if (side > 360 && side > fabsf(forward))
			{
				const float lead = fminf(1, (landingProgress / length - .50f) * 3);
				plan.target = VehAIRoad_Lerp(plan.target, exit, lead);
			}
		}
		// A gate jump can overshoot its first landing quad while the tyres
		// are still in the air. If the old aim has slipped behind the nose,
		// follow the same connected exit around the bend. This changes only
		// the steering target. Contact must still confirm the jump below.
		if (edge->kind == ROAD_JUMP && edge->launchAtGate && exitCount > 1 && !supportedLanding && landingProgress > length)
		{
			const float noseX = rsin(driver->angle), noseZ = rcos(driver->angle);
			const float ahead = (plan.target.x - position.x) * noseX + (plan.target.z - position.z) * noseZ;
			if (ahead <= ROAD_RUNOUT_LEAD * 4096.0f)
			{
				const float offset = VehAIRoad_Distance(landing, position);
				const Vec3 next = VehAIRoad_Along(exitPath, exitCount, offset + lookahead);
				if ((next.x - position.x) * noseX + (next.z - position.z) * noseZ > ahead)
				{
					plan.target = next;
					overrun = offset;
				}
			}
		}
		plan.further = VehAIRoad_AlongRoad(exitPath, exitCount, lookahead + overrun + 600, exitNode, exitGoal, exitCandidate);
		// If a drop leads directly to a turn, the next landing can be
		// narrower than our current turning circle. Only use this on a
		// practised descent after clearing the first part of the gap.
		if (edge->kind == ROAD_DROP && (edge->airTurnMask || edge->lateTurnMask) && !grounded && exitCount > 1 &&
		    takeoff.y - landing.y > ROAD_DROP_PREVIEW_HEIGHT && landingProgress >= length * .48f && VehAI_ExpertTurn(driver))
		{
			const unsigned engine = Character_DriverEngine(driver->driverID);
			const float side = fabsf((exit.x - landing.x) * dz - (exit.z - landing.z) * dx);
			const int turn = abs(((ratan2(plan.target.x - position.x, plan.target.z - position.z) -
			                      driver->angle + ANG_PI) & (ANG_TWO_PI - 1)) - ANG_PI);
			if (engine < NUM_CLASSES && side > .28f * fmaxf(1, VehAIRoad_Distance(exit, landing)))
			{
				const unsigned bit = 1u << engine;
				if ((edge->airTurnMask & bit) && turn >= 160)
				{
					plan.airTurn = AI_AIR_EARLY;
				}
				// Some engines can clear the turn with ordinary steering.
				// Correct only a severe overshoot late in their descent.
				else if ((edge->lateTurnMask & bit) && landingProgress >= length * 1.18f && turn >= 470)
				{
					plan.airTurn = AI_AIR_TIGHT;
				}
			}
		}
		// A high shelf with an onward road lets the player hold the takeoff
		// shoulder through the flight and start charging at touchdown. A
		// cross-bank jump needs the full steering range until the kart settles.
		plan.bankDrift = edge->kind == ROAD_JUMP && edge->launchAtGate && !crossBank &&
		                 landing.y - takeoff.y > .45f * length && exitCount > 1 && VehAI_ExpertSlide(driver) &&
		                 !driver->instTntRecv && !driver->clockReceive && driver->kartState == KS_NORMAL;
		// Buffer the shoulder early enough for the normal jump buffer to
		// expire before a long landing. Steer into the supported runout.
		const bool firstDrift = plan.reserveMode == RESERVE_TOUCH && !driver->clockReceive && !driver->instTntRecv;
		if ((plan.landing == LANDING_SETTLE || firstDrift) && edge->kind == ROAD_RAMP && !grounded && !exitShortcut &&
		    driver->jump_LandingBoost >= 640 && takeoff.y - landing.y > 1000 && exitCount > 1 &&
		    driver->velocity.y < 0 && !driver->jump_CoyoteTimerMS)
		{
			const int height = position.y - landing.y;
			const bool primed = (driver->drivingAI.previousHeld & BTN_L1) != 0;
			if (primed || height > 1000)
			{
				plan.landingTurn = 2;
				if (height <= 400)
				{
					const Vec3 beyond = VehAIRoad_Along(exitPath, exitCount, overrun + 1800);
					const int turn = ((ratan2(beyond.x-position.x,beyond.z-position.z)-driver->angle+ANG_PI)&(ANG_TWO_PI-1))-ANG_PI;
					if (abs(turn) > 275 || VehAIWorld_Risk(driver,position,plan.target,8).cost >= 80)
					{
						plan.landingTurn = 0;
					}
					else
					{
						plan.landingTurn = turn > 0 ? 1 : -1;
					}
				}
			}
		}
		if (shelfRamp >= 0)
		{
			const VehAIRoadEdge *next = &s_roadNetwork->edges[shelfRamp];
			const Vec3 end = VehAIRoad_Vector(next->b);
			plan.target = supportedLanding ? VehAIRoad_Lerp(VehAIRoad_Vector(next->a), end, .30f) : end;
			plan.further = plan.target;
		}
		float floorHeight = -1e6f;
		// On a bank the target can sit well above the tyre contact point.
		// Check the actual floor on the connected run-out before declaring
		// a miss and falling back to the old lane for one tick.
		const bool actualLanding =
		    VehAIRoad_OnLanding(node, edge) && VehAIRoad_Height(&s_roadNetwork->areas[node], position, &floorHeight) &&
		    (floorHeight > landing.y - 100 ||
		     (fabsf(position.y - floorHeight) < 80 && ((crossBank && node == edge->to) ||
		      (edge->kind == ROAD_DROP && VehAIRoad_LandingArea(node, edge)))));
		if (shelfRamp >= 0 && grounded && driver->drivingAI.roadAirborne)
		{
			// Contact on the outside shoulder need not be mapped to the
			// centre lane. Check height and proximity before handing off.
			const Vec3 lip = VehAIRoad_Vector(s_roadNetwork->edges[shelfRamp].a);
			const bool shoulder = !supportedLanding && position.y < takeoff.y - 55 && abs(position.y - lip.y) < 120 &&
			                      VehAIRoad_Distance(lip, position) < 950;
			if ((actualLanding && along > length * .65f) || shoulder)
			{
				// Re-evaluate now, while a normal hop may still be available.
				// The destination is a ramp and cannot chain into another step.
				driver->drivingAI.roadPhase = ROAD_APPROACH;
				driver->drivingAI.roadLink = shelfRamp + 1;
				driver->drivingAI.roadTicks = driver->drivingAI.roadAirborne = 0;
				return VehAIRoad_Link(driver, position, node, lookahead, skill);
			}
		}
		const bool crossed = grounded && driver->drivingAI.roadAirborne && crossBank && landingProgress >= bankEntry &&
		                     (actualLanding || VehAIRoad_CrossedBank(node, edge, position, landing));
		if (grounded && driver->drivingAI.roadAirborne && ((along > length * .65f && actualLanding) || crossed))
		{
			driver->drivingAI.shortcutSuccesses += edge->kind == ROAD_JUMP;
			if (edge->kind == ROAD_JUMP)
			{
				driver->drivingAI.roadAttemptLap = driver->lapIndex + 1;
			}
			driver->drivingAI.roadPhase = ROAD_IDLE;
			driver->drivingAI.roadLink = 0;
			driver->drivingAI.roadTicks = driver->drivingAI.roadAirborne = 0;
			plan.committed = false;
			// The previous flight is still supplying this tick's plan. A fresh
			// drift hop on touchdown can sail over the next low-gravity ramp.
			if (VehAI_ExpertTurn(driver) && node >= 0 && driver->underDriver &&
			    (driver->underDriver->quadFlags & QUADBLOCK_FLAG_LOW_GRAVITY) &&
			    VehAIRoad_ForwardRamp(node, position))
			{
				plan.saveHop = true;
			}
		}
		else if (driver->drivingAI.roadTicks > 24 && grounded && (position.y < landing.y - 130 || along > length * 1.7f))
		{
			const bool lateLanding = crossBank && driver->drivingAI.roadAirborne &&
			                         landingProgress >= bankEntry && VehAIRoad_ExitContact(edge, position);
			VehAIRoad_ReleaseLink(driver, lateLanding);
			return (VehAIRoadPlan){0};
		}
	}
	if (VehAI_ExpertTurn(driver) && edge->kind == ROAD_JUMP && edge->launchAtGate && along < (crossBank ? -270 : -180) &&
	    (driver->drivingAI.roadPhase==ROAD_APPROACH || (driver->drivingAI.roadPhase==ROAD_ALIGN && !plan.preparing)))
	{
		// Blend a heading target into position pursuit as the gate approaches.
		const float f = fmaxf(1, -along);
		const float miss = (position.x - takeoff.x) * dz - (position.z-takeoff.z) * dx;
		float bias = fmaxf(-.86f, fminf(.86f, -miss / (crossBank ? f : f * ((landing.y - takeoff.y > .45f * length) ? .78f : .81f))));
		const float fx=driver->velocity.x/256.f, fz=driver->velocity.z/256.f;
		const float side=fx*dz-fz*dx, moving=fx*dx+fz*dz;
		if (moving>22 && fabsf(side)>5 && side*miss<0)
		{
			const float speed=hypotf(side,moving);
			const float rate=fmaxf(1,driver->const_TurnRate+(s8)driver->turnConst*2/5);
			const float radius=speed*(ANG_TWO_PI/6.28318530718f)/(rate*.74f);
			const float drift=radius*(1-moving/speed) + 3*fabsf(side);
			const float correction=fminf(.52f,fmaxf(0,drift - fabsf(miss) + 40)/180.f);
			bias-=copysignf(correction,side);
		}
		if (crossBank)
		{
			// Obtain most of the height before asking for the lateral
			// turn. Ease the alignment bias out on the final approach.
			const float side = dz * (landing.x - takeoff.x) - dx * (landing.z - takeoff.z);
			const float approach = fminf(1, f / 700);
			bias -= copysignf((4 + 17 * approach) / 100, side);
		}
		const float reach = fminf(620, f*.88f);
		plan.target = (Vec3){position.x + (int)((dx + dz*bias)*reach),takeoff.y,position.z + (int)((dz-dx*bias)*reach)};
		plan.manoeuvres = true;
	}
	// On a descent centre the approach using observed sideways movement.
	// Short ramps allow an early correction. Shallow jumps need a gentler
	// correction that straightens before the lip, especially at high speed.
	const bool shortRamp = edge->kind == ROAD_RAMP && s_roadNetwork->carryRamps && length < 820 &&
	                       edge->runup >= 1000 && along < -180 && along > -1350 && lateral < 550;
	const bool shallowJump = edge->kind == ROAD_JUMP && !bank && takeoff.y - landing.y < length * .25f &&
	                         along < 0 && along > -ROAD_LIP_RUNUP && lateral < ROAD_LIP_OFFSET;
	if ((shortRamp || shallowJump) && landing.y < takeoff.y && !edge->launchAtGate &&
	    grounded && VehAI_ExpertTurn(driver) && error < 640 &&
	    (driver->drivingAI.roadPhase == ROAD_ALIGN || driver->drivingAI.roadPhase == ROAD_APPROACH))
	{
		const float miss = (position.x - takeoff.x) * dz - (position.z - takeoff.z) * dx;
		const float side = ((driver->posCurr.x - driver->posPrev.x) * dz - (driver->posCurr.z - driver->posPrev.z) * dx) / 256.0f;
		const float bias = VehAIRoad_LipCorrection(miss, side, along, shallowJump);
		plan.target = (Vec3){position.x + (int)((dx + dz * bias) * ROAD_LIP_AIM), takeoff.y,
		                     position.z + (int)((dz - dx * bias) * ROAD_LIP_AIM)};
		plan.manoeuvres = plan.preparing = plan.allowSlide = false;
	}
	if (bank && driver->drivingAI.roadPhase == ROAD_APPROACH)
	{
		plan.target = landing;
		plan.allowSlide = false;
	}
	if (plan.allowSlide && VehAIRoad_SaveLaunchHop(driver, edge, along))
	{
		plan.saveHop = true;
		plan.allowSlide = false;
	}
	// A funded shortcut approach must retain momentum while aligning. The
	// committed corridor already passed clearance checks; a large correction
	// can still request a brake, and takeoff rechecks actual jump feasibility.
	plan.preserveSpeed = driver->drivingAI.roadPhase != ROAD_ALIGN || edge->kind == ROAD_JUMP;
	VehAIRoad_FollowSteps(driver,edge,position,node,lookahead,grounded,&plan);
	return plan;
}

static VehAIRoadCurve VehAIRoad_DefaultCurve(void)
{
	return (VehAIRoadCurve){s_roadNetwork->guide, s_roadNetwork->guideAnchors, s_roadNetwork->guideCount, ROAD_GUIDE_REJOIN};
}

static bool VehAIRoad_SampleCurve(VehAIRoadCurve curve, int index, float along, float distance, Vec3 *point)
{
	for (int step = 0; step < ROAD_GUIDE_SAMPLE_LIMIT; step++)
	{
		const VehAIRacingPoint *current = &curve.points[index];
		const int next = (index + 1) % curve.count;
		if (!current->connected)
		{
			return false;
		}
		const Vec3 a = VehAIRoad_Vector(current->position), b = VehAIRoad_Vector(curve.points[next].position);
		const float length = VehAIRoad_Distance(a, b);
		if (length > 1 && distance + along <= length)
		{
			*point = VehAIRoad_Lerp(a, b, (distance + along) / length);
			return true;
		}
		distance -= fmaxf(0, length - along);
		along = 0;
		index = next;
	}
	return false;
}

static int VehAIRoad_Anchor(VehAIRoadCurve curve, int node, Vec3 position, float *along, Vec3 *road)
{
	if (node < 0 || node >= s_roadNetwork->numAreas || !curve.count || curve.anchors[node] >= curve.count || s_roadNetwork->areas[node].optional)
	{
		return -1;
	}
	const int anchor = curve.anchors[node], count = curve.count;
	float best = (float)curve.rejoin * curve.rejoin;
	int selected = -1;

	for (int offset = -ROAD_GUIDE_SEARCH; offset <= ROAD_GUIDE_SEARCH; offset++)
	{
		const int index = ((anchor + offset) % count + count) % count;
		const VehAIRacingPoint *p = &curve.points[index];
		const int checkpoint = s_roadNetwork->areas[node].checkpoint;
		if (!p->connected || p->checkpoint >= s_roadNetwork->checkpointCount ||
		    (s_roadNetwork->distance[checkpoint * s_roadNetwork->checkpointCount + p->checkpoint] > 2 &&
		     s_roadNetwork->distance[p->checkpoint * s_roadNetwork->checkpointCount + checkpoint] > 1))
		{
			continue;
		}
		const Vec3 a = VehAIRoad_Vector(p->position), b = VehAIRoad_Vector(curve.points[(index + 1) % count].position);
		const float length = VehAIRoad_Distance(a, b);
		if (length < 1)
		{
			continue;
		}
		const float t = fmaxf(0, fminf(1, ((position.x - a.x) * (float)(b.x - a.x) + (position.z - a.z) * (float)(b.z - a.z)) / (length * length)));
		const Vec3 projected = VehAIRoad_Lerp(a, b, t);
		const float distance = VehAIRoad_Distance(position, projected);
		const float score = distance * distance + (position.y - projected.y) * (float)(position.y - projected.y) * 4;
		if (abs(position.y - projected.y) < 200 && score < best)
		{
			best = score;
			selected = index;
			*along = length * t;
			*road = projected;
		}
	}
	return selected;
}

static bool VehAIRoad_GuideSample(int index, float along, float distance, Vec3 *point)
{
	return VehAIRoad_SampleCurve(VehAIRoad_DefaultCurve(), index, along, distance, point);
}

static bool VehAIRoad_SamplePath(VehAIRoadCurve curve, const struct Driver *driver, Vec3 position, float distance,
                                 Vec3 *points, int count, int blendDistance)
{
	if (driver->drivingAI.routeChoice.active || count < 2)
	{
		return false;
	}
	float along = 0;
	Vec3 projected = position;
	const int selected = VehAIRoad_Anchor(curve, driver->drivingAI.roadArea - 1, position, &along, &projected);
	if (selected < 0)
	{
		return false;
	}
	points[0] = position;
	for (int i = 1; i < count; i++)
	{
		const float ahead = distance * i / (count - 1);
		if (!VehAIRoad_SampleCurve(curve, selected, along, ahead, &points[i]))
		{
			return false;
		}
		if (blendDistance > 0 && ahead < blendDistance)
		{
			// Enter from the actual lateral offset. Never snap back to a
			// reference line after being knocked away or passing a rival.
			const float remaining = 1 - ahead / blendDistance;
			const float weight = remaining * remaining;
			points[i].x += (int)((position.x - projected.x) * weight);
			points[i].z += (int)((position.z - projected.z) * weight);
		}
	}
	return true;
}

bool VehAIRoad_Reference(const struct Driver *driver, Vec3 position, float distance, Vec3 *points, int count)
{
	return VehAIRoad_SamplePath(VehAIRoad_DefaultCurve(), driver, position, distance, points, count, 0);
}

static VehAIRoadCurve VehAIRoad_CornerCurve(void)
{
	return (VehAIRoadCurve){s_roadNetwork->cornerGuide, s_roadNetwork->cornerAnchors, s_roadNetwork->cornerCount, ROAD_CORNER_REJOIN};
}

// Velocity can point well outside the steering target on banked ice.
// Work in road units per physics tick and inspect just the current tile
// and its walkable neighbours. A shared portal is never a shoulder.
enum
{
	ROAD_ICE_MIN_STEP = 10,
	ROAD_ICE_LOOK_TICKS = 15,
	ROAD_ICE_LOOK_DISTANCE = 870,
	ROAD_ICE_SHOULDER = 180,
	ROAD_ICE_MARGIN = 210,
	ROAD_ICE_MAX_NUDGE = 285,
	ROAD_ICE_BANK_REACH = 960,
	ROAD_ICE_BANK_LEAD = 430,
	ROAD_ICE_BANK_LIMIT = 210,
};

typedef struct
{
	Vec3 position;
	float vx, vz, tx, tz, distance, ticks;
	bool onPlan;
} VehAIRoadIceMotion;

static bool VehAIRoad_Shoulder(const VehAIRoadArea *area, SVec3 a, SVec3 b)
{
	for (int i = area->first; i < area->first + area->count; i++)
	{
		const VehAIRoadEdge *e = &s_roadNetwork->edges[i];
		if ((e->a.x == a.x && e->a.z == a.z && e->b.x == b.x && e->b.z == b.z) ||
		    (e->a.x == b.x && e->a.z == b.z && e->b.x == a.x && e->b.z == a.z))
		{
			return false;
		}
	}
	return true;
}

// Solve the height gradient along both diagonals. Flat ice keeps the
// normal controller. Across a slope, aim a little higher to allow for slip.
static bool VehAIRoad_IceGrade(const VehAIRoadArea *area, float *gx, float *gz)
{
	if (area->terrain != TERRAIN_ICE)
	{
		return false;
	}
	const SVec3 *v = area->corners;
	const float ax = v[2].x - v[0].x, ay = v[2].y - v[0].y, az = v[2].z - v[0].z;
	const float bx = v[3].x - v[1].x, by = v[3].y - v[1].y, bz = v[3].z - v[1].z;
	const float det = ax * bz - az * bx;
	const float minArea = 100;
	if (fabsf(det) <= minArea)
	{
		return false;
	}
	*gx = (ay * bz - by * az) / det;
	*gz = (ax * by - bx * ay) / det;
	return true;
}

static bool VehAIRoad_SteepGrade(float x, float z)
{
	const float minGrade = .10f;
	return x * x + z * z > minGrade * minGrade;
}

static float VehAIRoad_IceMargin(const VehAIRoadIceMotion *motion, const VehAIRoadArea *area, SVec3 a, SVec3 b)
{
	enum
	{
		MIN_SIDE = 40, END_SLOP = 25, PLAN_LEAD = 300, PLAN_OVERRUN = 125,
		PLAN_NUDGE = 150, EDGE_OVERRUN = 90, STEER_LEAD = 260, SIDE_TICKS = 5
	};
	const float dx = b.x - a.x, dz = b.z - a.z;
	const float length = hypotf(dx, dz);
	if (length < MIN_SIDE)
	{
		return 0;
	}
	// Resolve velocity and aim into components along and inward from this edge.
	const float hand = (area->center.x - a.x) * dz < (area->center.z - a.z) * dx ? -1 : 1;
	const float nx = hand * dz / length, nz = -hand * dx / length;
	const float across = (motion->tz * nx - motion->tx * nz) / motion->distance;
	const float minSideways = .36f, parallel = .69f;
	if (fabsf(across) < minSideways)
	{
		return 0;
	}
	const float x = motion->position.x - a.x, z = motion->position.z - a.z;
	const float gap = x * nx + z * nz;
	const float inward = motion->vx * nx + motion->vz * nz;
	const float aimGap = gap + motion->tx * nx + motion->tz * nz;
	const float along = (x * dx + z * dz) / length;
	const float forward = (motion->vx * dx + motion->vz * dz) / length;
	const float end = along + forward * motion->ticks;
	const float aimAlong = along + (motion->tx * dx + motion->tz * dz) / length;
	float correction = 0;
	// Ease a planned apex away from a near-parallel lip. A trajectory
	// already heading back in needs no further steering.
	if (motion->onPlan && fabsf(across) > parallel && gap > 0 && aimAlong >= -PLAN_LEAD && aimAlong <= length + PLAN_LEAD &&
	    aimGap < ROAD_ICE_MARGIN && aimGap > -PLAN_OVERRUN && inward < ROAD_ICE_MIN_STEP)
	{
		correction = fminf(PLAN_NUDGE, (ROAD_ICE_MARGIN - aimGap) / fabsf(across));
	}
	// Stop projecting at the end of the segment, especially in switchbacks.
	if (inward <= 2 && fminf(along, end) <= length + END_SLOP && fmaxf(along, end) >= -END_SLOP && gap >= -EDGE_OVERRUN)
	{
		float duration = motion->ticks;
		if (fabsf(forward) >= 1)
		{
			const float exitTime = (forward > 0 ? length - along : -along) / forward;
			duration = fmaxf(0, fminf(duration, exitTime));
		}
		const float shortfall = ROAD_ICE_SHOULDER - (gap + duration * inward);
		const float room = STEER_LEAD - aimGap - inward * SIDE_TICKS;
		correction = fmaxf(correction, fminf(ROAD_ICE_MAX_NUDGE, fminf(shortfall, room)));
	}
	return copysignf(correction, across);
}

static const VehAIRoadArea *VehAIRoad_IceNeighbour(const VehAIRoadArea *current, int index)
{
	if (index < 0)
	{
		return current;
	}
	const VehAIRoadEdge *link = &s_roadNetwork->edges[current->first + index];
	return link->kind == ROAD_WALK ? &s_roadNetwork->areas[link->to] : NULL;
}

bool VehAIRoad_IceLine(const struct Driver *driver, const VehAIRoadPlan *plan, Vec3 position, bool onPlan, Vec3 *target)
{
	const int node = driver->drivingAI.roadArea - 1;
	if (!plan->active || !plan->referenceAllowed || plan->committed || plan->preparing || plan->hop || plan->saveHop ||
	    plan->wait || plan->breakable || driver->drivingAI.routeChoice.active || driver->drivingAI.reverseTicks ||
	    (driver->kartState != KS_NORMAL && driver->kartState != KS_DRIFTING) ||
	    !s_roadNetwork || node < 0 || node >= s_roadNetwork->numAreas || s_roadNetwork->areas[node].terrain != TERRAIN_ICE)
	{
		return false;
	}
	const VehAIRoadArea *current = &s_roadNetwork->areas[node];
	const float vx = driver->velocity.x / 256.f, vz = driver->velocity.z / 256.f;
	const float speed = hypotf(vx, vz);
	const float tx = target->x - position.x, tz = target->z - position.z;
	const float distance = fmaxf(1, hypotf(tx, tz));
	const float minBank = .075f;
	float closest = ROAD_ICE_BANK_REACH * ROAD_ICE_BANK_REACH, bank = 0;
	bool sloped = false;
	for (int i = -1; i < current->count; i++)
	{
		const VehAIRoadArea *area = VehAIRoad_IceNeighbour(current, i);
		if (!area)
		{
			continue;
		}
		float gx, gz;
		if (!VehAIRoad_IceGrade(area, &gx, &gz))
		{
			continue;
		}
		sloped |= VehAIRoad_SteepGrade(gx, gz);
		if (speed < ROAD_ICE_MIN_STEP)
		{
			return sloped;
		}
		const float x = target->x - area->center.x, z = target->z - area->center.z;
		const float squared = x * x + z * z;
		if (squared < closest)
		{
			closest = squared;
			bank = (gx * tz - gz * tx) / distance;
		}
	}
	if (!sloped || speed < ROAD_ICE_MIN_STEP)
	{
		return sloped;
	}
	const float ticks = fminf(ROAD_ICE_LOOK_TICKS, ROAD_ICE_LOOK_DISTANCE / speed);
	const VehAIRoadIceMotion motion = {position, vx, vz, tx, tz, distance, ticks, onPlan};
	float shift = 0;
	for (int i = -1; i < current->count; i++)
	{
		const VehAIRoadArea *area = VehAIRoad_IceNeighbour(current, i);
		if (!area)
		{
			continue;
		}
		for (int side = 0; side < len(area->corners); side++)
		{
			const SVec3 a = area->corners[side], b = area->corners[(side + 1) % len(area->corners)];
			if (VehAIRoad_Shoulder(area, a, b))
			{
				const float margin = VehAIRoad_IceMargin(&motion, area, a, b);
				if (fabsf(margin) > fabsf(shift))
				{
					shift = margin;
				}
			}
		}
	}
	// The edge takes priority. Once airborne on a descent the kart has
	// already left the bank and needs to line up with the next contact.
	const bool onSlope = (driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) || target->y > position.y;
	const float edgePriority = 120;
	if (onSlope && fabsf(bank) > minBank && fabsf(shift) < edgePriority)
	{
		const float high = fmaxf(-ROAD_ICE_BANK_LIMIT, fminf(ROAD_ICE_BANK_LIMIT, bank * ROAD_ICE_BANK_LEAD));
		if (high * shift >= 0 && fabsf(high) > fabsf(shift))
		{
			shift = high;
		}
	}
	if (shift != 0)
	{
		const Vec3 aim = {target->x + (int)(shift * tz / distance), target->y, target->z - (int)(shift * tx / distance)};
		if (VehAIWorld_ClearCorridor(position, aim))
		{
			*target = aim;
		}
	}
	return true;
}

static bool VehAIRoad_GradedIce(const struct Driver *driver)
{
	const int node = driver->drivingAI.roadArea - 1;
	if (!s_roadNetwork || node < 0 || node >= s_roadNetwork->numAreas)
	{
		return false;
	}
	float x, z;
	return VehAIRoad_IceGrade(&s_roadNetwork->areas[node], &x, &z) && VehAIRoad_SteepGrade(x, z);
}

// The nearest portal on a bank can aim across the turn. Give a less
// experienced kart a continuous preview of the connected road. Ordinary
// traffic, item and skill decisions still apply to the blended target.
static void VehAIRoad_IceGuide(const struct Driver *driver, Vec3 position, VehAIRoadPlan *plan)
{
	enum { MIN_LEAD = 690, MAX_LEAD = 1180, LEAD_TICKS = 19, BLEND = 1650 };
	if (VehAI_ExpertTurn(driver) || !plan->referenceAllowed || plan->guided || plan->saveHop || plan->preserveSpeed ||
	    plan->preparing || plan->committed || plan->wait || plan->breakable || plan->hop ||
	    driver->drivingAI.reverseTicks || !VehAIRoad_GradedIce(driver))
	{
		return;
	}
	Vec3 path[3];
	const float reach = fmaxf(MIN_LEAD, fminf(MAX_LEAD, VehAI_ForwardSpeed(driver) / 256.f * LEAD_TICKS));
	if (!VehAIRoad_SamplePath(VehAIRoad_CornerCurve(), driver, position, reach * 2, path, len(path), BLEND) ||
	    !VehAIWorld_ClearCorridor(position, path[1]))
	{
		return;
	}
	plan->target = path[1];
	plan->further = path[2];
	plan->road = position;
	plan->guided = true;
}

// Look past the local steering target when choosing which shoulder to hold.
// Follow the connected racing line, never through a gap, split or launch.
int VehAIRoad_SlideArc(const struct Driver *driver, const VehAIRoadPlan *plan, Vec3 position)
{
	if (!plan || !plan->active || !plan->referenceAllowed || !plan->manoeuvres ||
	    plan->committed || plan->preparing || driver->drivingAI.routeChoice.active)
	{
		return 0;
	}
	const VehAIRoadCurve curve = VehAIRoad_CornerCurve();
	float along;
	Vec3 projected;
	const int at = VehAIRoad_Anchor(curve, driver->drivingAI.roadArea - 1, position, &along, &projected);
	if (at < 0) { return 0; }
	// Seven 12-tick windows cover the entry hop and most of a triple.
	// Use the first decisive bend, even when the following one is sharper.
	enum { ARC_WINDOWS=7, ARC_TICKS=12, ARC_BEND=125, ARC_MAX=1400 };
	const float step = fmaxf(40, VehAI_ForwardSpeed(driver) / 256.0f) * ARC_TICKS;
	Vec3 last = position;
	int arc = 0;
	for (int i = 1; i <= ARC_WINDOWS; i++)
	{
		Vec3 ahead;
		if (!VehAIRoad_SampleCurve(curve, at, along, i * step, &ahead)) { break; }
		int heading = ratan2(ahead.x - last.x, ahead.z - last.z);
		int change = ((heading - driver->angle + ANG_PI) & (ANG_TWO_PI - 1)) - ANG_PI;
		if (abs(change) > ARC_MAX) { break; }
		if (i > 1 && abs(change) > ARC_BEND) { return change; }
		if (i > 1 && abs(change) > abs(arc)) { arc = change; }
		last = ahead;
	}
	return arc;
}

bool VehAIRoad_CornerLine(const struct Driver *driver, Vec3 position, float distance, Vec3 *points, int count)
{
	// Keep the local approach available for an optional jump or a split.
	const int node = driver->drivingAI.roadArea - 1;
	const bool expert = VehAI_ExpertTurn(driver);
	if (!s_roadNetwork || !s_roadNetwork->cornerCount || node < 0 || node >= s_roadNetwork->numAreas ||
	    (!expert && !VehAIRoad_GradedIce(driver)) || VehAIRoad_JumpSector(s_roadNetwork->areas[node].checkpoint, ROAD_CORNER_JUMP_PREVIEW))
	{
		return false;
	}
	// A practised line is still only a candidate. Blending starts at the
	// kart, and the manoeuvre planner tests clearances along the entire arc.
	const int engine = Character_DriverEngine(driver->driverID);
	const int id = expert ? VehAIRoad_PractisedPace(driver, engine).line : LINE_STANDARD;
	if (id && !driver->drivingAI.rescueTicks && !driver->drivingAI.stuckTicks && !driver->instTntRecv)
	{
		const VehAIRoadCurve line = s_roadNetwork->lines[id];
		const int blend = id == LINE_FLOW ? 2600 : ROAD_CORNER_BLEND;
		if (VehAIRoad_SamplePath(line, driver, position, distance, points, count, blend))
		{
			return true;
		}
	}
	return VehAIRoad_SamplePath(VehAIRoad_CornerCurve(), driver, position, distance, points, count, ROAD_CORNER_BLEND);
}

// The offline line gives us a bend, not a speed profile. Compute the braking
// distance from this engine's live speed and brake friction. Returning false
// leaves the ordinary steering, slide, passing and recovery inputs untouched.
bool VehAIRoad_Pivot(struct Driver *driver, Vec3 position, const VehAIRoadPlan *plan)
{
	if (!s_roadNetwork || !s_roadNetwork->hairpinCount || !plan->active || plan->preparing || plan->committed ||
	    plan->breakable || plan->preserveSpeed || !VehAI_ExpertTurn(driver) || driver->drivingAI.routeChoice.active ||
	    (driver->kartState != KS_NORMAL && driver->kartState != KS_DRIFTING) || !(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) ||
	    driver->drivingAI.reverseTicks || driver->instTntRecv || driver->drivingAI.yieldAction || driver->drivingAI.stuckTicks)
	{
		return false;
	}
	const int speed = VehAI_ForwardSpeed(driver);
	if (speed < 2300)
	{
		return false;
	}
	const VehAIRoadCurve curve = VehAIRoad_CornerCurve();
	float along;
	Vec3 centre;
	const int at = VehAIRoad_Anchor(curve, driver->drivingAI.roadArea - 1, position, &along, &centre);
	if (at < 0)
	{
		return false;
	}
	// Stay committed through the apex, then release as soon as the exit
	// comes into alignment. Sample indices can wrap across the start line.
	int separation = 17, turn = 0, apex = 0;
	for (int i = 0; i < s_roadNetwork->hairpinCount; ++i)
	{
		const VehAIRoadHairpin *bend = &s_roadNetwork->hairpins[i];
		const int ahead = (bend->index - at + curve.count + 4) % curve.count - 4;
		if (ahead < separation)
		{
			turn = bend->angle;
			apex = bend->index;
			separation = ahead;
		}
	}
	const float distance = separation * ROAD_CORNER_SPACING - along;
	if (!turn || distance < -610 || distance > 2850)
	{
		return false;
	}
	// In a switchback the exit is already setting up the next pivot.
	// Brake earlier, then release sooner to carry speed into the reversal.
	bool linked = false;
	for (int i = 0; i < s_roadNetwork->hairpinCount; ++i)
	{
		const VehAIRoadHairpin *other = &s_roadNetwork->hairpins[i];
		const int gap = abs(other->index - apex);
		if (turn * other->angle < 0 && (gap <= 18 || curve.count - gap <= 18))
		{
			linked = true;
			break;
		}
	}
	const float decel = fmaxf(115, driver->const_BrakeFriction * .95f);
	const float apexSpeed = fmaxf(linked ? 5300 : 4600, (linked ? 9200 : 9050) - (abs(turn) - 1550) * 6);
	// v^2 = u^2 + 2as. Speeds have eight fractional bits, distances none.
	const float limit = sqrtf(apexSpeed * apexSpeed + 2 * decel * 256 * fmaxf(0, distance - (linked ? 465 : 390)));
	const bool brake = speed > limit && distance > (linked ? -40 : -270);
	if (!brake && distance > 1810)
	{
		return false;
	}
	const float reach = fminf(880, fmaxf(linked ? 595 : 495, speed * .054f));
	Vec3 aim;
	if (!VehAIRoad_SampleCurve(curve, at, along, reach, &aim) || !VehAIWorld_ClearCorridor(position, aim) ||
	    VehAIWorld_Risk(driver, position, aim, 12).cost >= 80)
	{
		return false;
	}
	const int sign = turn > 0 ? 1 : -1;
	const int heading = ratan2(aim.x - position.x, aim.z - position.z);
	const int angleLeft = (((heading - driver->angle + ANG_PI) & (ANG_TWO_PI - 1)) - ANG_PI) * sign;
	if (distance < (linked ? 160 : 0) && angleLeft < 70)
	{
		return false;
	}
	driver->drivingAI.slideHopTicks = 0;
	driver->drivingAI.steer = distance < (linked ? 1480 : 1540) && angleLeft > 60 ? (sign > 0 ? 1 : 255) : VehAIManoeuvre_Steer(driver, position, aim);
	driver->drivingAI.held = brake ? BTN_SQUARE : BTN_CROSS;
	return true;
}

static bool VehAIRoad_StayGrounded(const struct Driver *driver, int node, Vec3 position)
{
	if (!s_roadNetwork->staggered || !VehAI_ExpertTurn(driver) || driver->drivingAI.routeChoice.active)
	{
		return false;
	}
	const VehAIRoadCurve curve = VehAIRoad_CornerCurve();
	float along;
	Vec3 projected;
	const int at = VehAIRoad_Anchor(curve, node, position, &along, &projected);
	return at >= 0 && curve.points[at].stayDown;
}

static bool VehAIRoad_Guide(const struct Driver *driver, int node, Vec3 position, float lookahead, VehAIRoadPlan *plan)
{
	if (!s_roadGuideEnabled)
	{
		return false;
	}
	float along = 0;
	Vec3 road = position;
	const int selected = VehAIRoad_Anchor(VehAIRoad_DefaultCurve(), node, position, &along, &road);
	Vec3 target, further;
	if (selected < 0 || !VehAIRoad_GuideSample(selected, along, lookahead, &target) || !VehAIWorld_ClearCorridor(position, target))
	{
		return false;
	}
	// A forthcoming gap should end the preview, not discard a useful curve
	// through the preceding corner. The graph still owns takeoff and flight.
	if (!VehAIRoad_GuideSample(selected, along, lookahead + 800, &further) &&
	    !VehAIRoad_GuideSample(selected, along, lookahead + 300, &further))
	{
		further = target;
	}
	plan->road = road;
	plan->target = target;
	plan->further = further;
	plan->guided = true;
	// A separate advance preview plans slide direction/length without moving
	// the immediate steering target past a tight corner or across a wall.
	Vec3 previous = road, current = target;
	const float horizon = fmaxf(1200, fminf(ROAD_GUIDE_PREVIEW_STEP * ROAD_GUIDE_PREVIEW_SAMPLES, abs(VehAI_ForwardSpeed(driver)) / 256.0f * 48));
	for (int sample = 1; sample <= ROAD_GUIDE_PREVIEW_SAMPLES; sample++)
	{
		const float distance = lookahead + sample * ROAD_GUIDE_PREVIEW_STEP;
		Vec3 next;
		if (distance > horizon || !VehAIRoad_GuideSample(selected, along, distance, &next))
		{
			break;
		}
		const int incoming = ratan2(current.x - previous.x, current.z - previous.z);
		const int outgoing = ratan2(next.x - current.x, next.z - current.z);
		const int bend = ((outgoing - incoming + ANG_PI) & (ANG_TWO_PI - 1)) - ANG_PI;
		if (abs(bend) > 160)
		{
			plan->previewBend = bend;
			plan->previewDistance = distance - ROAD_GUIDE_PREVIEW_STEP;
			break;
		}
		previous = current;
		current = next;
	}
	return true;
}

static void VehAIRoad_ChooseSplit(struct Driver *driver, int node, Vec3 position, int skill)
{
	VehAIRoadChoiceState *choice = &driver->drivingAI.routeChoice;
	s_roadSplit = NULL;
	const bool expert = VehAI_ExpertTurn(driver);
	if ((!s_roadRaceChoices && !expert) || choice->index > s_roadNetwork->splitCount || choice->option > 1 || choice->lap != driver->lapIndex + 1 ||
	    driver->kartState == KS_MASK_GRABBED || driver->drivingAI.reverseTicks)
	{
		choice->active = false;
	}
	if ((!s_roadRaceChoices && !expert) || node < 0 || driver->kartState == KS_MASK_GRABBED || driver->drivingAI.reverseTicks)
	{
		return;
	}
	const int checkpoint = s_roadNetwork->areas[node].checkpoint;
	if (choice->active && choice->index)
	{
		const VehAIRoadSplit *split = &s_roadNetwork->splits[choice->index - 1];
		const int join = split->joins[choice->option];
		const int gate = split->gates[choice->option];
		choice->passedGate |= s_roadNetwork->distance[gate * s_roadNetwork->checkpointCount + checkpoint] <=
		                      s_roadNetwork->distance[gate * s_roadNetwork->checkpointCount + join];
		if (s_roadNetwork->distance[join * s_roadNetwork->checkpointCount + checkpoint] < ROAD_SPLIT_COMPLETE_WINDOW)
		{
			choice->active = false;
			driver->drivingAI.manoeuvre.count = driver->drivingAI.manoeuvre.ticks = 0;
		}
	}
	for (int index = 0; !choice->active && index < s_roadNetwork->splitCount; index++)
	{
		const VehAIRoadSplit *split = &s_roadNetwork->splits[index];
		if (choice->index == index + 1 && choice->lap == driver->lapIndex + 1)
		{
			continue;
		}
		// A fork is worth lining up for if the predicted advantage
		// exceeds ten ticks at this engine's cruising speed. A solo
		// run stays on the pace line for near-ties, while a race can
		// still take a detour for traffic, pickups or driver variety.
		const u32 difference = split->costs[0] > split->costs[1] ? split->costs[0] - split->costs[1] : split->costs[1] - split->costs[0];
		const bool early = expert && difference > (u32)(driver->const_Speed_ClassStat * 10) / 256;
		if (!s_roadRaceChoices && !early && !split->preferred)
		{
			continue;
		}
		bool entering = false;
		for (int entry = 0; entry < split->entryCount; entry++)
		{
			const int cp = split->entries[entry];
			entering |= checkpoint == cp || (early && s_roadNetwork->distance[checkpoint * s_roadNetwork->checkpointCount + cp] <= 3);
		}
		if (!entering)
		{
			continue;
		}
		const float baseline = fmaxf(1, fminf(split->costs[0], split->costs[1]));
		float scores[2];
		bool safe[2];
		for (int option = 0; option < 2; option++)
		{
			Vec3 path[ROAD_MAX_PORTALS];
			int link;
			const int count = VehAIRoad_Corridor(driver, node, split->gates[option], ROAD_WALK, position, path, &link);
			const Vec3 preview = VehAIRoad_Along(path, count, ROAD_SPLIT_PREVIEW_DISTANCE);
			const VehAIRisk risk = VehAIWorld_Risk(driver, position, preview, 18);
			scores[option] = split->costs[option] / baseline + fminf(3, risk.cost * .001f);
			safe[option] = count >= 2 && !risk.imminent && !risk.insideHazard && risk.cost - risk.contactCost < 100;
		}
		// A clocked fork includes the approach and exit. Use that evidence
		// for a clean lap, but never insist on an unsafe or unreachable gate.
		int selected = scores[1] < scores[0] ? 1 : 0;
		if (split->preferred && safe[split->preferred - 1])
		{
			selected = split->preferred - 1;
		}
		if (!safe[selected] && safe[1 - selected]) { selected = 1 - selected; }
		// A stable lap/personality roll permits a modest detour in races. Expert
		// racers still normally pick the lower-cost route; traffic can favour either.
		u32 seed = driver->drivingAI.personaSeed ^ (u32)(driver->lapIndex + 1) * 0x85ebca6bu ^ (u32)(index + 1) * 0xc2b2ae35u;
		seed = (seed ^ (seed >> 16)) * 0x7feb352du;
		seed ^= seed >> 15;
		const int rank = skill == DIFFICULTY_EASY ? 0 : skill == DIFFICULTY_NORMAL ? 1 : skill;
		const int variation = ROAD_SPLIT_EXPERT_VARIATION + (DIFFICULTY_ULTRA_HARD - rank) * ROAD_SPLIT_VARIATION_STEP;
		const int other = 1 - selected;
		if (s_roadRaceChoices && safe[other] && split->costs[other] <= baseline * ROAD_SPLIT_MAX_DETOUR_PERCENT / 100 && seed % 100 < variation)
		{
			selected = other;
		}
		choice->index = index + 1;
		choice->option = selected;
		choice->lap = driver->lapIndex + 1;
		choice->active = true;
		choice->passedGate = false;
		driver->drivingAI.manoeuvre.count = driver->drivingAI.manoeuvre.ticks = 0;
	}
	if (choice->active && choice->index)
	{
		s_roadSplit = &s_roadNetwork->splits[choice->index - 1];
		s_roadSplitOption = choice->option;
		s_roadSplitGateAtKart = choice->passedGate;
		VehAIRoad_StartFlow();
	}
}

// Optional ledges return a branch to the through-road. Never infer one
// from a gap in the collision mesh. Both floors are reviewed in the same
// road descriptor as ramps. The ordinary exit remains in the flow table.
static int VehAIRoad_SideExit(const struct Driver *driver, int node, Vec3 position)
{
	if (node < 0 || !s_roadNetwork->sideExitCount || s_roadSplit || !VehAI_ExpertTurn(driver) ||
	    driver->drivingAI.abilities.shortcuts < VEH_AI_EXPERT_ABILITY || driver->drivingAI.roadCooldown ||
	    driver->clockReceive > 0 || driver->instTntRecv || driver->drivingAI.rescuePlan ||
	    VehAI_ForwardSpeed(driver) < driver->const_Speed_ClassStat * 3 / 4)
	{
		return ROAD_NONE;
	}
	const int from = s_roadNetwork->areas[node].checkpoint;
	const int first = s_roadNetwork->numEdges - s_roadNetwork->sideExitCount;
	for (int i = first; i < s_roadNetwork->numEdges; i++)
	{
		const VehAIRoadEdge *drop = &s_roadNetwork->edges[i];
		const int gate = s_roadNetwork->areas[drop->source].checkpoint;
		if (s_roadNetwork->distance[from * s_roadNetwork->checkpointCount + gate] > 6)
		{
			continue;
		}
		const Vec3 a = VehAIRoad_Vector(drop->a), b = VehAIRoad_Vector(drop->b);
		const float distance = VehAIRoad_Distance(position, a);
		if (abs(position.y - a.y) > 340 || distance > 4000)
		{
			continue;
		}
		const float forward = (a.x - position.x) * (float)rsin(driver->angle) + (a.z - position.z) * (float)rcos(driver->angle);
		if (forward < -64 * 4096)
		{
			continue;
		}
		// Keep both a blocked opening and a hazardous landing off the plan.
		const Vec3 above = VehAIRoad_Lerp(a, (Vec3){b.x, a.y, b.z}, fminf(1, 310.0f / fmaxf(1, VehAIRoad_Distance(a, b))));
		if (VehAIWorld_ClearShot(a, above) && VehAIWorld_Risk(driver, a, b, 18).cost < 80)
		{
			return i;
		}
	}
	return ROAD_NONE;
}

enum
{
	ROAD_ARC_RESERVE_HOP = 650,
	ROAD_ARC_HOP_LEAD = 35,
	ROAD_ARC_HOP_LATE = 130,
	ROAD_ARC_HOP_SETTLE = 200,
	ROAD_ARC_MAX_HEIGHT = 880,
	ROAD_ARC_STALL_TICKS = 240,
	ROAD_ARC_LOST_SPEED = 6000,
	ROAD_ARC_WORLD_PREVIEW = 12,
	ROAD_ARC_RISK_INTERVAL = 6,
	ROAD_ARC_MAX_RISK = 120,
	ROAD_ARC_BEND_PREVIEW = 660,
};

typedef struct
{
	Vec3 foot;
	float progress;
	int segment;
} VehAIArcProjection;

static bool VehAIRoad_ProjectArc(const VehAIArc *arc, Vec3 position, VehAIArcProjection *projection)
{
	float best = arc->width * (float)arc->width;
	bool found = false;
	for (int i = 0; i + 1 < arc->count; i++)
	{
		const VehAIArcPoint *point = &arc->points[i];
		const Vec3 a = VehAIRoad_Vector(point->position), b = VehAIRoad_Vector(point[1].position);
		const float length = point[1].distance - point->distance;
		const float dot = (position.x - a.x) * (float)(b.x - a.x) + (position.z - a.z) * (float)(b.z - a.z);
		const float t = fminf(1, fmaxf(0, dot / (length * length)));
		const Vec3 foot = VehAIRoad_Lerp(a, b, t);
		const float dx = position.x - foot.x, dz = position.z - foot.z;
		const float cost = dx * dx + dz * dz;
		if (cost < best && abs(position.y - foot.y) < ROAD_ARC_MAX_HEIGHT)
		{
			best = cost;
			*projection = (VehAIArcProjection){foot, point->distance + t * length, i};
			found = true;
		}
	}
	return found;
}

static Vec3 VehAIRoad_ArcTarget(const VehAIArc *arc, int segment, float distance)
{
	const VehAIArcPoint *p = arc->points + segment;
	const VehAIArcPoint *last = arc->points + arc->count - 1;
	while (p < last && p[1].distance < distance)
	{
		p++;
	}
	if (p == last)
	{
		return VehAIRoad_Vector(last->position);
	}
	const float t = (distance - p->distance) / (p[1].distance - p->distance);
	return VehAIRoad_Lerp(VehAIRoad_Vector(p->position), VehAIRoad_Vector(p[1].position), t);
}

static Vec3 VehAIRoad_PatrolAim(const struct Driver *driver, const VehAIArc *arc, VehAIArcProjection where, Vec3 position, Vec3 target)
{
	if (!arc->patrol.width) { return target; }
	enum { STEP = 2, SAMPLES = 21 };
	Vec3 line[SAMPLES];
	line[0] = where.foot;
	const float speed = fmaxf(12, VehAI_ForwardSpeed(driver) / 256.f);
	int n = 1;
	const float finish = arc->points[arc->exit].distance;
	for (; n < SAMPLES && n * STEP <= arc->patrol.lead; n++)
	{
		const float at = where.progress + speed * n * STEP;
		if (at >= finish) { break; }
		line[n] = VehAIRoad_ArcTarget(arc, where.segment, at);
	}
	const int lane = VehAIWorld_PatrolLane(driver, line, n, arc->patrol.width, STEP, arc->patrol.clearance);
	if (!lane) { return target; }
	const float x = target.x - where.foot.x, z = target.z - where.foot.z;
	const float scale = lane / fmaxf(1, hypotf(x, z));
	const Vec3 shifted = {target.x + (int)(z * scale), target.y, target.z - (int)(x * scale)};
	return VehAIWorld_ClearCorridor(position, shifted) ? shifted : target;
}

static bool VehAIRoad_ArcClear(const struct Driver *driver, Vec3 position, Vec3 aim)
{
	const VehAIRisk risk = VehAIWorld_Risk(driver, position, aim, ROAD_ARC_WORLD_PREVIEW);
	return !risk.imminent && !risk.insideHazard && risk.cost - risk.contactCost < ROAD_ARC_MAX_RISK;
}

// At a second commitment point the preceding landing may have left the
// kart too wide, slow or sideways. The normal road is still reachable here.
static bool VehAIRoad_ArcGate(struct Driver *driver, const VehAIArcGate *gate, Vec3 position, Vec3 aim)
{
	const float x = position.x - gate->position.x, z = position.z - gate->position.z;
	const float nx = rsin(gate->heading) / 4096.0f, nz = rcos(gate->heading) / 4096.0f;
	const float along = x * nx + z * nz;
	if (along < 0)
	{
		return true;
	}
	const int delta = ((driver->angle - gate->heading + ANG_PI) & (ANG_TWO_PI - 1)) - ANG_PI;
	driver->drivingAI.arc.passed = true;
	return along < ROAD_CORNER_SPACING && fabsf(x * nz - z * nx) < gate->width && abs(delta) < gate->tolerance &&
	       VehAI_ForwardSpeed(driver) >= gate->speed && driver->reserves >= gate->reserves &&
	       VehAIRoad_ArcClear(driver, position, aim);
}

static void VehAIRoad_ArcHop(const struct Driver *driver, const VehAIArc *arc, float progress, VehAIRoadPlan *plan)
{
	for (int i = 0; i < arc->count; i++)
	{
		const VehAIArcPoint *p = &arc->points[i];
		if (p->hopLead == ROAD_ARC_DISABLED_HOP)
		{
			continue;
		}
		const float left = p->distance - progress - p->hopLead;
		if (left < -ROAD_ARC_HOP_SETTLE || left > ROAD_ARC_RESERVE_HOP)
		{
			continue;
		}
		plan->saveHop = plan->committed = true;
		plan->hop = left <= ROAD_ARC_HOP_LEAD && left > -ROAD_ARC_HOP_LATE &&
		            (driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) && driver->kartState == KS_NORMAL &&
		            !driver->jump_CooldownMS && !(driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1));
		return;
	}
}

// A tight entry can be worth trading a small bank for a sharper
// airborne turn. A kart with more than a full tap in hand is better
// served by the rolling approach, which preserves its current tier.
static bool VehAIRoad_DriftEntry(const struct Driver *driver)
{
	const int fullTap = (u8)driver->const_turboFullBarReserveGain * 32;
	return driver->kartState == KS_DRIFTING && fullTap > 0 && driver->reserves <= fullTap;
}

// A long climb can take more than eight seconds even at racing speed.
// Only time out after that long without reaching a new segment. Keep
// the hazard sampling cadence independent of where the segments fall.
static void VehAIRoad_AdvanceArc(VehAIArcState *state, int segment)
{
	if (segment > state->furthest)
	{
		state->furthest = segment;
		state->ticks %= ROAD_ARC_RISK_INTERVAL;
	}
	state->ticks++;
}

static bool VehAIRoad_ValidSectors(const VehAISectorCue *sectors, int count)
{
	if (count < 0 || count > 24 || (count && (!sectors || !s_roadNetwork || !SpectatorRace_TrialField(GAME_TRACKER))))
	{
		return false;
	}
	for (int i = 0; i < count; i++)
	{
		const VehAISectorCue *cue = &sectors[i];
		if (cue->first > cue->last || cue->last >= s_roadNetwork->checkpointCount ||
		    !cue->engines || cue->engines >= (1u << NUM_CLASSES) ||
		    cue->tapTicks > 15 || (cue->retryTicks && cue->retryTicks != 6 && cue->retryTicks != 9 && cue->retryTicks != 12) ||
		    cue->crest > 2 || cue->sightPercent < -32 || cue->sightPercent > 30 ||
		    !(cue->tapTicks || cue->retryTicks || cue->crest || cue->sightPercent))
		{
			return false;
		}
		for (int j = 0; j < i; j++)
		{
			if (cue->first <= sectors[j].last && cue->last >= sectors[j].first &&
			    (cue->engines & sectors[j].engines)) { return false; }
		}
	}
	return true;
}

const VehAISectorCue *VehAIRoad_SectorCue(const struct Driver *driver)
{
	const VehAIPractice *practice = VehAIRoad_PracticeFor(driver);
	if (!s_roadAvailable || (!practice->sectorCount && !s_roadNetwork->sectorCount) ||
	    !VehAI_ExpertTurn(driver) || !VehAI_ExpertSlide(driver) ||
	    driver->drivingAI.reverseTicks || driver->drivingAI.rescueTicks || driver->drivingAI.stuckTicks ||
	    driver->drivingAI.roadPhase || driver->drivingAI.yieldAction || driver->instTntRecv || driver->clockReceive ||
	    (driver->kartState != KS_NORMAL && driver->kartState != KS_DRIFTING))
	{
		return NULL;
	}
	const unsigned engine = Character_DriverEngine(driver->driverID);
	const unsigned cp = driver->checkpoint.currentIndex;
	if (engine >= NUM_CLASSES) { return NULL; }
	for (int i = 0; i < practice->sectorCount + s_roadNetwork->sectorCount; i++)
	{
		const VehAISectorCue *cue = i < practice->sectorCount ? &practice->sectors[i] : &s_roadNetwork->sectors[i - practice->sectorCount];
		if (cp >= cue->first && cp <= cue->last && (cue->engines & (1u << engine)))
		{
			// A trial replaces exactly this interval during export. A full
			// bank must fall back to normal driving in either representation.
			return cue->maxBank && driver->reserves > cue->maxBank ? NULL : cue;
		}
	}
	return NULL;
}

static bool VehAIRoad_ValidJumps(const VehAIRoadJumpCue *cues, int count)
{
	if (count < 0 || (count && (!cues || !s_roadNetwork || !SpectatorRace_TrialField(GAME_TRACKER))))
	{
		return false;
	}
	for (int i = 0; i < count; i++)
	{
		const VehAIRoadJumpCue *cue = &cues[i];
		if (cue->link >= s_roadNetwork->numEdges || !cue->engines || cue->engines >= (1u << NUM_CLASSES) ||
		    !cue->minSpeed || cue->minSpeed > 32767 || cue->coastTicks > ROAD_BANK_MAX_COAST || cue->exitTicks > 12 ||
		    cue->precision > 100 || abs(cue->lane) > 100 || (cue->lane && !cue->precision))
		{
			return false;
		}
		const VehAIRoadEdge *edge = &s_roadNetwork->edges[cue->link];
		// On ordinary ramps and drops the only choice is an aim inside
		// the existing gate. The speed check and both endpoints stay put.
		if (edge->kind != ROAD_JUMP &&
		    ((edge->kind != ROAD_RAMP && edge->kind != ROAD_DROP) || !edge->width || !cue->precision ||
		     cue->minSpeed != edge->minSpeed || cue->takeoff.x != edge->a.x || cue->takeoff.z != edge->a.z ||
		     cue->coastTicks || cue->exitTicks || cue->hangTime))
		{
			return false;
		}
		if (cue->takeoff.y != edge->a.y ||
		    VehAIRoad_Distance(VehAIRoad_Vector(edge->a), VehAIRoad_Vector(cue->takeoff)) > ROAD_JUMP_CUE_RADIUS ||
		    (cue->takeoff.x == edge->b.x && cue->takeoff.z == edge->b.z))
		{
			return false;
		}
		for (int j = 0; j < i; j++)
		{
			if (cue->link == cues[j].link && (cue->engines & cues[j].engines)) { return false; }
		}
	}
	return true;
}

static bool VehAIRoad_ValidArcs(const VehAIArc *arcs, int count)
{
	if (count < 0 || (count && (!arcs || !s_roadNetwork || count > 255 - s_roadNetwork->arcCount ||
	                          !SpectatorRace_TrialField(GAME_TRACKER)))) { return false; }
	for (int i = 0; i < count; i++)
	{
		const unsigned edge = arcs[i].jumpEdge;
		if (edge && (edge > (unsigned)s_roadNetwork->numEdges || !arcs[i].shortcut ||
		             s_roadNetwork->edges[edge - 1].kind != ROAD_JUMP)) { return false; }
	}
	return true;
}

bool VehAIRoad_Practice(const VehAIPractice *options, int count)
{
	if (count < 0 || (count && !options) || (count > 1 && count != len(s_roadPractice))) { return false; }
	// Validate all candidates before replacing any driver's active choices.
	for (int i = 0; i < count; i++)
	{
		const VehAIPractice *item = &options[i];
		if (!VehAIRoad_ValidArcs(item->arcs, item->arcCount) ||
		    !VehAIRoad_ValidJumps(item->jumps, item->jumpCount) ||
		    !VehAIRoad_ValidSectors(item->sectors, item->sectorCount))
		{
			return false;
		}
	}
	for (unsigned i = 0; i < len(s_roadPractice); i++)
	{
		s_roadPractice[i] = count ? options[count == 1 ? 0 : i] : (VehAIPractice){0};
	}
	return true;
}

static const VehAIArc *VehAIRoad_ActiveArc(const struct Driver *driver)
{
	const VehAIPractice *practice = VehAIRoad_PracticeFor(driver);
	const VehAIArcState *state = &driver->drivingAI.arc;
	const int id = state->index - 1;
	if (id < 0) { return NULL; }
	if (id < s_roadNetwork->arcCount) { return &s_roadNetwork->arcs[id]; }
	const int candidate = id - s_roadNetwork->arcCount;
	return candidate < practice->arcCount ? &practice->arcs[candidate] : NULL;
}

// A spatial sequence can cover a whole reviewed jump without handing off
// to ROAD_ALIGN. Count the real airborne crossing and supported touchdown,
// including contact or an abort. A scheduled hop alone never earns credit.
static void VehAIRoad_ObserveFlight(struct Driver *driver, int node, Vec3 position)
{
	VehAIArcState *state = &driver->drivingAI.arc;
	if (!state->index || !state->ticks || state->landed) { return; }
	const VehAIArc *arc = VehAIRoad_ActiveArc(driver);
	if (!arc || !arc->jumpEdge || arc->jumpEdge > s_roadNetwork->numEdges) { return; }
	const VehAIRoadEdge *edge = &s_roadNetwork->edges[arc->jumpEdge - 1];
	const Vec3 from = VehAIRoad_Vector(edge->a), to = VehAIRoad_Vector(edge->b);
	const bool grounded = driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED;
	if (!state->flight)
	{
		if (!grounded && VehAIRoad_Distance(position, from) <= 540 && abs(position.y - from.y) < 480)
		{
			state->flight = true;
			driver->drivingAI.shortcutAttempts++;
		}
		return;
	}
	if (grounded)
	{
		const float length = VehAIRoad_Distance(from, to);
		const float dot = (position.x - from.x) * (float)(to.x - from.x) + (position.z - from.z) * (float)(to.z - from.z);
		const bool supported = VehAIRoad_OnLanding(node, edge) || VehAIRoad_CrossedBank(node, edge, position, to);
		// A momentary wheel contact on the lip or top of a divider is
		// neither a successful landing nor a failure. Wait for support on
		// the exit road, or end the observation if the sequence is lost.
		if (supported && dot > .65f * length * length)
		{
			state->flight = false;
			state->landed = true;
			driver->drivingAI.shortcutSuccesses++;
		}
	}
}

static bool VehAIRoad_EntryFits(const struct Driver *driver, const VehAIArc *arc, Vec3 position)
{
	if (!arc->entry.maxSpeed) { return true; }
	if (VehAI_ForwardSpeed(driver) > arc->entry.maxSpeed || driver->reserves > arc->entry.maxBank) { return false; }
	const SVec3 a = arc->points[0].position, b = arc->points[1].position;
	const float dx = b.x - a.x, dz = b.z - a.z;
	const float offset = ((position.x - a.x) * dz - (position.z - a.z) * dx) / arc->points[1].distance;
	const int heading = ((driver->angle - ratan2((int)dx, (int)dz) + 2048) & 4095) - 2048;
	return offset >= arc->entry.minOffset && offset <= arc->entry.maxOffset &&
	       heading >= arc->entry.minHeading && heading <= arc->entry.maxHeading;
}

static bool VehAIRoad_PractisedArc(struct Driver *driver, Vec3 position, float lookahead, int skill, VehAIRoadPlan *plan)
{
	VehAIArcState *state = &driver->drivingAI.arc;
	const VehAIPractice *practice = VehAIRoad_PracticeFor(driver);
	const unsigned cp = driver->checkpoint.currentIndex;
	if (!VehAIRoad_Manoeuvres() || !VehAI_ExpertTurn(driver) || !VehAI_ExpertSlide(driver) || driver->drivingAI.reverseTicks ||
	    driver->drivingAI.rescueTicks || driver->drivingAI.stuckTicks || driver->drivingAI.roadPhase ||
	    driver->instTntRecv || driver->clockReceive || (driver->kartState != KS_NORMAL && driver->kartState != KS_DRIFTING))
	{
		if (state->flight) { driver->drivingAI.shortcutAborts++; }
		*state = (VehAIArcState){0};
		return false;
	}
	// Release the previous approach before asking the next one. Clearing
	// this while iterating allowed the order of unrelated entries in the
	// table to hide an earlier candidate for one tick after a hand-off.
	if (state->index && !state->ticks)
	{
		const VehAIArc *last = VehAIRoad_ActiveArc(driver);
		if (last && cp >= last->first && cp <= last->last) { return false; }
		*state = (VehAIArcState){0};
	}
	// Additional candidates get first refusal. Keep the original indices so
	// an approach already in progress at capture cannot change underneath it.
	for (int order = -practice->arcCount; order < s_roadNetwork->arcCount; order++)
	{
		const int i = order < 0 ? s_roadNetwork->arcCount + practice->arcCount + order : order;
		const VehAIArc *arc = order < 0 ? &practice->arcs[practice->arcCount + order] : &s_roadNetwork->arcs[order];
		const bool active = state->index == i + 1 && state->ticks;
		if (!active)
		{
			if (cp < arc->first || cp > arc->last) { continue; }
			const unsigned engine = Character_DriverEngine(driver->driverID);
			if (state->index || engine >= NUM_CLASSES || !arc->engines[engine] ||
			    VehAI_ForwardSpeed(driver) < arc->speed || driver->reserves < arc->reserves ||
			    !VehAIRoad_EntryFits(driver, arc, position) ||
			    (arc->hops.shortDrift && !VehAIRoad_DriftEntry(driver)) ||
			    (arc->shortcut && !VehAIRoad_CanChoose(driver, skill, VehAIRoad_JumpSector(arc->first, 0))) ||
			    (arc->branch && (!s_roadSplit || s_roadSplit->gates[s_roadSplitOption] != arc->branch)))
			{
				continue;
			}
		}
		VehAIArcProjection projection;
		if (!VehAIRoad_ProjectArc(arc, position, &projection) || projection.progress >= arc->points[arc->exit].distance ||
		    (active && state->ticks >= ROAD_ARC_STALL_TICKS && projection.segment <= state->furthest) ||
		    VehAI_ForwardSpeed(driver) < ROAD_ARC_LOST_SPEED)
		{
			if (active)
			{
				if (state->flight)
				{
					driver->drivingAI.shortcutAborts++;
					state->flight = false;
				}
				state->ticks = 0;
				return false;
			}
			continue;
		}
		const float aim = projection.progress + lookahead * arc->points[projection.segment].sight * .001f;
		const Vec3 centre = VehAIRoad_ArcTarget(arc, projection.segment, aim);
		const Vec3 target = VehAIRoad_PatrolAim(driver, arc, projection, position, centre);
		if (!active)
		{
			if (projection.progress > arc->points[arc->approach].distance || !VehAIRoad_ArcClear(driver, position, target))
			{
				continue;
			}
			*state = (VehAIArcState){.index = i + 1};
		}
		// A clear entry can change when a weapon or moving hazard arrives.
		// Hand steering back to the road planner while a detour is possible.
		// In mid-air retain the chosen landing.
		else if (s_roadRaceChoices && state->ticks % ROAD_ARC_RISK_INTERVAL == 0 &&
		         (driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) && !VehAIRoad_ArcClear(driver, position, target))
		{
			state->ticks = 0;
			return false;
		}
		if (arc->gate && !state->passed && projection.segment >= arc->gate->after &&
		    !VehAIRoad_ArcGate(driver, arc->gate, position, target))
		{
			state->ticks = 0;
			return false;
		}
		VehAIRoad_AdvanceArc(state, projection.segment);
		plan->active = plan->guided = true;
		plan->road = projection.foot;
		plan->target = target;
		plan->further = VehAIRoad_ArcTarget(arc, projection.segment, aim + ROAD_ARC_BEND_PREVIEW);
		plan->firePlan = FIRE_HOP;
		plan->preserveSpeed = plan->committed = arc->narrow;
		if (arc->exitClearance)
		{
			const Vec3 start = VehAIRoad_Vector(arc->points[arc->exit].position);
			const Vec3 end = VehAIRoad_Vector(arc->points[arc->count - 1].position);
			plan->brake = VehAIManoeuvre_ExitBrake(driver, position, start, end, arc->exitClearance);
			plan->preserveSpeed = !plan->brake;
		}
		plan->airTurn = arc->airTurn;
		if (arc->charge.target && projection.segment >= arc->charge.begin && projection.segment < arc->charge.end)
		{
			plan->chargeTarget = arc->charge.target;
			plan->chargeDirection = arc->charge.direction;
			plan->carryBank = arc->charge.carryBank;
			plan->carryAngle = arc->charge.carryAngle;
			plan->chargeDistance = arc->points[arc->charge.end].distance - projection.progress;
			plan->committed = true;
		}
		plan->linkedHop = projection.segment >= arc->hops.begin && projection.segment < arc->hops.end;
		VehAIRoad_ArcHop(driver, arc, projection.progress, plan);
		return true;
	}
	return false;
}

// On a fast approach over ice, the turn can take longer than the
// remaining run-up. Start aiming through a rising ramp if the current
// course would cross its axis and carry the kart out the other side.
// Probe just the steering path. The lip itself may end in open air.
static bool VehAIRoad_SkewedCrest(const struct Driver *driver, Vec3 position, Vec3 takeoff,
                                   const VehAIRoadEdge *edge, float commitDistance, Vec3 *aim)
{
	enum { PREVIEW = 28, MIN_RISE = 240, MIN_MISS = 440, MIN_SPEED = 36 };
	if ((driver->currentTerrain != TERRAIN_ICY_ROAD && driver->currentTerrain != TERRAIN_ICE) ||
	    takeoff.y - position.y < MIN_RISE || edge->launchAtGate || driver->kartState != KS_NORMAL ||
	    !(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) || driver->drivingAI.reverseTicks ||
	    driver->drivingAI.routeChoice.active || driver->drivingAI.roadCooldown || driver->instTntRecv)
	{
		return false;
	}
	const float vx = driver->velocity.x / 256.f, vz = driver->velocity.z / 256.f;
	const float speed = hypotf(vx, vz);
	const float distance = VehAIRoad_Distance(position, takeoff);
	if (speed < MIN_SPEED || distance < commitDistance || distance > speed * PREVIEW)
	{
		return false;
	}
	// A deep drop has room to turn in flight. Let its landing plan
	// choose an approach instead of pulling toward the crest.
	const Vec3 landing = VehAIRoad_Vector(edge->b);
	const float maxDropGrade = .25f;
	if (takeoff.y - landing.y > maxDropGrade * VehAIRoad_Distance(takeoff, landing))
	{
		return false;
	}
	const Vec3 launch = VehAIRoad_LaunchVector(edge, takeoff, landing);
	const float scale = fmaxf(1, hypotf(launch.x, launch.z));
	const float dx = launch.x / scale, dz = launch.z / scale;
	const float x = position.x - takeoff.x, z = position.z - takeoff.z;
	const float ahead = -x * dx - z * dz, side = x * dz - z * dx;
	const float along = vx * dx + vz * dz, across = vx * dz - vz * dx;
	const float miss = side * along + ahead * across;
	const float oblique = .68f, checkAhead = .4f;
	if (ahead <= 0 || along <= 0 || fabsf(across) <= speed * oblique || side * across >= 0 ||
	    miss * across <= 0 || fabsf(miss) <= MIN_MISS * speed ||
	    !VehAIWorld_BoostAt(VehAIRoad_Vector(s_roadNetwork->areas[edge->source].center)))
	{
		return false;
	}
	const Vec3 stage = VehAIRoad_Lerp(position, takeoff, checkAhead);
	if (!VehAIWorld_ClearCorridor(position, stage))
	{
		return false;
	}
	*aim = stage;
	return true;
}

// A kart in a walled side pocket must go back through its opening first.
// Use the wheel contact to disambiguate an adjacent or raised through-road.
// A return is not a shortcut candidate and never changes route progress.
static bool VehAIRoad_Return(const struct Driver *driver, Vec3 position, VehAIRoadPlan *plan)
{
	if (!s_roadNetwork->returnCount || !driver->underDriver || !(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) ||
	    !GAME_TRACKER->level1 || !GAME_TRACKER->level1->ptr_mesh_info)
	{
		return false;
	}
	const struct mesh_info *mesh = GAME_TRACKER->level1->ptr_mesh_info;
	for (int i = 0; i < s_roadNetwork->returnCount; i++)
	{
		const VehAIRoadReturn *gate = &s_roadNetwork->returns[i];
		if (gate->quad >= mesh->numQuadBlock || driver->underDriver != &mesh->ptrQuadBlockArray[gate->quad])
		{
			continue;
		}
		const SVec3 mouth = mesh->ptrVertexArray[QuadBlock_VertexIndex(driver->underDriver, gate->middle)].pos;
		if (mouth.x != gate->mouth.x || mouth.y != gate->mouth.y || mouth.z != gate->mouth.z)
		{
			return false;
		}
		plan->active = true;
		plan->committed = true;
		plan->road = position;
		plan->further = VehAIRoad_Vector(s_roadNetwork->areas[gate->area].center);
		plan->target = VehAIRoad_Lerp(VehAIRoad_Vector(mouth), plan->further, gate->step ? .7f : .25f);
		if (gate->step && driver->kartState == KS_NORMAL && !(driver->drivingAI.previousHeld & (BTN_L1 | BTN_R1)))
		{
			const int aim = ratan2(plan->target.x - position.x, plan->target.z - position.z);
			const int error = ((aim - driver->angle + ANG_PI) & (ANG_TWO_PI - 1)) - ANG_PI;
			const float reach = fminf(320, 100 + VehAI_ForwardSpeed(driver) * .02f);
			plan->hop = abs(error) < 400 && VehAIRoad_Distance(position, VehAIRoad_Vector(mouth)) < reach;
		}
		return true;
	}
	return false;
}

// A missed approach can put the kart on an earlier floor below the
// crossing. Require real tyre contact on a distant, mapped section.
// An airborne overlap or an adjacent landing still belongs to the jump.
static bool VehAIRoad_BelowCrossing(const struct Driver *driver, int node, Vec3 position)
{
	const int link = driver->drivingAI.roadLink - 1;
	if (node < 0 || !driver->drivingAI.roadPhase || !(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) ||
	    link < 0 || link >= s_roadNetwork->numEdges)
	{
		return false;
	}
	const VehAIRoadEdge *edge = &s_roadNetwork->edges[link];
	if ((edge->kind != ROAD_DROP && edge->kind != ROAD_RAMP) ||
	    position.y + ROAD_DROP_PREVIEW_HEIGHT >= edge->a.y || position.y + ROAD_DROP_PREVIEW_HEIGHT >= edge->b.y)
	{
		return false;
	}
	const int here = s_roadNetwork->areas[node].checkpoint;
	return !VehAIRoad_NearCheckpoint(s_roadNetwork, here, s_roadNetwork->areas[edge->source].checkpoint) &&
	       !VehAIRoad_NearCheckpoint(s_roadNetwork, here, s_roadNetwork->areas[edge->to].checkpoint);
}

// Leave a novice room to coast in the preceding bend. Accelerate in
// time to reach class speed before committing to the actual lip. Keep
// the whole authored run-up and any extra room for a distant landing.
static bool VehAIRoad_ProtectRunUp(const struct Driver *driver, const VehAIRoadEdge *edge,
                                   Vec3 position, int skill, float commitDistance)
{
	if (edge->kind != ROAD_RAMP && edge->kind != ROAD_DROP)
	{
		return edge->kind == ROAD_JUMP;
	}
	if (skill != DIFFICULTY_EASY || driver->const_Accel_ClassStat <= 0 || driver->const_Speed_ClassStat <= 0)
	{
		return true;
	}
	const float cruise = driver->const_Speed_ClassStat;
	const float build = cruise * cruise / (2.f * 256 * driver->const_Accel_ClassStat);
	const float approachDistance = fmaxf(edge->runup, commitDistance + build);
	return VehAIRoad_Distance(position, VehAIRoad_Vector(edge->a)) <= approachDistance;
}

VehAIRoadPlan VehAIRoad_Plan(struct Driver *driver, Vec3 position, float lookahead, int skill, bool canBreakGate)
{
	VehAIRoadPlan plan = {0};
	s_roadShortcutCheck[driver->driverID] = VEH_AI_SHORTCUT_UNCHECKED;
	s_sideExit = ROAD_NONE;
	s_roadSplit = NULL;
	s_roadFastTerrain = false;
	s_roadGateOpen = s_roadGate.open || (s_roadGate.available && !driver->drivingAI.roadCooldown && (s_roadGate.opening || canBreakGate));
	if (driver->drivingAI.roadCooldown > 0)
	{
		driver->drivingAI.roadCooldown--;
	}
	driver->drivingAI.roadArea = 0;
	if (!s_roadAvailable || driver->drivingAI.reverseTicks)
	{
		VehAIRoad_Cancel(driver);
		return plan;
	}
	int node = VehAIRoad_Locate(position, driver->checkpoint.currentIndex);
	if (node < 0 && driver->underDriver && (driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) && !driver->drivingAI.roadPhase && GAME_TRACKER->level1)
	{
		node = VehAIRoad_BranchFloor(GAME_TRACKER->level1->ptr_mesh_info, driver->underDriver, position, driver->checkpoint.currentIndex);
	}
	if (VehAIRoad_BelowCrossing(driver, node, position))
	{
		VehAIRoad_Cancel(driver);
	}
	VehAIRoad_ObserveFlight(driver, node, position);
	if (!driver->drivingAI.roadPhase && VehAIRoad_Return(driver, position, &plan))
	{
		driver->drivingAI.roadArea = node + 1;
		return plan;
	}
	VehAIRoad_ChooseSplit(driver, node, position, skill);
	if ((s_roadNetwork->arcCount || VehAIRoad_PracticeFor(driver)->arcCount) && VehAIRoad_PractisedArc(driver, position, lookahead, skill, &plan))
	{
		driver->drivingAI.roadArea = node + 1;
		return plan;
	}
	s_sideExit = VehAIRoad_SideExit(driver, node, position);
	if (node >= 0 && !driver->drivingAI.roadPhase && !VehAIRoad_JumpSector(s_roadNetwork->areas[node].checkpoint, 0))
	{
		// A failed or completed approach locks only that opportunity, not every
		// other shortcut in the lap. The normal cooldown still prevents loops.
		driver->drivingAI.roadAttemptLap = 0;
	}
	if (driver->drivingAI.roadPhase)
	{
		if (driver->drivingAI.roadLink <= 0 || driver->drivingAI.roadLink > s_roadNetwork->numEdges)
		{
			VehAIRoad_Cancel(driver);
			return plan;
		}
		const bool flight = driver->drivingAI.roadPhase == ROAD_FLIGHT;
		const VehAIRoadEdge *lastEdge = &s_roadNetwork->edges[driver->drivingAI.roadLink - 1];
		if (flight && node < 0 && lastEdge->kind == ROAD_DROP && (driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED))
		{
			const int candidate = VehAIRoad_Locate(position, s_roadNetwork->areas[lastEdge->to].checkpoint);
			// A drop can reach another fork one tick before the checkpoint
			// switches. Require the landing quad or its connected neighbour.
			if (VehAIRoad_LandingArea(candidate, lastEdge))
			{
				node = candidate;
			}
		}
		plan = driver->drivingAI.roadPhase == ROAD_INTERACT ? VehAIRoad_Gate(driver, position) : VehAIRoad_Link(driver, position, node, lookahead, skill);
		driver->drivingAI.roadArea = plan.active ? node + 1 : 0;
		if (plan.active || !s_roadGate.open)
		{
			return plan;
		}
	}
	if (node < 0)
	{
		return plan;
	}
	const int goal = VehAIRoad_Goal(s_roadNetwork->areas[node].checkpoint);
	s_roadFastTerrain = VehAIRoad_FastTerrain(driver, node, goal);
	const int window = VehAIRoad_JumpSector(s_roadNetwork->areas[node].checkpoint, 0);
	s_roadShortcutCheck[driver->driverID] = window ? VEH_AI_SHORTCUT_POLICY : VEH_AI_SHORTCUT_UNCHECKED;
	const bool jumps = !s_roadSplit && window && VehAIRoad_CanChoose(driver, skill, window) &&
	                   VehAIRoad_CanReachJump(driver, node, position);
	const bool ramp =
	    ((s_roadNetwork->areas[node].checkpoint >= s_roadNetwork->rampFirst && s_roadNetwork->areas[node].checkpoint <= s_roadNetwork->rampLast) ||
	     s_roadNetwork->areas[node].optional) &&
	    !driver->drivingAI.roadCooldown && VehAI_ForwardSpeed(driver) > driver->const_Speed_ClassStat / 2 && VehAIRoad_ForwardRamp(node, position);
	if (VehAIRoad_Flow(goal, node) == ROAD_NONE)
	{
		return plan;
	}
	Vec3 path[ROAD_MAX_PORTALS];
	int link;
	const int candidate = jumps ? ROAD_JUMP : ramp && !s_roadSplit ? ROAD_RAMP : ROAD_WALK;
	const int count = VehAIRoad_Corridor(driver, node, goal, candidate, position, path, &link);
	// A kart already at the waiting point has a zero-length corridor. It still
	// needs the interaction phase instead of falling back into the closed door.
	if (link >= 0 && s_roadNetwork->edges[link].kind == ROAD_GATE && VehAIRoad_Distance(position, s_roadGate.position) < ROAD_GATE_COMMIT &&
	    VehAIWorld_ClearCorridor(position, VehAIRoad_Vector(s_roadNetwork->areas[s_roadNetwork->edges[link].source].center)))
	{
		driver->drivingAI.roadPhase = ROAD_INTERACT;
		driver->drivingAI.roadLink = link + 1;
		driver->drivingAI.roadTicks = 0;
		driver->drivingAI.roadArea = node + 1;
		return VehAIRoad_Gate(driver, position);
	}
	if (count < 2)
	{
		return plan;
	}
	plan.active = true;
	if (VehAI_ExpertSlide(driver) && VehAI_ExpertTurn(driver))
	{
		const unsigned engine = Character_DriverEngine(driver->driverID);
		plan.exitMode = VehAIRoad_Exit(engine);
		plan.stair = VehAIRoad_StairPhase(engine, node, driver->reserves);
	}
	// A ramp needs its own alignment even before its takeoff is committed.
	// Reuse the path search so cornering cannot interfere with that run-up.
	if (!ramp && !jumps && VehAI_ExpertTurn(driver))
	{
		plan.entryMode = VehAIRoad_Entry(Character_DriverEngine(driver->driverID));
	}
	driver->drivingAI.roadArea = node + 1;
	plan.road = position;
	plan.manoeuvres = VehAIRoad_Manoeuvres();
	if (plan.manoeuvres && VehAI_ExpertTurn(driver) && VehAI_ExpertSlide(driver))
	{
		int engine = Character_DriverEngine(driver->driverID);
		if ((unsigned)engine < NUM_CLASSES)
		{
			plan.technique = s_roadNetwork->technique[engine];
			// Compare identical grids with a single policy, without compiling a
			// different game for every candidate. Never affect live races.
			if (SpectatorRace_TrialField(GAME_TRACKER))
			{
				static const u8 policies[] = {ROAD_STANDARD, ROAD_SEQUENCE, ROAD_SWEEP, ROAD_CHARGE};
				const int which = NativeLaunch_Get()->trialTechnique;
				if (which > 0 && which <= (int)len(policies)) { plan.technique = policies[which-1]; }
			}
			plan.landing = s_roadNetwork->landingByEngine[engine];
			if (!driver->drivingAI.rescueTicks && !driver->drivingAI.stuckTicks && !driver->instTntRecv)
			{
				plan.firePlan = VehAIRoad_PractisedPace(driver, engine).fire;
			}
			const int checkpoint = driver->checkpoint.currentIndex;
			if ((unsigned)checkpoint < (unsigned)s_roadNetwork->checkpointCount && !s_roadSplit &&
			    !driver->drivingAI.rescueTicks && !driver->drivingAI.stuckTicks && !driver->instTntRecv)
			{
				if (s_roadNetwork->momentum)
				{
					plan.momentum = s_roadNetwork->momentum[checkpoint][engine];
					plan.trafficRange = s_roadNetwork->trafficRange;
				}
				if (SpectatorRace_TrialField(GAME_TRACKER))
				{
					const int option = NativeLaunch_Get()->trialMomentum;
					if (option > 0 && option <= MOMENTUM_COUNT)
					{
						plan.momentum = (enum VehAIMomentum)(option - 1);
					}
				}
				plan.momentum = VehAIRoad_TimedCorner(plan.momentum, driver->drivingAI.abilities.boostTiming);
				if (s_roadNetwork->sequences)
				{
					plan.sequence = s_roadNetwork->sequences[checkpoint][engine];
				}
			}
		}
	}
	plan.pathCount = count < VEH_AI_MANOEUVRE_POINTS ? count : VEH_AI_MANOEUVRE_POINTS;
	memcpy(plan.path, path, plan.pathCount * sizeof(*path));
	plan.target = VehAIRoad_AlongRoad(path, count, lookahead, node, goal, candidate);
	plan.further = VehAIRoad_AlongRoad(path, count, lookahead + 800, node, goal, candidate);
	if (count > 2 && !VehAIWorld_ClearCorridor(position, plan.target))
	{
		plan.target = path[1];
	}
	if (link >= 0 && s_roadNetwork->edges[link].kind == ROAD_GATE)
	{
		plan.breakable = true;
		plan.interaction = s_roadGate.position;
		return plan;
	}
	VehAIRoadEdge approachEdge;
	const VehAIRoadEdge *approach = link >= 0 ? VehAIRoad_DriverEdge(driver, link, &approachEdge) : NULL;
	float commitDistance = 900;
	if (link >= 0)
	{
		const VehAIRoadEdge *edge = approach;
		commitDistance = edge->kind == ROAD_JUMP && VehAI_ExpertTurn(driver) && edge->launchAtGate &&
		                 edge->b.y - edge->a.y > .45f * VehAIRoad_Distance(VehAIRoad_Vector(edge->a), VehAIRoad_Vector(edge->b)) ?
		                 ROAD_COMMIT_DISTANCE + 150 : edge->kind == ROAD_JUMP ? ROAD_COMMIT_DISTANCE : edge->kind == ROAD_DROP ? ROAD_DROP_PREVIEW : 900;
		if (VehAI_ExpertTurn(driver) && VehAIRoad_FarBank(edge))
		{
			commitDistance = VehAIRoad_Distance(VehAIRoad_Vector(edge->a), VehAIRoad_Vector(edge->b)) * 2.7f;
		}
		plan.runUp = VehAIRoad_ProtectRunUp(driver, edge, position, skill, commitDistance);
		if (edge->kind == ROAD_DROP && VehAI_ExpertTurn(driver))
		{
			// Save the next hop on a rising approach to a long drop. Starting
			// a drift here can skip the last bend before the actual takeoff.
			const Vec3 crest = VehAIRoad_Vector(edge->a);
			const float span = VehAIRoad_Distance(crest, VehAIRoad_Vector(edge->b));
			plan.saveHop = span > ROAD_LONG_DROP && crest.y - position.y > 180 &&
			               VehAIRoad_Distance(position, crest) < VehAI_ForwardSpeed(driver) / 256.f * 30;
		}
		if (edge->kind == ROAD_RAMP)
		{
			const Vec3 takeoff = VehAIRoad_Vector(edge->a), landing = VehAIRoad_Vector(edge->b);
			const float length = VehAIRoad_Distance(takeoff, landing);
			// A small entry hop over a low-gravity crest can carry the kart
			// past the actual ramp. Stay grounded until the required launch.
			if (driver->underDriver && (driver->underDriver->quadFlags & QUADBLOCK_FLAG_LOW_GRAVITY))
			{
				plan.saveHop = VehAIRoad_Distance(position, takeoff) < fminf(3600, VehAI_ForwardSpeed(driver) / 256.0f * 58);
			}
			else
			{
				plan.saveHop = VehAIRoad_SaveCrestHop(driver, position, takeoff, landing, length, edge->launchAtGate);
			}
			const Vec3 runup = {takeoff.x - (landing.x - takeoff.x) * edge->runup / length, takeoff.y - 20,
			                    takeoff.z - (landing.z - takeoff.z) * edge->runup / length};
			if (VehAIWorld_ClearCorridor(position, runup))
			{
				// Higher approach speed needs time to align before the next bank.
				// Only leave the corridor early when the run-up is reachable on floor.
				commitDistance = fmaxf(900, fminf(ROAD_COMMIT_DISTANCE, VehAI_ForwardSpeed(driver) / 256.0f * 24));
			}
			if (VehAIRoad_SkewedCrest(driver, position, takeoff, edge, commitDistance, &plan.target))
			{
				plan.further = landing;
				plan.saveHop = true;
				plan.preparing = true;
				plan.manoeuvres = false;
				plan.allowSlide = false;
				return plan;
			}
		}
	}
	if (link >= 0 && !driver->drivingAI.roadCooldown && (driver->kartState == KS_NORMAL || driver->kartState == KS_DRIFTING) &&
	    VehAIRoad_Distance(position, VehAIRoad_Vector(approach->a)) < commitDistance)
	{
		const VehAIRoadEdge *edge = approach;
		const VehAIRisk risk = VehAIWorld_Risk(driver, position, VehAIRoad_Vector(edge->b), 18);
		// A blocked *optional* jump can use the road. On a required
		// ramp, abandoning the launch to avoid contact means missing
		// the landing altogether. Keep steering and hop intent there.
		if (edge->kind == ROAD_DROP || edge->kind == ROAD_RAMP || (!risk.imminent && risk.cost < 180))
		{
			driver->drivingAI.roadPhase = edge->kind == ROAD_JUMP || edge->kind == ROAD_RAMP ? ROAD_ALIGN : ROAD_APPROACH;
			driver->drivingAI.roadLink = link + 1;
			driver->drivingAI.roadTicks = driver->drivingAI.roadAirborne = 0;
			plan = VehAIRoad_Link(driver, position, node, lookahead, skill);
			driver->drivingAI.roadArea = plan.active ? node + 1 : 0;
			return plan;
		}
	}
	// Supported reference geometry can help build momentum before a shortcut
	// is affordable. Its broken gap markers still prevent crossing an
	// uncommitted jump; route eligibility is checked separately every update.
	if (!s_roadSplit && !jumps && !s_roadFastTerrain && (link < 0 || s_roadNetwork->edges[link].kind == ROAD_RAMP))
	{
		plan.referenceAllowed = true;
		VehAIRoad_Guide(driver, node, position, lookahead, &plan);
		plan.saveHop = plan.saveHop || VehAIRoad_StayGrounded(driver, node, position);
		VehAIRoad_IceGuide(driver, position, &plan);
	}
	return plan;
}
