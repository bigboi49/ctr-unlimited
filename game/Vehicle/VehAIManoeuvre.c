#include "VehAIManoeuvre.h"
#include "VehAIWorld.h"
#include "VehAI.h"
#include <math.h>

enum
{
	MANOEUVRE_PICKUP_CANDIDATE = 7,
	MANOEUVRE_CORNER_CANDIDATE = 8,
	MANOEUVRE_CANDIDATES = 9,
	MANOEUVRE_REPLAN_TICKS = 6,
	MANOEUVRE_MIN_LENGTH = 700,
	MANOEUVRE_MAX_LENGTH = 3200,
	MANOEUVRE_HORIZON_TICKS = 54,
	MANOEUVRE_REJOIN_DISTANCE = 360,
	MANOEUVRE_OFFSET_STEP = 180,
	MANOEUVRE_BRAKE_MARGIN = 1000,
	MANOEUVRE_STEER_TICKS = 12,
	MANOEUVRE_PAD_REWARD = 8,
	MANOEUVRE_NORMAL_PAD_REWARD = 5,
	MANOEUVRE_STEER_MIN_SPEED = 0x10,
	MANOEUVRE_STEER_FULL_SPEED = 0x300,
};

typedef struct
{
	float speed, cruise, acceleration, deceleration, yaw;
} VehAIManoeuvreCapability;

static bool s_manoeuvreEnabled = true;
void VehAIManoeuvre_SetEnabled(bool enabled)
{
	s_manoeuvreEnabled = enabled;
}
bool VehAIManoeuvre_IsEnabled(void)
{
	return s_manoeuvreEnabled;
}

static float VehAIManoeuvre_Distance(Vec3 a, Vec3 b)
{
	return hypotf(b.x - a.x, b.z - a.z);
}

static Vec3 VehAIManoeuvre_Lerp(Vec3 a, Vec3 b, float t)
{
	return (Vec3){a.x + (int)((b.x - a.x) * t), a.y + (int)((b.y - a.y) * t), a.z + (int)((b.z - a.z) * t)};
}

static VehAIManoeuvreCapability VehAIManoeuvre_Capability(const struct Driver *driver)
{
	// These are the same resolved coefficients consumed by Driving_PhysLinear,
	// PowerSlide_Init and JumpAndFriction. Prediction never writes them back.
	const float normalTurn = fmaxf(1, driver->const_TurnRate + (s8)driver->turnConst * 2 / 5);
	const float resistance = fminf(normalTurn * driver->const_SteerAccelTurnVelScale / 256.0f,
	                              abs(driver->const_SteerAccel_Stage1_MaxSteer) / 256.0f);
	float turn = fmaxf(1, normalTurn - resistance);
	if (driver->kartState == KS_DRIFTING)
	{
		turn = fmaxf(turn, abs(driver->multDrift) / 256.0f + driver->const_SteerVel_DriftStandard);
	}
	const float accel = driver->reserves > 0 ? driver->const_Accel_Reserves : driver->const_Accel_ClassStat + (s8)driver->accelConst * 32 / 5;
	return (VehAIManoeuvreCapability){.speed = fmaxf(1, VehAI_ForwardSpeed(driver) / 256.0f),
	                                 .cruise = fmaxf(1, driver->const_Speed_ClassStat / 256.0f),
	                                 .acceleration = fmaxf(.25f, accel / 256.0f),
	                                 .deceleration = fmaxf(.5f, abs(driver->const_BrakeFriction) / 256.0f),
	                                 .yaw = turn * (6.28318530718f / ANG_TWO_PI)};
}

// Aiming at the next gate alone misses the sideways motion of a fast kart.
// Project its turning circle onto the exit normal. Brake only while it needs
// more room than the remaining approach and the safe part of the exit.
bool VehAIManoeuvre_ExitBrake(const struct Driver *driver, Vec3 position, Vec3 start, Vec3 end, int clearance)
{
	if (!(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) || driver->drivingAI.reverseTicks ||
	    (driver->stepFlagSet & COLL_STEP_TRIGGER_TURBO_PAD_MASK))
	{
		return false;
	}
	const float length = VehAIManoeuvre_Distance(start, end);
	if (length < 1)
	{
		return false;
	}
	const float dx = (end.x - start.x) / length, dz = (end.z - start.z) / length;
	const float vx = driver->velocity.x / 256.f, vz = driver->velocity.z / 256.f;
	const float side = vx * dz - vz * dx;
	const float forward = vx * dx + vz * dz;
	const VehAIManoeuvreCapability cap = VehAIManoeuvre_Capability(driver);
	const float speed = hypotf(vx, vz);
	if (speed < fmaxf(29, cap.cruise * .52f) || fabsf(side) < speed * .23f)
	{
		return false;
	}
	// With the nose already turning down the exit, keeping the brake
	// held makes the kart slide straight on. Drive out to regain grip.
	const float heading = driver->angle * (6.28318530718f / ANG_TWO_PI);
	if (dx * sinf(heading) + dz * cosf(heading) > .58f)
	{
		return false;
	}
	const float offset = (position.x - end.x) * dz - (position.z - end.z) * dx;
	const float available = clearance - (side > 0 ? offset : -offset);
	// R * (1 - cos(turn)) plus steering response while the tyres settle.
	const float excursion = (speed - forward) / cap.yaw + 12 * fabsf(side);
	return excursion > available;
}

