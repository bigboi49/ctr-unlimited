#ifndef CTR_NATIVE_TRACK_HAZARDS_H
#define CTR_NATIVE_TRACK_HAZARDS_H

#include <stdint.h>
#include <stddef.h>

enum { NATIVE_HAZARD_MAX_ZONES = 96, NATIVE_HAZARD_MAX_ACTORS = 1024, NATIVE_HAZARD_MAX_POINTS = 8,
       NATIVE_HAZARD_MAX_RACERS = 32 };
// The circle bit is only valid on static, eight-sample floor sectors.
// Four alternatives per group share one race clock and one live strike.
enum { NATIVE_HAZARD_RANDOM_CIRCLE = 0x100u, NATIVE_HAZARD_ICICLE = 0x200u,
       NATIVE_HAZARD_ICE_SHUFFLE = 0x400u, NATIVE_HAZARD_SECTOR_MASK = 0xffu };
enum NativeHazardPhase { NATIVE_HAZARD_IDLE, NATIVE_HAZARD_WARNING, NATIVE_HAZARD_ERUPTION, NATIVE_HAZARD_BODY };
enum NativeHazardKind { NATIVE_HAZARD_LAVA, NATIVE_HAZARD_SLIME, NATIVE_HAZARD_SPORES, NATIVE_HAZARD_POISON_AURA, NATIVE_HAZARD_SPORE_BURST, NATIVE_HAZARD_CROSSING, NATIVE_HAZARD_CRITTER, NATIVE_HAZARD_ORBIT, NATIVE_HAZARD_ICE_WALL, NATIVE_HAZARD_GLASS };
struct NativeTrackHazards
{
	char magic[8];
	uint32_t bytes, zoneCount, actorCount, instanceCount;
};
struct NativeHazardZone
{
	uint32_t pointCount, sectorIndex, sectorCount, delayMs, warningMs, activeMs, restMs, behaviorOffset;
	int32_t minY, maxY, lastPulse;
	uint32_t hitMask;
	int32_t points[NATIVE_HAZARD_MAX_POINTS][2];
};
struct NativeHazardActor { uint32_t instance, phase, zone, periodMs, opacityOffset, opacityFrames; };
// The idle actor's zone word holds its first lap and optional last stage.
enum {
	NATIVE_HAZARD_FIRST_LAP_MASK = 0xff,
	NATIVE_HAZARD_HOLD_BEFORE_LAP = 0x100,
	NATIVE_HAZARD_LAST_LAP_SHIFT = 9,
	NATIVE_HAZARD_LAST_LAP_MASK = 3
};
static inline int NativeTrackHazards_OnStage(const struct NativeHazardActor *actor, unsigned lap)
{
	unsigned first = actor->zone & NATIVE_HAZARD_FIRST_LAP_MASK;
	unsigned last = (actor->zone >> NATIVE_HAZARD_LAST_LAP_SHIFT) & NATIVE_HAZARD_LAST_LAP_MASK;
	return lap >= first && (last == 0 || lap <= last);
}
static inline int NativeTrackHazards_Dormant(const struct NativeHazardActor *actor, unsigned lap)
{
	return actor->phase == NATIVE_HAZARD_IDLE && (actor->zone & NATIVE_HAZARD_HOLD_BEFORE_LAP) && (actor->zone & NATIVE_HAZARD_FIRST_LAP_MASK) > lap;
}
struct NativeHazardBehavior
{
	uint32_t kind, travelMs, phaseMs, speedPercent, cooldownMs;
	int32_t movement[3];
	uint32_t nextHitMs[NATIVE_HAZARD_MAX_RACERS];
};

/* Native LEV extension at reserved header word 0x2c. Records contain no host
   pointers; their small mutable hit masks are captured with the level arena. */
int NativeTrackHazards_Validate(const void *data, size_t bytes, uint32_t instances);
int NativeTrackHazards_Phase(const struct NativeHazardZone *zone, int elapsedMs, int *pulse);
int NativeTrackHazards_Contains(const struct NativeHazardZone *zone, int x, int y, int z);
struct NativeHazardBehavior *NativeTrackHazards_Behavior(const struct NativeTrackHazards *header, const struct NativeHazardZone *zone);
int NativeTrackHazards_ZonePhase(const struct NativeTrackHazards *header, const struct NativeHazardZone *zone, int elapsedMs, int *pulse);
uint32_t NativeTrackHazards_Clock(const struct NativeHazardBehavior *behavior, const struct NativeHazardZone *zone, int elapsedMs);
void NativeTrackHazards_Movement(const struct NativeHazardBehavior *behavior, const struct NativeHazardZone *zone, int elapsedMs, int offset[3]);
int NativeTrackHazards_Intersects(const struct NativeTrackHazards *header, const struct NativeHazardZone *zone,
    const int start[3], const int end[3], int elapsedMs);
struct GameTracker;
struct Driver;
unsigned TrackHazards_Stage(const struct GameTracker *game);
void TrackHazards_Tick(struct GameTracker *game);
int TrackHazards_GripForDriver(const struct Driver *driver, int grip);
int TrackHazards_SpeedForDriver(const struct Driver *driver, int speed);

#endif
