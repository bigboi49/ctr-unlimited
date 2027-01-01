#ifndef CTR_NATIVE_TRACK_ENVIRONMENT_H
#define CTR_NATIVE_TRACK_ENVIRONMENT_H
#include <stddef.h>
#include <stdint.h>

enum { NATIVE_ENVIRONMENT_MAX_ZONES = 16, NATIVE_ENVIRONMENT_FULL = 4096 };
struct NativeTrackEnvironment { char magic[8]; uint32_t bytes, count; };
struct NativeSkyZone
{
	float x, z, axisX, axisZ, halfWidth, halfLength, fade;
	uint32_t top, horizon;
};
struct NativeEnvironmentFog { float start, end; uint32_t color; };
struct NativeSkyZoneV2 { struct NativeSkyZone zone; uint32_t tint; };
// V4 extends the fog and zone prefix with a camera-centred, textured
// backdrop. Positions are directions in model space, never road geometry.
// A signed period rotates one layer around Y. Zero keeps the horizon fixed.
enum { NATIVE_SKY_MAX_FACES = 2048 };
struct NativeSkyCorner
{
    int16_t x, y, z;
    uint8_t u, v, r, g, b, reserved;
};
struct NativeSkyTriangle
{
    uint16_t clut, tpage;
    int16_t orbitSeconds;
    uint16_t reserved;
    struct NativeSkyCorner vertex[3];
};
struct NativeSkyMesh { uint32_t count, panelBytes; };
const struct NativeSkyMesh *NativeTrackEnvironment_Backdrop(const struct NativeTrackEnvironment *env);
struct NativeSkyBlend
{
	int weight;
	uint32_t top, horizon, tint;
	struct NativeEnvironmentFog fog;
};
int NativeTrackEnvironment_Validate(const void *data, size_t bytes);
struct NativeSkyBlend NativeTrackEnvironment_At(const struct NativeTrackEnvironment *data, float x, float z);
uint32_t NativeTrackEnvironment_Color(uint32_t source, uint32_t target, int weight);
uint32_t NativeTrackEnvironment_Tint(uint32_t source, uint32_t tint);
uint32_t NativeTrackEnvironment_Fog(const struct NativeSkyBlend *view, float depth);

// Camera-local shadows of solid architecture. The bounds table contains
// only static scenery in its original instance order.
enum { NATIVE_PANEL_LIMIT = 96, NATIVE_SHADOW_PLANES = 5 };
struct NativeTrackPanel { float center[3], u[3], v[3], depth; };
struct NativeTrackBounds { int16_t low[3], high[3]; };
struct NativeTrackPanels { uint32_t count, staticCount; };
struct NativeShadowPlane
{
    float normal[3], offset;
    uint8_t corner[3];
};
struct NativePanelShadow { struct NativeShadowPlane plane[NATIVE_SHADOW_PLANES]; };
struct NativeOcclusionView
{
    const struct NativeTrackBounds *boxes;
    uint32_t count, staticCount;
    int twoEyes;
    // Four side planes and the camera plane at each interpolation endpoint.
    unsigned clipReady;
    struct NativeShadowPlane clip[2][5];
    struct NativePanelShadow now[NATIVE_PANEL_LIMIT], previous[NATIVE_PANEL_LIMIT];
};

void NativeTrackEnvironment_View(struct NativeOcclusionView *view, const struct NativeTrackEnvironment *env,
                                 const float eye[3], const float previous[3]);
void NativeTrackEnvironment_SetClip(struct NativeOcclusionView *view, unsigned endpoint, const float eye[3],
                                    const int16_t rotation[3][3], int width, int height, int distance);
int NativeTrackEnvironment_Hidden(const struct NativeOcclusionView *view, uint32_t index);
#endif
