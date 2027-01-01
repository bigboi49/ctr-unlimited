#include "CustomVehiclePresentation.h"
#include <platform/native_model_textures.h>
#include <stdint.h>
#include <string.h>

enum { VEHICLE_SPIN_STEPS = 16, VEHICLE_DISTANCE_MASK = 4095 };
static const int s_vehiclePoseCounts[] = {21, 7, 15, 4};
static const char s_vehicleClipNames[4][16] = {"vehicle_turn", "vehicle_reverse", "vehicle_bump", "vehicle_jump"};

/* Visual state only: no Driver fields, collision shapes, reserves or controls
 * are changed. One bounded cache per admitted racer; split-screen views share
 * its phase. Level time/generation/instance changes discard stale presentation.
 * Do not use distanceDriven: retail stops that statistics counter at ten minutes. */
static struct
{
    const struct Driver *driver;
    const struct Instance *instance;
    u32 generation, time, distance;
} s_vehicleWheels[sizeof(((struct GameTracker *)0)->drivers) / sizeof(((struct GameTracker *)0)->drivers[0])];

bool CustomVehiclePresentation_IsModel(const struct ModelHeader *model)
{
    return model != NULL && (model->flags & NATIVE_MODEL_TEXTURE_INDEX16) != 0 &&
           model->numAnimations > 4 && model->ptrAnimations != NULL && model->ptrAnimations[4] != NULL &&
           memcmp(model->ptrAnimations[4]->name, s_vehicleClipNames[0], 16) == 0;
}

void CustomVehiclePresentation_AdjustExhaust(const struct Instance *instance, int *height, int *rear)
{
    if (instance == NULL || instance->model == NULL || height == NULL || rear == NULL ||
        !CustomVehiclePresentation_IsModel(instance->model->headers))
    {
        return;
    }
    /* Full-car adapters normalize to a 2.2 m body. Existing lateral emitters
     * stay paired; place their origins 0.112 m high and 1.088 m behind centre. */
    enum { EXHAUST_HEIGHT_NUMERATOR = 7, EXHAUST_REAR_NUMERATOR = -17 };
    *height = instance->scale.y * EXHAUST_HEIGHT_NUMERATOR / 16;
    *rear = instance->scale.z * EXHAUST_REAR_NUMERATOR / 4;
}

bool CustomVehiclePresentation_Select(const struct ModelHeader *model, const struct Instance *instance,
                                     const struct GameTracker *game, u32 generation,
                                     struct ModelAnim **animation, int *frame)
{
    if (!CustomVehiclePresentation_IsModel(model) || model->numAnimations != 8 || instance == NULL ||
        animation == NULL || frame == NULL || instance->animIndex < 0 || instance->animIndex >= 4)
    {
        return false;
    }
    int slot = instance->animIndex;
    struct ModelAnim *base = model->ptrAnimations[slot];
    struct ModelAnim *grid = model->ptrAnimations[slot + 4];
    if (base == NULL || grid == NULL || base->numFrames != s_vehiclePoseCounts[slot] ||
        grid->numFrames != s_vehiclePoseCounts[slot] * VEHICLE_SPIN_STEPS || grid->frameSize <= 0 ||
        memcmp(grid->name, s_vehicleClipNames[slot], 16) != 0)
    {
        return false;
    }

    int pose = slot == 0 ? s_vehiclePoseCounts[0] / 2 : instance->animFrame;
    if (pose < 0) { pose = 0; }
    if (pose >= s_vehiclePoseCounts[slot]) { pose = s_vehiclePoseCounts[slot] - 1; }
    u32 spin = 0;
    if (game != NULL)
    {
        for (unsigned i = 0; i < sizeof(s_vehicleWheels) / sizeof(s_vehicleWheels[0]); ++i)
        {
            const struct Driver *driver = game->drivers[i];
            if (driver == NULL || driver->instSelf != instance) { continue; }
            u32 time = (u32)game->msInThisLEV;
            u32 delta = time - s_vehicleWheels[i].time;
            if (s_vehicleWheels[i].driver != driver || s_vehicleWheels[i].instance != instance ||
                s_vehicleWheels[i].generation != generation || delta > 128)
            {
                s_vehicleWheels[i].driver = driver;
                s_vehicleWheels[i].instance = instance;
                s_vehicleWheels[i].generation = generation;
                s_vehicleWheels[i].distance = 0;
            }
            else if (delta != 0)
            {
                int64_t distance = (int64_t)driver->speedApprox * delta / 256;
                s_vehicleWheels[i].distance = (s_vehicleWheels[i].distance + (u32)distance) & VEHICLE_DISTANCE_MASK;
            }
            s_vehicleWheels[i].time = time;
            spin = s_vehicleWheels[i].distance >> 8;
            if (slot == 0)
            {
                int steering = driver->wheelRotation;
                if (steering < -64) { steering = -64; }
                if (steering > 64) { steering = 64; }
                pose = (steering + 64) * (s_vehiclePoseCounts[0] - 1) / 128;
            }
            break;
        }
    }
    *animation = grid;
    *frame = pose * VEHICLE_SPIN_STEPS + (int)spin;
    return true;
}
