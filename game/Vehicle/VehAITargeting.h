#ifndef VEH_AI_TARGETING_H
#define VEH_AI_TARGETING_H

#include <common.h>
#include <math.h>

// Estimate closest approach in world units using only observed movement.
// The controller requests a launch one tick before weapon creation. Cap
// extrapolation because straight-line estimates deteriorate on a bend.
static inline float VehAITargeting_Miss(float dx, float dz, Vec3 step, float xAxis, float zAxis, bool rear, int aim)
{
	// VehPickupItem_ShootNow launches a rear shot at 30% of normal speed.
	const float speed = rear ? -28.8f : 96.f;
	const float vx = xAxis * speed - step.x, vz = zAxis * speed - step.z;
	const float closing = dx * vx + dz * vz;
	const float speed2 = vx * vx + vz * vz;
	if (closing <= 0 || speed2 < 1)
	{
		return 1e20f;
	}
	const float intercept = closing / speed2;
	const float lead = fminf(intercept, 4 + aim * .13f);
	const float x = dx + step.x * lead, z = dz + step.z * lead;
	return fabsf(x * zAxis - z * xAxis);
}

// A potion starts with 48 vertical speed, losing four per update.
// A level throw touches down after about 25 updates. A driver slightly
// behind that point can still run into the settled trap.
static inline bool VehAITargeting_Potion(float gap, float side, float dy, float advance, float drift, int aim, float *distance)
{
	enum { FLIGHT_SPEED = 120 };
	if (gap < 380 || gap > 3700 || fabsf(dy) > 200 || advance < 8)
	{
		return false;
	}
	const float landing = (50.f + sqrtf(2500.f - 8.f * dy)) * .25f;
	*distance = FLIGHT_SPEED * landing;
	const float crossing = (*distance - gap) / advance;
	if (crossing < landing - 1 || crossing > landing + 15)
	{
		return false;
	}
	const float lead = fminf(crossing, 8 + aim * .21f);
	const float miss = fabsf(side + drift * lead);
	return miss < 175 + (100 - aim) * 2;
}

#endif
