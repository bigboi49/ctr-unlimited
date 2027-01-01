#ifndef CTR_CAM_DEMO_CAMERA_H
#define CTR_CAM_DEMO_CAMERA_H

void CAM_ResetDemoCamera(void);
void CAM_PrepareDemoCamera(const struct Level *level);
bool CAM_HasDemoShots(void);
void CAM_UpdateDemoCamera(struct CameraDC *camera);
void CAM_EndDemoCamera(struct CameraDC *camera);
// Title screen demos on custom tracks without cameras of their own use the placed shots too.
bool CAM_FilmsDemoRace(void);
// False unless Director's Cut or a title demo uses placed shots. NULL keeps the current shot.
bool CAM_FindDemoCamera(const struct CameraDC *camera, s16 **shot);
void CAM_ApplyLevelVisibilityRules(const struct PushBuffer *pushBuffer, struct VisMem *visibility,
                                   const struct mesh_info *mesh, int playerIndex);

#endif
