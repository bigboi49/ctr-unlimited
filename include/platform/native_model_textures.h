#ifndef NATIVE_MODEL_TEXTURES_H
#define NATIVE_MODEL_TEXTURES_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Extended commands use the low 16 bits for a texture-layout index and one
 * neutral colour. Legacy commands and their scratch-cache layout are unchanged. */
#define NATIVE_MODEL_TEXTURE_INDEX16 0x8000u
/* Static imported scenery sorts each triangle with the road, not by chunk centre. */
#define NATIVE_MODEL_WORLD_SCENERY 0x4000u
#define NATIVE_MODEL_HOST_TPAGE 0x8000u
/* Tpage blend bits 5/6 are rewritten by the native ghost/lighting writers. */
#define NATIVE_MODEL_TEXTURE_KEY_MASK 0x7f9fffffu

/* CTX1 is an optional trailer after the CTR relocation map. Uploads happen
 * during loading, never drawing. arenaBytes excludes the host-only trailer. */
/* Map a logical 256-unit UV page to its region in a track texture. */
struct NativeModelPage
{
    uint32_t handle;
    uint16_t x, y, width, height;
    const uint16_t *opaquePrefix;
};

// A logical page has 256 UV units, with four host pixels per unit. A
// cell covers two full UV units, including the half-texel shader offset.
enum { MODEL_COVERAGE_SIDE = 128, MODEL_COVERAGE_STRIDE = MODEL_COVERAGE_SIDE + 1 };
static inline bool NativeModelPage_BlendOnly(const uint16_t *prefix, unsigned u0, unsigned v0, unsigned u1, unsigned v1)
{
    if (!prefix || u0 > u1 || v0 > v1 || u1 >= 256 || v1 >= 256) { return false; }
    const unsigned left = u0 >> 1, right = (u1 >> 1) + 1;
    const uint16_t *top = prefix + (v0 >> 1) * MODEL_COVERAGE_STRIDE;
    const uint16_t *bottom = prefix + ((v1 >> 1) + 1) * MODEL_COVERAGE_STRIDE;
    return bottom[right] - bottom[left] == top[right] - top[left];
}
struct NativeModelPage NativeModelTextures_Page(uint16_t tpage, uint16_t clut);
bool NativeModelTextures_PrepareTrack(const void *bytes, size_t size, size_t *arenaBytes);
bool NativeModelTextures_Prepare(const void *bytes, size_t size, size_t *arenaBytes);
/* Preview artwork is owned by the same bounded cache entry as its model.
 * A shared race/track texture remains resident after the last preview releases it. */
struct NativeModelTextureLease;
bool NativeModelTextures_PreparePreview(const void *bytes, size_t size, size_t *arenaBytes,
                                       struct NativeModelTextureLease **lease);
uint32_t NativeModelTextures_PreviewPage(const unsigned char *rgba, struct NativeModelTextureLease **out);
void NativeModelTextures_ReleasePreview(struct NativeModelTextureLease *lease);
uint32_t NativeModelTextures_Find(uint16_t tpage, uint16_t clut);
void NativeModelTextures_EndLevel(void);
void NativeModelTextures_Shutdown(void);
#endif
