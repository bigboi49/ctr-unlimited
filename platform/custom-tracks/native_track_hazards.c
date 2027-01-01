#include <platform/custom-tracks/native_track_hazards.h>
#include <string.h>
#include <limits.h>
#include <math.h>

_Static_assert(sizeof(struct NativeTrackHazards) == 24, "hazard header layout");
_Static_assert(sizeof(struct NativeHazardZone) == 112, "hazard zone layout");
_Static_assert(sizeof(struct NativeHazardActor) == 24, "hazard actor layout");
_Static_assert(sizeof(struct NativeHazardBehavior) == 160, "hazard behavior layout");

int NativeTrackHazards_Validate(const void *data, size_t bytes, uint32_t instances)
{
	if (data == NULL || bytes < sizeof(struct NativeTrackHazards)) { return 0; }
	const struct NativeTrackHazards *header = data;
	const int extended = memcmp(header->magic, "CTRHZ003", sizeof(header->magic)) == 0;
	if ((!extended && memcmp(header->magic, "CTRHZ002", sizeof(header->magic)) != 0) ||
	    header->zoneCount > NATIVE_HAZARD_MAX_ZONES || header->actorCount > NATIVE_HAZARD_MAX_ACTORS ||
	    header->instanceCount != instances) { return 0; }
	size_t expected = sizeof(*header) + header->zoneCount * sizeof(struct NativeHazardZone) +
	    header->actorCount * sizeof(struct NativeHazardActor);
	if (header->bytes < expected || header->bytes > bytes) { return 0; }
	const struct NativeHazardZone *zones = (const void *)(header + 1);
	for (uint32_t i = 0; i < header->zoneCount; i++)
	{
		const struct NativeHazardZone *zone = &zones[i];
		const uint32_t count = zone->sectorCount & NATIVE_HAZARD_SECTOR_MASK;
		if (zone->sectorCount & ~(NATIVE_HAZARD_RANDOM_CIRCLE | NATIVE_HAZARD_ICICLE | NATIVE_HAZARD_ICE_SHUFFLE | NATIVE_HAZARD_SECTOR_MASK)) { return 0; }
		if ((zone->sectorCount & NATIVE_HAZARD_ICICLE) &&
		    (zone->sectorCount != (NATIVE_HAZARD_ICICLE|1u) || zone->behaviorOffset)) { return 0; }
		if ((zone->sectorCount & NATIVE_HAZARD_ICE_SHUFFLE) &&
		    (zone->sectorCount != (NATIVE_HAZARD_ICE_SHUFFLE|3u) || !zone->behaviorOffset)) { return 0; }
		if ((zone->sectorCount & NATIVE_HAZARD_RANDOM_CIRCLE) &&
		    (zone->pointCount != 8 || (count % 4) != 0 || zone->behaviorOffset != 0)) { return 0; }
		if (zone->pointCount < 3 || zone->pointCount > NATIVE_HAZARD_MAX_POINTS ||
		    count == 0 || count > NATIVE_HAZARD_MAX_ZONES || zone->sectorIndex >= count ||
		    zone->delayMs > 60000 || zone->warningMs < 100 || zone->warningMs > 10000 ||
		    zone->activeMs < 100 || zone->activeMs > 10000 || zone->restMs < 100 || zone->restMs > 10000 ||
		    zone->minY < INT16_MIN || zone->maxY > INT16_MAX || zone->minY >= zone->maxY) { return 0; }
		for (uint32_t j = 0; j < zone->pointCount; j++)
		{
			const int32_t *a = zone->points[j];
			if (a[0] < INT16_MIN || a[0] > INT16_MAX || a[1] < INT16_MIN || a[1] > INT16_MAX) { return 0; }
		}
		int winding = 0;
		for (uint32_t j = 0; j < zone->pointCount; j++)
		{
			const int32_t *a = zone->points[j], *b = zone->points[(j+1)%zone->pointCount], *c = zone->points[(j+2)%zone->pointCount];
			int64_t cross = ((int64_t)b[0]-a[0])*((int64_t)c[1]-b[1]) - ((int64_t)b[1]-a[1])*((int64_t)c[0]-b[0]);
			int sign = cross > 0 ? 1 : cross < 0 ? -1 : 0;
			if (sign != 0 && winding != 0 && sign != winding) { return 0; }
			if (sign != 0) { winding = sign; }
		}
		if (winding == 0) { return 0; }
		if (zone->behaviorOffset != 0)
		{
			if (!extended || (zone->behaviorOffset & 3) || zone->behaviorOffset < expected ||
			    zone->behaviorOffset > header->bytes || sizeof(struct NativeHazardBehavior) > header->bytes-zone->behaviorOffset) { return 0; }
			const struct NativeHazardBehavior *behavior = NativeTrackHazards_Behavior(header, zone);
			if ((zone->sectorCount & NATIVE_HAZARD_ICE_SHUFFLE) && behavior->kind != NATIVE_HAZARD_ICE_WALL) { return 0; }
			if (behavior->kind < NATIVE_HAZARD_SLIME || behavior->kind > NATIVE_HAZARD_GLASS ||
			    behavior->travelMs < 2000 || behavior->travelMs > 60000 || behavior->phaseMs >= behavior->travelMs ||
			    behavior->speedPercent < 20 || behavior->speedPercent > 100 ||
			    behavior->cooldownMs < 500 || behavior->cooldownMs > 10000) { return 0; }
			for (int axis = 0; axis < 3; axis++)
			{
				if (behavior->movement[axis] < -4000 || behavior->movement[axis] > 4000) { return 0; }
			}
			if (behavior->kind == NATIVE_HAZARD_CRITTER &&
			    (behavior->travelMs <= zone->warningMs || behavior->cooldownMs >= behavior->travelMs)) { return 0; }
			if (behavior->kind == NATIVE_HAZARD_CROSSING &&
			    (zone->activeMs >= behavior->travelMs || zone->restMs != behavior->travelMs-zone->activeMs)) { return 0; }
			if (behavior->kind != NATIVE_HAZARD_SLIME && behavior->kind != NATIVE_HAZARD_CROSSING && behavior->kind != NATIVE_HAZARD_ORBIT &&
			    (behavior->movement[0] || behavior->movement[1] || behavior->movement[2])) { return 0; }
		}
	}
	const struct NativeHazardActor *actors = (const void *)(zones + header->zoneCount);
	for (uint32_t i = 0; i < header->actorCount; i++)
	{
		if (actors[i].instance >= instances || actors[i].phase > (extended ? NATIVE_HAZARD_BODY : NATIVE_HAZARD_ERUPTION) ||
		    (actors[i].phase != NATIVE_HAZARD_IDLE && actors[i].zone >= header->zoneCount) ||
		    actors[i].periodMs < 50 || actors[i].periodMs > 20000) { return 0; }
		if (actors[i].phase == NATIVE_HAZARD_BODY && zones[actors[i].zone].behaviorOffset == 0) { return 0; }
		if (actors[i].opacityFrames > 120 ||
		    (actors[i].opacityFrames != 0 && (actors[i].opacityOffset < expected ||
		    actors[i].opacityOffset > header->bytes || actors[i].opacityFrames > header->bytes - actors[i].opacityOffset))) { return 0; }
	}
	return 1;
}

