#include <shared/ctr_test.h>
#include <stdint.h>
#include <string.h>
#include <platform/native_model_textures.c>

static unsigned uploads, deletes;
static bool failUpload, smallAtlas;
uint32_t NativeRenderer_UploadModelTexture(const unsigned char *pixels, int width, int height)
{ (void)pixels; (void)width; (void)height; return failUpload ? 0 : ++uploads; }
uint32_t NativeRenderer_UploadModelPages(const unsigned char *const *p, int columns, int rows)
{
    if (columns==4 && rows==5 && !smallAtlas && p[18][0]==18 && !p[19]) { return ++uploads; }
    if (columns==4 && rows==4 && p[15][0]==15) { return ++uploads; }
    return columns==2 && rows==2 && p[3][0]==3 ? ++uploads : 0;
}
void NativeRenderer_DeleteModelTexture(uint32_t texture) { (void)texture; deletes++; }
static void PutWord(unsigned char *p, uint32_t n)
{ for (int i=0;i<4;i++) { p[i]=(unsigned char)(n>>(8*i)); } }

int main(void)
{
    unsigned char bytes[36] = {0};
    size_t arena = 0;
    CTR_TEST_CHECK(NativeModelTextures_Prepare(bytes,8,&arena) && arena==8 && uploads==0,
                   "legacy envelope does not allocate a host texture");
    memcpy(bytes+8,"CTX1",4); PutWord(bytes+12,1);
    PutWord(bytes+20,1); PutWord(bytes+24,1); PutWord(bytes+28,4);
    bytes[32]=23; bytes[33]=42; bytes[34]=99; bytes[35]=254;
    uint32_t key = (uint32_t)ModelTexture_Hash(bytes+20,16)&NATIVE_MODEL_TEXTURE_KEY_MASK;
    PutWord(bytes+16,key);
    CTR_TEST_CHECK(NativeModelTextures_Prepare(bytes,sizeof(bytes),&arena) && arena==8 && uploads==1,
                   "RGBA trailer uploads without taking arena space");
    CTR_TEST_CHECK(NativeModelTextures_Find((uint16_t)(0x8000|(key>>16)),(uint16_t)key)==1,
                   "relocatable content key resolves the host texture");
    CTR_TEST_CHECK(NativeModelTextures_Find((uint16_t)(0x8060|(key>>16)),(uint16_t)key)==1,
                   "retail blend-bit changes preserve the material identity");
    CTR_TEST_CHECK(NativeModelTextures_Find(0,(uint16_t)key)==0,"retail texture pages cannot select a host material");
    CTR_TEST_CHECK(NativeModelTextures_Prepare(bytes,sizeof(bytes),&arena) && uploads==1,
                   "preview and race share one texture allocation");
    CTR_TEST_CHECK(!NativeModelTextures_Prepare(bytes,sizeof(bytes)-1,&arena),"truncated pixels are rejected");
    bytes[32]++;
    CTR_TEST_CHECK(!NativeModelTextures_Prepare(bytes,sizeof(bytes),&arena) && uploads==1,
                   "changed content cannot silently reuse an old key");
    bytes[32]--; PutWord(bytes+20,2049);
    CTR_TEST_CHECK(!NativeModelTextures_Prepare(bytes,sizeof(bytes),&arena),"oversized texture is rejected");
    NativeModelTextures_Shutdown();
    CTR_TEST_CHECK(deletes==1 && NativeModelTextures_Find((uint16_t)(0x8000|(key>>16)),(uint16_t)key)==0,
                   "shutdown releases the host resource and invalidates lookup");

    CTR_TEST_SECTION("preview texture ownership follows live models");
    PutWord(bytes+20,1);
    struct NativeModelTextureLease *first = NULL, *second = NULL;
    CTR_TEST_CHECK(NativeModelTextures_PreparePreview(bytes,sizeof(bytes),&arena,&first) &&
                   NativeModelTextures_PreparePreview(bytes,sizeof(bytes),&arena,&second) && s_modelTextureCount==1,
                   "two previews share one allocation and hold independent ownership");
    uint32_t handle=NativeModelTextures_Find((uint16_t)(0x8000|(key>>16)),(uint16_t)key);
    NativeModelTextures_ReleasePreview(first);
    CTR_TEST_CHECK(NativeModelTextures_Find((uint16_t)(0x8000|(key>>16)),(uint16_t)key)==handle,
                   "evicting one preview preserves another viewport's texture");
    NativeModelTextures_ReleasePreview(second);
    CTR_TEST_CHECK(s_modelTextureBytes==0 && s_modelTextureCount==0 &&
                   NativeModelTextures_Find((uint16_t)(0x8000|(key>>16)),(uint16_t)key)==0,
                   "evicting the final preview returns memory and clears cached texture handles");

    CTR_TEST_CHECK(NativeModelTextures_PreparePreview(bytes,sizeof(bytes),&arena,&first) &&
                   NativeModelTextures_Prepare(bytes,sizeof(bytes),&arena),
                   "race loading can retain artwork already shown by a preview");
    NativeModelTextures_ReleasePreview(first);
    CTR_TEST_CHECK(s_modelTextureBytes==4 && NativeModelTextures_Find((uint16_t)(0x8000|(key>>16)),(uint16_t)key)!=0,
                   "preview cleanup never removes a texture retained by a race or track");
    NativeModelTextures_Shutdown();

    CTR_TEST_SECTION("race and cup transitions");
    CTR_TEST_CHECK(NativeModelTextures_Prepare(bytes,sizeof(bytes),&arena) &&
                   NativeModelTextures_PreparePreview(bytes,sizeof(bytes),&arena,&first),
                   "the race can share material ownership with a menu preview");
    NativeModelTextures_EndLevel();
    CTR_TEST_CHECK(s_modelTextureBytes==4 && s_modelTextureCount==1, "an active preview survives a level unload");
    NativeModelTextures_ReleasePreview(first);
    CTR_TEST_CHECK(!s_modelTextureBytes && !s_modelTextureCount, "the old race no longer pins menu artwork");
    bool complete=true;
    for (unsigned i=0;i<48;i++)
    {
        bytes[32]=(unsigned char)i;
        uint32_t next=(uint32_t)ModelTexture_Hash(bytes+20,16)&NATIVE_MODEL_TEXTURE_KEY_MASK;
        PutWord(bytes+16,next);
        complete=complete && NativeModelTextures_Prepare(bytes,sizeof(bytes),&arena) &&
            NativeModelTextures_Find((uint16_t)(0x8000|(next>>16)),(uint16_t)next)!=0;
        NativeModelTextures_EndLevel();
        complete=complete && !s_modelTextureBytes && !s_modelTextureCount &&
            !NativeModelTextures_Find((uint16_t)(0x8000|(next>>16)),(uint16_t)next);
    }
    CTR_TEST_CHECK(complete,"sequential race fields release textures and invalidate cached handles");

    failUpload=true;
    CTR_TEST_CHECK(!NativeModelTextures_PreparePreview(bytes,sizeof(bytes),&arena,&first) && first==NULL && s_modelTextureBytes==0,
                   "failed uploads publish no lease and spend no cache budget");
    failUpload=false;
    CTR_TEST_CHECK(NativeModelTextures_PreparePreview(bytes,sizeof(bytes),&arena,&first), "a failed preview can be loaded again");
    NativeModelTextures_Shutdown();
    CTR_TEST_CHECK(NativeModelTextures_PreparePreview(bytes,sizeof(bytes),&arena,&second), "a fresh renderer can reload the same content key");
    NativeModelTextures_ReleasePreview(first);
    CTR_TEST_CHECK(s_modelTextureCount==1, "an old renderer's lease cannot remove the new renderer's texture");
    NativeModelTextures_ReleasePreview(second);

    CTR_TEST_SECTION("browsing more artwork than the session budget");
    enum { LARGE_PIXELS=2048*2048*4, LARGE_MODEL_BYTES=32+LARGE_PIXELS };
    unsigned char *large=calloc(1,LARGE_MODEL_BYTES);
    if (large==NULL) { CtrTest_Bail("cannot allocate texture fixture"); }
    memcpy(large+8,"CTX1",4);PutWord(large+12,1);PutWord(large+20,2048);PutWord(large+24,2048);PutWord(large+28,LARGE_PIXELS);
    bool browsed=true;
    for (unsigned i=0;i<18;i++)
    {
        large[32]=(unsigned char)i;
        PutWord(large+16,(uint32_t)ModelTexture_Hash(large+20,12+LARGE_PIXELS)&NATIVE_MODEL_TEXTURE_KEY_MASK);
        first=NULL;
        browsed=NativeModelTextures_PreparePreview(large,LARGE_MODEL_BYTES,&arena,&first) && browsed;
        NativeModelTextures_ReleasePreview(first);
    }
    CTR_TEST_CHECK(browsed && s_modelTextureCount==0 && s_modelTextureBytes==0,
                   "288 MiB of browsed artwork is released after preview eviction");
    free(large);
    CTR_TEST_SECTION("Packed track pages share one upload and survive preview leases");
    const size_t pageBytes=1024u*1024u*4u, stride=16+pageBytes, total=16+4*stride;
    unsigned char *pack=calloc(1,total);
    if (!pack) { CtrTest_Bail("test pack allocation failed"); }
    memcpy(pack+8,"CTX1",4); PutWord(pack+12,4);
    for (unsigned i=0;i<4;i++)
    {
        unsigned char *p=pack+16+i*stride;
        PutWord(p+4,1024); PutWord(p+8,1024); PutWord(p+12,pageBytes); p[16]=(unsigned char)i;
        p[16 + 3] = 255;
        p[16 + (513 * 1024 + 514) * 4 + 3] = 254;
        p[16 + pageBytes - 1] = 1;
        PutWord(p,(uint32_t)ModelTexture_Hash(p+4,12+pageBytes)&NATIVE_MODEL_TEXTURE_KEY_MASK);
    }
    const unsigned oldUploads=uploads, oldDeletes=deletes;
    CTR_TEST_CHECK(NativeModelTextures_PrepareTrack(pack,total,&arena) && uploads==oldUploads+1,"four pages use one handle");
    key=ModelTexture_Word(pack+16+3*stride);
    struct NativeModelPage tile=NativeModelTextures_Page(0x8000|(key>>16),key);
    CTR_TEST_CHECK(tile.handle==uploads && tile.x==256 && tile.y==256 && tile.width==512 && tile.height==512,"logical tile mapping");
    CTR_TEST_CHECK(NativeModelPage_BlendOnly(tile.opaquePrefix,0,0,127,127), "empty and STP texels batch together");
    CTR_TEST_CHECK(!NativeModelPage_BlendOnly(tile.opaquePrefix,0,0,200,200), "an opaque island inside a face prevents batching");
    CTR_TEST_CHECK(!NativeModelPage_BlendOnly(tile.opaquePrefix,128,128,128,128), "sample includes its entire UV cell");
    CTR_TEST_CHECK(NativeModelPage_BlendOnly(tile.opaquePrefix,130,130,250,250), "an opaque island outside a face is ignored");
    CTR_TEST_CHECK(!NativeModelPage_BlendOnly(tile.opaquePrefix,255,255,255,255), "nonzero alpha below STP needs the opaque pass");
    CTR_TEST_CHECK(!NativeModelPage_BlendOnly(NULL,0,0,0,0), "unavailable coverage falls back safely");
    PutWord(pack+12,1);
    first=NULL;
    CTR_TEST_CHECK(NativeModelTextures_PreparePreview(pack,16+stride,&arena,&first),"lease one logical tile");
    NativeModelTextures_EndLevel();
    CTR_TEST_CHECK(deletes==oldDeletes && s_modelTextureBytes==4*pageBytes,"live tile retains storage");
    NativeModelTextures_ReleasePreview(first);
    CTR_TEST_CHECK(deletes==oldDeletes+1 && !s_modelTextureBytes,"delete shared allocation once");
    free(pack);

    CTR_TEST_SECTION("Nearly full track atlas and smaller GPU fallback");
    const size_t citySize=16+19*stride;
    pack=calloc(1,citySize);
    if (!pack) { CtrTest_Bail("city pack allocation failed"); }
    memcpy(pack+8,"CTX1",4); PutWord(pack+12,19);
    for (unsigned i=0;i<19;i++)
    {
        unsigned char *p=pack+16+i*stride;
        PutWord(p+4,1024); PutWord(p+8,1024); PutWord(p+12,pageBytes); p[16]=(unsigned char)i;
        PutWord(p,(uint32_t)ModelTexture_Hash(p+4,12+pageBytes)&NATIVE_MODEL_TEXTURE_KEY_MASK);
    }
    unsigned startUploads=uploads;
    CTR_TEST_CHECK(NativeModelTextures_PrepareTrack(pack,citySize,&arena) && uploads==startUploads+1 &&
                   s_modelTextureBytes==20*pageBytes && s_modelTextureCount==19,"one unused slot has a cost but no key");
    key=ModelTexture_Word(pack+16+18*stride);
    tile=NativeModelTextures_Page(0x8000|(key>>16),key);
    CTR_TEST_CHECK(tile.handle==uploads && tile.x==512 && tile.y==1024 &&
                   tile.width==1024 && tile.height==1280,"last valid page uses its original coordinates");
    NativeModelTextures_EndLevel();
    CTR_TEST_CHECK(!s_modelTextureBytes && !s_modelTextureCount,"release the whole padded atlas");
    startUploads=uploads;
    smallAtlas=true;
    CTR_TEST_CHECK(NativeModelTextures_PrepareTrack(pack,citySize,&arena) && uploads==startUploads+4 &&
                   s_modelTextureBytes==19*pageBytes,"4096 limit uses a 4 by 4 atlas plus three individual pages");
    NativeModelTextures_EndLevel();
    free(pack);
    static unsigned char pixels[256*256*4];
    uint32_t tileKey=NativeModelTextures_PreviewPage(pixels,&first);
    struct NativeModelTextureLease *ref=NULL;
    CTR_TEST_CHECK(tileKey && NativeModelTextures_PreviewPage(pixels,&ref)==tileKey && s_modelTextureCount==1,
                   "two actors can share a decoded palette page");
    NativeModelTextures_ReleasePreview(first);
    CTR_TEST_CHECK(NativeModelTextures_Find(tileKey>>16,(uint16_t)tileKey)!=0,"second actor retains its page");
    NativeModelTextures_ReleasePreview(ref);
    CTR_TEST_CHECK(!s_modelTextureCount && !s_modelTextureBytes,"closing podium releases decoded pages");
    return CtrTest_Summary();
}