static float VehAIManoeuvre_Heading(const struct Driver *driver, int stick)
{
	const int range = driver->const_TurnRate + (s8)driver->turnConst * 2 / 5;
	const int input = -VehPhysJoystick_GetStrengthAbsolute(stick, range, NULL);
	const bool grounded = (driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) != 0;
	float goal = input * 256.0f;
	if (grounded && !(driver->stepFlagSet & COLL_STEP_TRIGGER_TURBO_PAD_MASK))
	{
		goal *= fmaxf(0, fminf(1, (abs(VehAI_ForwardSpeed(driver)) - MANOEUVRE_STEER_MIN_SPEED) /
		                         (float)(MANOEUVRE_STEER_FULL_SPEED - MANOEUVRE_STEER_MIN_SPEED)));
	}
	float spin = driver->rotationSpinRate, heading = 0;
	// Driving_Update resets resistance on a direction change, but releasing
	// the stick skips directly to the zero-resistance stage.
	int frames = !input ? driver->const_SteerAccel_Stage4_FirstFrame : input * driver->simpTurnState > 0 ? driver->numFramesSpentSteering : 0;
	const float responseScale = driver->terrainMeta1 ? driver->terrainMeta1->turnResponseScale / 256.0f : 1;
	for (int tick = 0; tick < MANOEUVRE_STEER_TICKS; tick++)
	{
		const bool building = goal > 0 ? spin < goal : goal < 0 && spin > goal;
		const float response = fmaxf(1, (driver->const_TurnInputDelay + (s8)driver->turnConst * (building ? 100 : 50)) * responseScale);
		spin += fmaxf(-response, fminf(response, goal - spin));
		float effective = spin;
		if (grounded && abs(VehAI_ForwardSpeed(driver)) >= MANOEUVRE_STEER_FULL_SPEED)
		{
			const int resistance = VehCalc_SteerAccel(frames++, driver->const_SteerAccel_Stage2_FirstFrame, driver->const_SteerAccel_Stage2_FrameLength,
			                                        driver->const_SteerAccel_Stage4_FirstFrame, driver->const_SteerAccel_Stage1_MinSteer,
			                                        driver->const_SteerAccel_Stage1_MaxSteer);
			const float reduction = fminf(fabsf(spin) * driver->const_SteerAccelTurnVelScale / 256.0f, resistance);
			// Resistance follows the requested direction, not residual spin.
			// During reversal the kart can still rotate the previous way.
			effective += input > 0 ? -reduction : input < 0 ? reduction : 0;
			if (spin > 0)
			{
				effective = fmaxf(-driver->const_SteerAccelTurnVelLimit, effective);
			}
			else if (spin < 0)
			{
				effective = fminf(driver->const_SteerAccelTurnVelLimit, effective);
			}
		}
		heading += effective / 256;
	}
	return heading;
}

int VehAIManoeuvre_Steer(const struct Driver *driver, Vec3 position, Vec3 target)
{
	const float distance = fmaxf(180, VehAIManoeuvre_Distance(position, target));
	const int desired = ratan2(target.x - position.x, target.z - position.z);
	const int error = ((desired - driver->angle + ANG_PI) & (ANG_TWO_PI - 1)) - ANG_PI;
	const float requested = 2 * sinf(error * (6.28318530718f / ANG_TWO_PI)) * VehAI_ForwardSpeed(driver) / (256 * distance) *
	                        (ANG_TWO_PI / 6.28318530718f) * MANOEUVRE_STEER_TICKS;
	const int sticks[] = {128, 1, 9, 17, 25, 33, 41, 49, 65, 191, 207, 215, 223, 231, 239, 247, 255};
	int best = 128;
	float score = 1e20f;
	for (int i = 0; i < len(sticks); i++)
	{
		const float difference = fabsf(requested - VehAIManoeuvre_Heading(driver, sticks[i]));
		if (difference < score)
		{
			score = difference;
			best = sticks[i];
		}
	}
	return best;
}

