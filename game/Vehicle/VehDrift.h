#ifndef VEH_DRIFT_H
#define VEH_DRIFT_H

#include <common.h>

enum { VEH_DRIFT_MAX_BOOSTS = 3 };

// Failed taps also consume attempts. A timed-out slide spends the rest.
static inline bool VehDrift_HasAttempts(const struct Driver *driver)
{
	return driver->KartStates.Drifting.numBoostsAttempted < VEH_DRIFT_MAX_BOOSTS;
}

#endif
