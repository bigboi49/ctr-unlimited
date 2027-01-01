#ifndef VEH_PHYS_JUMP_H
#define VEH_PHYS_JUMP_H
#include <common.h>

static inline int VehPhysJump_Gravity(int gravity, u16 floorFlags)
{
	if (floorFlags & QUADBLOCK_FLAG_LOW_GRAVITY)
	{
		const int scaled = CTR_MipsAddLo(CTR_MipsSll(gravity, 2), gravity);
		return CTR_MipsAddLo(CTR_MipsSll(scaled, 3), gravity) / 100;
	}
	return gravity;
}

// The same fixed-point impulse for actual hops and read-only AI estimates.
static inline int VehPhysJump_VerticalSpeed(int slopeVelocity, int force, int levelCap)
{
	const int squared = CTR_MipsAddLo(CTR_MipsMulLo(slopeVelocity, slopeVelocity), CTR_MipsMulLo(force, force));
	const int speed = CTR_MipsSubLo(VehCalc_FastSqrt((u32)CTR_MipsSra(squared, 8), 8), slopeVelocity);
	int cap = CTR_MipsSll(levelCap, 8);
	if (cap == 0)
	{
		cap = 0x3700;
	}
	else if (cap > 0x5000)
	{
		cap = 0x5000;
	}
	return speed > cap ? cap : speed;
}
#endif
