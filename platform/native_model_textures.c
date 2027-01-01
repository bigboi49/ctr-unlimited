#include <platform/native_model_textures.h>
#include <stdlib.h>
#include <string.h>

/* Content-addressed keys survive model relocation and checkpoint restore.
 * Level textures expire with the loaded pack. Preview leases are independent. */
extern uint32_t NativeRenderer_UploadModelTexture(const unsigned char *, int, int);
extern void NativeRenderer_DeleteModelTexture(uint32_t);
extern uint32_t NativeRenderer_UploadModelPages(const unsigned char *const *, int, int);
struct NativeModelPageGroup { size_t remaining, bytes; };
enum { MODEL_TEXTURE_MAX_COUNT = 4096, MODEL_TEXTURE_BUDGET = 512 * 1024 * 1024 };
struct NativeModelTexture
{
    uint32_t key, handle, width, height;
    uint64_t hash;
    size_t bytes, previewUsers;
    bool persistent;
    struct NativeModelPageGroup *group;
    uint16_t x, y, columns, rows;
    uint16_t *opaquePrefix;
};
struct NativeModelTextureLease { size_t count; uint64_t generation; uint32_t keys[256]; };
static struct NativeModelTexture s_modelTextures[MODEL_TEXTURE_MAX_COUNT];
static size_t s_modelTextureCount, s_modelTextureBytes;
static uint64_t s_modelTextureGeneration = 1;
// The renderer asks for these keys for every triangle. Cache resolved lookups,
// including misses, and invalidate them whenever the texture population changes.
static struct { uint32_t key; struct NativeModelPage page; size_t count; } s_modelTextureLookup[4096];

