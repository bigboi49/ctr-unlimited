#include "VehAI.h"
#include "VehAICombat.h"
#include "VehAIMotion.h"
#include "VehAITargeting.h"
#include "VehAIWorld.h"
#include "VehItemEffects.h"
#include "VehItemOptions.h"
#include <spectator_race.h>
#include <math.h>

enum
{
	VEH_AI_ITEM_PHASE_STEP = 17,
	VEH_AI_ITEM_RANGE = 2500,
	VEH_AI_SHIELD_LAST_CHANCE = 1920,
	VEH_AI_COUNTER_RANGE = 1080,
	VEH_AI_COUNTER_CONE = 245,
	VEH_AI_ITEM_MIN_RANGE = 100,
	VEH_AI_ITEM_HEIGHT = 220,
	VEH_AI_BUMP_SPACE = 240,
	VEH_AI_THREAT_SPACE = 430,
	VEH_AI_TRAFFIC_FLOOR = 430,
	VEH_AI_READ_TRAFFIC = 45,
	VEH_AI_SHIELD_THREAT = 310,
	VEH_AI_MAX_LOCK_TICKS = 255,
	VEH_AI_TURBO_ALIGNMENT = 170,
};

// An adjacent kart with a different exit should not cancel a launch.
// Only compromise the practised line for contact which can happen while
// the driver is committed. Defence also considers a closing pursuer.
bool VehAI_TrafficWithin(const struct Driver *driver, int radius)
{
	if (SpectatorRace_TrialField(GAME_TRACKER))
	{
		return false;
	}
	const Vec3 motion = VehAIMotion_Step(driver);
	const int horizon = 6 + VehAIItem_Skills(driver->drivingAI.abilities, &driver->drivingAI.style).awareness / 9;
	for (int i = 0; i < len(GAME_TRACKER->drivers); i++)
	{
		const struct Driver *other = GAME_TRACKER->drivers[i];
		if (!other || other == driver || other->kartState == KS_MASK_GRABBED || other->invisibleTimer ||
		    (other->actionsFlagSet & ACTION_RACE_FINISHED))
		{
			continue;
		}
		const float x = (other->posCurr.x - driver->posCurr.x) / 256;
		const float y = (other->posCurr.y - driver->posCurr.y) / 256;
		const float z = (other->posCurr.z - driver->posCurr.z) / 256;
		if (fabsf(x) >= radius || fabsf(z) >= radius || fabsf(y) > VEH_AI_TRAFFIC_FLOOR || x * x + z * z >= radius * radius)
		{
			continue;
		}
		const Vec3 step = VehAIMotion_Step(other);
		const float dx = step.x - motion.x, dz = step.z - motion.z;
		const float separation = x * dx + z * dz;
		const float t = fminf(horizon, fmaxf(0, -separation / fmaxf(1, dx * dx + dz * dz)));
		const float px = x + dx * t, pz = z + dz * t;
		const bool attack = other->instBubbleHold || (g_config.maskDamagesOthers && (other->actionsFlagSet & ACTION_MASK_WEAPON));
		const float space = attack ? VEH_AI_THREAT_SPACE : VEH_AI_BUMP_SPACE;
		// A completed pass is no reason to abandon a planned landing.
		// Keep the buffer while alongside or closing and never dismiss
		// an active contact weapon just because it is moving away.
		const float exitX = x + dx * horizon, exitZ = z + dz * horizon;
		if (!attack && separation > 0 && exitX * exitX + exitZ * exitZ > space * space)
		{
			continue;
		}
		if (px * px + pz * pz > space * space || fabsf(y + (step.y - motion.y) * t) > VEH_AI_ITEM_HEIGHT)
		{
			continue;
		}
		if (!VehSmoke_Between(driver, other))
		{
			return true;
		}
	}
	return false;
}

// Short-horizon observations only. A shield, mask, trajectory or missile
// warning is visible. A rival's inventory and intended line are private.
static bool VehAI_CanTarget(const struct Driver *driver, const struct Driver *other)
{
	return other && other != driver && other->kartState != KS_MASK_GRABBED && other->kartState != KS_BLASTED &&
	       !other->invisibleTimer && !other->invincibleTimer && !(other->actionsFlagSet & (ACTION_RACE_FINISHED | ACTION_MASK_WEAPON)) &&
	       (!(GAME_TRACKER->gameMode1 & BATTLE_MODE) || other->BattleHUD.teamID != driver->BattleHUD.teamID);
}

static bool VehAI_Anticipate(const struct Driver *driver, int skill, unsigned channel)
{
	const u32 choice = VehAIItem_Opportunity(driver->drivingAI.personaSeed, driver->numTimesHitWeaponBox, channel);
	return VehAIItem_Anticipate(skill, choice);
}

// Preserve a missile stack. Only our own live shot is known. A lost lock
// or a projectile destroyed by cover immediately releases the target.
static bool VehAI_LaunchedAt(const struct Driver *driver, const struct Driver *other)
{
	if ((driver->heldItemID != HELD_ITEM_MISSILE_3X && driver->heldItemID != HELD_ITEM_MISSILE_1X) ||
	    !VehAI_Anticipate(driver, driver->drivingAI.abilities.items, 0))
	{
		return false;
	}
	for (const struct Thread *th = GAME_TRACKER->threadBuckets[TRACKING].thread; th; th = th->siblingThread)
	{
		if ((th->flags & THREAD_FLAG_DEAD) || !th->inst || !th->inst->model || th->inst->model->id != DYNAMIC_ROCKET)
		{
			continue;
		}
		const struct TrackerWeapon *weapon = th->object;
		if (weapon && weapon->driverParent == driver && weapon->driverTarget == other)
		{
			return true;
		}
	}
	return false;
}