static Vec3 VehAIManoeuvre_Along(const Vec3 *points, int count, float distance)
{
	for (int i = 1; i < count; i++)
	{
		const float length = VehAIManoeuvre_Distance(points[i - 1], points[i]);
		if (length > distance)
		{
			return VehAIManoeuvre_Lerp(points[i - 1], points[i], distance / length);
		}
		distance -= length;
	}
	return points[count - 1];
}

static float VehAIManoeuvre_Curvature(Vec3 a, Vec3 b, Vec3 c)
{
	const float ab = VehAIManoeuvre_Distance(a, b), bc = VehAIManoeuvre_Distance(b, c), ac = VehAIManoeuvre_Distance(a, c);
	const float cross = (b.x - a.x) * (float)(c.z - b.z) - (b.z - a.z) * (float)(c.x - b.x);
	return ab > 1 && bc > 1 && ac > 1 ? 2 * cross / (ab * bc * ac) : 0;
}

static void VehAIManoeuvre_Curve(const Vec3 base[], int candidate, Vec3 curve[])
{
	const int count = VEH_AI_MANOEUVRE_POINTS;
	memcpy(curve, base, count * sizeof(*curve));
	const int passes = candidate == 6 ? 0 : candidate == 0 ? 1 : 3;
	for (int pass = 0; pass < passes; pass++)
	{
		Vec3 previous = curve[0];
		for (int i = 1; i < count - 1; i++)
		{
			const Vec3 current = curve[i];
			curve[i].x = (previous.x + current.x * 2 + curve[i + 1].x) / 4;
			curve[i].z = (previous.z + current.z * 2 + curve[i + 1].z) / 4;
			previous = current;
		}
	}
	const int offsets[MANOEUVRE_CANDIDATES] = {0, 0, MANOEUVRE_OFFSET_STEP, -MANOEUVRE_OFFSET_STEP,
	                                         MANOEUVRE_OFFSET_STEP * 2, -MANOEUVRE_OFFSET_STEP * 2, 0};
	for (int i = 1; i < count - 1; i++)
	{
		const Vec3 a = base[i - 1], b = base[i + 1];
		const float distance = fmaxf(1, VehAIManoeuvre_Distance(a, b));
		const float offset = offsets[candidate] * sinf(i * (3.14159265359f / (count - 1)));
		curve[i].x += (int)((b.z - a.z) * offset / distance);
		curve[i].z -= (int)((b.x - a.x) * offset / distance);
	}
}

// Shape the setup around both the approaching apex and the turn after it.
// The ordinary surface, hazard and speed checks still score the whole curve.
static void VehAIManoeuvre_Apex(Vec3 curve[], bool setup)
{
	const int last = VEH_AI_MANOEUVRE_POINTS - 1;
	const Vec3 origin = curve[0], centre = curve[last / 2], exit = curve[last];
	const float turn = VehAIManoeuvre_Curvature(origin, centre, exit);
	const float offset = fmaxf(-250, fminf(250, turn * 470000));
	if (fabsf(offset) < 24) { return; }
	const float dx = exit.x - origin.x, dz = exit.z - origin.z;
	const float length = fmaxf(1, hypotf(dx, dz));
	for (int i = 1; i <= last; ++i)
	{
		const float t = (float)i / last;
		const float bias = offset * (setup ? t * (3.0f * t - 1.9f) : t * (3.5f - 3.0f * t));
		curve[i].x += (int)(dz * bias / length);
		curve[i].z -= (int)(dx * bias / length);
	}
}

