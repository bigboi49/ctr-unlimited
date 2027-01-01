#ifndef VEH_WALL_PIN_H
#define VEH_WALL_PIN_H
#include <common.h>

// Two overlapping wall contacts can make a driven kart report speed
// without any displacement. Use the normal rescue routine for every
// driver, and abandon the test on real motion, a damage state or a park.
static inline bool VehWallPin_Stalled(struct Driver *d, int elapsedMS)
{
	enum { POSITION_SLOP = 3, AIR_MS = 2000, PUSH_MS = 5000, DIRECTION_MS = 800, MIN_SPEED = 0x200 };
	if (d->kartState == KS_MASK_GRABBED || !d->lastValid || elapsedMS <= 0 || elapsedMS > 100)
	{
		d->wallPin.pinnedMS = d->wallPin.driveMS = d->wallPin.backMS = 0;
		return false;
	}

	const int x = CTR_MipsSra(d->posCurr.x, 8);
	const int y = CTR_MipsSra(d->posCurr.y, 8);
	const int z = CTR_MipsSra(d->posCurr.z, 8);
	if ((!d->wallPin.pinnedMS && !d->wallPin.driveMS && !d->wallPin.backMS) ||
	    abs(x - d->wallPin.anchor.x) > POSITION_SLOP || abs(y - d->wallPin.anchor.y) > POSITION_SLOP ||
	    abs(z - d->wallPin.anchor.z) > POSITION_SLOP)
	{
		d->wallPin.anchor.x = (s16)x;
		d->wallPin.anchor.y = (s16)y;
		d->wallPin.anchor.z = (s16)z;
		d->wallPin.pinnedMS = d->wallPin.driveMS = d->wallPin.backMS = 0;
	}

	const int mask = DRIVER_COLL_FLAG_SURFACE_PUSHBACK | DRIVER_COLL_FLAG_GROUNDED;
	if ((d->collisionFlags & mask) == DRIVER_COLL_FLAG_SURFACE_PUSHBACK && abs((int)d->speed) >= 0x800)
	{
		d->wallPin.pinnedMS += elapsedMS;
	}
	else
	{
		const int decay = (elapsedMS + 1) / 2;
		d->wallPin.pinnedMS = d->wallPin.pinnedMS > decay ? d->wallPin.pinnedMS - decay : 0;
	}

	// A blast can put the kart inside a grounded, closed prop. Require
	// sustained pushback in BOTH directions at essentially one point. A
	// queue, a wall ride or a driver holding the throttle alone cannot
	// trigger this. Allow short pauses for a gear change or a hop.
	if ((d->collisionFlags & mask) == mask && d->kartState == KS_NORMAL &&
	    !(d->actionsFlagSet & ACTION_RACE_FINISHED) && abs((int)d->speedApprox) >= MIN_SPEED)
	{
		u16 *attempt = (d->actionsFlagSet & ACTION_REVERSING_ENGINE) ? &d->wallPin.backMS : &d->wallPin.driveMS;
		if (*attempt < PUSH_MS)
		{
			*attempt += elapsedMS;
		}
	}
	else
	{
		const int decay = (elapsedMS + 3) / 4;
		d->wallPin.driveMS = d->wallPin.driveMS > decay ? d->wallPin.driveMS - decay : 0;
		d->wallPin.backMS = d->wallPin.backMS > decay ? d->wallPin.backMS - decay : 0;
	}
	if (d->wallPin.pinnedMS >= AIR_MS ||
	    (d->wallPin.driveMS >= DIRECTION_MS && d->wallPin.backMS >= DIRECTION_MS &&
	     d->wallPin.driveMS + d->wallPin.backMS >= PUSH_MS))
	{
		d->wallPin.pinnedMS = d->wallPin.driveMS = d->wallPin.backMS = 0;
		return true;
	}
	return false;
}

// A blast can put a kart on the underside of a rail. It can visibly
// vibrate there but never find a driveable floor. Apply the normal rescue
// only after sustained wall contact in a small volume far below the last
// valid road. A landing or a new drop cancels this independently of any
// custom scenery pin. All racers, including local players, follow this rule.
static inline bool VehWallPin_Underside(struct Driver *d, int elapsedMS)
{
	enum { MIN_DROP = 480, SLOP = 72, LIMIT_MS = 3000 };
	const int y = CTR_MipsSra(d->posCurr.y, 8);
	if ((d->collisionFlags & (DRIVER_COLL_FLAG_GROUNDED | DRIVER_COLL_FLAG_MASK_GRAB_REQUEST)) ||
	    d->kartState != KS_NORMAL || !d->lastValid || (d->actionsFlagSet & ACTION_RACE_FINISHED) ||
	    elapsedMS <= 0 || elapsedMS > 100 || y >= d->lastValid->bbox.min.y - MIN_DROP)
	{
		d->wallPin.belowMS = 0;
		return false;
	}
	const int x = CTR_MipsSra(d->posCurr.x, 8), z = CTR_MipsSra(d->posCurr.z, 8);
	const SVec3 base = d->wallPin.below;
	if (!d->wallPin.belowMS || abs(x - base.x) > SLOP || abs(y - base.y) > SLOP || abs(z - base.z) > SLOP)
	{
		d->wallPin.below = (SVec3){(s16)x, (s16)y, (s16)z};
		d->wallPin.belowMS = 0;
	}
	const int wall = DRIVER_COLL_FLAG_SURFACE_PUSHBACK | DRIVER_COLL_FLAG_TOUCHED_QUADBLOCK;
	if ((d->collisionFlags & wall) != wall)
	{
		const int decay = (elapsedMS + 1) / 2;
		d->wallPin.belowMS = d->wallPin.belowMS > decay ? d->wallPin.belowMS - decay : 0;
		return false;
	}
	d->wallPin.belowMS += elapsedMS;
	if (d->wallPin.belowMS < LIMIT_MS)
	{
		return false;
	}
	d->wallPin.belowMS = 0;
	return true;
}
#endif
