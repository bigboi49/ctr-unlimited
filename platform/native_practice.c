// One explicitly requested validation process. Each attempt begins just after
// the same game-logic tick. Keep replay verification separate from scoring.
#include <common.h>
#include <spectator_race.h>
#include <character_defaults.h>
#include <game/Vehicle/VehAI.h>
#include <game/Vehicle/VehAIWorld.h>
#include <game/Vehicle/VehAIRoad.h>
#include <game/Vehicle/VehAIArc.h>
#include <math.h>
#include <game/Vehicle/VehAIMotion.h>
#include <platform/native_checkpoint.h>
#include <platform/native_launch.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum
{
	PRACTICE_SPLIT_FIELD_VERSION = 8,
	PRACTICE_APPROACH_VERSION = 9,
	PRACTICE_BATCH_VERSION = 10,
	PRACTICE_MAX_START = 36000,
	PRACTICE_MAX_TICKS = 2400,
	PRACTICE_MAX_TRIALS = 128,
	PRACTICE_MAX_ARCS = 24,
	PRACTICE_MAX_CUES = 64,
	PRACTICE_MAX_POINTS = 56
};

struct PracticeOptions
{
	int count, cueCount, sectorCount;
	VehAISectorCue sectors[PRACTICE_MAX_ARCS];
	VehAIRoadJumpCue cues[PRACTICE_MAX_CUES];
	VehAIArc arcs[PRACTICE_MAX_ARCS];
	VehAIArcPoint points[PRACTICE_MAX_ARCS][PRACTICE_MAX_POINTS];
	VehAIArcGate gates[PRACTICE_MAX_ARCS];
};

struct PracticeSample
{
	int clock, lap, cp, state, x, y, z, vx, vy, vz, yaw, speed, reserve, fire, steer, held;
	int actions, contacts, boosts, meter, phase, link, attempts, successes, rng, arc, segment;
};

struct PracticeFrame
{
	int obstacleCount;
	Vec3 obstacles[AI_WORLD_MAX_OBSTACLES];
	struct PracticeSample kart[RACE_FIELD_CONFIG_MAX_RACERS];
};

// Screening only. Reuse one loaded level and the same live starting
// state for each candidate. The final unmodified field is checked by
// the trainer against an independent race with the same grid.
struct PracticeHeatResult
{
	int clock, state, rescues, spins, attempts, successes, aborts;
};

struct PracticeBatch
{
	int slots[PRACTICE_MAX_TRIALS][RACE_FIELD_CONFIG_MAX_RACERS];
	struct PracticeHeatResult field[RACE_FIELD_CONFIG_MAX_RACERS];
};

struct NativePractice
{
	int start, duration, trace, trials, tick, trial, warmup, racers;
	bool initialized, passed, splitField;
	FILE *output, *obstacles;
	VehAIMotionHistory history;
	struct PracticeOptions *options, *approach;
	struct PracticeBatch *batch;
	VehAIArc retryArcs[2 * PRACTICE_MAX_ARCS];
	struct NativePracticeSnapshot *snapshot;
	struct PracticeFrame *reference, previous;
	int emptyTicks[RACE_FIELD_CONFIG_MAX_RACERS], brakeTicks[RACE_FIELD_CONFIG_MAX_RACERS];
};
static struct NativePractice s_practice;

bool NativePractice_Retrying(void)
{
	return s_practice.trial > 0;
}

static bool NativePractice_Values(FILE *file, int *values, int count)
{
	char line[512];
	if (!fgets(line, sizeof(line), file) || (!strchr(line, '\n') && !feof(file))) { return false; }
	char *cursor = line;
	for (int i = 0; i < count; i++)
	{
		char *end;
		errno = 0;
		long v = strtol(cursor, &end, 10);
		if (errno || end == cursor || v < INT32_MIN || v > INT32_MAX ||
		    (*end && !strchr(" \t\r\n", *end))) { return false; }
		values[i] = (int)v;
		cursor = end;
	}
	return cursor[strspn(cursor, " \t\r\n")] == '\0';
}