static uint32_t ModelTexture_Word(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint64_t ModelTexture_Hash(const unsigned char *p, size_t n)
{
    uint64_t hash = UINT64_C(14695981039346656037);
    for (size_t i = 0; i < n; i++) { hash = (hash ^ p[i]) * UINT64_C(1099511628211); }
    return hash;
}

static struct NativeModelTexture *ModelTexture_FindKey(uint32_t key)
{
    for (size_t i = 0; i < s_modelTextureCount; i++)
        if (s_modelTextures[i].key == key) { return &s_modelTextures[i]; }
    return NULL;
}

struct NativeModelPage NativeModelTextures_Page(uint16_t tpage, uint16_t clut)
{
    if (!(tpage & NATIVE_MODEL_HOST_TPAGE)) { return (struct NativeModelPage){0}; }
    uint32_t key=(((uint32_t)tpage << 16)|clut)&NATIVE_MODEL_TEXTURE_KEY_MASK;
    uint32_t slot=((key^(key>>16))*2654435761u)>>20;
    if (s_modelTextureLookup[slot].key==key && s_modelTextureLookup[slot].count==s_modelTextureCount)
        return s_modelTextureLookup[slot].page;
    struct NativeModelTexture *texture = ModelTexture_FindKey(key);
    s_modelTextureLookup[slot].key=key; s_modelTextureLookup[slot].count=s_modelTextureCount;
    struct NativeModelPage page={0};
    if (texture)
    {
        page.handle=texture->handle;
        page.opaquePrefix=texture->opaquePrefix;
        page.x=texture->x*256; page.y=texture->y*256;
        page.width=texture->group ? texture->columns*256 : 256;
        page.height=texture->group ? texture->rows*256 : 256;
    }
    return s_modelTextureLookup[slot].page=page;
}

uint32_t NativeModelTextures_Find(uint16_t tpage, uint16_t clut)
{
    return NativeModelTextures_Page(tpage,clut).handle;
}

// Preview leases may keep one logical page alive after the race. Charge
// physical storage and delete the GL handle only when the final page leaves.
static void ModelTexture_Release(struct NativeModelTexture *texture)
{
    free(texture->opaquePrefix);
    if (texture->group)
    {
        if (--texture->group->remaining) { return; }
        s_modelTextureBytes-=texture->group->bytes;
        free(texture->group);
    }
    else { s_modelTextureBytes-=texture->bytes; }
    NativeRenderer_DeleteModelTexture(texture->handle);
}

// An opaque texel in a translucent primitive requires the original two
// ordered passes. Count 8x8 blocks that contain any such texel, once at
// upload. Rectangles then take four reads. Missing data is conservative.
static uint16_t *ModelTexture_OpaquePrefix(const unsigned char *rgba)
{
    enum { SIDE = MODEL_COVERAGE_SIDE, STRIDE = MODEL_COVERAGE_STRIDE, BLOCK = 1024 / SIDE };
    uint16_t *prefix = calloc(STRIDE * STRIDE, sizeof(*prefix));
    if (!prefix) { return NULL; }
    for (int y = 0; y < SIDE; ++y)
    {
        unsigned sum = 0;
        for (int x = 0; x < SIDE; ++x)
        {
            bool opaque = false;
            for (int dy = 0; dy < BLOCK && !opaque; ++dy)
            {
                const unsigned char *row = rgba + 4 * ((y * BLOCK + dy) * 1024 + x * BLOCK);
                for (int dx = 0; dx < BLOCK; ++dx)
                {
                    unsigned alpha = row[dx * 4 + 3];
                    if (alpha && alpha < 255) { opaque = true; break; }
                }
            }
            sum += opaque;
            prefix[(y+1)*STRIDE+x+1] = (uint16_t)(prefix[y*STRIDE+x+1] + sum);
        }
    }
    return prefix;
}

// Keep neighbouring pages on the same handle. A single unused slot can
// avoid thousands of switches in a scene whose pages nearly fill a rectangle.
// Budget the physical storage but never publish the padding as a texture.
static unsigned ModelTexture_Group(const unsigned char *src, unsigned remaining, const uint64_t *hashes)
{
    const size_t bytes=1024u*1024u*4u;
    const unsigned char *pages[25]={0};
    const unsigned available=remaining<25 ? remaining : 25;
    for (unsigned i=0; i<available; i++) { pages[i]=src+i*(bytes+16)+16; }
    unsigned columns=0, rows=0, count=0;
    uint32_t handle=0;
    struct NativeModelPageGroup *group=malloc(sizeof(*group));
    if (!group) { return 0; }
    for (unsigned side=5; side>=4; --side)
    {
        columns=rows=0;
        for (unsigned i=2; i<=side; i++)
        {
            unsigned r=remaining/i;
            if (r>side) { r=side; }
            if (r*i>columns*rows) { columns=i; rows=r; }
        }
        count=columns*rows;
        if (count<4) { break; }
        if (count<remaining && remaining>=8 && remaining<side*side &&
            (remaining+1)*bytes<=MODEL_TEXTURE_BUDGET-s_modelTextureBytes)
        {
            for (unsigned i=2; i<=side; ++i)
            {
                if ((remaining+1)%i==0 && (remaining+1)/i<=side)
                {
                    columns=i; rows=(remaining+1)/i; count=remaining;
                    break;
                }
            }
        }
        handle=NativeRenderer_UploadModelPages(pages,columns,rows);
        // Retry with at most 4096 pixels per dimension on older GPUs.
        if (handle || (columns<=4 && rows<=4)) { break; }
    }
    if (!handle) { free(group); return 0; }
    group->remaining=count; group->bytes=columns*rows*bytes;
    for (unsigned i=0; i<count; i++)
    {
        s_modelTextures[s_modelTextureCount++]=(struct NativeModelTexture){
            .key=ModelTexture_Word(pages[i]-16),.handle=handle,.width=1024,.height=1024,
            .hash=hashes[i],.bytes=bytes,.group=group,.x=i%columns,.y=i/columns,.columns=columns,.rows=rows,
            .opaquePrefix=ModelTexture_OpaquePrefix(pages[i])};
    }
    s_modelTextureBytes+=group->bytes;
    return count;
}

static bool ModelTextures_Prepare(const void *buffer, size_t size, size_t *arenaBytes,
                                  struct NativeModelTextureLease **leaseOut, bool track, const uint64_t *preparedHashes)
{
    if (leaseOut != NULL) { *leaseOut = NULL; }
    if (buffer == NULL || size < 8 || arenaBytes == NULL) { return false; }
    const unsigned char *bytes = buffer;
    size_t map = (size_t)ModelTexture_Word(bytes) + 4;
    if (map > size - 4) { return false; }
    size_t mapBytes = ModelTexture_Word(bytes + map);
    if (mapBytes > size - map - 4) { return false; }
    size_t offset = map + 4 + mapBytes;
    *arenaBytes = offset;
    if (offset == size) { return true; }
    /* Legacy model writers may pad the envelope; an unrecognised trailer is
     * left intact so its old semantics are preserved. */
    if (size - offset < 8 || memcmp(bytes + offset, "CTX1", 4) != 0) { *arenaBytes = size; return true; }
    uint32_t count = ModelTexture_Word(bytes + offset + 4);
    if (count > 256) { return false; }
    offset += 8;
    size_t start = offset, additionalBytes = 0, additionalCount = 0;
    uint32_t keys[256];
    uint64_t hashes[256];
    size_t keyCount = 0;
    /* Validate the entire trailer before uploading anything. */
    for (uint32_t i = 0; i < count; i++)
    {
        if (size - offset < 16) { return false; }
        uint32_t key = ModelTexture_Word(bytes + offset), width = ModelTexture_Word(bytes + offset + 4);
        uint32_t height = ModelTexture_Word(bytes + offset + 8), n = ModelTexture_Word(bytes + offset + 12);
        if (!key || key > 0x7fffffff || !width || !height || width > 2048 || height > 2048 ||
            n != width * height * 4 || n > size - offset - 16) { return false; }
        uint64_t hash = preparedHashes ? preparedHashes[i] : ModelTexture_Hash(bytes + offset + 4, 12 + n);
        hashes[i]=hash;
        if (width!=1024 || height!=1024) { track=false; }
        if (((uint32_t)hash & NATIVE_MODEL_TEXTURE_KEY_MASK) != key) { return false; }
        struct NativeModelTexture *old = ModelTexture_FindKey(key);
        if (old != NULL && (old->hash != hash || old->width != width || old->height != height)) { return false; }
        bool repeated = false;
        for (size_t j = 0; j < keyCount; j++)
        {
            if (keys[j] == key) { repeated = true; }
        }
        if (!repeated)
        {
            keys[keyCount++] = key;
            if (old == NULL) { additionalBytes += n; additionalCount++; }
        }
        offset += 16 + n;
    }
    if (offset != size || additionalBytes > MODEL_TEXTURE_BUDGET - s_modelTextureBytes ||
        additionalCount > MODEL_TEXTURE_MAX_COUNT - s_modelTextureCount) { return false; }
    struct NativeModelTextureLease *lease = leaseOut != NULL ? calloc(1, sizeof(*lease)) : NULL;
    if (leaseOut != NULL && lease == NULL) { return false; }
    size_t previousCount = s_modelTextureCount, previousBytes = s_modelTextureBytes;
    offset = start;
    bool uploaded = true;
    uint32_t first=0;
    if (track && additionalCount==count)
    {
        while (count-first>=4)
        {
            unsigned packed=ModelTexture_Group(bytes+offset,count-first,hashes+first);
            if (!packed) { break; }
            first+=packed;
            offset+=packed*(16+1024*1024*4);
        }
    }
    for (uint32_t i = first; i < count && uploaded; i++)
    {
        uint32_t key = ModelTexture_Word(bytes + offset), width = ModelTexture_Word(bytes + offset + 4);
        uint32_t height = ModelTexture_Word(bytes + offset + 8), n = ModelTexture_Word(bytes + offset + 12);
        uint64_t hash = hashes[i];
        struct NativeModelTexture *old = ModelTexture_FindKey(key);
        if (old != NULL && old->hash != hash) { uploaded = false; }
        else if (old == NULL)
        {
            uint32_t handle = NativeRenderer_UploadModelTexture(bytes + offset + 16, (int)width, (int)height);
            if (!handle) { uploaded = false; }
            else
            {
                s_modelTextures[s_modelTextureCount++] = (struct NativeModelTexture){
                    .key = key, .handle = handle, .width = width, .height = height, .hash = hash, .bytes = n,
                    .opaquePrefix = track ? ModelTexture_OpaquePrefix(bytes + offset + 16) : NULL};
                s_modelTextureBytes += n;
            }
        }
        offset += 16 + n;
    }
    if (!uploaded)
    {
        memset(s_modelTextureLookup, 0, sizeof(s_modelTextureLookup));
        while (s_modelTextureCount > previousCount) { ModelTexture_Release(&s_modelTextures[--s_modelTextureCount]); }
        s_modelTextureBytes = previousBytes;
        free(lease);
        return false;
    }
    for (size_t i = 0; i < keyCount; i++)
    {
        struct NativeModelTexture *texture = ModelTexture_FindKey(keys[i]);
        if (lease != NULL) { texture->previewUsers++; }
        else { texture->persistent = true; }
    }
    if (lease != NULL)
    {
        lease->count = keyCount;
        lease->generation = s_modelTextureGeneration;
        memcpy(lease->keys, keys, keyCount * sizeof(*keys));
        *leaseOut = lease;
    }
    return true;
}

bool NativeModelTextures_Prepare(const void *bytes, size_t size, size_t *arenaBytes)
{
    return ModelTextures_Prepare(bytes, size, arenaBytes, NULL, false, NULL);
}

bool NativeModelTextures_PrepareTrack(const void *bytes, size_t size, size_t *arenaBytes)
{
    return ModelTextures_Prepare(bytes,size,arenaBytes,NULL,true,NULL);
}

bool NativeModelTextures_PreparePreview(const void *bytes, size_t size, size_t *arenaBytes,
                                       struct NativeModelTextureLease **lease)
{
    return lease != NULL && ModelTextures_Prepare(bytes, size, arenaBytes, lease, false, NULL);
}

// A decoded 256x256 console page uses the same lifetime as imported previews.
// Hash the page independently of its original VRAM address and palette bank.
uint32_t NativeModelTextures_PreviewPage(const unsigned char *rgba, struct NativeModelTextureLease **out)
{
    const size_t bytes=256*256*4;
    if (!out || !rgba) { return 0; }
    *out=NULL;
    uint64_t hash=ModelTexture_Hash(rgba,bytes);
    uint32_t key=(uint32_t)hash & NATIVE_MODEL_TEXTURE_KEY_MASK;
    if (!key) { return 0; }
    struct NativeModelTexture *texture=ModelTexture_FindKey(key);
    if (texture && texture->hash!=hash) { return 0; }
    if (!texture && (s_modelTextureCount>=MODEL_TEXTURE_MAX_COUNT ||
                     bytes>MODEL_TEXTURE_BUDGET-s_modelTextureBytes)) { return 0; }
    struct NativeModelTextureLease *lease=calloc(1,sizeof(*lease));
    if (!lease) { return 0; }
    if (!texture)
    {
        uint32_t handle=NativeRenderer_UploadModelTexture(rgba,256,256);
        if (!handle) { free(lease); return 0; }
        texture=&s_modelTextures[s_modelTextureCount++];
        *texture=(struct NativeModelTexture){.key=key,.handle=handle,.width=256,.height=256,.hash=hash,.bytes=bytes};
        s_modelTextureBytes+=bytes;
    }
    texture->previewUsers++;
    lease->generation=s_modelTextureGeneration;
    lease->count=1;
    lease->keys[0]=key;
    *out=lease;
    return key | ((uint32_t)NATIVE_MODEL_HOST_TPAGE<<16);
}

void NativeModelTextures_ReleasePreview(struct NativeModelTextureLease *lease)
{
    if (lease == NULL) { return; }
    if (lease->generation == s_modelTextureGeneration)
    {
        for (size_t i = 0; i < lease->count; i++)
        {
            struct NativeModelTexture *texture = ModelTexture_FindKey(lease->keys[i]);
            if (texture == NULL || texture->previewUsers == 0) { continue; }
            texture->previewUsers--;
            if (texture->previewUsers == 0 && !texture->persistent)
            {
                ModelTexture_Release(texture);
                *texture = s_modelTextures[--s_modelTextureCount];
                memset(s_modelTextureLookup, 0, sizeof(s_modelTextureLookup));
            }
        }
    }
    free(lease);
}

// Only call after the previous level has stopped drawing. A second model
// cache reset during driver loading must leave the new track's textures intact.
void NativeModelTextures_EndLevel(void)
{
    size_t kept = 0;
    for (size_t i = 0; i < s_modelTextureCount; i++)
    {
        struct NativeModelTexture *texture = &s_modelTextures[i];
        texture->persistent = false;
        if (texture->previewUsers) { s_modelTextures[kept++] = *texture; }
        else
        {
            ModelTexture_Release(texture);
        }
    }
    s_modelTextureCount = kept;
    memset(s_modelTextureLookup, 0, sizeof(s_modelTextureLookup));
}

void NativeModelTextures_Shutdown(void)
{
    memset(s_modelTextureLookup,0,sizeof(s_modelTextureLookup));
    while (s_modelTextureCount) { ModelTexture_Release(&s_modelTextures[--s_modelTextureCount]); }
    s_modelTextureBytes = 0;
    s_modelTextureGeneration++;
}
