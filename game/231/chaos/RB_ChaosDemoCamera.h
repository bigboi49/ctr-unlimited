#ifndef CTR_NATIVE_RB_CHAOS_DEMO_CAMERA_H
#define CTR_NATIVE_RB_CHAOS_DEMO_CAMERA_H

#include <stdbool.h>

struct CameraDC;
struct Level;

// Chooses the level's own cameras or places trackside ones. Runs once per race.
void Chaos_PrepareDemoCamera(const struct Level *level);
bool Chaos_HasDemoShots(void);
// Placed shots stand where the ground-level PVS was never meant to be seen from.
bool Chaos_ShowsPlacedShot(const struct CameraDC *camera);

#endif