static struct Driver *VehAI_ItemTarget(const struct Driver *driver, bool rear, int range, int cone, int leadTicks)
{
	struct Driver *best = NULL;
	float bestScore = 1e20f;
	const Vec3 from = VehAI_Position(driver);
	for (int i = 0; i < len(GAME_TRACKER->drivers); i++)
	{
		struct Driver *other = GAME_TRACKER->drivers[i];
		if (!VehAI_CanTarget(driver, other))
		{
			continue;
		}
		const Vec3 to = VehAI_Position(other);
		const float x = to.x - from.x, z = to.z - from.z, distance = x * x + z * z;
		if (abs(to.y - from.y) > VEH_AI_ITEM_HEIGHT || distance < VEH_AI_ITEM_MIN_RANGE * VEH_AI_ITEM_MIN_RANGE || distance > range * range)
		{
			continue;
		}
		const Vec3 step = VehAIMotion_Step(other);
		const int bearing = abs(VehAI_AngleDelta(ratan2(x + step.x * leadTicks, z + step.z * leadTicks), driver->angle + (rear ? ANG_PI : 0)));
		if (bearing >= cone)
		{
			continue;
		}
		// Give a clean shot priority over a shield or a marginal lock.
		const float score = VehAIStyle_TargetScore(driver, i, distance * (other->instBubbleHold ? 4 : 1) * (1 + bearing * .002f));
		if (score < bestScore && !VehAI_LaunchedAt(driver, other) && !VehSmoke_Between(driver, other) && VehAIWorld_ClearShot(from, to))
		{
			best = other;
			bestScore = score;
		}
	}
	return best;
}

// A mine lands on our current line. Estimate whether someone will actually
// reach it, even if they are currently to one side when exiting a bend.
static bool VehAI_Pursued(const struct Driver *driver, int range, int width, int awareness)
{
	if (!VehAI_Anticipate(driver, awareness, 1))
	{
		return VehAI_ItemTarget(driver, true, range, 260, 0) != NULL;
	}
	const Vec3 here = VehAI_Position(driver);
	const float fx = rsin(driver->angle) / 4096.f, fz = rcos(driver->angle) / 4096.f;
	for (int i = 0; i < len(GAME_TRACKER->drivers); i++)
	{
		const struct Driver *other = GAME_TRACKER->drivers[i];
		if (!VehAI_CanTarget(driver, other) || other->instBubbleHold)
		{
			continue;
		}
		const Vec3 pos = VehAI_Position(other);
		const float x = here.x - pos.x, z = here.z - pos.z, distance = x * x + z * z;
		if (x * fx + z * fz < VEH_AI_ITEM_MIN_RANGE || distance > range * range || abs(pos.y - here.y) > VEH_AI_ITEM_HEIGHT)
		{
			continue;
		}
		const Vec3 step = VehAIMotion_Step(other);
		const float speed2 = step.x * step.x + step.z * step.z;
		const float closing = x * step.x + z * step.z;
		if (closing < 0 || (speed2 < 16 && distance > 600 * 600))
		{
			continue;
		}
		const float look = speed2 < 16 ? 0 : fminf(closing / speed2, 8 + awareness * .16f);
		const float miss = fabsf((x - step.x * look) * fz - (z - step.z * look) * fx);
		if (miss <= width && (speed2 < 16 || closing >= .65f * sqrtf(distance * speed2)) &&
		    !VehSmoke_Between(driver, other) && VehAIWorld_ClearShot(here, pos))
		{
			return true;
		}
	}
	return false;
}

// A rolling bomb leaves along the nose of the kart. In a drift that can
// differ substantially from the direction of travel. Wait for a crossing,
// then use the normal forward/backward input. There is no aim correction
// on the projectile. The owner can still tap Circle again to detonate.
static u32 VehAI_RollingShot(const struct Driver *driver, int aim)
{
	const Vec3 from = VehAI_Position(driver);
	const float xAxis = rsin(driver->rotCurr.y) / 4096.f;
	const float zAxis = rcos(driver->rotCurr.y) / 4096.f;
	const int range = VehAIStyle_ItemRange(driver, 1800);
	const bool charged = driver->numWumpas >= DRIVER_WUMPA_JUICED_COUNT;
	const float size = VehAIItem_BombRadius(charged, g_config.bombExplosionRadiusMultiplier);
	const float width = fmaxf(110.f, size * (.38f + .003f * aim));
	float best = 1e20f;
	u32 shot = 0;
	for (int i = 0; i < len(GAME_TRACKER->drivers); ++i)
	{
		const struct Driver *other = GAME_TRACKER->drivers[i];
		if (!VehAI_CanTarget(driver, other))
		{
			continue;
		}
		const Vec3 to = VehAI_Position(other);
		const float dx = to.x - from.x, dz = to.z - from.z;
		const float d2 = dx * dx + dz * dz;
		if (abs(to.y - from.y) > VEH_AI_ITEM_HEIGHT || d2 > range * range || d2 < VEH_AI_ITEM_MIN_RANGE * VEH_AI_ITEM_MIN_RANGE)
		{
			continue;
		}
		const float along = dx * xAxis + dz * zAxis;
		const bool rear = along < 0;
		if ((rear && d2 > 1000 * 1000) || along * along < d2 * .55f)
		{
			continue;
		}
		const Vec3 step = VehAIMotion_Step(other);
		const float miss = VehAITargeting_Miss(dx, dz, step, xAxis, zAxis, rear, aim);
		if (miss >= width)
		{
			continue;
		}
		const float cost = (1 + miss / width) * (sqrtf(d2) + (rear ? 380 : 0));
		const float score = VehAIStyle_TargetScore(driver, i, cost * (other->instBubbleHold ? 3 : 1));
		if (score < best && !VehSmoke_Between(driver, other) && VehAIWorld_ClearShot(from, to))
		{
			best = score;
			shot = rear ? BTN_CIRCLE | BTN_DOWN : BTN_CIRCLE;
		}
	}
	return shot;
}