// Bound all counts and ranges before a plan can be used by the controller.
// This format contains spatial aims and thresholds, never controller inputs.
static bool NativePractice_ReadArc(FILE *file, struct PracticeOptions *options, int index, int version)
{
	VehAIArc *arc = &options->arcs[index];
	VehAIArcPoint *points = options->points[index];
	int v[22], entry[11] = {0};
	if (!NativePractice_Values(file, v, len(v)) || !NativePractice_Values(file, entry, version >= 2 ? len(entry) : 9)) { return false; }
	const int count = v[6], release = v[8];
	if (v[0] < 0 || v[0] > v[1] || v[1] > 65534 || v[2] < 64 || v[2] > 1800 || v[3] < 6000 || v[3] > 40000 ||
	    v[4] < 0 || v[4] > 32000 || v[5] < 0 || v[5] > 65534 || count < 4 || count > PRACTICE_MAX_POINTS ||
	    v[7] < 1 || v[7] >= release || release > count - 2 || (unsigned)v[9] > 1 || (unsigned)v[10] > 1 ||
	    v[11] < 1 || v[11] >= (1 << NUM_CLASSES) || (unsigned)v[12] > AI_AIR_SWITCHBACK ||
	    v[13] < 0 || v[13] > v[14] || v[14] > release || (unsigned)v[15] > 12000 || v[16] < -1 || v[16] > 1 ||
	    v[17] < 0 || v[17] > v[18] || v[18] > release || (unsigned)v[19] > 1 || (unsigned)v[20] > 1 || (unsigned)v[21] > 32767 ||
	    entry[0] < -32768 || entry[0] > entry[1] || entry[1] > 32767 || entry[2] < -2048 || entry[2] > entry[3] ||
	    entry[3] > 2047 || (unsigned)entry[4] > 65535 || (unsigned)entry[5] > 65535 ||
	    (unsigned)entry[6] > 600 || (unsigned)entry[7] > 400 || (unsigned)entry[8] > 40 ||
	    (unsigned)entry[9] > 12000 || (unsigned)entry[10] > 1024 ||
	    ((entry[9] || entry[10]) && (entry[9] < 32 || entry[10] < 1 || !v[15] || v[13] == v[14])) ||
	    (entry[6] && (entry[6] > v[2] || entry[7] < 100 || entry[8] < 4)))
	{
		return false;
	}
	*arc = (VehAIArc){.points = points, .first = v[0], .last = v[1], .width = v[2], .speed = v[3], .reserves = v[4],
	                  .branch = v[5], .count = count, .approach = v[7], .exit = release, .narrow = v[9], .shortcut = v[10],
	                  .airTurn = v[12], .charge = {v[13], v[14], v[15], v[16], entry[9], entry[10]}, .hops = {v[17], v[18], v[19]},
	                  .patrol = {entry[6], entry[7], entry[8]}, .jumpEdge = v[21],
	                  .entry = {entry[0], entry[1], entry[2], entry[3], entry[4], entry[5]}};
	for (int k = 0; k < NUM_CLASSES; k++) { arc->engines[k] = (v[11] & (1 << k)) != 0; }
	if (v[20])
	{
		int gate[9];
		if (!NativePractice_Values(file, gate, len(gate)) || gate[3] < v[7] || gate[3] >= release ||
		    (unsigned)gate[4] >= 4096 || gate[5] < 1 || gate[5] > v[2] || gate[6] < 1 || gate[6] > 1024 ||
		    gate[7] < 6000 || gate[7] > 40000 || (unsigned)gate[8] > 32000) { return false; }
		for (int k = 0; k < 3; k++)
		{
			if (gate[k] < -32768 || gate[k] > 32767) { return false; }
		}
		options->gates[index] = (VehAIArcGate){{gate[0], gate[1], gate[2]}, gate[3], gate[4], gate[5], gate[6], gate[7], gate[8]};
		arc->gate = &options->gates[index];
	}
	float distance = 0;
	for (int i = 0; i < count; i++)
	{
		int row[5];
		if (!NativePractice_Values(file, row, len(row)) || row[3] < 500 || row[3] > 1600 ||
		    (row[4] != -32768 && (row[4] < -500 || row[4] > 750))) { return false; }
		for (int k = 0; k < 3; k++)
		{
			if (row[k] < -32768 || row[k] > 32767) { return false; }
		}
		if (i)
		{
			const SVec3 prev = points[i - 1].position;
			const float step = (float)hypot(row[0] - prev.x, row[2] - prev.z);
			if (step < 24 || step > 2200 || abs(row[1] - prev.y) > 1600) { return false; }
			distance += step;
		}
		points[i] = (VehAIArcPoint){{row[0], row[1], row[2]}, distance, row[3], row[4]};
	}
	return true;
}

