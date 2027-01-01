#include <platform/custom-tracks/native_track_environment.h>
#include <platform/custom-tracks/native_track_capacity.h>
#include <math.h>
#include <string.h>

_Static_assert(sizeof(struct NativeTrackEnvironment) == 16, "environment header layout");
_Static_assert(sizeof(struct NativeSkyZone) == 36, "sky zone layout");
_Static_assert(sizeof(struct NativeSkyZoneV2) == 40, "extended sky zone layout");
_Static_assert(sizeof(struct NativeEnvironmentFog) == 12, "fog layout");


// V3 retains the V2 fog and sky prefix. The panel axes are half-edge
// vectors. Depth bounds the deviation of a stair profile from its slope.
_Static_assert(sizeof(struct NativeTrackPanel) == 40, "panel layout");
_Static_assert(sizeof(struct NativeTrackBounds) == 12, "scenery box layout");
static float Panel_Dot(const float a[3], const float b[3])
{
    return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
}

static int Panel_Validate(const struct NativeTrackPanels *data, size_t bytes)
{
    if (bytes < sizeof(*data) || !data->count || data->count > NATIVE_PANEL_LIMIT ||
        !data->staticCount || data->staticCount > NATIVE_TRACK_MAX_INSTANCES ||
        bytes != sizeof(*data)+data->count*sizeof(struct NativeTrackPanel)+data->staticCount*sizeof(struct NativeTrackBounds))
    {
        return 0;
    }
    const struct NativeTrackPanel *p=(const void *)(data+1);
    for (uint32_t i=0; i<data->count; i++)
    {
        const float uu=Panel_Dot(p[i].u,p[i].u), vv=Panel_Dot(p[i].v,p[i].v);
        if (!isfinite(uu) || !isfinite(vv) || uu<1 || vv<1 || uu>32767.f*32767.f || vv>32767.f*32767.f ||
            fabsf(Panel_Dot(p[i].u,p[i].v))>.001f*sqrtf(uu*vv) ||
            !isfinite(p[i].depth) || p[i].depth<0 || p[i].depth>32767) { return 0; }
        for (int j=0; j<3; j++)
        {
            if (!isfinite(p[i].center[j]) || fabsf(p[i].center[j])>32767) { return 0; }
        }
    }
    const struct NativeTrackBounds *bounds=(const void *)(p+data->count);
    for (uint32_t i=0; i<data->staticCount; i++)
    {
        for (int j=0; j<3; j++)
        {
            if (bounds[i].low[j]>bounds[i].high[j]) { return 0; }
        }
    }
    return 1;
}

_Static_assert(sizeof(struct NativeSkyMesh) == 8, "backdrop header layout");
_Static_assert(sizeof(struct NativeSkyTriangle) == 44, "backdrop triangle layout");

static const uint8_t *Environment_AfterZones(const struct NativeTrackEnvironment *env)
{
    return (const uint8_t *)(env+1)+sizeof(struct NativeEnvironmentFog)+env->count*sizeof(struct NativeSkyZoneV2);
}

// Called only on validated environment extensions owned by the current level.
const struct NativeSkyMesh *NativeTrackEnvironment_Backdrop(const struct NativeTrackEnvironment *env)
{
    if (!env || memcmp(env->magic,"CTRENV04",8)) { return NULL; }
    return (const void *)Environment_AfterZones(env);
}

static int Environment_ValidateBackdrop(const uint8_t *start,size_t size)
{
    if (size<sizeof(struct NativeSkyMesh)) { return 0; }
    const struct NativeSkyMesh *mesh=(const void *)start;
    if (!mesh->count || mesh->count>NATIVE_SKY_MAX_FACES) { return 0; }
    const size_t used=sizeof(*mesh)+mesh->count*sizeof(struct NativeSkyTriangle);
    if (size<used || mesh->panelBytes!=size-used) { return 0; }
    const struct NativeSkyTriangle *faces=(const void *)(mesh+1);
    for (unsigned i=0;i<mesh->count;i++)
    {
        const struct NativeSkyTriangle *face=&faces[i];
        if (face->reserved || (face->tpage&0x8060u)!=0x8060u ||
            (face->orbitSeconds!=0 && face->orbitSeconds>-10 && face->orbitSeconds<10)) { return 0; }
        for (unsigned j=0;j<3;j++)
        {
            const struct NativeSkyCorner *p=&face->vertex[j];
            if (p->reserved || !(p->x || p->y || p->z)) { return 0; }
        }
    }
    return !mesh->panelBytes || Panel_Validate((const void *)(start+used),mesh->panelBytes);
}