static bool VehAI_ForwardTrap(const struct Driver *driver, int aim)
{
	if (!driver->instSelf || !(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED))
	{
		return false;
	}
	const Vec3 from = VehAI_Position(driver);
	const float fx = driver->instSelf->matrix.m[0][2] / 4096.f;
	const float fz = driver->instSelf->matrix.m[2][2] / 4096.f;
	for (int i = 0; i < len(GAME_TRACKER->drivers); ++i)
	{
		const struct Driver *other = GAME_TRACKER->drivers[i];
		if (!VehAI_CanTarget(driver, other) || other->instBubbleHold)
		{
			continue;
		}
		const Vec3 to = VehAI_Position(other);
		const float x = to.x - from.x, z = to.z - from.z;
		const float side = x * fz - z * fx;
		if (fabsf(side) > 750)
		{
			continue;
		}
		const Vec3 step = VehAIMotion_Step(other);
		float distance;
		if (!VehAITargeting_Potion(x * fx + z * fz, side, to.y - from.y,
		                          step.x * fx + step.z * fz, step.x * fz - step.z * fx, aim, &distance))
		{
			continue;
		}
		const Vec3 landing = {from.x + (int)(fx * distance), to.y, from.z + (int)(fz * distance)};
		if (!VehSmoke_Between(driver, other) && VehAIWorld_ClearShot(from, to) && VehAIWorld_Supports(landing) &&
		    VehAIWorld_ClearShot(to, landing))
		{
			return true;
		}
	}
	return false;
}

static float VehAI_BombReach(const struct Driver *driver, int aim)
{
	const struct Instance *bomb = driver->instBombThrow;
	const struct TrackerWeapon *tracker = bomb->thread ? bomb->thread->object : NULL;
	const bool charged = tracker && (tracker->flags & TRACKER_FLAG_POWERED_UP);
	return VehAIItem_BombRadius(charged, g_config.bombExplosionRadiusMultiplier) * (.64f + .0032f * aim);
}

static bool VehAI_Detonate(const struct Driver *driver, int aim)
{
	const struct Instance *bomb = driver->instBombThrow;
	const struct TrackerWeapon *tracker = bomb->thread ? bomb->thread->object : NULL;
	const float range = VehAI_BombReach(driver, aim);
	const Vec3 from = {bomb->matrix.t[0], bomb->matrix.t[1], bomb->matrix.t[2]};
	const Vec3 here = VehAI_Position(driver);
	for (int i = 0; i < len(GAME_TRACKER->drivers); i++)
	{
		const struct Driver *other = GAME_TRACKER->drivers[i];
		if (!VehAI_CanTarget(driver, other))
		{
			continue;
		}
		const Vec3 pos = VehAI_Position(other);
		if (abs(pos.x - from.x) > range + 240 || abs(pos.z - from.z) > range + 240 ||
		    abs(pos.y - from.y) > VEH_AI_ITEM_HEIGHT)
		{
			continue;
		}
		// Circle sets the flag. The bomb advances one step before exploding.
		const Vec3 step = VehAIMotion_Step(other);
		const float dx = pos.x - from.x + step.x - (tracker ? tracker->vel.x : 0);
		const float dz = pos.z - from.z + step.z - (tracker ? tracker->vel.z : 0);
		const float dy = pos.y - from.y;
		if (dx * dx + dz * dz + dy * dy < range * range && !VehSmoke_Between(driver, other) &&
		    VehAIWorld_ClearShot(here, pos) && VehAIWorld_ClearShot(from, pos))
		{
			return true;
		}
	}
	return false;
}

struct Driver *VehAI_MissileTarget(const struct Driver *driver)
{
	return VehAI_ItemTarget(driver, false, VEH_AI_ITEM_RANGE, 260, 0);
}

static const struct Thread *VehAI_Incoming(struct Driver *driver, int range)
{
	// Use the same live lock as the HUD, including drivers without a viewport.
	// The HUD's saved pointer can outlive the projectile or miss a second one.
	const struct Thread *threat = RB_GetThread_ClosestTracker(driver);
	if (!threat)
	{
		return NULL;
	}
	const Vec3 from = VehAI_Position(driver);
	const float x = threat->inst->matrix.t[0] - from.x, z = threat->inst->matrix.t[2] - from.z;
	return abs(threat->inst->matrix.t[1] - from.y) < 350 && x * x + z * z < range * range ? threat : NULL;
}

static bool VehAI_CounterBomb(const struct Driver *driver, const struct Thread *threat)
{
	const Vec3 from = VehAI_Position(driver);
	const int x = threat->inst->matrix.t[0] - from.x, z = threat->inst->matrix.t[2] - from.z;
	return x * x + z * z < VEH_AI_COUNTER_RANGE * VEH_AI_COUNTER_RANGE &&
	       abs(VehAI_AngleDelta(ratan2(x, z), driver->angle + ANG_PI)) < VEH_AI_COUNTER_CONE;
}

