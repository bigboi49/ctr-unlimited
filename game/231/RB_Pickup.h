#ifndef RB_PICKUP_H
#define RB_PICKUP_H

#include <common.h>
#include <ctr_gte_transfer.h>

// NOTE(aalhendi): GTE screen coordinates are a word-aligned packed pair. The
// union exposes the signed halves without pointer casts that break native aliasing.
union RBPickupScreen
{
	u32 packed;
	s16 coords[2];
};

// A spent single still appears on the HUD during its cooldown. It can be
// replaced, unlike a live charge in a triple. Clock and mode-specific reward
// rules run separately because they can consume the box without a reward.
static inline bool RB_Pickup_AcceptsWeapon(const struct Driver *driver)
{
	return (driver->heldItemID == HELD_ITEM_NONE || driver->noItemTimer) && !driver->numHeldItems &&
	       !(driver->actionsFlagSet & ACTION_WEAPON_FIRE_REQUEST) &&
	       (!driver->thCloud || ((const struct RainCloud *)driver->thCloud->object)->effect != RAIN_CLOUD_EFFECT_ITEM_ROLL);
}

// Observation only; never creates the lazy collision thread or awards a pickup.
static inline bool RB_Pickup_IsAvailable(const struct Instance *inst)
{
	if (!inst || !inst->model || (inst->flags & HIDE_MODEL) || inst->scale.x != 0x1000)
	{
		return false;
	}
	const int model = inst->model->id;
	if (model != PU_RANDOM_CRATE && model != PU_FRUIT_CRATE && model != PU_WUMPA_FRUIT)
	{
		return false;
	}
	const struct Thread *thread = inst->thread;
	if (thread && (thread->flags & (THREAD_FLAG_DEAD | THREAD_FLAG_DISABLE_COLLISION)))
	{
		return false;
	}
	return model == PU_WUMPA_FRUIT || !thread || (thread->object && ((const struct Crate *)thread->object)->cooldown == 0);
}

// Pickup HUD effects use the collecting driver's camera.
static inline void RB_Pickup_SetCamera(struct Driver *driver)
{
	MATRIX *m;

	m = &GAME_TRACKER->pushBuffer[driver->driverID].matrix_ViewProj;
	CTR_GteSetRotMatrix(m);
	CTR_GteSetTransMatrix(m);
}

#endif