static bool NativePractice_ReadOptions(FILE *file, struct PracticeOptions *options, int version)
{
	int counts[3] = {0};
	if (!NativePractice_Values(file, counts, version >= 4 ? 3 : version >= 3 ? 2 : 1) ||
	    (unsigned)counts[0] > PRACTICE_MAX_ARCS || (unsigned)counts[1] > PRACTICE_MAX_CUES ||
	    (unsigned)counts[2] > PRACTICE_MAX_ARCS || counts[0] + counts[1] + counts[2] < 1)
	{
		return false;
	}
	options->count = counts[0];
	options->cueCount = counts[1];
	for (int i = 0; i < options->cueCount; i++)
	{
		int cue[11] = {0};
		if (!NativePractice_Values(file, cue, version >= 7 ? 11 : version >= 6 ? 9 : version >= 5 ? 8 : 7) || (unsigned)cue[0] > 65534 ||
		    cue[1] < 1 || cue[1] > 32767 || cue[2] < 1 || cue[2] >= (1 << NUM_CLASSES) ||
		    (unsigned)cue[6] > UINT8_MAX || (unsigned)cue[7] > UINT8_MAX || (unsigned)cue[8] > 1 ||
		    (unsigned)cue[9] > 100 || cue[10] < -100 || cue[10] > 100 || (cue[10] && !cue[9]))
		{
			return false;
		}
		for (int k = 3; k < 6; k++)
		{
			if (cue[k] < -32768 || cue[k] > 32767) { return false; }
		}
		options->cues[i] = (VehAIRoadJumpCue){cue[0], cue[1], cue[2], {cue[3], cue[4], cue[5]}, cue[6], cue[7], cue[8] != 0, cue[9], cue[10]};
	}
	options->sectorCount = counts[2];
	for (int i = 0; i < options->sectorCount; i++)
	{
		int v[8];
		if (!NativePractice_Values(file, v, len(v)) || (unsigned)v[0] > UINT16_MAX ||
		    (unsigned)v[1] > UINT16_MAX || (unsigned)v[2] > UINT16_MAX || (unsigned)v[3] > UINT8_MAX ||
		    (unsigned)v[4] > UINT8_MAX || (unsigned)v[5] > UINT8_MAX || (unsigned)v[6] > UINT8_MAX ||
		    v[7] < -128 || v[7] > 127)
		{
			return false;
		}
		options->sectors[i] = (VehAISectorCue){v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]};
	}
	for (int i = 0; i < options->count; i++)
	{
		if (!NativePractice_ReadArc(file, options, i, version)) { return false; }
	}
	return true;
}

static VehAIPractice NativePractice_View(const struct PracticeOptions *o)
{
	return (VehAIPractice){o->arcs, o->cues, o->sectors, o->count, o->cueCount, o->sectorCount};
}

static bool NativePractice_Apply(const struct PracticeOptions *options, int count)
{
	VehAIPractice views[RACE_FIELD_CONFIG_MAX_RACERS];
	if (count < 0 || count > len(views)) { return false; }
	for (int i = 0; i < count; i++)
	{
		views[i] = NativePractice_View(&options[i]);
	}
	return VehAIRoad_Practice(views, count);
}