// A mine distracts the missile for ten ticks before it resumes pursuit.
// Drop so it reaches our last position during that window. At the default
// speed a normal rocket travels about 80 units per tick. Leave a margin
// for the input delay and the path back onto the racing line.
static bool VehAI_TrapWindow(const struct Driver *driver, const struct Thread *threat)
{
	enum { SEEK_DISTANCE = 720, MIN_RANGE = 400, MAX_RANGE = 1300 };
	const int nominal = SEEK_DISTANCE * g_config.missileSpeedMultiplier / 100;
	const int range = nominal < MIN_RANGE ? MIN_RANGE : nominal > MAX_RANGE ? MAX_RANGE : nominal;
	const Vec3 from = VehAI_Position(driver);
	const int x = threat->inst->matrix.t[0] - from.x, z = threat->inst->matrix.t[2] - from.z;
	return x * x + z * z < range * range;
}

// A bomb can catch an incoming rocket with the edge of its explosion.
// Wait for an actual crossing in sight. No missile state is changed here.
static bool VehAI_Intercept(const struct Driver *driver, const struct Thread *threat, int guard)
{
	const struct Instance *bomb = driver->instBombThrow;
	const Vec3 from = {bomb->matrix.t[0], bomb->matrix.t[1], bomb->matrix.t[2]};
	const Vec3 to = {threat->inst->matrix.t[0], threat->inst->matrix.t[1], threat->inst->matrix.t[2]};
	const float x = to.x - from.x, y = to.y - from.y, z = to.z - from.z;
	const float range = VehAI_BombReach(driver, guard);
	const Vec3 eye = VehAI_Position(driver);
	return x * x + y * y + z * z < range * range &&
	       !VehSmoke_Blocked(from, driver) && !VehSmoke_Blocked(to, driver) &&
	       VehAIWorld_ClearShot(eye, to) && VehAIWorld_ClearShot(eye, from);
}

static bool VehAI_KeepShield(const struct Driver *driver, const VehAIRoadPlan *road, int corner)
{
	if ((road && (road->preparing || road->committed || road->saveHop)) || driver->drivingAI.rescueTicks ||
	    driver->clockReceive || corner > VEH_AI_SHIELD_THREAT || (driver->actionsFlagSet & ACTION_AIRBORNE) ||
	    VehAIWorld_IncomingShot(driver))
	{
		return true;
	}
	const struct Thread *thread = driver->instBubbleHold->thread;
	const struct Shield *shield = thread ? thread->object : NULL;
	if (shield && !(shield->flags & SHIELD_FLAG_BLUE) && shield->duration < VEH_AI_SHIELD_LAST_CHANCE)
	{
		return false;
	}
	// When boxed in, a shield blocks an attack and punishes contact. On an
	// open road an accurate shot or freeing the next item can be worth more.
	const VehAIStyle *style = &driver->drivingAI.style;
	const int margin = style->enabled ? (style->defence - style->aggression) * 3 : 0;
	// A legal shot directly ahead is not itself a reason to keep the
	// bubble. Keep it for an actual contact or a threatening pursuer.
	const VehAIItemSkills skills = VehAIItem_Skills(driver->drivingAI.abilities, style);
	return VehAI_TrafficWithin(driver, 650 + margin) || VehAI_Pursued(driver, 720 + margin, 330, skills.awareness) ||
	       (shield && (shield->flags & SHIELD_FLAG_BLUE) && driver->driverRank < 3 &&
	        (driver->heldItemID == HELD_ITEM_NONE || driver->noItemTimer));
}

// A lock persists around a bend, but the rocket starts along the kart's
// nose and needs room to turn. Read the first few ticks of the chase.
// Never steer the projectile or redirect an existing lock.
static bool VehAI_MissileOpening(const struct Driver *driver, const struct Driver *target, int aim)
{
	enum { NEAR_RANGE = 620, SIGHT_TICKS = 5, NORMAL_SPEED = 80, POWER_SPEED = 96, MIN_CLOSING = 16 };
	if (!VehAI_Anticipate(driver, aim, 4))
	{
		return true;
	}
	const Vec3 from = VehAI_Position(driver), to = VehAI_Position(target);
	const int x = to.x - from.x, z = to.z - from.z;
	const float distance = hypotf(x, z);
	const bool stack = driver->numHeldItems > 1;
	if (target->instBubbleHold && !stack && distance > NEAR_RANGE)
	{
		return false;
	}
	const Vec3 step = VehAIMotion_Step(target);
	const bool powered = driver->numWumpas >= DRIVER_WUMPA_JUICED_COUNT;
	const float speed = (powered ? POWER_SPEED : NORMAL_SPEED) * g_config.missileSpeedMultiplier * .01f;
	const float closing = speed - (x * step.x + z * step.z) / fmaxf(1, distance);
	if (!stack && distance > 1200 && closing < MIN_CLOSING)
	{
		return false;
	}
	const int yaw = driver->rotCurr.y;
	const int ticks = distance < NEAR_RANGE ? 2 : SIGHT_TICKS;
	const int turn = abs(VehAI_AngleDelta(ratan2(x + ticks * step.x, z + ticks * step.z), yaw));
	if (turn <= 185)
	{
		return true;
	}
	if (turn > (powered ? 640 : 480))
	{
		return false;
	}
	const float launch = fminf(distance, speed * 3) / 4096.f;
	const Vec3 first = {from.x + (int)(rsin(yaw) * launch), from.y, from.z + (int)(rcos(yaw) * launch)};
	return VehAIWorld_ClearShot(from, first);
}

