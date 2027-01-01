#ifndef VEH_AI_MOTION_H
#define VEH_AI_MOTION_H
#include <common.h>

// Shared once per decision tick. Keep enough observations to recognize a
// patrol with pauses and reversals without reading a hazard's private timers.
enum
{
	AI_MOTION_CAPACITY = 24,
	AI_MOTION_HISTORY = 192,
	AI_MOTION_MATCH = 6,
	AI_MOTION_PREVIEW = 48,
	AI_MOTION_EXTRAPOLATE = 12,
	AI_MOTION_MAX_STEP = 128
};

typedef struct
{
	const struct Instance *instance;
	int model;
	u32 observed;
	int count, index, period;
	Vec3 positions[AI_MOTION_HISTORY];
} VehAIMotion;

// Short-lived projectiles need only two observations. Keep them separate
// from periodic scenery so a burst of weapons cannot evict a learned patrol.
typedef struct
{
	const struct Instance *instance;
	u32 observed;
	int model;
	Vec3 position;
} VehAIShot;

typedef struct
{
	const struct Level *level;
	u32 tick;
	VehAIMotion tracks[AI_MOTION_CAPACITY];
	VehAIShot shots[2 * RACE_FIELD_CONFIG_MAX_RACERS];
} VehAIMotionHistory;

const VehAIMotionHistory *VehAIWorld_MotionHistory(void);
void VehAIWorld_RestoreMotion(const VehAIMotionHistory *history);

// A one-frame displacement is useful for traffic and leading a shot.
// Discard discontinuities from rescues, portals and fresh spawns.
static inline Vec3 VehAIMotion_Step(const struct Driver *driver)
{
	enum { MAX_KART_STEP = 500 };
	const Vec3 step = {(driver->posCurr.x - driver->posPrev.x) / 256,
	                   (driver->posCurr.y - driver->posPrev.y) / 256,
	                   (driver->posCurr.z - driver->posPrev.z) / 256};
	return abs(step.x) > MAX_KART_STEP || abs(step.y) > MAX_KART_STEP || abs(step.z) > MAX_KART_STEP ? (Vec3){0} : step;
}

static inline Vec3 VehAIMotion_Back(const VehAIMotion *track, int age)
{
	const int index = track->index - age;
	return track->positions[index < 0 ? index + AI_MOTION_HISTORY : index];
}

static inline bool VehAIMotion_Equal(Vec3 a, Vec3 b)
{
	return a.x == b.x && a.y == b.y && a.z == b.z;
}

static inline void VehAIMotion_Record(VehAIMotion *track, Vec3 now)
{
	const Vec3 previous = track->positions[track->index];
	if (track->count && (abs(previous.x - now.x) > AI_MOTION_MAX_STEP || abs(previous.y - now.y) > AI_MOTION_MAX_STEP ||
	                     abs(previous.z - now.z) > AI_MOTION_MAX_STEP))
	{
		// A teleport, new spawn or reused instance breaks the old prediction.
		track->period = track->count = 0;
	}
	if (++track->index >= AI_MOTION_HISTORY) { track->index = 0; }
	track->positions[track->index] = now;
	if (track->count < AI_MOTION_HISTORY) { track->count++; }
	if (track->period)
	{
		if (VehAIMotion_Equal(now, VehAIMotion_Back(track, track->period))) { return; }
		track->period = 0;
	}
	if (VehAIMotion_Equal(now, previous)) { return; }
	// Match several observations including motion, so that a wait at the end
	// or the same point traversed in reverse cannot lock a false period.
	for (int lag = AI_MOTION_MATCH; lag <= track->count - AI_MOTION_MATCH; lag++)
	{
		if (!VehAIMotion_Equal(now, VehAIMotion_Back(track, lag))) { continue; }
		int k = 1;
		while (k < AI_MOTION_MATCH && VehAIMotion_Equal(VehAIMotion_Back(track, k), VehAIMotion_Back(track, k + lag))) { k++; }
		if (k == AI_MOTION_MATCH)
		{
			track->period = lag;
			return;
		}
	}
}

static inline Vec3 VehAIMotion_Predict(const VehAIMotion *track, int ahead)
{
	const Vec3 now = track->positions[track->index];
	if (ahead <= 0 || track->count < 2) { return now; }
	if (track->period)
	{
		ahead = ahead > AI_MOTION_PREVIEW ? AI_MOTION_PREVIEW : ahead;
		return VehAIMotion_Back(track, (track->period - ahead % track->period) % track->period);
	}
	const Vec3 before = VehAIMotion_Back(track, 1);
	ahead = ahead > AI_MOTION_EXTRAPOLATE ? AI_MOTION_EXTRAPOLATE : ahead;
	return (Vec3){now.x + (now.x - before.x) * ahead, now.y + (now.y - before.y) * ahead, now.z + (now.z - before.z) * ahead};
}

#endif
