#ifndef VEH_PHYS_FORCE_H
#define VEH_PHYS_FORCE_H

// Existing player movement cap, also used by read-only AI flight forecasts.
enum { VEH_PHYS_FORCE_MAX_SPEED = 100 * 256 };

enum VehPhysForcePadFireLevel
{
	VEH_PHYS_FORCE_TURBO_PAD_FIRE_LEVEL = 0x100,
	VEH_PHYS_FORCE_SUPER_TURBO_PAD_FIRE_LEVEL = 0x800,
};

#endif
