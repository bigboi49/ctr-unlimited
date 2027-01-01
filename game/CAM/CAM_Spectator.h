#ifndef CAM_SPECTATOR_H
#define CAM_SPECTATOR_H
#include <common.h>

enum SpectatorCommand
{
	SPECTATOR_TOGGLE,
	SPECTATOR_PREVIOUS,
	SPECTATOR_NEXT,
	SPECTATOR_AUTO,
	SPECTATOR_VIEW
};
enum SpectatorView
{
	SPECTATOR_CHASE,
	SPECTATOR_LEADERS,
	SPECTATOR_PACK,
	SPECTATOR_VIEW_COUNT
};
void CAM_Spectator_Reset(void);
bool CAM_Spectator_Command(enum SpectatorCommand command);
void CAM_Spectator_Update(struct CameraDC *camera);
struct Driver *CAM_Spectator_Target(void);
bool CAM_Spectator_Automatic(void);
enum SpectatorView CAM_Spectator_View(void);
const char *CAM_Spectator_ViewName(void);
int CAM_Spectator_GroupCount(void);
void CAM_Spectator_ApplyGroup(struct CameraDC *camera);
void CAM_Spectator_ApplyVisibility(struct CameraDC *camera, struct VisMem *visibility, struct Level *level);
void UI_Spectator_Draw(struct Driver *driver);
#endif