struct NativeHazardBehavior *NativeTrackHazards_Behavior(const struct NativeTrackHazards *header, const struct NativeHazardZone *zone)
{
	return zone->behaviorOffset ? (void *)((uint8_t *)header+zone->behaviorOffset) : NULL;
}

int NativeTrackHazards_ZonePhase(const struct NativeTrackHazards *header, const struct NativeHazardZone *zone, int elapsedMs, int *pulse)
{
	const struct NativeHazardBehavior *behavior = NativeTrackHazards_Behavior(header, zone);
	if (behavior && (behavior->kind == NATIVE_HAZARD_CRITTER || behavior->kind == NATIVE_HAZARD_GLASS))
	{
		// All racers share the impact. The impact timestamp, like the
		// hit mask, lives in the level so restart and snapshot restores agree.
		*pulse = -1;
		if (elapsedMs < (int)zone->delayMs) { return NATIVE_HAZARD_IDLE; }
		if (zone->hitMask && zone->lastPulse >= 0 && elapsedMs >= zone->lastPulse)
		{
			const uint32_t age = (uint32_t)(elapsedMs - zone->lastPulse);
			if (behavior->kind == NATIVE_HAZARD_GLASS || age < behavior->travelMs)
			{
				*pulse = zone->lastPulse;
				return age < zone->warningMs ? NATIVE_HAZARD_WARNING : NATIVE_HAZARD_IDLE;
			}
		}
		return NATIVE_HAZARD_ERUPTION;
	}
	if (behavior && behavior->kind == NATIVE_HAZARD_CROSSING)
	{
		*pulse = elapsedMs < (int)zone->delayMs ? -1 : (elapsedMs-(int)zone->delayMs+(int)behavior->phaseMs)/(int)behavior->travelMs;
		return elapsedMs >= (int)zone->delayMs && NativeTrackHazards_Clock(behavior,zone,elapsedMs) < zone->activeMs ? NATIVE_HAZARD_ERUPTION : NATIVE_HAZARD_IDLE;
	}
	if (behavior && (behavior->kind == NATIVE_HAZARD_SLIME || behavior->kind == NATIVE_HAZARD_ORBIT || behavior->kind == NATIVE_HAZARD_POISON_AURA))
	{
		*pulse = 0;
		return elapsedMs >= (int)zone->delayMs ? NATIVE_HAZARD_ERUPTION : NATIVE_HAZARD_IDLE;
	}
	const int phase = NativeTrackHazards_Phase(zone, elapsedMs, pulse);
	// Destruction belongs to just this cast. AI probes may query a later
	// pattern without mutating the current wall or suppressing its return.
	if (behavior && behavior->kind == NATIVE_HAZARD_ICE_WALL &&
	    zone->hitMask && zone->lastPulse == *pulse) { return NATIVE_HAZARD_IDLE; }
	return phase;
}

