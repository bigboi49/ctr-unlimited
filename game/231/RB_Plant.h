#ifndef RB_PLANT_H
#define RB_PLANT_H
#include <common.h>

static inline struct BoundingBox RB_Plant_AttackBounds(void)
{
	return (struct BoundingBox){.min = {-0x40, -0x40, 0}, .max = {0x40, 0x80, 0x1e0}};
}
#endif
