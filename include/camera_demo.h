#ifndef CTR_CAMERA_DEMO_H
#define CTR_CAMERA_DEMO_H

enum
{
	CAM_DEMO_SHOT_MAX = 96,
	// Checkpoint links are bytes, with 0xff meaning no link.
	CAM_DEMO_CHECKPOINT_MAX = 255,
	// Shared by every uncovered checkpoint, so the camera does not restart between them.
	CAM_DEMO_SHOT_CHASE = 0,
};

// Same layout as a mode and its data in a level's end-of-race camera list.
struct CamDemoShot
{
	s16 mode;
	SVec3 pos;
};

// Trackside shots, placed at race start on levels without their own.
struct CamDemoShots
{
	struct CamDemoShot shots[CAM_DEMO_SHOT_MAX];
	int count;
	u8 shotAtCheckpoint[CAM_DEMO_CHECKPOINT_MAX];
};

struct CamDemoCamera
{
	bool active[len(((struct GameTracker *)0)->cameraDC)];
	bool titleDemo;
	bool usesLevelCameras;
	union
	{
		struct CamDemoShots shots;
		// Offsets in s16 units from the level camera list. Zero is unresolved, negative is absent.
		s32 offsets[CAM_DEMO_CHECKPOINT_MAX + 1];
	};
};

#endif