uint32_t NativeTrackHazards_Clock(const struct NativeHazardBehavior *behavior, const struct NativeHazardZone *zone, int elapsedMs)
{
	int time = elapsedMs;
	if (behavior->kind == NATIVE_HAZARD_CROSSING) { time -= (int)zone->delayMs; }
	return ((uint32_t)(time < 0 ? 0 : time)+behavior->phaseMs) % behavior->travelMs;
}

void NativeTrackHazards_Movement(const struct NativeHazardBehavior *behavior, const struct NativeHazardZone *zone, int elapsedMs, int offset[3])
{
	offset[0] = offset[1] = offset[2] = 0;
	// Orbit movement is the horizontal radius vector at time zero.
	// Visuals, AI prediction and swept contacts use this same transformation.
	if (behavior && behavior->kind == NATIVE_HAZARD_ORBIT)
	{
		const double angle = 6.283185307179586 * NativeTrackHazards_Clock(behavior, zone, elapsedMs) / behavior->travelMs;
		const double c = cos(angle) - 1.0, s = sin(angle);
		const int x = behavior->movement[0], z = behavior->movement[2];
		offset[0] = (int)lround(c * x - s * z);
		offset[2] = (int)lround(s * x + c * z);
		return;
	}
	if (!behavior || (behavior->kind != NATIVE_HAZARD_SLIME && behavior->kind != NATIVE_HAZARD_CROSSING)) { return; }
	uint32_t tick = NativeTrackHazards_Clock(behavior,zone,elapsedMs);
	if (behavior->kind == NATIVE_HAZARD_CROSSING)
	{
		if (tick > zone->activeMs) { tick = zone->activeMs; }
		for (int axis = 0; axis < 3; axis++) { offset[axis] = (int)((int64_t)behavior->movement[axis]*tick/zone->activeMs); }
		return;
	}
	int64_t phase = (int64_t)tick*20000/behavior->travelMs;
	if (phase > 10000) { phase = 20000-phase; }
	// Ease both ends of the patrol, with the exact same position for mesh and hitbox.
	phase = phase*phase*(30000-2*phase)/100000000;
	for (int axis = 0; axis < 3; axis++) { offset[axis] = (int)(behavior->movement[axis]*phase/10000); }
}

