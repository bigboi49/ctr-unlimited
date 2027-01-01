#include <shared/ctr_test.h>
#include <common.h>
#include "platform/custom-tracks/native_track_environment.c"
#include "platform/graphics/native_scenery.c"

NativeConfig g_config;
struct sData sdata_static;
void Platform_SceneryCheckpoint(void) {}
static int packets;
static bool presentation;
static u32 generation=100;
bool NativePresentation_Active(void) { return presentation; }
u32 NativePresentation_Generation(void) { return generation; }
static bool linkPackets;
void AddPrim(void *ot, void *primitive)
{
    (void)primitive;
    packets++;
    if (linkPackets) { CTR_GPU_WriteTagWord(ot,packets); }
}

static int shadeCalls;
static u32 testShade(u32 color, s16 alpha)
{
    shadeCalls++;
    return color - alpha;
}

int main(void)
{
    const struct NativeSkyBlend clearEnvironment={.tint=0xffffff};
    CTR_TEST_SECTION("near clipping preserves visible portions of large floors");
    SceneryVertex input[3] = {{-4,0,0,0,0,0,0,0},{4,0,32,100,0,100,0,0},{0,4,32,0,100,0,100,0}}, clipped[4];
    int count = Scenery_ClipNear(input, clipped, 16);
    CTR_TEST_CHECK_EQ(count,4,"one corner behind the camera produces a visible quad");
    int intersections = 0;
    for (int i=0;i<count;i++)
    {
        CTR_TEST_CHECK(clipped[i].z>=16,"clipped vertices stay in front of the near plane");
        if (clipped[i].z==16)
        {
            intersections++;
            CTR_TEST_CHECK(clipped[i].u+clipped[i].v==50 && clipped[i].r+clipped[i].g==50,
                           "UV and colour interpolate at the crossing");
        }
    }
    CTR_TEST_CHECK_EQ(intersections,2,"both crossing edges are clipped");
    input[1].z = input[2].z = -1;
    CTR_TEST_CHECK_EQ(Scenery_ClipNear(input,clipped,16),0,"geometry fully behind the camera emits nothing");

    CTR_TEST_SECTION("static stream projection preserves texture, depth and reuse");
    struct ModelHeader model = {0}; model.flags = NATIVE_MODEL_WORLD_SCENERY;
    struct TestFrame { struct ModelFrame frame; u8 vertices[9]; } frame = {0};
    frame.frame.vertexOffset = offsetof(struct TestFrame,vertices);
    const u8 xyz[9] = {0,0,0, 10,0,0, 0,0,10}; memcpy(frame.vertices,xyz,sizeof(xyz));
    u32 commands[] = {1,0x80400001,0x00410001,0x00420001,0x84400001,0x04410001,0x04420001,0xffffffff};
    u32 colors[128] = {0x00806040};
    u32 layout[] = {0x12340000,0x806000ff,0x0000ff00};
    struct TextureLayout *textures[] = {(struct TextureLayout *)layout};
    struct PushBuffer pb = {0}; u32 ot[1024]={0}; pb.ptrOT=ot; pb.rect.w=512; pb.rect.h=216; pb.distanceToScreen_PREV=256;
    struct InstDrawPerPlayer draw = {0}; draw.mh=&model; draw.ptrCurrFrame=&frame.frame; draw.ptrCommandList=(u32)commands;
    draw.ptrTexLayout=textures; draw.ptrColorLayout=(u32)colors; draw.pushBuffer=&pb;
    draw.mvp.m[0][0]=draw.mvp.m[1][1]=draw.mvp.m[2][2]=4096; draw.mvp.t[2]=400; draw.depthOffset[0]=2;
    NativeSceneryPacket output[4]={0}; struct PrimMem memory={0}; memory.cursor=output; memory.guardEnd=output+4;
    g_config.pgxpMode=PGXP_MODE_PERSPECTIVE;
    CTR_TEST_CHECK(NativeScenery_Draw(&draw,&memory,&clearEnvironment,NULL),"the supported static stream uses native projection");
    CTR_TEST_CHECK_EQ(packets,2,"cached corners emit the second triangle");
    const GrVertex *saved=NativeScenery_GetTriangle(output[0].index)->vertices;
    CTR_TEST_CHECK(fabsf(saved[0].sceneryDepth-100)<.001f && fabsf(saved[1].x-281.6f)<.01f,"near projection normalizes depth and preserves subpixels");
    CTR_TEST_CHECK(saved[0].r==64 && saved[0].g==96 && saved[0].b==128 && saved[1].u==255,"packed colors and UVs survive submission");
    CTR_TEST_CHECK_EQ(getlen(&output[0]),2,"host packets retain registered OT links and an index");
    CTR_TEST_SECTION("shared projection keeps per-face paint separate");
    colors[1]=0x000000ff;
    commands[4] |= 1u<<9;
    packets=0; NativeScenery_EndFrame(); memory.cursor=output;
    CTR_TEST_CHECK(NativeScenery_Draw(&draw,&memory,&clearEnvironment,NULL),"two materials share the projected corner");
    const GrVertex *firstFace=NativeScenery_GetTriangle(0)->vertices;
    const GrVertex *otherFace=NativeScenery_GetTriangle(1)->vertices;
    CTR_TEST_CHECK(firstFace[0].x==otherFace[0].x && firstFace[0].r==64 && otherFace[0].r==255,
                   "a colour change on a shared position affects only its own face");
    commands[4] &= ~(1u<<9);
    CTR_TEST_SECTION("Animated water wraps inside its paired tile");
    layout[2]=0xed010000;
    NativeScenery_SetClock(1160,1);
    packets=0; NativeScenery_EndFrame(); memory.cursor=output;
    CTR_TEST_CHECK(NativeScenery_Draw(&draw,&memory,&clearEnvironment,NULL),"water uses the same static stream");
    saved=NativeScenery_GetTriangle(output[0].index)->vertices;
    CTR_TEST_CHECK(saved[0].u==10 && saved[0].v==5,"tile motion uses the game clock");
    NativeScenery_SetClock(0,1);
    CTR_TEST_SECTION("Spatial flame sheets wrap without sampling other atlas cells");
    layout[2]=0xec030000;
    layout[1]=0x8020000c;
    NativeScenery_SetClock(130,1);
    packets=0; NativeScenery_EndFrame(); memory.cursor=output;
    CTR_TEST_CHECK(NativeScenery_Draw(&draw,&memory,&clearEnvironment,NULL),"fire stream");
    saved=NativeScenery_GetTriangle(output[0].index)->vertices;
    CTR_TEST_CHECK(saved[0].u==8 && saved[0].v==8 && saved[1].u==20,"flame frame five uses the second row");
    layout[1]=0x806000ff;
    NativeScenery_SetClock(0,1);
    float before=s_effects[SCENE_ALTAR+1].b;
    NativeScenery_SetClock(0,2);
    CTR_TEST_CHECK(s_effects[SCENE_ALTAR+1].b>before && s_effects[SCENE_ALTAR+2].b==1,"only reached altars glow");
    layout[2]=0x0000ff00;
    CTR_TEST_SECTION("authored height fog interpolates per triangle corner");
    layout[2]=0xdf800000;
    const struct NativeSkyBlend localMist={.tint=0xffffff,.fog={200,300,0x304050}};
    packets=0; NativeScenery_EndFrame(); memory.cursor=output;
    CTR_TEST_CHECK(NativeScenery_Draw(&draw,&memory,&localMist,NULL),"local mist uses static stream");
    saved=NativeScenery_GetTriangle(output[0].index)->vertices;
    CTR_TEST_CHECK(saved[0].fogRGBA==0 && saved[1].fogRGBA==0x88304050 && saved[2].fogRGBA==0xff304050,
                   "local mist fades from clear to full coverage");
    layout[2]=0x0000ff00;
    CTR_TEST_SECTION("distance fog retains radial falloff after culling");
    struct NativeSkyBlend mist={.tint=0x8090ff,.fog={100,101,0x304050}};
    packets=0; NativeScenery_EndFrame(); memory.cursor=output;
    CTR_TEST_CHECK(NativeScenery_Draw(&draw,&memory,&mist,NULL),"fogged stream is supported");
    saved=NativeScenery_GetTriangle(output[0].index)->vertices;
    CTR_TEST_CHECK_EQ(saved[0].fogRGBA,0,"the vertex exactly at the start remains clear");
    CTR_TEST_CHECK_EQ(saved[1].fogRGBA,NativeTrackEnvironment_Fog(&mist,hypotf(10,100)),
                      "off-axis depth uses the original radial fog ramp");
    CTR_TEST_CHECK_EQ(saved[0].b,128*128/255,"non-white tint is retained");
    CTR_TEST_SECTION("Packed faces reuse only position-dependent fog");
    u32 secondLayout[]={0x98760203,0x80600012,0x0000ff00};
    struct TextureLayout *twoTextures[]={textures[0],(struct TextureLayout *)secondLayout};
    draw.ptrTexLayout=twoTextures;
    layout[2]=0xd00f0000;
    commands[4]=0x84400202;
    packets=0; NativeScenery_EndFrame(); memory.cursor=output;
    CTR_TEST_CHECK(NativeScenery_Draw(&draw,&memory,&mist,NULL) && packets==2,"mixed mist and clear faces");
    firstFace=NativeScenery_GetTriangle(0)->vertices;
    otherFace=NativeScenery_GetTriangle(1)->vertices;
    CTR_TEST_CHECK(firstFace[0].fogRGBA==0xff304050 && otherFace[0].fogRGBA==0,
                   "height fog belongs only to the face that authored it");
    CTR_TEST_CHECK(otherFace[1].fogRGBA!=0 && firstFace[1].fogRGBA==otherFace[1].fogRGBA &&
                   otherFace[0].r==255 && otherFace[0].a==255 && otherFace[0].u==3 && otherFace[0].v==2,
                   "shared distance fog retains per-face tint, alpha and UV");
    CTR_TEST_CHECK(otherFace[0].tcx==0 && otherFace[0].tcy==0 && otherFace[0].dither==0 &&
                   otherFace[0].bright==2 && (u16)otherFace[0].clut==0x9876,
                   "a recycled triangle has clean texture state");
    draw.ptrTexLayout=textures;
    layout[2]=0x0000ff00;
    commands[4]=0x84400001;

    CTR_TEST_SECTION("A slot overwritten inside one face preserves earlier positions");
    u32 rewrite[]={1,0x80400001,0x00400001,0x00400001,0xffffffff};
    draw.ptrCommandList=(u32)rewrite;
    packets=0; NativeScenery_EndFrame(); memory.cursor=output;
    CTR_TEST_CHECK(NativeScenery_Draw(&draw,&memory,&mist,NULL) && packets==1,"repeated destination slot");
    saved=NativeScenery_GetTriangle(0)->vertices;
    CTR_TEST_CHECK(saved[0].x==256 && saved[1].x>256 && saved[2].y>108 &&
                   saved[0].fogRGBA==0 && saved[1].fogRGBA!=0 && saved[2].fogRGBA==0,
                   "position and fog follow each write in command order");
    draw.ptrCommandList=(u32)commands;

    pb.rect.w=256; pb.rect.h=108; pb.distanceToScreen_PREV=128;
    packets=0; NativeScenery_EndFrame(); memory.cursor=output;
    CTR_TEST_CHECK(NativeScenery_Draw(&draw,&memory,&clearEnvironment,NULL) && fabsf(saved[1].x-140.8f)<.01f && saved[0].y==54,
                   "a smaller viewport uses its own projection and center");
    packets=0; NativeScenery_EndFrame(); memory.cursor=output; memory.guardEnd=output;
    CTR_TEST_CHECK(NativeScenery_Draw(&draw,&memory,&clearEnvironment,NULL) && packets==0,
                   "a full primitive arena emits nothing beyond its guard");
    memory.guardEnd=output+4;
    model.flags |= NATIVE_MODEL_TEXTURE_INDEX16;
    CTR_TEST_CHECK(!NativeScenery_Draw(&draw,&memory,&clearEnvironment,NULL),"extended character commands retain their own decoder");
    model.flags = NATIVE_MODEL_WORLD_SCENERY;
    commands[4] |= 0x10000000;
    packets=0; memory.cursor=output;
    CTR_TEST_CHECK(!NativeScenery_Draw(&draw,&memory,&clearEnvironment,NULL) && packets==0,"unsupported commands fall back before emitting any partial model");
    commands[4] &= ~0x10000000u;
    presentation=true;
    memory.cursor=output; NativeScenery_EndFrame();
    CTR_TEST_CHECK(NativeScenery_Draw(&draw,&memory,&clearEnvironment,NULL),"capture the chunk's previous projection");
    generation++;
    draw.depthOffset[0]=0;
    for (int i=0;i<3;i++) { draw.mvp.m[i][i]=1024; }
    draw.mvp.t[2]=100;
    memory.cursor=output; NativeScenery_EndFrame();
    CTR_TEST_CHECK(NativeScenery_Draw(&draw,&memory,&clearEnvironment,NULL),"the projection can cross a depth tier");
    saved=NativeScenery_GetTriangle(output[0].index)->vertices;
    CTR_TEST_CHECK(fabsf(saved[0].previousDepth-100)<.01f && fabsf(saved[0].previousW-saved[0].w)<.01f,
        "previous depth is normalized when near/far projection scaling changes");
    CTR_TEST_SECTION("static bounds preserve edge visibility and near-plane crossings");
    SceneryBounds box;
    Scenery_Measure(&box,&frame.frame,commands+1,6);
    SceneryBounds gridBox = {0};
    SceneryGrid cameraGrid = {.base = {-180, 0, 100}, .view = {{1,0,0},{0,1,0},{0,0,1}}};
    CTR_TEST_CHECK(Scenery_GridOutside(&gridBox,&cameraGrid,&pb,0)==SCENE_LEFT,"grid behind left plane");
    gridBox.gridMax[0]=12;
    CTR_TEST_CHECK(!Scenery_GridOutside(&gridBox,&cameraGrid,&pb,0),"retain grid crossing left edge");
    cameraGrid.base.z=-100;
    CTR_TEST_CHECK(Scenery_GridOutside(&gridBox,&cameraGrid,&pb,0)==SCENE_BEHIND,"grid behind near plane");
    cameraGrid.base.x=10;
    gridBox.gridMax[2]=18;
    CTR_TEST_CHECK(!Scenery_GridOutside(&gridBox,&cameraGrid,&pb,0),"retain partially clipped grid");
    MATRIX moved=draw.mvp;
    moved.t[0]=-200;
    CTR_TEST_CHECK(Scenery_Outside(&box,&moved,&pb,0)==SCENE_LEFT,"entire group is left of the viewport");
    moved.t[0]=-106;
    CTR_TEST_CHECK(!Scenery_Outside(&box,&moved,&pb,0),"partially visible group is retained");
    moved.t[0]=180; moved.t[2]=16;
    CTR_TEST_CHECK(!Scenery_Outside(&box,&moved,&pb,0),"near-plane intersection must be clipped normally");
    moved.t[2]=-100;
    CTR_TEST_CHECK(Scenery_Outside(&box,&moved,&pb,0)==SCENE_BEHIND,"behind camera rejection");
    draw.mvp.t[0]=-200;
    for (int i=0; i<3; i++)
    {
        generation++;
        if (i==2) { draw.mvp.t[0]=0; }
        packets=0; memory.cursor=output; NativeScenery_EndFrame();
        CTR_TEST_CHECK(NativeScenery_Draw(&draw,&memory,&clearEnvironment,NULL),"static stream handled");
        CTR_TEST_CHECK_EQ(packets,i==1 ? 0 : 2,"edge exit and re-entry preserve both projections");
    }
    saved=NativeScenery_GetTriangle(output[0].index)->vertices;
    CTR_TEST_CHECK(saved[0].previousX<0 && saved[0].x>0,"re-entering vertices use the skipped frame matrix");
    CTR_TEST_SECTION("leaving scenery stays until it exits the intermediate image");
    const SceneryVertex edge[3] = {
        {.x=-105,.y=0,.z=100,.previousX=-90,.previousY=0,.previousZ=100},
        {.x=-108,.y=5,.z=100,.previousX=-93,.previousY=5,.previousZ=100},
        {.x=-110,.y=-5,.z=100,.previousX=-95,.previousY=-5,.previousZ=100}};
    packets=0; memory.cursor=output; NativeScenery_EndFrame();
    CTR_TEST_CHECK(Scenery_Emit(&draw,&memory,&edge[0],&edge[1],&edge[2],textures[0],&pb,&clearEnvironment) && packets==1,
        "a scenery triangle offscreen now still emits when its previous projection is visible");
    presentation=false; packets=0; memory.cursor=output; NativeScenery_EndFrame();
    CTR_TEST_CHECK(Scenery_Emit(&draw,&memory,&edge[0],&edge[1],&edge[2],textures[0],&pb,&clearEnvironment) && packets==0,
        "without interpolation the same offscreen triangle is culled");
    NativeScenery_EndFrame();
    CTR_TEST_CHECK(NativeScenery_GetTriangle(0)==NULL,"packet indices retire after their frame is consumed");
    CTR_TEST_SECTION("shared terrain is watertight across origins and depth tiers");
    struct Instance tile={0};
    model.scale.x=model.scale.y=model.scale.z=32512;
    pb.matrix_ViewProj.m[0][0]=pb.matrix_ViewProj.m[1][1]=pb.matrix_ViewProj.m[2][2]=4096;
    pb.matrix_ViewProj.m[0][2]=123;
    pb.pos.x=-18;
    tile.matrix.t[2]=127;
    frame.frame.pos.y=1;
    draw.depthOffset[0]=2;
    draw.m3x3.m[0][0]=draw.m3x3.m[1][1]=draw.m3x3.m[2][2]=32512;
    packets=0; memory.cursor=output; NativeScenery_EndFrame();
    CTR_TEST_CHECK(NativeScenery_Draw(&draw,&memory,&clearEnvironment,&tile) && packets==2,"near tile emitted");
    const GrVertex close=NativeScenery_GetTriangle(output[0].index)->vertices[0];
    tile.matrix.t[0]=127; frame.frame.pos.x=-16;
    tile.matrix.t[1]=-127; frame.frame.pos.y=17;
    draw.depthOffset[0]=0;
    draw.m3x3.m[0][0]=draw.m3x3.m[1][1]=draw.m3x3.m[2][2]=8128;
    packets=0; memory.cursor=output; NativeScenery_EndFrame();
    CTR_TEST_CHECK(NativeScenery_Draw(&draw,&memory,&clearEnvironment,&tile) && packets==2,"far tile emitted");
    const GrVertex distant=NativeScenery_GetTriangle(output[0].index)->vertices[0];
    CTR_TEST_CHECK(close.x==distant.x && close.y==distant.y && close.y==62 &&
                   close.sceneryDepth==127 && distant.sceneryDepth==127,"odd Y and fractional X agree exactly");
    frame.frame.pos.x=frame.frame.pos.y=0;
    model.scale.x=model.scale.y=model.scale.z=0;

    CTR_TEST_SECTION("Custom racers keep their own depth and texture addressing");
    model.flags=NATIVE_MODEL_TEXTURE_INDEX16;
    draw.otRangeNormal=(int)(uintptr_t)ot;
    draw.depthOffset[0]=0; draw.depthOffset[1]=15;
    struct TextureLayout *extended[513]={0};
    extended[512]=(struct TextureLayout *)layout;
    draw.ptrTexLayout=extended;
    for (int i=1;i<=6;i++) { commands[i]|=512; }
    packets=0; memory.cursor=output; presentation=true; generation++;
    CTR_TEST_CHECK(NativeScenery_DrawRacer(&draw,&memory,&clearEnvironment,NULL,NULL) && packets==2,
        "16-bit indices beyond the world texture range retain shared corners");
    const NativeSceneryTriangle *racer=NativeScenery_GetTriangle(output[0].index);
    CTR_TEST_CHECK(racer && racer->racer && racer->vertices[1].u==255 && racer->vertices[0].r==64,
        "racer UVs and palette remain independent of scenery depth writes");
    generation++; draw.mvp.t[0]+=10; memory.cursor=output; NativeScenery_EndFrame();
    CTR_TEST_CHECK(NativeScenery_DrawRacer(&draw,&memory,&clearEnvironment,NULL,NULL),"project second racer pose");
    saved=NativeScenery_GetTriangle(output[0].index)->vertices;
    CTR_TEST_CHECK(fabsf(saved[0].previousX-128)<.01f && saved[0].x>140, "interpolation keeps the prior racer position");
    const u8 omitFirst[6]={0,0,1,0,0,0};
    packets=0; memory.cursor=output; NativeScenery_EndFrame();
    CTR_TEST_CHECK(NativeScenery_DrawRacer(&draw,&memory,&clearEnvironment,NULL,omitFirst) && packets==1,
        "suppressing a relocated exhaust still feeds the following shared vertices");
    packets=0; memory.cursor=output; NativeScenery_EndFrame();
    CTR_TEST_CHECK(NativeScenery_DrawRacer(&draw,&memory,&clearEnvironment,NULL,NULL) && packets==2,
        "a second draw of the original asset retains every face");
    draw.alphaScale=1; packets=0;
    CTR_TEST_CHECK(!NativeScenery_DrawRacer(&draw,&memory,&clearEnvironment,NULL,NULL) && !packets,"faded racers require a shader");
    memory.cursor=output;
    CTR_TEST_CHECK(NativeScenery_DrawRacer(&draw,&memory,&clearEnvironment,testShade,NULL) && shadeCalls==1 &&
        NativeScenery_GetTriangle(output[0].index)->vertices[0].r==63, "depth cue once per racer");
    NativeScenery_EndFrame();
    CTR_TEST_SECTION("One packet per uninterrupted opaque depth run");
    linkPackets=true; presentation=false; model.flags=NATIVE_MODEL_WORLD_SCENERY;
    draw.ptrTexLayout=textures; draw.alphaScale=0; draw.mvp.t[0]=0;
    packets=0; memory.cursor=output;
    CTR_TEST_CHECK(NativeScenery_Draw(&draw,&memory,&clearEnvironment,NULL) && packets==1,
        "same-bin triangles use one link");
    CTR_TEST_CHECK(output[0].index==1 && NativeScenery_GetTriangle(1)->nextInBatch==1,
        "batch prepends just like the ordering table");
    memset(ot,0,sizeof(ot));
    CTR_TEST_CHECK(NativeScenery_Draw(&draw,&memory,&clearEnvironment,NULL) && packets==2 && output[1].index==3,
        "a changed OT head forces another packet");
    NativeScenery_EndFrame();
    layout[1]=0x802000ff;
    packets=0; memory.cursor=output;
    CTR_TEST_CHECK(NativeScenery_Draw(&draw,&memory,&clearEnvironment,NULL) && packets==1 &&
                   NativeScenery_GetTriangle(1)->semiTrans && NativeScenery_GetTriangle(1)->nextInBatch==1,
                   "blended geometry retains order in a shared packet");
    layout[1]=0x806000ff;
    NativeScenery_EndFrame();
    CTR_TEST_SECTION("Orthographic coloured mesh preview");
    const NativeFlatFace faces[]={
        {{0,0,0, 16,0,0, 0,16,0},{255,195,75}},
        {{0,0,16, 16,0,16, 0,16,16},{95,121,178}}
    };
    const NativeFlatView view={.x=36,.y=78,.right={.5f,0,0},.down={0,-.35f,0},.toward={0,0,.1f}};
    packets=0; memory.cursor=output;
    CTR_TEST_CHECK(NativeScenery_DrawFlat(faces,2,&view,&memory,ot) && packets==1 &&
                   output[0].code==((u32)NATIVE_FLAT_PACKET<<24) && output[0].index==1,
                   "one registered packet submits two painted faces");
    const GrVertex *farFace=NativeScenery_GetTriangle(0)->vertices;
    const GrVertex *nearFace=NativeScenery_GetTriangle(1)->vertices;
    CTR_TEST_CHECK(nearFace[1].x==36.5f && fabsf(farFace[2].y-77.65f)<.001f &&
                   nearFace[0].sceneryDepth<farFace[0].sceneryDepth && !nearFace[0].w &&
                   nearFace[1].r==95 && farFace[0].b==75 && nearFace[0].bright==1,
                   "orthographic projection keeps subpixel positions, depth and face colours");
    memory.guardEnd=memory.cursor;
    CTR_TEST_CHECK(!NativeScenery_DrawFlat(faces,2,&view,&memory,ot) && packets==1 &&
                   !NativeScenery_GetTriangle(2),"insufficient packet space leaves the pool unchanged");
    NativeScenery_EndFrame();
    CTR_TEST_CHECK(!NativeScenery_GetTriangle(0),"the next frame cannot reuse old mesh indices");
    CTR_TEST_SECTION("Persistent indexed surfaces and camera updates");
    NativeScenery_SetMeshCapacity(24,24);
    SceneryHistory h={.generation=10};
    const u32 cmd[]={0x80400001,0x00410001,0x00420001,0x84400001,0x04410001,0x04420001};
    u32 paint[128]={0x00b08020};
    struct TextureLayout surface={.u0=3,.v0=4};
    struct TextureLayout *set[]={&surface};
    struct InstDrawPerPlayer modelDraw={.ptrTexLayout=set};
    u32 mesh=Scenery_MeshRange(&h,6,&modelDraw,cmd,paint);
    CTR_TEST_CHECK(mesh==1 && s_mesh.count==6 && s_mesh.corners[3].indexUV==0x403 &&
                   s_mesh.corners[5].indexUV>>16==2,"retained topology references shared positions");
    h.generation++;
    s_mesh.pointCount=9;
    CTR_TEST_CHECK(Scenery_MeshRange(&h,6,&modelDraw,cmd,paint)==mesh && s_mesh.count==6 &&
                   !s_mesh.pointCount,"camera update retains attributes and starts fresh points");
    s_mesh.pointCount=20;
    CTR_TEST_CHECK(!Scenery_MeshRange(&h,6,&modelDraw,cmd,paint),"capacity keeps the ordinary path available");
    const u32 epoch=s_mesh.epoch;
    h.generation+=3;
    surface.u0=17;
    CTR_TEST_CHECK(Scenery_MeshRange(&h,6,&modelDraw,cmd,paint)==1 && s_mesh.epoch!=epoch &&
                   s_mesh.corners[0].indexUV==0x411,"a gap in updates reloads the retained surface");
    NativeScenery_SetMeshCapacity(0,0);
    CTR_TEST_CHECK(!s_mesh.points && !s_mesh.corners && !Scenery_MeshRange(&h,6,&modelDraw,cmd,paint),
                   "release and unsupported devices return to full vertices");
    return CtrTest_Summary();
}
