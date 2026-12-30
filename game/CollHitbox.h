#pragma once

#include <common.h>
#include <string.h>

enum
{
	COLL_HITBOX_SCRUB_DEPTH_BONUS = 0x200,
	COLL_MOVED_PLAYER_HIT_RADIUS = 0x19,
	COLL_HITBOX_CAPACITY = len(((struct ScratchpadStruct *)0)->bspHitboxesHit),
};

static inline s32 Coll_DistanceSquared(s32 x, s32 y, s32 z)
{
	// Retail caps each square at 0x0fffffff. Check before multiplying so
	// distant objects cannot wrap into range on large tracks.
	enum { MAX_AXIS_DELTA = 16383 };
	if (x < -MAX_AXIS_DELTA || x > MAX_AXIS_DELTA || y < -MAX_AXIS_DELTA || y > MAX_AXIS_DELTA ||
	    z < -MAX_AXIS_DELTA || z > MAX_AXIS_DELTA)
	{
		return INT32_MAX;
	}
	return x * x + y * y + z * z;
}

static inline u8 Coll_BspHitboxClass(const struct BSP *bsp)
{
	// NOTE(aalhendi): Retail reads the hitbox kind with lbu +0x1, not BSP.id.
	return (u8)(bsp->flag >> 8);
}

static inline bool Coll_SameHitbox(const struct BSP *a, const struct BSP *b)
{
	// Custom tracks can copy a pickup into several BSP leaves. Each copy
	// would otherwise consume another iteration of the same movement step.
	return a == b ||
	       (Coll_BspHitboxClass(a) == BSP_HITBOX_CLASS_TOUCH &&
	        a->data.hitbox.instDef != NULL && a->data.hitbox.instDef == b->data.hitbox.instDef &&
	        memcmp(a, b, sizeof(*a)) == 0);
}

static inline bool Coll_ShouldSkipHitbox(const struct ScratchpadStruct *sps, const struct BSP *box)
{
	// Once the history is full, finish the sweep against solid objects and track geometry.
	if (sps->numBspHitboxesHit >= COLL_HITBOX_CAPACITY && Coll_BspHitboxClass(box) == BSP_HITBOX_CLASS_TOUCH)
	{
		return true;
	}
	for (int i = sps->numBspHitboxesHit - 1; i >= 0; i--)
	{
		if (Coll_SameHitbox(box, sps->bspHitboxesHit[i]))
		{
			return true;
		}
	}
	return false;
}