static int HazardCircleContact(const struct NativeHazardZone *zone, const int a[3], const int b[3])
{
	// Opposite samples define a diameter. Clip to the height band before
	// projecting onto the motion segment so jumps and fast crossings agree.
	double x = (zone->points[0][0]+zone->points[4][0])*.5;
	double z = (zone->points[0][1]+zone->points[4][1])*.5;
	double rx = zone->points[0][0]-x, rz = zone->points[0][1]-z;
	double dx = (double)b[0]-a[0], dy = (double)b[1]-a[1], dz = (double)b[2]-a[2];
	if ((a[1]<zone->minY && b[1]<zone->minY) || (a[1]>zone->maxY && b[1]>zone->maxY)) { return 0; }
	double lo = 0, hi = 1;
	if (dy != 0)
	{
		double enter = ((double)(dy>0 ? zone->minY : zone->maxY)-a[1])/dy;
		double leave = ((double)(dy>0 ? zone->maxY : zone->minY)-a[1])/dy;
		if (enter>lo) { lo=enter; }
		if (leave<hi) { hi=leave; }
	}
	double len2=dx*dx+dz*dz;
	double t=len2>0 ? ((x-a[0])*dx+(z-a[2])*dz)/len2 : lo;
	t=t<lo ? lo : t>hi ? hi : t;
	x-=a[0]+dx*t;
	z-=a[2]+dz*t;
	return x*x+z*z<=rx*rx+rz*rz;
}

int NativeTrackHazards_Intersects(const struct NativeTrackHazards *header, const struct NativeHazardZone *zone,
    const int start[3], const int end[3], int elapsedMs)
{
	if (zone->sectorCount & NATIVE_HAZARD_RANDOM_CIRCLE) { return HazardCircleContact(zone,start,end); }
	int offset[3];
	const struct NativeHazardBehavior *behavior = NativeTrackHazards_Behavior(header,zone);
	int pulse;
	// Lane planning probes the entire field. A stationary floor creature
	// on a different elevation cannot intersect this segment.
	if ((!behavior || !behavior->movement[1]) &&
	    ((start[1] > zone->maxY && end[1] > zone->maxY) ||
	     (start[1] < zone->minY && end[1] < zone->minY))) { return 0; }
	if (behavior && (behavior->kind == NATIVE_HAZARD_CROSSING || behavior->kind == NATIVE_HAZARD_ICE_WALL ||
	                 behavior->kind == NATIVE_HAZARD_CRITTER || behavior->kind == NATIVE_HAZARD_GLASS) &&
	    NativeTrackHazards_ZonePhase(header,zone,elapsedMs,&pulse) != NATIVE_HAZARD_ERUPTION) { return 0; }
	NativeTrackHazards_Movement(behavior,zone,elapsedMs,offset);
	double low = 0, high = 1;
	int64_t area = 0;
	for (uint32_t i=0; i<zone->pointCount; i++)
	{
		const int32_t *a=zone->points[i], *b=zone->points[(i+1)%zone->pointCount];
		area += (int64_t)a[0]*b[1]-(int64_t)b[0]*a[1];
	}
	for (uint32_t plane=0; plane<zone->pointCount+2; plane++)
	{
		double from, to;
		if (plane < zone->pointCount)
		{
			const int32_t *a=zone->points[plane], *b=zone->points[(plane+1)%zone->pointCount];
			double dx=(double)b[0]-a[0], dz=(double)b[1]-a[1];
			int sign=area > 0 ? 1 : -1;
			from=sign*(dx*((double)start[2]-offset[2]-a[1])-dz*((double)start[0]-offset[0]-a[0]));
			to=sign*(dx*((double)end[2]-offset[2]-a[1])-dz*((double)end[0]-offset[0]-a[0]));
		}
		else
		{
			from=(double)start[1]-offset[1]; to=(double)end[1]-offset[1];
			if (plane==zone->pointCount) { from-=zone->minY; to-=zone->minY; }
			else { from=zone->maxY-from; to=zone->maxY-to; }
		}
		if (from < 0 && to < 0) { return 0; }
		if (from < 0 || to < 0)
		{
			double crossing=from/(from-to);
			if (from < 0 && crossing > low) { low=crossing; }
			if (to < 0 && crossing < high) { high=crossing; }
			if (low > high) { return 0; }
		}
	}
	return 1;
}

