#ifndef CTR_CAM_GRID_INTRO_H
#define CTR_CAM_GRID_INTRO_H

#include <common.h>
#include <platform/custom-tracks/native_track_registry.h>

// The race intro consists of two curves in local starting-grid coordinates.
// Only the bytes of the two curves are shared. Never attach the donor's spawn
// table, kart positions, ghosts or finish camera to a different level.
enum
{
	// At this point in the shared sweep the camera is already beyond the
	// banner and still faces back at the drivers. Restore it out of view.
	GRID_INTRO_BANNER_FRAME = 110,
	GRID_INTRO_TARGETS = 142,
	GRID_INTRO_POSITIONS = 150,
	GRID_INTRO_POSITION_OFFSET = GRID_INTRO_TARGETS * sizeof(SVec3),
	GRID_INTRO_BYTES = (GRID_INTRO_TARGETS + GRID_INTRO_POSITIONS) * sizeof(SVec3),
};

CTR_STATIC_ASSERT(GRID_INTRO_POSITION_OFFSET == 0x354);

static struct
{
	SVec3 path[GRID_INTRO_TARGETS + GRID_INTRO_POSITIONS];
	bool loaded;
} s_gridIntro;

static inline u8 *GridIntro_CoursePath(const struct Level *level)
{
	const struct SpawnType1 *st = level->ptrSpawnType1;
	if (st && st->count > ST1_CAMERA_PATH)
	{
		void **pointers = ST1_GETPOINTERS(st);
		return pointers[ST1_CAMERA_PATH];
	}
	return NULL;
}

static inline bool GridIntro_CanUseShared(const struct GameTracker *gGT)
{
	return gGT->levelID >= NATIVE_TRACK_CUSTOM_ID_BASE && gGT->level1 &&
	       gGT->level1->cnt_restart_points > 2 && gGT->numPlyrCurrGame == 1 &&
	       !(gGT->gameMode1 & (MAIN_MENU | GAME_CUTSCENE | ADVENTURE_ARENA | BATTLE_MODE | CRYSTAL_CHALLENGE));
}

#endif