// Keep a turn already in progress at the instant of capture. Its index
// must still resolve to the original points, even if a proposal reorders
// or replaces the following turns. Disabled entries cannot start again.
static bool NativePractice_Retry(struct NativePractice *p)
{
	if (p->trial == p->trials)
	{
		return NativePractice_Apply(p->approach, p->approach ? 1 : 0);
	}
	const struct PracticeOptions *next = &p->options[p->trial];
	if (!p->approach || !p->approach->count) { return NativePractice_Apply(next, 1); }
	const int used = p->approach->count;
	for (int i = 0; i < used; i++)
	{
		p->retryArcs[i] = p->approach->arcs[i];
		memset(p->retryArcs[i].engines, 0, sizeof(p->retryArcs[i].engines));
	}
	memcpy(p->retryArcs + used, next->arcs, next->count * sizeof(VehAIArc));
	const VehAIPractice view = {
		p->retryArcs, next->cues, next->sectors, used + next->count, next->cueCount, next->sectorCount
	};
	return VehAIRoad_Practice(&view, 1);
}

static bool NativePractice_ReadBatch(FILE *file, struct NativePractice *p)
{
	const int count = p->trials;
	if (NativeLaunch_Get()->practiceField || !NativeLaunch_Get()->practiceFast ||
	    NativeLaunch_Get()->racers != RACE_FIELD_CONFIG_MAX_RACERS || !count || p->start || p->duration != 1 || p->trace)
	{
		return false;
	}
	if (!NativePractice_Values(file, &p->trials, 1) || p->trials < 1 || p->trials > PRACTICE_MAX_TRIALS)
	{
		return false;
	}
	p->batch = calloc(1, sizeof(*p->batch));
	if (!p->batch) { return false; }
	for (int i = 0; i < p->trials; i++)
	{
		int *slots = p->batch->slots[i];
		if (!NativePractice_Values(file, slots, RACE_FIELD_CONFIG_MAX_RACERS)) { return false; }
		for (int j = 0; j < RACE_FIELD_CONFIG_MAX_RACERS; j++)
		{
			if (slots[j] < 0 || slots[j] >= count) { return false; }
		}
	}
	return true;
}

static bool NativePractice_Read(FILE *file, struct NativePractice *p)
{
	int v[5];
	if (!NativePractice_Values(file, v, len(v)) || v[0] < 1 || v[0] > PRACTICE_BATCH_VERSION ||
	    v[1] < 0 || v[1] > PRACTICE_MAX_START || v[2] < 1 || v[2] > PRACTICE_MAX_TICKS ||
	    v[3] < 0 || v[3] > 2 || v[4] < 0 || v[4] > PRACTICE_MAX_TRIALS)
	{
		return false;
	}
	p->splitField = v[0] == PRACTICE_SPLIT_FIELD_VERSION;
	if (p->splitField && (!NativeLaunch_Get()->practiceField || v[4] != RACE_FIELD_CONFIG_MAX_RACERS ||
	                      NativeLaunch_Get()->racers != v[4]))
	{
		return false;
	}
	const bool approach = v[0] == PRACTICE_APPROACH_VERSION;
	if (approach && (NativeLaunch_Get()->practiceField || !v[4])) { return false; }
	p->start = v[1];
	p->duration = v[2];
	p->trace = v[3];
	p->trials = v[4];
	if (p->trials)
	{
		p->options = calloc((size_t)p->trials + approach, sizeof(*p->options));
		if (!p->options) { return false; }
	}
	if (approach)
	{
		p->approach = &p->options[p->trials];
		if (!NativePractice_ReadOptions(file, p->approach, v[0])) { return false; }
	}
	for (int n = 0; n < p->trials; n++)
	{
		if (!NativePractice_ReadOptions(file, &p->options[n], v[0])) { return false; }
	}
	if (v[0] == PRACTICE_BATCH_VERSION && !NativePractice_ReadBatch(file, p)) { return false; }
	return fgetc(file) == EOF && !ferror(file);
}

static FILE *NativePractice_Output(const char *suffix)
{
	char path[600];
	snprintf(path, sizeof(path), "%s.practice.%s", NativeLaunch_Get()->validationPrefix, suffix);
	return fopen(path, "w");
}

static bool NativePractice_Load(struct NativePractice *p)
{
	FILE *file = fopen(NativeLaunch_Get()->practicePlan, "r");
	if (!file) { return false; }
	const bool valid = NativePractice_Read(file, p);
	fclose(file);
	return valid;
}