static float VehAIManoeuvre_Profile(const struct Driver *driver, const Vec3 curve[], float limits[], bool roundEntry)
{
	const int count = VEH_AI_MANOEUVRE_POINTS;
	const VehAIManoeuvreCapability cap = VehAIManoeuvre_Capability(driver);
	const float ceiling = fmaxf(cap.speed, fmaxf(cap.cruise, driver->reserves > 0 ? (VehAI_ExpertTurn(driver) ? cap.cruise : 0) + driver->fireSpeedCap / 256.0f : 0));
	for (int i = 0; i < count; i++)
	{
		limits[i] = ceiling;
		if (i > 0 && i < count - 1)
		{
			const float curvature = VehAIManoeuvre_Curvature(curve[i - 1], curve[i], curve[i + 1]);
			if (fabsf(curvature) > .00001f)
			{
				limits[i] = fminf(ceiling, (VehAI_ExpertTurn(driver) ? 1.15f : 1) * cap.yaw / fabsf(curvature));
			}
		}
	}
	// The first curve segment also has an entry corner: the kart cannot
	// instantly replace its present momentum with the new path's tangent.
	// Include that turn in the same engine-aware braking profile used for
	// later corners, especially after bumps or a drifting exit.
	const float entryLength = VehAIManoeuvre_Distance(curve[0], curve[1]);
	const float velocityLength = hypotf(driver->velocity.x, driver->velocity.z);
	if (velocityLength > 256 && entryLength > 1)
	{
		const Vec3 incoming = {curve[0].x - (int)(driver->velocity.x * entryLength / velocityLength), curve[0].y,
		                       curve[0].z - (int)(driver->velocity.z * entryLength / velocityLength)};
		float curvature = fabsf(VehAIManoeuvre_Curvature(incoming, curve[0], curve[1]));
		// An offset at the first sample can look like a hairpin even
		// when velocity already points into the next section. Blend a
		// longer chord only for that initial steering correction. All
		// downstream curvature, braking and corridor checks still apply.
		if (roundEntry)
		{
			const float next = fabsf(VehAIManoeuvre_Curvature(incoming, curve[0], curve[2]));
			curvature = .35f * curvature + .65f * fminf(curvature, next);
		}
		if (curvature > .00001f)
		{
			limits[0] = fminf(limits[0], cap.yaw / curvature);
		}
	}
	// Propagate the exit's constraints back to the entry using this engine's
	// braking capability. The live controller still decides ordinary buttons.
	for (int i = count - 2; i >= 0; i--)
	{
		const float distance = VehAIManoeuvre_Distance(curve[i], curve[i + 1]);
		limits[i] = fminf(limits[i], sqrtf(limits[i + 1] * limits[i + 1] + 2 * cap.deceleration * distance));
	}
	float speed = fminf(cap.speed, limits[0]), ticks = 0;
	const bool losesFire = cap.speed > limits[0] + MANOEUVRE_BRAKE_MARGIN / 256.0f;
	for (int i = 1; i < count; i++)
	{
		const float distance = VehAIManoeuvre_Distance(curve[i - 1], curve[i]);
		const bool funded = !losesFire && ticks * 32 < driver->reserves;
		const float top = funded ? ceiling : cap.cruise;
		const float next = fminf(limits[i], fminf(top, sqrtf(speed * speed + 2 * cap.acceleration * distance)));
		ticks += 2 * distance / fmaxf(8, speed + next);
		speed = next;
	}
	// Braking loses real earned reserves. Favor an exit carrying momentum,
	// but never assume a future slide or item has already awarded a boost.
	return ticks + fmaxf(0, cap.speed - limits[0]) / cap.acceleration + (losesFire && driver->reserves > 0 ? 12 : 0) - speed * .12f;
}

static int VehAIManoeuvre_PadReward(u32 pads)
{
	return pads & COLL_STEP_TRIGGER_SUPER_TURBO_PAD ? MANOEUVRE_PAD_REWARD : pads & COLL_STEP_TRIGGER_TURBO_PAD ? MANOEUVRE_NORMAL_PAD_REWARD : 0;
}

