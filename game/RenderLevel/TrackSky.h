#ifndef CTR_TRACK_SKY_H
#define CTR_TRACK_SKY_H
#include <platform/custom-tracks/native_track_environment.h>
#include <platform/custom-tracks/native_track_registry.h>

static inline struct NativeSkyBlend TrackSky_ForView(const struct PushBuffer *pb)
{
	const struct GameTracker *game = GAME_TRACKER;
	const struct NativeTrackEnvironment *environment = NULL;
	if (game->levelID >= NATIVE_TRACK_CUSTOM_ID_BASE && game->level1 != NULL)
	{
		environment = game->level1->null2;
	}
	return NativeTrackEnvironment_At(environment, pb->pos.x, pb->pos.z);
}
#endif