static u32 VehAICombat_Action(const struct Driver *driver, int headingError, int corner, bool incoming, bool canLob)
{
	const VehAIItemSkills ability = VehAIItem_Skills(driver->drivingAI.abilities, &driver->drivingAI.style);
	const int lead = VehAIItem_Policy(ability.aim, driver->drivingAI.skillBias).lead;
	// Circle first controls an existing bomb/shield, even with empty inventory.
	if (driver->instBombThrow)
	{
		return VehAI_Detonate(driver, ability.aim) ? BTN_CIRCLE : 0;
	}
	if (driver->instBubbleHold)
	{
		return !incoming && VehAI_ItemTarget(driver, false, VehAIStyle_ShieldRange(driver), 150, 0) ? BTN_CIRCLE : 0;
	}
	if (driver->heldItemID == HELD_ITEM_NONE || driver->heldItemID == HELD_ITEM_ROULETTE || driver->itemRollTimer || driver->noItemTimer || (driver->clockReceive && !g_config.allowWeaponsDuringClock))
	{
		return 0;
	}
	switch (driver->heldItemID)
	{
	case HELD_ITEM_SMOKE:
		if (VehSmoke_Between(driver, driver))
		{
			return 0;
		}
		// Save the screen for an incoming rocket or a close pursuer.
		if (incoming)
		{
			return BTN_CIRCLE;
		}
		return VehAI_Pursued(driver, 1250, 400, ability.awareness) ? BTN_CIRCLE : 0;
	case HELD_ITEM_WUMPA_DRIP:
		return !driver->raceItems.drops && driver->numWumpas < DRIVER_WUMPA_MAX_COUNT ? BTN_CIRCLE : 0;
	case HELD_ITEM_TURBO_3X:
	case HELD_ITEM_TURBO:
	case HELD_ITEM_SUPER_ENGINE:
		return abs(headingError) < VEH_AI_TURBO_ALIGNMENT && corner < VEH_AI_TURBO_ALIGNMENT && driver->reserves < 1200 && !VehAI_KeepSuperFire(driver)
		           ? BTN_CIRCLE
		           : 0;
	case HELD_ITEM_MASK:
		return !(driver->actionsFlagSet & ACTION_MASK_WEAPON) ? BTN_CIRCLE : 0;
	case HELD_ITEM_SHIELD:
	case HELD_ITEM_INVISIBILITY:
		return BTN_CIRCLE;
	case HELD_ITEM_CLOCK:
		for (int i = 0; i < len(GAME_TRACKER->drivers); i++)
		{
			const struct Driver *other = GAME_TRACKER->drivers[i];
			if (other && other->driverRank < driver->driverRank && other->clockReceive < 960 && !(other->actionsFlagSet & ACTION_RACE_FINISHED))
			{
				return BTN_CIRCLE;
			}
		}
		return 0;
	case HELD_ITEM_WARPBALL:
		return driver->driverRank > 0 ? BTN_CIRCLE : 0;
	case HELD_ITEM_MISSILE_1X:
	case HELD_ITEM_MISSILE_3X:
		{
			const struct Driver *target = VehAI_MissileTarget(driver);
			if (!target || !VehAI_MissileOpening(driver, target, ability.aim)) { return 0; }
			if (driver->drivingAI.style.enabled && !incoming)
			{
				const Vec3 from = VehAI_Position(driver), to = VehAI_Position(target);
				const int range = VehAIStyle_ItemRange(driver, VEH_AI_ITEM_RANGE);
				if (hypotf(to.x - from.x, to.z - from.z) > range) { return 0; }
			}
			return BTN_CIRCLE;
		}
	case HELD_ITEM_BOMB_1X:
	case HELD_ITEM_BOMB_3X:
		if (VehAI_Anticipate(driver, ability.aim, 0))
		{
			return VehAI_RollingShot(driver, ability.aim);
		}
		if (VehAI_ItemTarget(driver, false, VehAIStyle_ItemRange(driver, 1700), 160, lead * 2))
		{
			return BTN_CIRCLE;
		}
		return VehAI_ItemTarget(driver, true, 900, 160, lead) ? BTN_CIRCLE | BTN_DOWN : 0;
	case HELD_ITEM_TNT:
	case HELD_ITEM_POTION:
	{
		const int rearRange = 1100 - VehAIItem_Guard(ability) * 4;
		// Mines drop below the kart. Keep them over a void unless the
		// HUD warns that a missile needs to be distracted right now.
		if (!incoming && (driver->actionsFlagSet & ACTION_AIRBORNE) &&
		    VehAI_Anticipate(driver, ability.awareness, 3) && !VehAIWorld_Supports(VehAI_Position(driver)))
		{
			return 0;
		}
		if (incoming || VehAI_Pursued(driver, rearRange, 175, ability.awareness))
		{
			return BTN_CIRCLE;
		}
		if (driver->heldItemID == HELD_ITEM_POTION && canLob &&
		    (VehAI_Anticipate(driver, ability.aim, 0) ? VehAI_ForwardTrap(driver, ability.aim) :
		     VehAI_ItemTarget(driver, false, 1000, 110, lead) != NULL))
		{
			return BTN_CIRCLE | BTN_UP;
		}
		return 0;
	}
	default:
		return 0;
	}
}

// Only real controller inputs: pickup, roulette, projectile and shield owners
// still decide what is available and consume it exactly as for a player.
bool VehAI_CanBreakGate(const struct Driver *driver)
{
	if (driver->actionsFlagSet & ACTION_MASK_WEAPON)
	{
		return true;
	}
	if ((driver->clockReceive && !g_config.allowWeaponsDuringClock) || driver->itemRollTimer || driver->noItemTimer || driver->instTntRecv)
	{
		return false;
	}
	if (driver->instBombThrow)
	{
		return false;
	}
	if (driver->instBubbleHold)
	{
		return true;
	}
	switch (driver->heldItemID)
	{
	case HELD_ITEM_BOMB_1X:
	case HELD_ITEM_BOMB_3X:
	case HELD_ITEM_POTION:
	case HELD_ITEM_SHIELD:
	case HELD_ITEM_MASK:
		return true;
	case HELD_ITEM_MISSILE_1X:
	case HELD_ITEM_MISSILE_3X:
		// A locked missile would pursue its racer instead of the door.
		return VehAI_MissileTarget(driver) == NULL;
	default:
		return false;
	}
}