// A split field screens different plans side by side in a non-contact race.
// Mark the result so it cannot be used as proof for a single combined plan.
static bool NativePractice_BeginField(const struct GameTracker *g)
{
	struct NativePractice *p = &s_practice;
	if (!SpectatorRace_TrialField(g) || !NativePractice_Load(p) || (!p->splitField && p->trials != 1) ||
	    p->start || p->duration != 1 || p->trace)
	{
		fprintf(stderr, "Invalid proposal for an isolated trial field\n");
		return false;
	}
	p->passed = NativePractice_Apply(p->options, p->trials);
	return p->passed;
}

static bool NativePractice_SplitField(void)
{
	return s_practice.splitField;
}

static bool NativePractice_Init(struct NativePractice *p)
{
	if (!NativePractice_Load(p)) { return false; }
	if (p->approach && !NativePractice_Apply(p->approach, 1)) { return false; }
	p->racers = NativeLaunch_Get()->racers;
	if (p->racers < 1 || p->racers > RACE_FIELD_CONFIG_MAX_RACERS) { return false; }
	if (p->batch)
	{
		p->output = NativePractice_Output("heats.csv");
		if (!p->output) { return false; }
		fputs("heat,driver,engine,race_clock_units,rescues,spinouts,shortcut_attempts,shortcut_successes,shortcut_aborts\n", p->output);
		p->initialized = true;
		return true;
	}
	p->reference = calloc((size_t)p->duration, sizeof(*p->reference));
	p->output = NativePractice_Output("csv");
	p->obstacles = NativePractice_Output("hazards.csv");
	if (!p->reference || !p->output || !p->obstacles) { return false; }
	fputs("trial,tick,driver,engine,clock,lap,cp,state,x,y,z,vx,vy,vz,yaw,speed,reserve,fire,steer,held,actions,contacts,boosts,meter,phase,link,attempts,successes,arc,segment,decision,empty_ticks,brake_ticks\n", p->output);
	fputs("tick,slot,x,y,z\n", p->obstacles);
	p->initialized = true;
	return true;
}

static struct PracticeSample NativePractice_Sample(const struct Driver *d)
{
	return (struct PracticeSample){
	    d->timeElapsedInRace, d->lapIndex, d->checkpoint.currentIndex, d->kartState, d->posCurr.x, d->posCurr.y, d->posCurr.z,
	    d->velocity.x, d->velocity.y, d->velocity.z, d->angle, VehAI_ForwardSpeed(d), d->reserves, d->fireSpeedCap,
	    d->drivingAI.steer, d->drivingAI.held, d->actionsFlagSet, d->collisionFlags,
	    d->kartState == KS_DRIFTING ? d->KartStates.Drifting.numBoostsSuccess : 0, d->turbo_MeterRoomLeft,
	    d->drivingAI.roadPhase, d->drivingAI.roadLink, d->drivingAI.shortcutAttempts, d->drivingAI.shortcutSuccesses,
	    (int)d->drivingAI.decisionRng, d->drivingAI.arc.ticks ? d->drivingAI.arc.index : 0, d->drivingAI.arc.furthest};
}

