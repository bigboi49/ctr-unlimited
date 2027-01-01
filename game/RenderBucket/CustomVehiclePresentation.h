#ifndef CUSTOM_VEHICLE_PRESENTATION_H
#define CUSTOM_VEHICLE_PRESENTATION_H
#include <stdbool.h>
#include <common.h>

bool CustomVehiclePresentation_IsModel(const struct ModelHeader *model);
void CustomVehiclePresentation_AdjustExhaust(const struct Instance *instance, int *height, int *rear);
bool CustomVehiclePresentation_Select(const struct ModelHeader *model, const struct Instance *instance,
                                     const struct GameTracker *game, u32 generation,
                                     struct ModelAnim **animation, int *frame);
#endif