// The box endpoint minimising a plane distance depends only on the
// plane normal. Select it once per view for all the visible instances.
static void Panel_SelectCorner(struct NativeShadowPlane *plane)
{
    for (unsigned axis=0; axis<3; ++axis)
    {
        plane->corner[axis]=(uint8_t)(axis+(plane->normal[axis]<0 ? 3 : 0));
    }
}

static int Panel_Project(struct NativePanelShadow *out, const struct NativeTrackPanel *p, const float eye[3])
{
    const float *u=p->u, *v=p->v;
    const float su=sqrtf(Panel_Dot(u,u)), sv=sqrtf(Panel_Dot(v,v));
    float delta[3],normal[3];
    for (int i=0; i<3; i++)
    {
        delta[i]=p->center[i]-eye[i];
        normal[i]=(u[(i+1)%3]*v[(i+2)%3]-u[(i+2)%3]*v[(i+1)%3])/(su*sv);
    }
    // Far walls save little and can be near the visibility-list boundary.
    const float range=100.f*62.5f;
    if (Panel_Dot(delta,delta)>range*range) { return 0; }
    float d=Panel_Dot(delta,normal);
    if (fabsf(d)<p->depth+96.f) { return 0; }
    if (d<0)
    {
        d=-d;
        for (int i=0; i<3; i++) { normal[i]=-normal[i]; }
    }
    for (int i=0; i<3; i++) { out->plane[0].normal[i]=normal[i]; }
    out->plane[0].offset=Panel_Dot(normal,p->center)+p->depth+1.f;
    Panel_SelectCorner(&out->plane[0]);
    for (int j=0; j<4; j++)
    {
        struct NativeShadowPlane *plane=&out->plane[1+j];
        const float *axis=j<2 ? u : v;
        const float extent=j<2 ? su : sv;
        const float scale=(j&1 ? -1.f : 1.f)/extent;
        // The whole ray must stay inside the panel across both depths,
        // including the risers between the ends of a sloping tread.
        const float edge=Panel_Dot(delta,axis)*scale-extent;
        const float slope=edge/(edge>0 ? d-p->depth : d+p->depth);
        for (int i=0; i<3; i++) { plane->normal[i]=axis[i]*scale-normal[i]*slope; }
        plane->offset=Panel_Dot(plane->normal,eye)+1.f;
        Panel_SelectCorner(plane);
    }
    return 1;
}

void NativeTrackEnvironment_View(struct NativeOcclusionView *view, const struct NativeTrackEnvironment *env,
                                 const float eye[3], const float previous[3])
{
    view->count=0;
    view->staticCount=0;
    view->clipReady=0;
    if (!env || !eye) { return; }
    const struct NativeSkyMesh *sky=NativeTrackEnvironment_Backdrop(env);
    const struct NativeTrackPanels *table;
    if (sky && sky->panelBytes)
    {
        table=(const void *)((const uint8_t *)env+env->bytes-sky->panelBytes);
    }
    else if (!memcmp(env->magic,"CTRENV03",8))
    {
        table=(const void *)Environment_AfterZones(env);
    }
    else { return; }
    const struct NativeTrackPanel *panels=(const void *)(table+1);
    view->boxes=(const void *)(panels+table->count);
    view->staticCount=table->staticCount;
    view->twoEyes=previous!=NULL;
    for (uint32_t i=0; i<table->count; i++)
    {
        if (Panel_Project(&view->now[view->count],&panels[i],eye) &&
            (!previous || Panel_Project(&view->previous[view->count],&panels[i],previous)))
        {
            view->count++;
        }
    }
}

