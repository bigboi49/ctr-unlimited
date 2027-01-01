#include <shared/ctr_test.h>
#include <platform/custom-tracks/native_track_validate.c>
#include <platform/custom-tracks/native_track_hazards.c>
#include <platform/custom-tracks/native_track_environment.c>
#include <string.h>

static void Write32(unsigned char *p, uint32_t value)
{
	p[0] = (unsigned char)value;
	p[1] = (unsigned char)(value >> 8);
	p[2] = (unsigned char)(value >> 16);
	p[3] = (unsigned char)(value >> 24);
}

int main(void)
{
	CTR_TEST_SECTION("Per-view sky zones");
    struct { struct NativeTrackEnvironment header; struct NativeSkyZone zone; } env = {0};
    memcpy(env.header.magic, "CTRENV01", 8);
    env.header.bytes = sizeof(env); env.header.count = 1;
    env.zone = (struct NativeSkyZone){0,0,1,0,100,100,20,0x110703,0x302020};
    CTR_TEST_CHECK(NativeTrackEnvironment_Validate(&env,sizeof(env)), "valid sky zone");
    CTR_TEST_CHECK(!NativeTrackEnvironment_Validate(&env,sizeof(env)-1), "truncated zone rejected");
    CTR_TEST_CHECK(NativeTrackEnvironment_At(&env.header,0,0).weight == 4096, "night at centre");
    CTR_TEST_CHECK(NativeTrackEnvironment_At(&env.header,101,0).weight == 0, "day outside");
    CTR_TEST_CHECK(NativeTrackEnvironment_At(&env.header,90,0).weight == 2048, "smooth midpoint");
    CTR_TEST_CHECK(NativeTrackEnvironment_At(NULL,0,0).weight == 0, "other tracks unchanged");
    env.zone.fade = NAN;
    CTR_TEST_CHECK(!NativeTrackEnvironment_Validate(&env,sizeof(env)), "nonfinite zone rejected");
    struct { struct NativeTrackEnvironment header; struct NativeEnvironmentFog fog; struct NativeSkyZoneV2 zone; } atmosphere = {0};
    memcpy(atmosphere.header.magic,"CTRENV02",8);
    atmosphere.header.bytes=sizeof(atmosphere); atmosphere.header.count=1;
    atmosphere.fog=(struct NativeEnvironmentFog){100,200,0x998877};
    atmosphere.zone=(struct NativeSkyZoneV2){{0,0,1,0,100,100,20,0x110703,0x302020},0x806040};
    CTR_TEST_CHECK(NativeTrackEnvironment_Validate(&atmosphere,sizeof(atmosphere)),"tint and fog extension accepted");
    struct NativeSkyBlend night=NativeTrackEnvironment_At(&atmosphere.header,0,0);
    struct NativeSkyBlend day=NativeTrackEnvironment_At(&atmosphere.header,101,0);
    CTR_TEST_CHECK(night.tint==0x806040 && day.tint==0xffffff,"night shades assets; day preserves their colours");
    CTR_TEST_CHECK(NativeTrackEnvironment_Fog(&day,100)==0,"nearby geometry stays clear");
    CTR_TEST_CHECK((NativeTrackEnvironment_Fog(&day,150)>>24)==127,"fog fades smoothly through distance");
    CTR_TEST_CHECK(NativeTrackEnvironment_Fog(&day,200)==0xff998877,"far fog reaches its authored colour");
    CTR_TEST_CHECK(NativeTrackEnvironment_Fog(&night,200)==0xff302020,"night fog follows the night horizon");
    CTR_TEST_CHECK(NativeTrackEnvironment_Tint(0x34ffffff,0x806040)==0x34806040,"tint preserves primitive opcode");
    atmosphere.fog.end=100;
    CTR_TEST_CHECK(!NativeTrackEnvironment_Validate(&atmosphere,sizeof(atmosphere)),"zero fog span rejected");
    atmosphere.fog.end=NAN;
    CTR_TEST_CHECK(!NativeTrackEnvironment_Validate(&atmosphere,sizeof(atmosphere)),"nonfinite fog rejected");
    CTR_TEST_SECTION("Camera-centred track sky with bounded host triangles");
    struct
    {
        struct NativeTrackEnvironment header;
        struct NativeEnvironmentFog fog;
        struct NativeSkyMesh mesh;
        struct NativeSkyTriangle face;
    } sky={0};
    memcpy(sky.header.magic,"CTRENV04",8);
    sky.header.bytes=sizeof(sky);
    sky.mesh.count=1;
    sky.face.tpage=0x8060;
    sky.face.orbitSeconds=95;
    sky.face.vertex[0].x=14000;
    sky.face.vertex[1].y=14000;
    sky.face.vertex[2].z=14000;
    CTR_TEST_CHECK(NativeTrackEnvironment_Validate(&sky,sizeof(sky)), "single sky layer");
    CTR_TEST_CHECK(NativeTrackEnvironment_Backdrop(&sky.header)==&sky.mesh, "sky mesh follows fog");
    CTR_TEST_CHECK(!NativeTrackEnvironment_Backdrop(&atmosphere.header), "ordinary fog has no sky mesh");
    CTR_TEST_CHECK(!NativeTrackEnvironment_Validate(&sky,sizeof(sky)-1), "truncated sky");
    sky.mesh.count++;
    CTR_TEST_CHECK(!NativeTrackEnvironment_Validate(&sky,sizeof(sky)), "oversized sky");
    sky.mesh.count=1;
    sky.face.tpage=0;
    CTR_TEST_CHECK(!NativeTrackEnvironment_Validate(&sky,sizeof(sky)), "non-host atlas");
    sky.face.tpage=0x8060;
    sky.face.orbitSeconds=-1;
    CTR_TEST_CHECK(!NativeTrackEnvironment_Validate(&sky,sizeof(sky)), "excessive rotation");
    sky.face.orbitSeconds=0;
    sky.mesh.panelBytes=4;
    CTR_TEST_CHECK(!NativeTrackEnvironment_Validate(&sky,sizeof(sky)), "missing sky occlusion panels");
    CTR_TEST_SECTION("Camera occlusion only rejects boxes behind solid panels");
    struct
    {
        struct NativeTrackEnvironment header;
        struct NativeEnvironmentFog fog;
        struct NativeTrackPanels table;
        struct NativeTrackPanel screen;
        struct NativeTrackBounds boxes[3];
    } structure={0};
    memcpy(structure.header.magic,"CTRENV03",8);
    structure.header.bytes=sizeof(structure);
    structure.table=(struct NativeTrackPanels){1,3};
    structure.screen=(struct NativeTrackPanel){{0,0,0},{500,0,0},{0,500,0},15};
    structure.boxes[0]=(struct NativeTrackBounds){{-200,-200,300},{200,200,700}};
    structure.boxes[1]=(struct NativeTrackBounds){{100,100,300},{1200,300,420}};
    structure.boxes[2]=(struct NativeTrackBounds){{-100,-100,-15},{100,100,400}};
    CTR_TEST_CHECK(NativeTrackEnvironment_Validate(&structure,sizeof(structure)), "panel table is valid");
    CTR_TEST_CHECK(!NativeTrackEnvironment_Validate(&structure,sizeof(structure)-1),"truncated bound rejected");
    struct NativeOcclusionView view;
    const float eye[3]={0,0,-500}, priorEye[3]={2200,0,-500}, grazing[3]={0,0,0};
    NativeTrackEnvironment_View(&view,&structure.header,eye,NULL);
    CTR_TEST_CHECK(NativeTrackEnvironment_Hidden(&view,0),"wall hides entire distant box");
    CTR_TEST_CHECK(!NativeTrackEnvironment_Hidden(&view,1),"edge of doorway stays visible");
    CTR_TEST_CHECK(!NativeTrackEnvironment_Hidden(&view,2),"mesh touches the wall");
    CTR_TEST_CHECK(!NativeTrackEnvironment_Hidden(&view,3),"dynamic instances stay visible");
    NativeTrackEnvironment_View(&view,&structure.header,eye,priorEye);
    CTR_TEST_CHECK(!NativeTrackEnvironment_Hidden(&view,0),"prior camera sees around the wall");
    NativeTrackEnvironment_View(&view,&structure.header,grazing,NULL);
    CTR_TEST_CHECK(!NativeTrackEnvironment_Hidden(&view,0),"inside plane thickness stays visible");
    CTR_TEST_SECTION("Static scenery queue clipping and interpolated cameras");
    const int16_t rotation[3][3]={{4096,0,0},{0,4096,0},{0,0,4096}};
    const float rightEye[3]={1200,0,0}, farEye[3]={2000,0,0};
    structure.boxes[0]=(struct NativeTrackBounds){{1100,-30,400},{1300,50,700}};
    structure.boxes[1]=(struct NativeTrackBounds){{650,-30,400},{1300,50,700}};
    structure.boxes[2]=(struct NativeTrackBounds){{-100,-100,-300},{100,100,-100}};
    NativeTrackEnvironment_View(&view,&structure.header,grazing,NULL);
    NativeTrackEnvironment_SetClip(&view,0,grazing,rotation,512,240,256);
    CTR_TEST_CHECK(NativeTrackEnvironment_Hidden(&view,0),"entire group outside right edge is skipped");
    CTR_TEST_CHECK(!NativeTrackEnvironment_Hidden(&view,1),"box touching the visible region stays");
    CTR_TEST_CHECK(NativeTrackEnvironment_Hidden(&view,2),"behind the camera is skipped");
    CTR_TEST_CHECK(!NativeTrackEnvironment_Hidden(&view,3),"dynamic instances do not enter the clip test");
    NativeTrackEnvironment_View(&view,&structure.header,grazing,rightEye);
    NativeTrackEnvironment_SetClip(&view,0,grazing,rotation,512,240,256);
    NativeTrackEnvironment_SetClip(&view,1,rightEye,rotation,512,240,256);
    CTR_TEST_CHECK(!NativeTrackEnvironment_Hidden(&view,0),"visible in previous projection");
    NativeTrackEnvironment_SetClip(&view,1,farEye,rotation,512,240,256);
    CTR_TEST_CHECK(!NativeTrackEnvironment_Hidden(&view,0),"different clipped edges retain interpolation");
    NativeTrackEnvironment_SetClip(&view,1,grazing,rotation,512,240,256);
    CTR_TEST_CHECK(NativeTrackEnvironment_Hidden(&view,0),"both views clip the same edge");
    NativeTrackEnvironment_View(&view,&structure.header,grazing,NULL);
    NativeTrackEnvironment_SetClip(&view,0,grazing,rotation,0,0,0);
    CTR_TEST_CHECK(!NativeTrackEnvironment_Hidden(&view,0),"invalid clip projection keeps the group");
    structure.screen.v[0]=200;
    CTR_TEST_CHECK(!NativeTrackEnvironment_Validate(&structure,sizeof(structure)),"non-orthogonal panel rejected");
    CTR_TEST_SECTION("LEV pointer map");
	unsigned char lev[4 + NATIVE_TRACK_LEV_HEADER_MIN_BYTES + 8] = {0};
	unsigned char empty[8] = {0};
	CTR_TEST_CHECK(!NativeTrackValidate_Lev(empty, sizeof(empty)), "an empty payload with an empty map is rejected");
	Write32(lev, NATIVE_TRACK_LEV_HEADER_MIN_BYTES - 1);
	CTR_TEST_CHECK(!NativeTrackValidate_Lev(lev, sizeof(lev)), "a map overlapping the last byte of the level header is rejected");
	Write32(lev, NATIVE_TRACK_LEV_HEADER_MIN_BYTES);
	Write32(lev + 4, 4);
	Write32(lev + 4 + NATIVE_TRACK_LEV_HEADER_MIN_BYTES, 4);
	Write32(lev + 8 + NATIVE_TRACK_LEV_HEADER_MIN_BYTES, 0);
	CTR_TEST_CHECK(NativeTrackValidate_Lev(lev, sizeof(lev)), "a complete minimum header and bounded pointer map are accepted");
	Write32(lev + 8 + NATIVE_TRACK_LEV_HEADER_MIN_BYTES, NATIVE_TRACK_LEV_HEADER_MIN_BYTES);
	CTR_TEST_CHECK(!NativeTrackValidate_Lev(lev, sizeof(lev)), "a pointer slot outside the payload is rejected");
	Write32(lev + 8 + NATIVE_TRACK_LEV_HEADER_MIN_BYTES, 0);
	Write32(lev + 4, NATIVE_TRACK_LEV_HEADER_MIN_BYTES);
	CTR_TEST_CHECK(!NativeTrackValidate_Lev(lev, sizeof(lev)), "a relocated target outside the payload is rejected");
	Write32(lev + 4 + NATIVE_TRACK_LEV_HEADER_MIN_BYTES, 100);
	CTR_TEST_CHECK(!NativeTrackValidate_Lev(lev, sizeof(lev)), "a truncated map is rejected");

	CTR_TEST_SECTION("shared DRAM pointer map");
	unsigned char model[4 + 24 + 8] = {0};
	Write32(model, 24);
	Write32(model + 4 + 24, 4);
	Write32(model + 8 + 24, 20);
	Write32(model + 4 + 20, 4);
	CTR_TEST_CHECK(NativeDramValidate_PointerMap(model, sizeof(model), 24), "a model-sized payload can use the shared relocation check");
	CTR_TEST_CHECK(!NativeDramValidate_PointerMap(model, sizeof(model), 25), "each format can require its own minimum payload");
	Write32(model + 4 + 20, 24);
	CTR_TEST_CHECK(!NativeDramValidate_PointerMap(model, sizeof(model), 24), "a model pointer cannot target the relocation table");

	CTR_TEST_SECTION("VRM image bounds");
	unsigned char vrm[36] = {0};
	Write32(vrm, 0x20);
	Write32(vrm + 4, 24);
	vrm[8 + 16] = 2;
	vrm[8 + 18] = 1;
	CTR_TEST_CHECK(NativeTrackValidate_Vrm(vrm, sizeof(vrm)), "a bounded multi-image VRM is accepted");
	CTR_TEST_CHECK(!NativeTrackValidate_Vrm(vrm, 33), "a missing terminator is rejected");
	vrm[8 + 16] = 3;
	CTR_TEST_CHECK(!NativeTrackValidate_Vrm(vrm, sizeof(vrm)), "pixel data shorter than the rectangle is rejected");
	vrm[8 + 16] = 2;
	vrm[8 + 12] = 0xff;
	vrm[8 + 13] = 0x03;
	CTR_TEST_CHECK(!NativeTrackValidate_Vrm(vrm, sizeof(vrm)), "a rectangle beyond VRAM is rejected");
	return CtrTest_Summary();
}