// Keep both halves, the AI lookahead and the warning on the same pattern.
// All three gaps appear in each bag. The last cannot repeat the next first.
static uint32_t IcePatternHash(uint32_t value)
{
	value = (value ^ (value >> 16)) * 0x45d9f3bu;
	value = (value ^ (value >> 16)) * 0x45d9f3bu;
	return value ^ (value >> 16);
}

static uint32_t IcePattern(uint32_t delay, uint32_t cast)
{
	const uint32_t bag = 1u + delay + cast / 3u;
	const uint32_t first = IcePatternHash(bag) % 3u;
	uint32_t middle = IcePatternHash(bag+1) % 3u;
	if (middle == first) { middle = (first + 1u + (IcePatternHash(bag) & 1u)) % 3u; }
	return cast % 3u == 0 ? first : cast % 3u == 1 ? middle : 3u-first-middle;
}

int NativeTrackHazards_Phase(const struct NativeHazardZone *zone, int elapsedMs, int *pulse)
{
	*pulse = -1;
	if (elapsedMs < 0 || (uint32_t)elapsedMs < zone->delayMs) { return NATIVE_HAZARD_IDLE; }
	uint32_t tick = (uint32_t)elapsedMs - zone->delayMs;
	uint32_t step = zone->warningMs + zone->activeMs + zone->restMs;
	*pulse = (int)(tick / step);
	if (zone->sectorCount & NATIVE_HAZARD_RANDOM_CIRCLE)
	{
		// Shuffle each group once per four casts. Independent of query order,
		// camera, AI lookahead, and the gameplay RNG used for items.
		uint32_t round = tick / step;
		uint32_t seed = (round / 4 + 1u) * 0x9e3779b9u ^ (zone->sectorIndex / 4 + 1u) * 0x85ebca6bu;
		seed ^= seed >> 16;
		seed *= 0x7feb352du;
		seed ^= seed >> 15;
		uint32_t slots[4]={0,1,2,3};
		for (uint32_t i=3; i>0; i--)
		{
			uint32_t j=seed%(i+1), tmp=slots[i];
			slots[i]=slots[j];
			slots[j]=tmp;
			seed /= i+1;
		}
		if (slots[round%4] != zone->sectorIndex%4) { return NATIVE_HAZARD_IDLE; }
	}
	else if (zone->sectorCount & NATIVE_HAZARD_ICE_SHUFFLE)
	{
		if (IcePattern(zone->delayMs,tick / step) != zone->sectorIndex) { return NATIVE_HAZARD_IDLE; }
	}
	else if ((tick / step) % (zone->sectorCount & NATIVE_HAZARD_SECTOR_MASK) != zone->sectorIndex) { return NATIVE_HAZARD_IDLE; }
	uint32_t local = tick % step;
	if (local < zone->warningMs) { return NATIVE_HAZARD_WARNING; }
	return local < zone->warningMs + zone->activeMs ? NATIVE_HAZARD_ERUPTION : NATIVE_HAZARD_IDLE;
}

int NativeTrackHazards_Contains(const struct NativeHazardZone *zone, int x, int y, int z)
{
	if (y < zone->minY || y > zone->maxY) { return 0; }
	if (zone->sectorCount & NATIVE_HAZARD_RANDOM_CIRCLE)
	{
		const int p[3] = {x,y,z};
		return HazardCircleContact(zone,p,p);
	}
	int winding = 0;
	for (uint32_t i = 0; i < zone->pointCount; i++)
	{
		const int32_t *a = zone->points[i], *b = zone->points[(i+1)%zone->pointCount];
		int64_t cross = ((int64_t)b[0]-a[0])*((int64_t)z-a[1]) - ((int64_t)b[1]-a[1])*((int64_t)x-a[0]);
		int sign = cross > 0 ? 1 : cross < 0 ? -1 : 0;
		if (sign != 0 && winding != 0 && sign != winding) { return 0; }
		if (sign != 0) { winding = sign; }
	}
	return 1;
}
