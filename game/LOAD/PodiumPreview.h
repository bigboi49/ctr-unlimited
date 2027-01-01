#ifndef CTR_PODIUM_PREVIEW_H
#define CTR_PODIUM_PREVIEW_H
#include <character_reference.h>

// Owns the detached preview and its textures. No live race instances or menu
// viewports are borrowed. Time is in the game's 960 units per second.
struct PodiumPreview;
struct PodiumPreview *PodiumPreview_Load(struct CharacterReference racer, bool win);
void PodiumPreview_Free(struct PodiumPreview *actor);
void PodiumPreview_Draw(struct PodiumPreview *actor,int x,int floor,int width,int height,float yaw,int age);

#endif
