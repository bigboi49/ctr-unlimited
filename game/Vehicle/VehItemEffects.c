#include "VehItemEffects.h"
#include <platform/native_audio.h>

static int VehSmoke_SoundGain(const struct Driver *d, SVec3 center)
{
	if (!sdata->boolAudioEnabled || !sdata->vol_FX)
	{
		return 0;
	}
	// The local drop is always audible. Other drops fall off with camera distance.
	if (d->driverID < GAME_TRACKER->numPlyrCurrGame && !d->drivingAI.enabled)
	{
		return sdata->vol_FX;
	}
	enum { HEARING_RANGE = 2600 };
	int best = 0;
	for (int i = 0; i < GAME_TRACKER->numPlyrCurrGame; i++)
	{
		SVec3 eye = GAME_TRACKER->pushBuffer[i].pos;
		int x = eye.x - center.x, y = eye.y - center.y, z = eye.z - center.z;
		if (abs(x) >= HEARING_RANGE || abs(y) >= HEARING_RANGE || abs(z) >= HEARING_RANGE)
		{
			continue;
		}
		int gain = 180 - (int)((s64)(x * x + y * y + z * z) * 180 / (HEARING_RANGE * HEARING_RANGE));
		if (gain > best)
		{
			best = gain;
		}
	}
	return best * sdata->vol_FX / 255;
}

static void VehSmoke_Start(struct Driver *d)
{
	struct RaceSmokeCloud *cloud = &d->raceItems.clouds[0];
	for (int i = 1; i < (int)len(d->raceItems.clouds); i++)
	{
		if (d->raceItems.clouds[i].remainingMS < cloud->remainingMS)
		{
			cloud = &d->raceItems.clouds[i];
		}
	}
	cloud->durationMS = d->numWumpas >= DRIVER_WUMPA_JUICED_COUNT ? VEH_SMOKE_JUICED_MS : VEH_SMOKE_NORMAL_MS;
	cloud->center = (SVec3){d->posCurr.x >> 8, (d->posCurr.y >> 8) + VehSmoke_Height(cloud), d->posCurr.z >> 8};
	cloud->upX = d->normalVecUP.y > 2048 ? d->normalVecUP.x / 32 : 0;
	cloud->upZ = d->normalVecUP.y > 2048 ? d->normalVecUP.z / 32 : 0;
	cloud->remainingMS = cloud->durationMS;
	NativeAudio_PlaySmokeDrop(VehSmoke_SoundGain(d, cloud->center));
}

static void VehSmoke_Tick(struct Driver *d, int elapsed)
{
	for (int i = 0; i < (int)len(d->raceItems.clouds); i++)
	{
		struct RaceSmokeCloud *cloud = &d->raceItems.clouds[i];
		cloud->remainingMS = cloud->remainingMS > elapsed ? cloud->remainingMS - elapsed : 0;
	}
}

static void VehDrip_Start(struct Driver *d)
{
	if (d->numWumpas < DRIVER_WUMPA_MAX_COUNT && !d->raceItems.drops)
	{
		d->raceItems.drops = VEH_DRIP_FRUIT;
		d->raceItems.dripMS = VEH_DRIP_INTERVAL_MS;
	}
}

static void VehDrip_Tick(struct Driver *d, int elapsed)
{
	if (!d->raceItems.drops)
	{
		return;
	}
	if (d->numWumpas >= DRIVER_WUMPA_MAX_COUNT || (d->actionsFlagSet & ACTION_RACE_FINISHED))
	{
		d->raceItems.drops = 0;
		return;
	}
	d->raceItems.dripMS -= elapsed;
	while (d->raceItems.drops && d->raceItems.dripMS <= 0)
	{
		d->raceItems.dripMS += VEH_DRIP_INTERVAL_MS;
		d->raceItems.drops--;
		RB_Player_ModifyWumpa(d, 1);
		if (d->numWumpas >= DRIVER_WUMPA_MAX_COUNT)
		{
			d->raceItems.drops = 0;
		}
		if (d->driverID < GAME_TRACKER->numPlyrCurrGame && !d->drivingAI.enabled)
		{
			OtherFX_Play(HOWL_SFX_WUMPA_PICKUP, 1);
		}
	}
}
