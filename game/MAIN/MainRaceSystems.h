#ifndef CTR_MAIN_RACE_SYSTEMS_H
#define CTR_MAIN_RACE_SYSTEMS_H

#include <game/CAM/CAM_DemoCamera.h>
#include <platform/custom-tracks/native_track_registry.h>

static inline void Main_ResetRaceSystems(void)
{
	CAM_ResetDemoCamera();
	Chaos_Reset();
}

static inline void Main_BeginRaceSystems(struct GameTracker *gGT)
{
	CAM_ResetDemoCamera();
	Chaos_BeginRace(gGT);
	if (gGT->boolDemoMode && g_config.customTrackDemos && gGT->levelID >= NATIVE_TRACK_CUSTOM_ID_BASE)
	{
		CAM_PrepareDemoCamera(gGT->level1);
	}
}

#endif