static bool NativePractice_Frame(struct NativePractice *p, struct GameTracker *g)
{
	struct PracticeFrame *frame = &p->previous;
	const bool control = p->trial == p->trials + 1;
	for (int i = 0; i < p->racers; i++)
	{
		const struct Driver *d = g->drivers[i];
		if (!d || !d->drivingAI.enabled) { return false; }
		const struct PracticeSample before = frame->kart[i], row = NativePractice_Sample(d);
		// Integrate at physics frequency even when the CSV only writes transitions.
		// Attribute each interval to its starting state and reset on every retry.
		if (!p->tick)
		{
			p->emptyTicks[i] = p->brakeTicks[i] = 0;
		}
		else if (before.reserve <= 0)
		{
			p->emptyTicks[i]++;
		}
		if (p->tick && (row.held & BTN_SQUARE)) { p->brakeTicks[i]++; }
		frame->kart[i] = row;
		if (!control && (!p->tick || p->tick == p->duration || p->trace == 2 ||
		                 (p->trace == 1 && (row.cp != before.cp || row.arc != before.arc || row.state != before.state || row.lap != before.lap ||
		                                    row.attempts != before.attempts || row.successes != before.successes))))
		{
			fprintf(p->output, "%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%s,%d,%d\n",
			        p->trial, p->tick, i, Character_DriverEngine(i), row.clock, row.lap, row.cp, row.state,
			        row.x, row.y, row.z, row.vx, row.vy, row.vz, row.yaw, row.speed, row.reserve, row.fire, row.steer,
			        row.held, row.actions, row.contacts, row.boosts, row.meter, row.phase, row.link, row.attempts,
			        row.successes, row.arc, row.segment, VehAI_SlideDecision(d), p->emptyTicks[i], p->brakeTicks[i]);
		}
	}
	// The observed obstacle list is rebuilt by AI at the next decision tick.
	if (p->tick == 0) { return true; }
	if (p->trial && !control) { return true; }
	frame->obstacleCount = VehAIWorld_ObservedPositions(frame->obstacles);
	struct PracticeFrame *reference = &p->reference[p->tick - 1];
	if (!control)
	{
		*reference = *frame;
		for (int i = 0; i < frame->obstacleCount && p->trace; i++)
		{
			Vec3 a = frame->obstacles[i];
			fprintf(p->obstacles, "%d,%d,%d,%d,%d\n", p->tick, i, a.x, a.y, a.z);
		}
		return true;
	}
	if (frame->obstacleCount != reference->obstacleCount ||
	    memcmp(frame->obstacles, reference->obstacles, frame->obstacleCount * sizeof(Vec3)))
	{
		fprintf(stderr, "Practice obstacle mismatch at tick %d\n", p->tick);
		return false;
	}
	for (int i = 0; i < p->racers; i++)
	{
		const struct PracticeSample a = frame->kart[i], b = reference->kart[i];
		if (memcmp(&a, &b, sizeof(a)))
		{
			fprintf(stderr, "Practice mismatch tick %d driver %d: clock %d/%d, xyz %d,%d,%d / %d,%d,%d, steer %d/%d, buttons %d/%d, rng %d/%d\n",
			        p->tick, i, a.clock, b.clock, a.x, a.y, a.z, b.x, b.y, b.z, a.steer, b.steer, a.held, b.held, a.rng, b.rng);
			return false;
		}
	}
	return true;
}

static bool NativePractice_BeginHeat(struct NativePractice *p)
{
	p->tick = 0;
	memset(p->batch->field, 0, sizeof(p->batch->field));
	if (p->trial == p->trials) { return NativePractice_Apply(NULL, 0); }
	VehAIPractice views[RACE_FIELD_CONFIG_MAX_RACERS];
	for (int i = 0; i < p->racers; i++)
	{
		views[i] = NativePractice_View(&p->options[p->batch->slots[p->trial][i]]);
	}
	return VehAIRoad_Practice(views, p->racers);
}

static bool NativePractice_Heat(struct NativePractice *p, const struct GameTracker *g)
{
	if (g->numLaps != 3 || ++p->tick > PRACTICE_MAX_START) { return true; }
	bool allFinished = true;
	for (int i = 0; i < p->racers; i++)
	{
		struct PracticeHeatResult *row = &p->batch->field[i];
		const struct Driver *d = g->drivers[i];
		if (!d || !d->drivingAI.enabled) { return true; }
		if (row->clock) { continue; }
		if (row->state != d->kartState)
		{
			row->rescues += d->kartState == KS_MASK_GRABBED;
			row->spins += d->kartState == KS_SPINNING;
			row->state = d->kartState;
		}
		if (d->lapIndex < g->numLaps || !(d->actionsFlagSet & ACTION_RACE_FINISHED))
		{
			allFinished = false;
			continue;
		}
		row->clock = d->timeElapsedInRace;
		row->attempts = d->drivingAI.shortcutAttempts;
		row->successes = d->drivingAI.shortcutSuccesses;
		row->aborts = d->drivingAI.shortcutAborts;
	}
	if (!allFinished) { return false; }
	for (int i = 0; i < p->racers; i++)
	{
		const struct PracticeHeatResult *r = &p->batch->field[i];
		fprintf(p->output, "%d,%d,%d,%d,%d,%d,%d,%d,%d\n", p->trial, i, Character_DriverEngine(i), r->clock,
		        r->rescues, r->spins, r->attempts, r->successes, r->aborts);
	}
	if (p->trial == p->trials)
	{
		p->passed = true;
		return true;
	}
	if (!NativeCheckpoint_RestorePractice(p->snapshot)) { return true; }
	VehAIWorld_RestoreMotion(&p->history);
	p->trial++;
	return !NativePractice_BeginHeat(p);
}