static u32 VehAI_BreakGateAction(const struct Driver *driver, Vec3 target)
{
	if (!VehAI_CanBreakGate(driver) || driver->instBombThrow || (driver->actionsFlagSet & ACTION_MASK_WEAPON))
	{
		return 0;
	}
	const Vec3 position = VehAI_Position(driver);
	const float distance = hypotf(target.x - position.x, target.z - position.z);
	const int error = abs(VehAI_AngleDelta(ratan2(target.x - position.x, target.z - position.z), driver->angle));
	if (distance > 1800 || abs(position.y - target.y) > 280 || error > 100 || !VehAIWorld_ClearShot(position, target))
	{
		return 0;
	}
	if (driver->heldItemID == HELD_ITEM_POTION && !driver->instBubbleHold)
	{
		return distance < 900 ? BTN_CIRCLE | BTN_UP : 0;
	}
	return BTN_CIRCLE;
}

// Circle has fixed priorities in VehPhysProc. A remote detonation or an
// attached shield consumes the press before an item in the next slot.
static bool VehAI_CanCounter(int item)
{
	return item == HELD_ITEM_TNT || item == HELD_ITEM_POTION || item == HELD_ITEM_SMOKE ||
	       item == HELD_ITEM_BOMB_1X || item == HELD_ITEM_BOMB_3X || item == HELD_ITEM_ROULETTE;
}

// With an available box in reach, place a useful trap on the racing line.
// A grounded pad is another opening: a pursuer who was out of reach on
// the straight is likely to aim for the same boost. No path or inventory
// information from the pursuer is needed.
static bool VehAI_RefreshTrap(const struct Driver *driver, const VehAIRoadPlan *road, int error, int corner, VehAIItemSkills skills)
{
	enum { REPLACE_ALIGNMENT = 220, REPLACE_BEND = 340, CHASER_DISTANCE = 2100 };
	if (skills.awareness < VEH_AI_READ_TRAFFIC || driver->noItemTimer || driver->itemRollTimer ||
	    driver->numHeldItems > 1 || (driver->clockReceive && !g_config.allowWeaponsDuringClock) ||
	    abs(error) > REPLACE_ALIGNMENT || corner > REPLACE_BEND || driver->drivingAI.impactTicks ||
	    (road && (road->brake || road->wait || road->preparing || road->committed || road->saveHop)))
	{
		return false;
	}
	const bool pad = (driver->stepFlagSet & COLL_STEP_TRIGGER_TURBO_PAD) &&
	                 (driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) &&
	                 !(driver->actionsFlagSet & (ACTION_AIRBORNE | ACTION_DRIVING_AGAINST_WALL)) &&
	                 !(road && road->hop) && VehAI_Anticipate(driver, (skills.aim + skills.awareness) / 2, 2);
	if (pad && VehAI_Pursued(driver, CHASER_DISTANCE, 280, skills.awareness))
	{
		return true;
	}
	return VehAIWorld_BoxAhead(driver) && VehAI_ItemTarget(driver, true, CHASER_DISTANCE, 420, 0);
}

static bool VehAI_UseTurboHere(const struct Driver *driver, const VehAIRoadPlan *road)
{
	if ((driver->drivingAI.held & BTN_SQUARE) || driver->drivingAI.yieldAction ||
	    (road && (road->brake || road->wait)))
	{
		return false;
	}
	const int timing = driver->drivingAI.abilities.boostTiming;
	if (timing >= VEH_AI_READ_TRAFFIC && !driver->drivingAI.impactTicks)
	{
		// The item tops up the current outside boost. Spread the charges
		// across the exit and avoid an immediate downgrade on a super pad.
		const bool launch = road && (road->preparing || road->committed || road->saveHop || road->hop);
		const int remaining = 360 + (100 - timing) * 8;
		const int speed = VehAI_ForwardSpeed(driver);
		if ((driver->stepFlagSet & COLL_STEP_TRIGGER_TURBO_PAD_MASK) ||
		    (!launch && speed > driver->const_Speed_ClassStat * 3 / 4 &&
		     (driver->turbo_outsideTimer > remaining || (driver->actionsFlagSet & ACTION_AIRBORNE))))
		{
			return false;
		}
	}
	if (!driver->drivingAI.impactTicks && !(driver->actionsFlagSet & ACTION_DRIVING_AGAINST_WALL))
	{
		return true;
	}
	// A boost after being hit is valuable only when we can actually use it.
	const Vec3 position = VehAI_Position(driver);
	const Vec3 ahead = {position.x + rsin(driver->angle) / 8, position.y, position.z + rcos(driver->angle) / 8};
	return (road && road->committed) || (VehAIWorld_ClearCorridor(position, ahead) &&
	       !VehAIWorld_Risk(driver, position, ahead, 10).imminent);
}

