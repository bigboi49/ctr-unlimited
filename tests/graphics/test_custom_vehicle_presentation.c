#include <common.h>
#include <platform/native_model_textures.h>
#include "../shared/ctr_test.h"
#include "../../game/RenderBucket/CustomVehiclePresentation.c"
#include <string.h>

int main(void)
{
    struct ModelAnim clips[8] = {0};
    struct ModelAnim *pointers[8];
    for (int i = 0; i < 8; ++i) { pointers[i] = &clips[i]; }
    const int counts[] = {21,7,15,4};
    const char *names[] = {"vehicle_turn","vehicle_reverse","vehicle_bump","vehicle_jump"};
    for (int i = 0; i < 4; ++i)
    {
        clips[i].numFrames = (u16)counts[i];
        clips[i+4].numFrames = (u16)(counts[i]*16);
        clips[i+4].frameSize = 40;
        strcpy(clips[i+4].name,names[i]);
    }
    struct ModelHeader model = {.flags=NATIVE_MODEL_TEXTURE_INDEX16,.numAnimations=8,.ptrAnimations=pointers};
    struct Instance instance = {.animIndex=0,.animFrame=10};
    static struct GameTracker game;
    struct Driver driver = {.instSelf=&instance,.speedApprox=4096};
    game.drivers[0]=&driver;
    struct ModelAnim *selected=NULL;
    int frame=-1;
    CTR_TEST_SECTION("car visual frame selection");
    CTR_TEST_CHECK(CustomVehiclePresentation_Select(&model,&instance,&game,1,&selected,&frame) && selected==&clips[4] && frame==160,"a stationary centred car keeps its straight wheel pose");
    game.msInThisLEV=32;
    CTR_TEST_CHECK(CustomVehiclePresentation_Select(&model,&instance,&game,1,&selected,&frame) && frame==162,"wheel spin advances with player-physics speed and elapsed time");
    CTR_TEST_CHECK(CustomVehiclePresentation_Select(&model,&instance,&game,1,&selected,&frame) && frame==162,"a second viewport cannot advance the wheels twice");
    driver.wheelRotation=64;
    CTR_TEST_CHECK(CustomVehiclePresentation_Select(&model,&instance,&game,1,&selected,&frame) && frame==322,"front wheel steering is independent of wheel spin");
    driver.speedApprox=-4096;game.msInThisLEV=64;
    CTR_TEST_CHECK(CustomVehiclePresentation_Select(&model,&instance,&game,1,&selected,&frame) && frame==320,"reversing reverses the wheels");
    driver.speedApprox=0;game.msInThisLEV=96;
    CTR_TEST_CHECK(CustomVehiclePresentation_Select(&model,&instance,&game,1,&selected,&frame) && frame==320,"a stopped car does not spin its wheels");
    instance.animIndex=3;instance.animFrame=3;
    CTR_TEST_CHECK(CustomVehiclePresentation_Select(&model,&instance,&game,1,&selected,&frame) && selected==&clips[7] && frame==48,"jump reactions use their own four-pose grid");
    CTR_TEST_CHECK(driver.speedApprox==0 && driver.wheelRotation==64 && instance.animIndex==3 && instance.animFrame==3,"choosing a visual frame leaves driving and animation state untouched");
    game.msInThisLEV=700000;driver.speedApprox=4096;
    CustomVehiclePresentation_Select(&model,&instance,&game,1,&selected,&frame);
    game.msInThisLEV+=32;
    CTR_TEST_CHECK(CustomVehiclePresentation_Select(&model,&instance,&game,1,&selected,&frame) && frame==50,"wheel animation continues beyond the retail ten-minute statistics limit");
    CTR_TEST_CHECK(CustomVehiclePresentation_Select(&model,&instance,&game,2,&selected,&frame) && frame==48,"a restored presentation generation discards stale wheel history");
    clips[7].numFrames=63;
    CTR_TEST_CHECK(!CustomVehiclePresentation_Select(&model,&instance,&game,2,&selected,&frame),"a truncated grid falls back without reading an invalid frame");
    model.flags=0;
    CTR_TEST_CHECK(!CustomVehiclePresentation_IsModel(&model),"retail models cannot enter the custom-car path");
    struct Model modelGroup = {.headers=&model};
    instance.model=&modelGroup;instance.scale.y=instance.scale.z=4096;
    int height=14336,rear=-14336;
    CustomVehiclePresentation_AdjustExhaust(&instance,&height,&rear);
    CTR_TEST_CHECK(height==14336 && rear==-14336,"ordinary kart exhaust sockets remain untouched");
    model.flags=NATIVE_MODEL_TEXTURE_INDEX16;
    CustomVehiclePresentation_AdjustExhaust(&instance,&height,&rear);
    CTR_TEST_CHECK(height==1792 && rear==-17408,"full-car exhaust sits low behind the bumper");
    instance.animIndex=0;instance.animFrame=0;
    CTR_TEST_CHECK(CustomVehiclePresentation_Select(&model,&instance,NULL,2,&selected,&frame) && frame==160,"menu previews keep the front wheels straight without a driver");
    return CtrTest_Summary();
}
