#ifndef VEH_ITEM_EFFECTS_H
#define VEH_ITEM_EFFECTS_H

#include <common.h>

enum
{
	VEH_SMOKE_RADIUS = 180,
	VEH_SMOKE_HEIGHT = 70,
	VEH_SMOKE_JUICED_RADIUS = VEH_SMOKE_RADIUS * 13 / 10,
	VEH_SMOKE_NORMAL_MS = 5000,
	VEH_SMOKE_JUICED_MS = 10000,
	VEH_DRIP_INTERVAL_MS = 1000,
	VEH_DRIP_FRUIT = 6,
	VEH_DRIP_FLIGHT_MS = 160,
};

// Duration records the strength at release, independent of later fruit gains or hits.
static inline int VehSmoke_Radius(const struct RaceSmokeCloud *cloud)
{
	return cloud->durationMS == VEH_SMOKE_JUICED_MS ? VEH_SMOKE_JUICED_RADIUS : VEH_SMOKE_RADIUS;
}

static inline int VehSmoke_Height(const struct RaceSmokeCloud *cloud)
{
	return VEH_SMOKE_HEIGHT * VehSmoke_Radius(cloud) / VEH_SMOKE_RADIUS;
}

// Distance from the cloud centre to the finite line of sight. Include
// elevation so a screen on one road cannot conceal a different deck.
static inline float VehSmoke_DistanceSquared(const struct RaceSmokeCloud *cloud, Vec3 from, Vec3 to)
{
	const float dx = to.x - from.x, dy = to.y - from.y, dz = to.z - from.z;
	const float length2 = dx * dx + dy * dy + dz * dz;
	float x = cloud->center.x - from.x, y = cloud->center.y - from.y, z = cloud->center.z - from.z;
	float t = length2 > 0 ? (x * dx + y * dy + z * dz) / length2 : 0;
	t = t < 0 ? 0 : t > 1 ? 1 : t;
	x -= t * dx;
	y -= t * dy;
	z -= t * dz;
	return x * x + y * y + z * z;
}

static inline bool VehSmoke_Blocked(Vec3 from, const struct Driver *to)
{
	const Vec3 target = {to->posCurr.x >> 8, to->posCurr.y >> 8, to->posCurr.z >> 8};
	for (int i = 0; i < (int)len(GAME_TRACKER->drivers); i++)
	{
		const struct Driver *driver = GAME_TRACKER->drivers[i];
		if (!driver)
		{
			continue;
		}
		for (int k = 0; k < (int)len(driver->raceItems.clouds); k++)
		{
			const struct RaceSmokeCloud *cloud = &driver->raceItems.clouds[k];
			if (cloud->remainingMS <= 0)
			{
				continue;
			}
			const int radius = VehSmoke_Radius(cloud);
			if (VehSmoke_DistanceSquared(cloud, from, target) <= radius * radius)
			{
				return true;
			}
		}
	}
	return false;
}

static inline bool VehSmoke_Between(const struct Driver *from, const struct Driver *to)
{
	return VehSmoke_Blocked((Vec3){from->posCurr.x >> 8, from->posCurr.y >> 8, from->posCurr.z >> 8}, to);
}
#endif