// A fruit in transit can turn a green shield blue or upgrade every charge
// in a stack. Estimate only what this driver can see on its own HUD and
// immediate line. Do not surrender a defence or a close-range opportunity.
static bool VehAI_ChargeSoon(const struct Driver *driver, VehAIItemSkills skills, const VehAIRoadPlan *road)
{
	enum { CLOSE = 510, MAX_MISSING = 5, TICK_MS = 32, FRUIT_TICKS = 6 };
	const int missing = DRIVER_WUMPA_JUICED_COUNT - driver->numWumpas;
	if (missing <= 0 || missing > MAX_MISSING || skills.awareness < VEH_AI_READ_TRAFFIC ||
	    driver->drivingAI.impactTicks || driver->drivingAI.rescueTicks || driver->instBubbleHold || driver->instBombThrow ||
	    (driver->actionsFlagSet & ACTION_DRIVING_AGAINST_WALL) ||
	    (road && (road->preparing || road->committed || road->saveHop || road->brake || road->wait)))
	{
		return false;
	}
	const VehAIStyle *style = &driver->drivingAI.style;
	const int patience = style->enabled ? style->patience : skills.composure;
	const int window = 7 + (skills.awareness + patience) / 10;
	const int pending = driver->PickupWumpaHUD.numCollected;
	const int drip = driver->raceItems.drops && driver->raceItems.dripMS <= window * TICK_MS;
	const int fromCrate = missing - drip;
	const bool ready = !fromCrate || (pending >= fromCrate &&
	    driver->PickupWumpaHUD.cooldown + 1 + (fromCrate - 1) * FRUIT_TICKS <= window);
	// New crates award at least five fruit, one at a time. A loose
	// fruit only closes the last gap. Reassess if someone gets it first.
	const int approach = window - (fromCrate - 1) * FRUIT_TICKS;
	if (!ready && (approach <= 0 || !VehAIWorld_FruitAhead(driver, fromCrate, approach)))
	{
		return false;
	}
	if (VehAIWorld_IncomingShot(driver) || VehAI_TrafficWithin(driver, CLOSE) ||
	    VehAI_Pursued(driver, CLOSE, 210, skills.awareness))
	{
		return false;
	}
	switch (driver->heldItemID)
	{
	case HELD_ITEM_CLOCK:
	case HELD_ITEM_WARPBALL:
	case HELD_ITEM_MASK:
	case HELD_ITEM_SHIELD:
		return true;
	case HELD_ITEM_TURBO:
	case HELD_ITEM_TURBO_3X:
		return VehAI_ForwardSpeed(driver) > driver->const_Speed_ClassStat * 3 / 4;
	case HELD_ITEM_BOMB_1X:
	case HELD_ITEM_BOMB_3X:
	case HELD_ITEM_MISSILE_1X:
	case HELD_ITEM_MISSILE_3X:
		return !VehAI_ItemTarget(driver, false, CLOSE, 245, 0);
	default:
		return false;
	}
}

// A quick roll is useful when there is something to do with the result.
// Read the HUD timer and traffic only. The pickup is still drawn by the
// ordinary roulette on the following update, even during a missile warning.
static bool VehAI_QuickRoll(const struct Driver *driver, VehAIItemSkills skills, bool counter)
{
	if (driver->rainCloudEffect == RAIN_CLOUD_EFFECT_ITEM_ROLL || driver->itemRollTimer <= 0 ||
	    driver->itemRollTimer >= VEH_ITEM_ROLL_FAST_STOP_FRAMES ||
	    (driver->clockReceive && !g_config.allowWeaponsDuringClock))
	{
		return false;
	}
	if (counter)
	{
		return VehAIItem_Guard(skills) >= VEH_AI_READ_TRAFFIC;
	}
	const int pause = (100 - skills.awareness) / 3 + driver->drivingAI.personaSeed % 8;
	if (skills.awareness < VEH_AI_READ_TRAFFIC || driver->itemRollTimer >= VEH_ITEM_ROLL_FAST_STOP_FRAMES - pause)
	{
		return false;
	}
	return driver->drivingAI.impactTicks || VehAIWorld_IncomingShot(driver);
}

// A backwards weapon press must not conflict with an air turn, or
// silently turn a planned forward shot into a rear one. Do not interfere
// with jump/brake input to get a shot.
static bool VehAI_ConflictingAim(const struct Driver *driver, u32 action)
{
	if (!action || driver->instBubbleHold || driver->instBombThrow)
	{
		return false;
	}
	const u32 held = driver->drivingAI.held;
	if (driver->heldItemID == HELD_ITEM_BOMB_1X || driver->heldItemID == HELD_ITEM_BOMB_3X)
	{
		return ((held & BTN_DOWN) && !(action & BTN_DOWN)) || ((held & BTN_UP) && (action & BTN_DOWN));
	}
	if (driver->heldItemID == HELD_ITEM_POTION)
	{
		return ((held & BTN_UP) && !(action & BTN_UP)) || ((held & BTN_DOWN) && (action & BTN_UP));
	}
	return false;
}