// Return true only when the caller should stop this validation process.
static bool NativePractice_Tick(struct GameTracker *g)
{
	struct NativePractice *p = &s_practice;
	if (!SpectatorRace_TrialField(g) || (!p->initialized && !NativePractice_Init(p)))
	{
		fprintf(stderr, "Practice requires a valid section plan and a trial field\n");
		return true;
	}
	if (p->batch && p->snapshot) { return NativePractice_Heat(p, g); }
	// Late snapshots are invalid. Once the last kart has finished, the game
	// may start a results transition and unload the live race arena.
	bool racing = false;
	for (int i = 0; i < p->racers; i++)
	{
		if (g->drivers[i] && !(g->drivers[i]->actionsFlagSet & ACTION_RACE_FINISHED))
		{
			racing = true;
			break;
		}
	}
	if (!racing)
	{
		fprintf(stderr, "Practice window extends beyond the race\n");
		return true;
	}
	if (!p->snapshot)
	{
		if (p->warmup++ < p->start) { return false; }
		p->history = *VehAIWorld_MotionHistory();
		p->snapshot = NativeCheckpoint_CapturePractice();
		if (!p->snapshot)
		{
			fprintf(stderr, "Unable to capture a live practice arena\n");
			return true;
		}
		if (p->batch) { return !NativePractice_BeginHeat(p); }
	}
	if (!NativePractice_Frame(p, g)) { return true; }
	if (p->tick == p->duration)
	{
		if (p->trial == p->trials + 1)
		{
			p->passed = true;
			return true;
		}
		if (!NativeCheckpoint_RestorePractice(p->snapshot))
		{
			fprintf(stderr, "Practice arena changed during the section\n");
			return true;
		}
		VehAIWorld_RestoreMotion(&p->history);
		if (!NativePractice_Retry(p))
		{
			fprintf(stderr, "Invalid practice overlay for this road network\n");
			return true;
		}
		p->trial++;
		p->tick = 0;
		if (!NativePractice_Frame(p, g)) { return true; }
	}
	p->tick++;
	return false;
}

static bool NativePractice_Close(void)
{
	struct NativePractice *p = &s_practice;
	if (p->output)
	{
		if (ferror(p->output)) { p->passed = false; }
		if (fclose(p->output) != 0) { p->passed = false; }
	}
	if (p->obstacles)
	{
		if (ferror(p->obstacles)) { p->passed = false; }
		if (fclose(p->obstacles) != 0) { p->passed = false; }
	}
	FILE *summary = NativeLaunch_Get()->practiceField ? NULL : NativePractice_Output("json");
	if (summary)
	{
		fprintf(summary, "{\"passed\":%s,\"start\":%d,\"ticks\":%d,\"trials\":%d,\"racers\":%d,\"snapshot_bytes\":%d}\n",
		        p->passed ? "true" : "false", p->start, p->duration, p->trials, p->racers, NativeCheckpoint_PracticeBytes(p->snapshot));
		if (fclose(summary) != 0) { p->passed = false; }
	}
	else if (!NativeLaunch_Get()->practiceField) { p->passed = false; }
	NativeCheckpoint_ReleasePractice(p->snapshot);
	NativePractice_Apply(NULL, 0);
	free(p->batch);
	free(p->options);
	free(p->reference);
	return p->passed;
}
