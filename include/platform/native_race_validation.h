#ifndef CTR_NATIVE_RACE_VALIDATION_H
#define CTR_NATIVE_RACE_VALIDATION_H
#include <stdbool.h>
struct GameTracker;
/* Opt-in runtime integration probe. True requests a clean exit after reporting. */
bool NativeRaceValidation_Tick(struct GameTracker *tracker);
bool NativePractice_Retrying(void);
#endif