u32 VehAICombat_Decide(struct Driver *driver, int headingError, int corner, const VehAIRoadPlan *roadPlan,
                       VehAIItemPolicy preset, bool *waitingForFruit)
{
	*waitingForFruit = false;
	const int item = driver->heldItemID;
	if ((driver->kartState != KS_NORMAL && driver->kartState != KS_DRIFTING) || driver->drivingAI.reverseTicks || driver->instTntRecv ||
	    (driver->actionsFlagSet & ACTION_RACE_FINISHED) || (!driver->instBombThrow && !driver->instBubbleHold &&
	     (item == HELD_ITEM_NONE || driver->rainCloudEffect == RAIN_CLOUD_EFFECT_ITEM_ROLL)))
	{
		driver->drivingAI.warningTicks = 0;
		return 0;
	}
	const VehAIStyle *style = &driver->drivingAI.style;
	const bool gate = roadPlan && roadPlan->breakable;
	const int bias = driver->drivingAI.skillBias;
	const VehAIItemSkills ability = VehAIItem_Skills(driver->drivingAI.abilities, style);
	const int guard = VehAIItem_Guard(ability);
	// Preserve the ordinary gate-shot window regardless of aggression.
	const VehAIItemPolicy policy = style->enabled && !gate ? VehAIItem_Policy(ability.aim, bias) : preset;

	const struct Thread *threat = gate ? NULL : VehAI_Incoming(driver, VehAIItem_Warning(ability));
	const bool rocket = threat && threat->inst->model && threat->inst->model->id == DYNAMIC_ROCKET;
	const bool counter = rocket && !driver->instBubbleHold && !driver->instBombThrow && VehAI_CanCounter(item);
	if (!counter)
	{
		driver->drivingAI.warningTicks = 0;
	}
	else if (driver->drivingAI.warningTicks < VEH_AI_MAX_LOCK_TICKS)
	{
		driver->drivingAI.warningTicks++;
	}
	const int reaction = VehAIItem_Reaction(ability) + driver->drivingAI.reactionDelay;
	if ((driver->drivingAI.previousHeld & BTN_CIRCLE) || (counter && driver->drivingAI.warningTicks < reaction))
	{
		return 0;
	}

	const bool rolling = item == HELD_ITEM_ROULETTE && !driver->instBombThrow && !driver->instBubbleHold;
	const bool defence = counter || item == HELD_ITEM_SHIELD || item == HELD_ITEM_MASK;
	const bool restart = driver->drivingAI.impactTicks && (item == HELD_ITEM_TURBO || item == HELD_ITEM_TURBO_3X);
	const int interval = gate ? policy.interval : driver->instBombThrow ? 2 + (100 - ability.aim) / 8 :
	                     defence || restart || rolling ? reaction : policy.interval;
	// Standard Circle first controls the existing bomb. Give the owner's
	// planned follow-up its own cadence, measured from the real launch.
	// An imminent interception still uses the defensive reaction window.
	int phase = counter ? driver->drivingAI.warningTicks : GAME_TRACKER->timer + driver->driverID * VEH_AI_ITEM_PHASE_STEP;
	if (!gate && driver->instBombThrow && !rocket)
	{
		const struct Thread *th = driver->instBombThrow->thread;
		const struct TrackerWeapon *tracker = th ? th->object : NULL;
		const u32 shot = VehAIItem_Opportunity(driver->drivingAI.personaSeed, driver->numTimesHitWeaponBox, driver->numHeldItems + 2);
		const int elapsed = tracker ? tracker->timeAlive / 32 : 0;
		phase = elapsed + 1 - VehAIItem_Fuse(ability.aim, shot);
		if (phase < 0)
		{
			return 0;
		}
	}
	if (phase % interval)
	{
		return 0;
	}
	u32 action;
	if (gate)
	{
		action = VehAI_BreakGateAction(driver, roadPlan->interaction);
	}
	else if (driver->instBombThrow)
	{
		if (rocket && guard >= VEH_AI_READ_TRAFFIC && VehAI_Intercept(driver, threat, guard))
		{
			return BTN_CIRCLE;
		}
		action = VehAICombat_Action(driver, headingError, corner, false, preset.interval <= 28);
	}
	else if (driver->instBubbleHold && (threat || (guard >= VEH_AI_READ_TRAFFIC && VehAI_KeepShield(driver, roadPlan, corner))))
	{
		return 0;
	}
	else if (rolling)
	{
		action = VehAI_QuickRoll(driver, ability, counter) ? BTN_CIRCLE : 0;
	}
	else if (counter && (item == HELD_ITEM_TNT || item == HELD_ITEM_POTION) &&
	         guard >= VEH_AI_READ_TRAFFIC && !VehAI_TrapWindow(driver, threat))
	{
		return 0;
	}
	else if (counter && (item == HELD_ITEM_BOMB_1X || item == HELD_ITEM_BOMB_3X) && guard >= VEH_AI_READ_TRAFFIC)
	{
		action = !driver->noItemTimer && !driver->itemRollTimer && (!driver->clockReceive || g_config.allowWeaponsDuringClock) &&
		         VehAI_CounterBomb(driver, threat) ? BTN_CIRCLE | BTN_DOWN : 0;
	}
	else
	{
		action = VehAICombat_Action(driver, headingError, corner, rocket, preset.interval <= 28);
		if (!action && !driver->instBubbleHold && (item == HELD_ITEM_POTION || item == HELD_ITEM_TNT ||
		    (item == HELD_ITEM_SMOKE && !VehSmoke_Between(driver, driver))) &&
		    VehAI_RefreshTrap(driver, roadPlan, headingError, corner, ability))
		{
			action = BTN_CIRCLE;
		}
		if (action && !driver->instBubbleHold && (item == HELD_ITEM_TURBO || item == HELD_ITEM_TURBO_3X) &&
		    !VehAI_UseTurboHere(driver, roadPlan))
		{
			return 0;
		}
	}
	if (VehAI_ConflictingAim(driver, action))
	{
		return 0;
	}
	if (action && !gate && !threat && !rolling && VehAI_ChargeSoon(driver, ability, roadPlan))
	{
		*waitingForFruit = true;
		return 0;
	}
	const int chance = !gate && defence && !driver->instBombThrow && !driver->instBubbleHold ? VehAIItem_CounterChance(ability) : policy.chance;
	return action && (int)(VehAI_Random(driver) % 100) < chance ? action : 0;
}