// Use the same view matrix and per-viewport projection as native scenery.
// The exporter already inflates each box for vertex quantisation. Leave an
// additional six pixels and a small translation margin for fixed-point MVPs.
void NativeTrackEnvironment_SetClip(struct NativeOcclusionView *view, unsigned endpoint, const float eye[3],
                                    const int16_t rotation[3][3], int width, int height, int distance)
{
    if (endpoint > 1 || width <= 0 || height <= 0 || distance <= 0) { return; }
    struct NativeShadowPlane *planes = view->clip[endpoint];
    for (int i=0; i<5; ++i)
    {
        const float slope = i == 0 ? 1.f : ((i<=2 ? width : height)*.5f+6.f)/distance;
        const float sign = i == 0 ? 0.f : (i&1 ? 1.f : -1.f);
        for (int axis=0; axis<3; ++axis)
        {
            planes[i].normal[axis] = (sign * rotation[i>2][axis] - slope * rotation[2][axis]) / 4096.f;
        }
        planes[i].offset = Panel_Dot(planes[i].normal, eye) + 12.f*(1.f+slope);
        Panel_SelectCorner(&planes[i]);
    }
    view->clipReady |= 1u<<endpoint;
}

static int Panel_Beyond(const struct NativeShadowPlane *plane, const float box[6])
{
    const float *n=plane->normal;
    const uint8_t *k=plane->corner;
    const float least=n[0]*box[k[0]] + n[1]*box[k[1]] + n[2]*box[k[2]];
    return least>plane->offset;
}

static int Panel_Covers(const struct NativePanelShadow *shadow, const float box[6])
{
    for (int i=0; i<NATIVE_SHADOW_PLANES; i++)
    {
        if (!Panel_Beyond(&shadow->plane[i],box)) { return 0; }
    }
    return 1;
}

int NativeTrackEnvironment_Hidden(const struct NativeOcclusionView *view, uint32_t index)
{
    if (index>=view->staticCount) { return 0; }
    const struct NativeTrackBounds *bounds=view->boxes+index;
    const float box[6]={bounds->low[0],bounds->low[1],bounds->low[2],
                        bounds->high[0],bounds->high[1],bounds->high[2]};
    // A passing object can cross the viewport between two outside endpoints.
    // Only reject when the entire box stays beyond the same screen edge.
    if (view->clipReady == (view->twoEyes ? 3u : 1u))
    {
        for (int i=0; i<5; ++i)
        {
            if (Panel_Beyond(&view->clip[0][i],box) &&
                (!view->twoEyes || Panel_Beyond(&view->clip[1][i],box))) { return 1; }
        }
    }
    for (uint32_t i=0; i<view->count; i++)
    {
        if (Panel_Covers(&view->now[i],box) && (!view->twoEyes || Panel_Covers(&view->previous[i],box))) { return 1; }
    }
    return 0;
}

static int NativeEnvironment_Extended(const struct NativeTrackEnvironment *header)
{
	return !memcmp(header->magic, "CTRENV02", 8) || !memcmp(header->magic, "CTRENV03", 8) ||
           !memcmp(header->magic, "CTRENV04", 8);
}

int NativeTrackEnvironment_Validate(const void *data, size_t bytes)
{
	if (!data || bytes < sizeof(struct NativeTrackEnvironment)) { return 0; }
	const struct NativeTrackEnvironment *header = data;
	const int extended = NativeEnvironment_Extended(header);
	const size_t stride = extended ? sizeof(struct NativeSkyZoneV2) : sizeof(struct NativeSkyZone);
	const size_t prefix = sizeof(*header) + (extended ? sizeof(struct NativeEnvironmentFog) : 0);
	if ((!extended && memcmp(header->magic, "CTRENV01", 8)) || header->count > NATIVE_ENVIRONMENT_MAX_ZONES ||
	    header->bytes < prefix + header->count * stride || header->bytes > bytes) { return 0; }
    const size_t base=prefix+header->count*stride;
    if (!memcmp(header->magic,"CTRENV03",8))
    {
        if (!Panel_Validate((const void *)((const uint8_t *)data+base),header->bytes-base)) { return 0; }
    }
    else if (!memcmp(header->magic,"CTRENV04",8))
    {
        if (!Environment_ValidateBackdrop((const uint8_t *)data+base,header->bytes-base)) { return 0; }
    }
    else if (header->bytes!=base) { return 0; }
	if (extended)
	{
		const struct NativeEnvironmentFog *fog = (const void *)(header + 1);
		if (!isfinite(fog->start) || !isfinite(fog->end) || fog->start < 0 || fog->end > 32767 ||
		    (fog->end != 0 && fog->end <= fog->start) || (fog->color & UINT32_C(0xff000000))) { return 0; }
	}
	const uint8_t *zones = (const uint8_t *)header + prefix;
	for (uint32_t i = 0; i < header->count; i++)
	{
		const struct NativeSkyZone *zone = (const void *)(zones + i * stride);
		if (extended && (((const struct NativeSkyZoneV2 *)zone)->tint & UINT32_C(0xff000000))) { return 0; }
		if (!isfinite(zone->x) || !isfinite(zone->z) || !isfinite(zone->axisX) || !isfinite(zone->axisZ) ||
		    !isfinite(zone->halfWidth) || !isfinite(zone->halfLength) || !isfinite(zone->fade) ||
		    fabsf(zone->x) > 32767 || fabsf(zone->z) > 32767 || zone->halfWidth > 32767 || zone->halfLength > 32767 ||
		    fabsf(zone->axisX * zone->axisX + zone->axisZ * zone->axisZ - 1) > .001f ||
		    zone->fade < 1 || zone->fade > zone->halfWidth || zone->fade > zone->halfLength ||
		    ((zone->top | zone->horizon) & UINT32_C(0xff000000))) { return 0; }
	}
	return 1;
}

