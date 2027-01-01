#ifndef CTR_NATIVE_RACER_PROFILES_H
#define CTR_NATIVE_RACER_PROFILES_H
#include <game/players/RacerProfiles.h>

uint32_t NativeRacers_Seed(void);
// A missing file represents a fresh install. A damaged or newer file is read-only.
bool NativeRacers_Load(const char *path, RacerBook *book, uint32_t *revision);
bool NativeRacers_Save(const char *path, const RacerBook *book, uint32_t *revision);
#endif