static bool VehAIManoeuvre_Choose(struct Driver *driver, const VehAIRoadPlan *road)
{
	VehAIManoeuvreState *state = &driver->drivingAI.manoeuvre;
	const int count = VEH_AI_MANOEUVRE_POINTS;
	Vec3 base[VEH_AI_MANOEUVRE_POINTS];
	float length = 0;
	for (int i = 1; i < road->pathCount; i++)
	{
		length += VehAIManoeuvre_Distance(road->path[i - 1], road->path[i]);
	}
	const float horizon = fmaxf(1400, fminf(MANOEUVRE_MAX_LENGTH, VehAI_ForwardSpeed(driver) / 256.0f * (VehAI_ExpertTurn(driver) ? 66 : MANOEUVRE_HORIZON_TICKS)));
	length = fminf(length, horizon);
	if (length < MANOEUVRE_MIN_LENGTH)
	{
		return false;
	}
	for (int i = 0; i < count; i++)
	{
		base[i] = VehAIManoeuvre_Along(road->path, road->pathCount, length * i / (count - 1));
	}
	Vec3 reference[VEH_AI_MANOEUVRE_POINTS];
	const bool hasReference = road->referenceAllowed && VehAIRoad_Reference(driver, base[0], length, reference, count);
	Vec3 cornerLine[VEH_AI_MANOEUVRE_POINTS];
	const bool hasCorner = road->referenceAllowed && VehAIRoad_CornerLine(driver, base[0], length, cornerLine, count);
	const VehAIPickup pickup = road->committed || road->preparing || road->preserveSpeed ? (VehAIPickup){0} : VehAIWorld_Pickup(driver, base, count);
	// Keep a reviewed apex intact. Pulling its endpoint onto the funnel's
	// centreline can turn a smooth corner into a late braking kink. Candidates
	// cover the same travel horizon and all still undergo live floor/hazard checks.
	const bool roundEntry = road->momentum == MOMENTUM_ROUND && driver->kartState == KS_NORMAL &&
	                        driver->currentTerrain != TERRAIN_ICE && !driver->drivingAI.impactTicks &&
	                        !road->landingTurn && !road->runUp && VehAI_ExitClear(driver, road);
	const int previousCandidate = state->selected;
	const bool hadPlan = state->count != 0;
	float best = 1e20f;
	bool found = false;
	// Price the smooth line first. A feasible plan lets us skip many
	// expensive surface probes for the remaining alternatives.
	for (int pass = 0; pass < MANOEUVRE_CANDIDATES; pass++)
	{
		const int candidate = pass == 0 ? MANOEUVRE_CORNER_CANDIDATE : pass - 1;
		Vec3 curve[VEH_AI_MANOEUVRE_POINTS];
		float limits[VEH_AI_MANOEUVRE_POINTS];
		if (candidate == MANOEUVRE_CORNER_CANDIDATE)
		{
			if (!hasCorner)
			{
				continue;
			}
			VehAIManoeuvre_Curve(cornerLine, 1, curve);
			if (road->sequence == SEQ_APEX || road->sequence == SEQ_SETUP || road->sequence == SEQ_CARRY)
			{
				VehAIManoeuvre_Apex(curve, road->sequence == SEQ_SETUP);
			}
		}
		else if (candidate == MANOEUVRE_PICKUP_CANDIDATE)
		{
			if (!VehAIWorld_PickupCurve(pickup, base, count, curve))
			{
				continue;
			}
		}
		else
		{
			VehAIManoeuvre_Curve(hasReference && (candidate == 4 || candidate == 5) ? reference : base,
			                    hasReference && candidate == 4 ? 0 : hasReference && candidate == 5 ? 1 : candidate, curve);
		}
		if (road->preparing && length < horizon)
		{
			const float axis = hypotf(road->launchDirection.x, road->launchDirection.z);
			if (axis > 1 && candidate == 1)
			{
				// Blend the whole approach into the launch tangent. Correcting
				// only its last sample creates a braking kink that spends the
				// very reserves needed to clear the gap. All samples still pass
				// the normal floor, clearance, hazard and speed-profile checks.
				const float direction = driver->angle * (6.28318530718f / ANG_TWO_PI);
				const Vec3 a = base[0], d = base[count - 1];
				const float lead = length * .4f;
				const Vec3 b = {a.x + (int)(sinf(direction) * lead), a.y, a.z + (int)(cosf(direction) * lead)};
				const Vec3 c = {d.x - (int)(road->launchDirection.x * lead / axis), d.y, d.z - (int)(road->launchDirection.z * lead / axis)};
				for (int i = 0; i < count; i++)
				{
					const float t = i / (float)(count - 1);
					const Vec3 ab = VehAIManoeuvre_Lerp(a, b, t), bc = VehAIManoeuvre_Lerp(b, c, t), cd = VehAIManoeuvre_Lerp(c, d, t);
					curve[i] = VehAIManoeuvre_Lerp(VehAIManoeuvre_Lerp(ab, bc, t), VehAIManoeuvre_Lerp(bc, cd, t), t);
				}
			}
			else if (axis > 1)
			{
				const float lead = fminf(300, length / (count - 1));
				curve[count - 2].x = curve[count - 1].x - (int)(road->launchDirection.x * lead / axis);
				curve[count - 2].z = curve[count - 1].z - (int)(road->launchDirection.z * lead / axis);
			}
		}
		float score = VehAIManoeuvre_Profile(driver, curve, limits, roundEntry);
		// One attainable pickup reward per curve, expressed in estimated ticks.
		// The speed profile still charges for braking and losing reserves.
		score -= VehAIWorld_PickupReward(driver, pickup, curve, count);
		const float angle = atan2f(curve[1].x - curve[0].x, curve[1].z - curve[0].z);
		const float correction = remainderf(angle - driver->angle * (6.28318530718f / ANG_TWO_PI), 6.28318530718f);
		const float adjustment = fabsf(correction);
		// Leave room for normal lateral changes. Only expensive reorientation
		// deserves the extra cost of throwing away a fast exit.
		score += adjustment * 18;
		if (VehAI_ExpertTurn(driver))
		{
			score += fmaxf(0, adjustment - .28f) * 32;
		}
		const float lineTrust = driver->drivingAI.style.enabled ? 32 + driver->drivingAI.style.line * .12f : 42;
		const float lineCredit = candidate == MANOEUVRE_CORNER_CANDIDATE ? (pickup.instance ? 2 : lineTrust) : 0;
		score -= lineCredit;
		bool contested = false;
		if (hadPlan && candidate != previousCandidate)
		{
			score += 2;
		}
		bool clear = score - MANOEUVRE_PAD_REWARD < best;
		u8 yield = VEH_AI_KEEP_THROTTLE;
		u32 pads = 0;
		int nextPad = 1;
		int arrivalTicks = 0;
		for (int i = 1; clear && i < count; i++)
		{
			// After pickup scoring all remaining penalties are nonnegative.
			// Once a curve needs a pad to compete, resolve that one possible
			// reward before performing any more tyre or traffic probes.
			if (score >= best)
			{
				for (; nextPad < count && !(pads & COLL_STEP_TRIGGER_SUPER_TURBO_PAD); nextPad++)
				{
					pads |= VehAIWorld_BoostAt(curve[nextPad]);
				}
				if (score - VehAIManoeuvre_PadReward(pads) >= best)
				{
					clear = false;
					break;
				}
			}
			const float segment = VehAIManoeuvre_Distance(curve[i - 1], curve[i]);
			const int horizonTicks = (int)fmaxf(4, fminf(18, segment / fmaxf(12, VehAI_ForwardSpeed(driver) / 256.0f)));
			const VehAIRisk risk = VehAIWorld_RiskAt(driver, curve[i - 1], curve[i], arrivalTicks, horizonTicks);
			arrivalTicks += horizonTicks;
			// A glancing bump shouldn't cost an entire practised corner.
			// Allow a genuine pass where rivals converge, and give a visible
			// mask or shield the same priority as an obstacle.
			if (!contested && lineCredit && (risk.dangerousContact || risk.cost - risk.contactCost > 75 || risk.contactCost > 24))
			{
				score += risk.dangerousContact || risk.cost - risk.contactCost > 75 ? lineCredit : lineCredit * .68f;
				contested = true;
			}
			score += (risk.cost + risk.contactCost * VehAIStyle_ContactWeight(driver)) * (i < 3 ? .04f : .015f);
			if (i == 1 && risk.imminent && !risk.insideHazard && risk.cost > 120)
			{
				yield = VEH_AI_BRAKE;
			}
			const int terrain = (int)fmaxf(1, VehAIWorld_TerrainScale(curve[i]));
			if (terrain < 256 && !VehAIWorld_CanCarryOffroad(driver, length))
			{
				score += segment * (256.0f / terrain - 1) / fmaxf(8, driver->const_Speed_ClassStat / 256.0f);
			}
			clear = score - MANOEUVRE_PAD_REWARD < best && VehAIWorld_ClearSlideCorridor(curve[i - 1], curve[i]);
			if (clear && nextPad == i && !(pads & COLL_STEP_TRIGGER_SUPER_TURBO_PAD))
			{
				pads |= VehAIWorld_BoostAt(curve[nextPad++]);
			}
		}
		if (!clear)
		{
			continue;
		}
		// Reward a pad once per manoeuvre, in estimated ticks, without assuming
		// the boost has already been earned. Geometry must still be supported.
		score -= VehAIManoeuvre_PadReward(pads);
		if (score >= best)
		{
			continue;
		}
		best = score;
		found = true;
		state->count = count;
		state->selected = (u8)candidate;
		state->yieldAction = yield;
		for (int i = 0; i < count; i++)
		{
			state->points[i][0] = (s16)curve[i].x;
			state->points[i][1] = (s16)curve[i].y;
			state->points[i][2] = (s16)curve[i].z;
			state->speeds[i] = (u16)fmaxf(1, fminf(32767, limits[i] * 256));
		}
	}
	state->planned++;
	state->rejected += !found;
	return found;
}

