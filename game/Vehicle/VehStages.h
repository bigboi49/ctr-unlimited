#ifndef VEH_STAGES_H
#define VEH_STAGES_H
#include <common.h>
#include <platform/custom-tracks/native_track_registry.h>
#include <platform/custom-tracks/native_track_stages.h>

static inline const struct TrackStages *VehStages_Get(const struct GameTracker *game)
{
	if (!game || game->levelID < NATIVE_TRACK_CUSTOM_ID_BASE || !game->level1) { return NULL; }
	return game->level1->unk3;
}

static inline bool VehStages_IsStaged(const struct GameTracker *game)
{
	const struct TrackStages *course = VehStages_Get(game);
	return course && course->format == TRACK_STAGES;
}

static inline bool VehStages_Discontinuity(const struct TrackStages *course, int index)
{
	if (course)
	{
		for (int i = 0; i < course->count; ++i)
		{
			if (course->gates[i].last == index && course->gates[i].kind != TRACK_GATE_SPLIT) { return true; }
		}
	}
	return false;
}
#endif