struct NativeSkyBlend NativeTrackEnvironment_At(const struct NativeTrackEnvironment *data, float x, float z)
{
	struct NativeSkyBlend result = {.tint = UINT32_C(0xffffff)};
	if (!data) { return result; }
	const int extended = NativeEnvironment_Extended(data);
	const size_t stride = extended ? sizeof(struct NativeSkyZoneV2) : sizeof(struct NativeSkyZone);
	const uint8_t *zones = (const void *)(data + 1);
	if (extended)
	{
		result.fog = *(const struct NativeEnvironmentFog *)zones;
		zones += sizeof(struct NativeEnvironmentFog);
	}
	uint32_t tint = UINT32_C(0xffffff);
	for (uint32_t i = 0; i < data->count; i++)
	{
		const struct NativeSkyZone *zone = (const void *)(zones + i * stride);
		float dx = x - zone->x, dz = z - zone->z;
		float edge = fminf(zone->halfWidth - fabsf(dx * zone->axisX + dz * zone->axisZ),
		                  zone->halfLength - fabsf(-dx * zone->axisZ + dz * zone->axisX));
		float t = fmaxf(0, fminf(1, edge / zone->fade));
		int weight = (int)(t * t * (3 - 2 * t) * NATIVE_ENVIRONMENT_FULL);
		if (weight > result.weight)
		{
			result.weight = weight; result.top = zone->top; result.horizon = zone->horizon;
			tint = extended ? ((const struct NativeSkyZoneV2 *)zone)->tint : UINT32_C(0xffffff);
		}
	}
	result.tint = NativeTrackEnvironment_Color(UINT32_C(0xffffff), tint, result.weight);
	result.fog.color = NativeTrackEnvironment_Color(result.fog.color, result.horizon, result.weight);
	return result;
}

uint32_t NativeTrackEnvironment_Tint(uint32_t source, uint32_t tint)
{
	uint32_t result = source & UINT32_C(0xff000000);
	for (int shift = 0; shift < 24; shift += 8)
	{
		result |= (((source >> shift) & 255) * ((tint >> shift) & 255) / 255) << shift;
	}
	return result;
}

uint32_t NativeTrackEnvironment_Fog(const struct NativeSkyBlend *view, float depth)
{
	if (view->fog.end <= view->fog.start || depth <= view->fog.start) { return 0; }
	float t = fminf(1, (depth - view->fog.start) / (view->fog.end - view->fog.start));
	uint32_t opacity = (uint32_t)(t * t * (3 - 2 * t) * 255);
	return view->fog.color | (opacity << 24);
}

uint32_t NativeTrackEnvironment_Color(uint32_t source, uint32_t target, int weight)
{
	uint32_t result = source & UINT32_C(0xff000000);
	for (int shift = 0; shift < 24; shift += 8)
	{
		int a = (source >> shift) & 255, b = (target >> shift) & 255;
		result |= (uint32_t)(a + (b - a) * weight / NATIVE_ENVIRONMENT_FULL) << shift;
	}
	return result;
}