VehAIManoeuvrePlan VehAIManoeuvre_Update(struct Driver *driver, Vec3 position, float lookahead, VehAIRoadPlan *road)
{
	VehAIManoeuvreState *state = &driver->drivingAI.manoeuvre;
	VehAIManoeuvrePlan plan = {0};
	if (VehAI_ExpertTurn(driver) && !road->preparing)
	{
		const float rate = fmaxf(1,driver->const_TurnRate + (s8)driver->turnConst * 2 / 5);
		lookahead *= fminf(1.2f,fmaxf(.97f,1.05f + (27-rate)*.033f));
	}
	if (!s_manoeuvreEnabled || (driver->drivingAI.abilitiesReady && driver->drivingAI.abilities.turning < 50))
	{
		road->manoeuvres = false;
	}
	if (!s_manoeuvreEnabled || !road->active || !road->manoeuvres || (road->committed && !road->preparing) || road->breakable || road->pathCount < 2 ||
	    (driver->drivingAI.abilitiesReady && driver->drivingAI.abilities.turning < 50) ||
	    driver->drivingAI.reverseTicks || driver->const_TurnRate == 0 || driver->const_Accel_ClassStat <= 0 ||
	    (driver->kartState != KS_NORMAL && driver->kartState != KS_DRIFTING))
	{
		state->count = state->ticks = 0;
		return plan;
	}
	if (state->ticks)
	{
		state->ticks--;
	}
	if (state->selected == MANOEUVRE_PICKUP_CANDIDATE && state->count)
	{
		Vec3 curve[VEH_AI_MANOEUVRE_POINTS];
		for (int i = 0; i < state->count; i++)
		{
			curve[i] = (Vec3){state->points[i][0], state->points[i][1], state->points[i][2]};
		}
		const VehAIPickup pickup = VehAIWorld_Pickup(driver, curve, state->count);
		if (!pickup.instance || road->committed || road->preparing || road->preserveSpeed)
		{
			state->ticks = 0;
		}
	}
	if (!state->count && state->ticks)
	{
		return plan;
	}
	if (!state->count || !state->ticks || state->preparing != road->preparing || state->turnStat != driver->const_TurnRate || state->accelStat != driver->const_Accel_ClassStat ||
	    state->engineSpeed != driver->const_Speed_ClassStat)
	{
		if (!(driver->collisionFlags & DRIVER_COLL_FLAG_GROUNDED))
		{
			// Keep the supported landing curve through the short entry hop.
			// A jump-link transition above still cancels the ground plan.
			if (!state->count)
			{
				return plan;
			}
		}
		else if (!VehAIManoeuvre_Choose(driver, road))
		{
			state->count = 0;
			state->ticks = MANOEUVRE_REPLAN_TICKS + (driver->driverID & 1);
			return plan;
		}
		state->ticks = MANOEUVRE_REPLAN_TICKS + (driver->driverID & 1) + VehAIStyle_Attention(driver);
		state->turnStat = driver->const_TurnRate;
		state->accelStat = driver->const_Accel_ClassStat;
		state->engineSpeed = driver->const_Speed_ClassStat;
		state->preparing = road->preparing;
	}
	Vec3 curve[VEH_AI_MANOEUVRE_POINTS];
	for (int i = 0; i < state->count; i++)
	{
		curve[i] = (Vec3){state->points[i][0], state->points[i][1], state->points[i][2]};
	}
	float nearest = MANOEUVRE_REJOIN_DISTANCE, progress = 0, travelled = 0, segmentProgress = 0;
	int segment = -1;
	for (int i = 1; i < state->count; i++)
	{
		const Vec3 a = curve[i - 1], b = curve[i];
		const float length = VehAIManoeuvre_Distance(a, b);
		const float t = fmaxf(0, fminf(1, ((position.x - a.x) * (float)(b.x - a.x) + (position.z - a.z) * (float)(b.z - a.z)) / fmaxf(1, length * length)));
		const Vec3 projected = VehAIManoeuvre_Lerp(a, b, t);
		const float distance = VehAIManoeuvre_Distance(position, projected);
		if (abs(projected.y - position.y) < 180 && distance < nearest)
		{
			nearest = distance;
			progress = travelled + t * length;
			segment = i - 1;
			segmentProgress = t;
		}
		travelled += length;
	}
	if (segment < 0 || travelled - progress < lookahead * .6f)
	{
		state->count = state->ticks = 0;
		return plan;
	}
	if (road->sequence && state->selected == MANOEUVRE_CORNER_CANDIDATE &&
	    !road->preparing && !road->committed && !state->yieldAction && nearest < 290)
	{
		// A following reversal needs a closer steering target than a flowing exit.
		float reach = 1;
		switch (road->sequence)
		{
			case SEQ_SWEEP: reach = 1.55f; break;
			case SEQ_LINK: reach = .78f; break;
			case SEQ_RUNOUT: reach = 1.24f; break;
			case SEQ_CARRY: reach = 1.32f; break;
			case SEQ_SETUP: reach = .89f; break;
			default: break;
		}
		lookahead = fminf(travelled - progress, lookahead * reach);
	}
	else if (road->technique == ROAD_SWEEP && state->selected == MANOEUVRE_CORNER_CANDIDATE &&
	    !road->preparing && !road->committed && !state->yieldAction)
	{
		// Only extend pursuit where the exit remains open and we are still on line.
		const Vec3 here = VehAIManoeuvre_Along(curve, state->count, progress);
		const Vec3 after = VehAIManoeuvre_Along(curve, state->count, progress + lookahead);
		const Vec3 exit = VehAIManoeuvre_Along(curve, state->count, progress + lookahead * 2.5f);
		const float curvature = VehAIManoeuvre_Curvature(here, after, exit);
		if (fabsf(curvature) < .00072f && VehAIManoeuvre_Distance(here, position) < 380)
		{
			lookahead *= 1.29f;
		}
	}
	Vec3 target = VehAIManoeuvre_Along(curve, state->count, progress + lookahead);
	// A fast kart follows a wider arc than the line it pursues. Look one
	// segment beyond the target and move the aim toward the inside before
	// a climb. Reduce the correction once we are on the slope itself.
	if (road->entryMode == ENTRY_APEX && !road->committed && !road->preparing &&
	    state->selected == MANOEUVRE_CORNER_CANDIDATE && !state->yieldAction &&
	    driver->reserves > 400 && driver->fireSpeedCap >= driver->const_SacredFireSpeed &&
	    !driver->instTntRecv && !driver->clockReceive && !driver->drivingAI.rescueTicks &&
	    VehAI_ForwardSpeed(driver) > 12000)
	{
		const Vec3 here = VehAIManoeuvre_Along(curve, state->count, progress);
		if (curve[state->count - 1].y - here.y > 300)
		{
			const Vec3 beyond = VehAIManoeuvre_Along(curve, state->count, progress + lookahead + 820);
			if (VehAIManoeuvre_Distance(target, beyond) > 320)
			{
				const int incoming = ratan2(target.x - here.x, target.z - here.z);
				const int outgoing = ratan2(beyond.x - target.x, beyond.z - target.z);
				const int turn = ((outgoing - incoming + ANG_PI) & (ANG_TWO_PI - 1)) - ANG_PI;
				if (abs(turn) > 40 && abs(turn) < 1050)
				{
					const float lead = target.y - here.y > 120 ? .10f : .63f;
					const float shift = fmaxf(-172, fminf(172, lead * turn));
					const Vec3 aim = {target.x + (int)(rcos(incoming) * shift / 4096), target.y,
					                  target.z - (int)(rsin(incoming) * shift / 4096)};
					if (VehAIWorld_ClearSlideCorridor(position, aim))
					{
						target = aim;
					}
				}
			}
		}
	}
	if (!VehAIWorld_ClearCorridor(position, target))
	{
		state->count = state->ticks = 0;
		return plan;
	}
	road->road = VehAIManoeuvre_Along(curve, state->count, progress);
	road->target = target;
	road->further = VehAIManoeuvre_Along(curve, state->count, progress + lookahead + (VehAI_ExpertTurn(driver) ? 680 : 800));
	road->guided = true;
	road->previewBend = 0;
	road->previewDistance = 0;
	road->slideWindowTicks = (int)((travelled - progress) / fmaxf(1, VehAI_ForwardSpeed(driver) / 256.0f));
	for (int i = segment + 1; i < state->count - 1; i++)
	{
		const int incoming = ratan2(curve[i].x - curve[i - 1].x, curve[i].z - curve[i - 1].z);
		const int outgoing = ratan2(curve[i + 1].x - curve[i].x, curve[i + 1].z - curve[i].z);
		const int bend = ((outgoing - incoming + ANG_PI) & (ANG_TWO_PI - 1)) - ANG_PI;
		if (abs(bend) > 120)
		{
			road->previewBend = bend;
			road->previewDistance = VehAIManoeuvre_Distance(position, curve[i]);
			road->slideWindowTicks = (int)(road->previewDistance / fmaxf(1, VehAI_ForwardSpeed(driver) / 256.0f));
			break;
		}
	}
	driver->drivingAI.yieldAction = state->yieldAction;
	driver->drivingAI.tactic = state->yieldAction ? VEH_AI_YIELD : state->selected >= 2 && state->selected <= 5 ? VEH_AI_PASS : VEH_AI_FOLLOW;
	driver->drivingAI.laneTarget = driver->drivingAI.laneOffset = 0;
	driver->drivingAI.tacticTicks = 0;
	plan.active = true;
	// Profile values belong to curve vertices. Keeping the previous vertex's
	// limit through the whole exit causes needless braking after the apex.
	const float entrySpeed = state->speeds[segment], exitSpeed = state->speeds[segment + 1];
	plan.speedLimit = (int)sqrtf(entrySpeed * entrySpeed + (exitSpeed * exitSpeed - entrySpeed * entrySpeed) * segmentProgress);
	plan.brake = VehAI_ForwardSpeed(driver) > plan.speedLimit + MANOEUVRE_BRAKE_MARGIN;
	const float groundYaw = VehAIManoeuvre_Capability(driver).yaw;
	const float airYaw = fmaxf(1, driver->const_TurnRate + (s8)driver->turnConst * 2 / 5) * (6.28318530718f / ANG_TWO_PI);
	plan.hopTurn = plan.brake && driver->kartState == KS_NORMAL && airYaw > groundYaw * 1.1f &&
	               VehAI_ForwardSpeed(driver) < plan.speedLimit * airYaw / groundYaw;
	return plan;
}
