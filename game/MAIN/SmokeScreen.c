#include <game/Vehicle/VehItemEffects.h>
#include <platform/native_pgxp.h>
#include <platform/native_renderer.h>
#include <math.h>

// Latitude rings of a sphere plus a low annulus at its intersection with
// the road. Texture coordinates are object-space, including at the poles.
enum { SMOKE_NEAR = 12, SMOKE_FAR = 4900, SMOKE_COLUMNS = 24, SMOKE_BUCKETS = 16 };
// One UV byte carries time to the smoke shader, including the full juiced effect.
enum { SMOKE_TICK_MS = 40 };
CTR_STATIC_ASSERT(VEH_SMOKE_JUICED_MS / SMOKE_TICK_MS <= 255);

struct SmokeVertex
{
	float x, y, z;        // Camera space
	float nx, ny, nz;     // Position in the smoke volume, in radii
};

struct SmokeMesh
{
	struct PushBuffer *pb;
	struct PrimMem *mem;
	DR_PSYX_TEX *bind[SMOKE_BUCKETS];
	int firstBucket;
	int time;
	int opacity;
	int interiorOpacity;
	int skirtOpacity;
	bool reflected;
	bool precise;
};

// Clip in camera space so the shell opens naturally as the camera enters it.
static int Smoke_ClipFace(const struct SmokeVertex *corners[4], struct SmokeVertex result[6])
{
	int count = 0;
	const struct SmokeVertex *a = corners[3];
	for (int i = 0; i < 4; ++i)
	{
		const struct SmokeVertex *b = corners[i];
		if ((a->z < SMOKE_NEAR) != (b->z < SMOKE_NEAR))
		{
			const float t = (SMOKE_NEAR - a->z) / (b->z - a->z);
			result[count++] = (struct SmokeVertex){
				a->x + (b->x - a->x) * t, a->y + (b->y - a->y) * t, SMOKE_NEAR,
				a->nx + (b->nx - a->nx) * t, a->ny + (b->ny - a->ny) * t, a->nz + (b->nz - a->nz) * t};
		}
		if (b->z >= SMOKE_NEAR) { result[count++] = *b; }
		a = b;
	}
	return count;
}

static void Smoke_DrawFace(struct SmokeMesh *mesh, const struct SmokeVertex *corners[4], bool skirt)
{
	struct SmokeVertex points[6];
	const int count = Smoke_ClipFace(corners, points);
	if (count < 3) { return; }

	struct PushBuffer *pb = mesh->pb;
	float depth = 0;
	float sx[6], sy[6];
	int outside = 15;
	for (int i = 0; i < count; ++i)
	{
		const float scale = pb->distanceToScreen_PREV / points[i].z;
		sx[i] = pb->rect.w * 0.5f + points[i].x * scale;
		sy[i] = pb->rect.h * 0.5f + points[i].y * scale;
		outside &= (sx[i] < 0) | ((sx[i] > pb->rect.w) << 1) | ((sy[i] < 0) << 2) | ((sy[i] > pb->rect.h) << 3);
		depth += points[i].z;
	}
	if (outside) { return; }

	// Cull the back of the opaque dome. As the camera enters it, fade in
	// the interior, so the track stays readable through the white smoke.
	float area = 0;
	for (int i = 1; i + 1 < count; ++i)
	{
		area += (sx[i] - sx[0]) * (sy[i + 1] - sy[0]) - (sy[i] - sy[0]) * (sx[i + 1] - sx[0]);
	}
	const bool rear = !skirt && ((area > 0) != mesh->reflected);
	const int opacity = skirt ? mesh->skirtOpacity : (rear ? mesh->interiorOpacity : mesh->opacity);
	if (!opacity || area == 0) { return; }
	depth /= count;
	const int bucket = ((int)depth >> 6) - mesh->firstBucket;
	if (bucket < 0 || bucket >= SMOKE_BUCKETS) { return; }

	// One bind/reset pair per occupied depth bucket, shared by every face
	// in it. Reserve both before emitting anything, even under memory pressure.
	struct PrimMem *mem = mesh->mem;
	const int bytes = (count > 4 ? 2 : 1) * sizeof(PolyGT4) + (mesh->bind[bucket] ? 0 : 2 * sizeof(DR_PSYX_TEX));
	if ((u8 *)mem->guardEnd - (u8 *)mem->cursor < bytes) { return; }
	u32 *ot = &pb->ptrOT[mesh->firstBucket + bucket];
	if (!mesh->bind[bucket])
	{
		DR_PSYX_TEX *reset = mem->cursor;
		SetPsyXTexture(reset, 0, 0, 0);
		AddPrim(ot, reset);
		mesh->bind[bucket] = reset + 1;
		mem->cursor = reset + 2;
	}

	// Triangle fans use the PSX quad's diagonal. A clipped five-sided face
	// needs one extra triangle (the last two packet vertices coincide).
	for (int j = 1; j + 1 < count; j += 2)
	{
		const int idx[] = {0, j, j + 2 < count ? j + 2 : j + 1, j + 1};
		PolyGT4 *face = mem->cursor;
		mem->cursor = face + 1;
		face->tag.bits.size = (sizeof(*face) - sizeof(Tag)) / sizeof(u32);
		for (int k = 0; k < 4; ++k)
		{
			const int i = idx[k];
			const struct SmokeVertex *p = &points[i];
			GTVertex *v = &face->v[k];
			v->pos = MakePoint((s16)sx[i], (s16)sy[i]);
			v->color = MakeColorCode((u8)(128 + p->nx * 80), (u8)(128 + p->ny * 80), (u8)(128 + p->nz * 80), (PrimCode){0});
			float nearFade = p->z >= 120 ? 1 : (p->z - SMOKE_NEAR) / (120 - SMOKE_NEAR);
			if (rear && p->ny < 0)
			{
				nearFade *= fmaxf(0, 1 + p->ny * VEH_SMOKE_RADIUS / VEH_SMOKE_HEIGHT);
			}
			v->texCoords = (UV){mesh->time, (int)(opacity * nearFade) + (skirt ? 128 : 0)};
			v->page.clut.self = 0;
			if (mesh->precise)
			{
				const NativePgxpVertex proj = {.x = sx[i], .y = sy[i], .w = p->z,
					.value = (u16)v->pos.x | ((u32)(u16)v->pos.y << 16)};
				NativePgxp_StoreProjected(&v->pos, &proj);
			}
		}
		face->v[0].color.code = (PrimCode){.kind.poly = {.renderCode = RenderCode_Polygon, .quad = 1,
		                                              .semiTransparency = 1, .textured = 1, .gouraud = 1}};
		AddPrimitive(face, ot);
	}
}

static void Smoke_RenderCloud(const struct RaceSmokeCloud *cloud, struct PushBuffer *pb, struct PrimMem *mem)
{
	const MATRIX *m = &pb->matrix_ViewProj;
	const int x = cloud->center.x - pb->pos.x;
	const int y = cloud->center.y - pb->pos.y;
	const int z = cloud->center.z - pb->pos.z;
	const int depth = (m->m[2][0] * x + m->m[2][1] * y + m->m[2][2] * z) >> 12;
	const int fullRadius = VehSmoke_Radius(cloud);
	if (depth < -fullRadius * 2 || depth > SMOKE_FAR) { return; }
	const int eyeX = (m->m[0][0] * x + m->m[0][1] * y + m->m[0][2] * z) >> 12;
	const int eyeY = (m->m[1][0] * x + m->m[1][1] * y + m->m[1][2] * z) >> 12;
	if (abs(eyeX) > depth * 2 + 4 * fullRadius || abs(eyeY) > depth + 3 * fullRadius) { return; }
	const TextureID texture = NativeRenderer_GetSmokeTexture();
	if (!texture || texture > 0xffffff) { return; }

	const int age = cloud->durationMS - cloud->remainingMS;
	const float bloom = age < 300 ? (300 - age) / 300.0f : 0;
	const float fade = cloud->remainingMS < 600 ? (600 - cloud->remainingMS) / 600.0f : 0;
	const float radius = fullRadius * (1 - 0.75f * bloom * bloom + 0.08f * fade);
	struct SmokeMesh mesh = {.pb = pb, .mem = mem, .firstBucket = (depth >> 6) - SMOKE_BUCKETS / 2,
	                         .time = age / SMOKE_TICK_MS, .opacity = (int)(127 * (1 - fade)), .precise = NATIVE_PGXP_ACTIVE()};
	if (!mesh.opacity) { return; }

	// Rotate local up to the surface normal captured at deployment. The
	// sphere stays centred on the gameplay volume on level ground.
	const float ux = cloud->upX / 128.0f, uz = cloud->upZ / 128.0f;
	const float uy = sqrtf(fmaxf(0, 1 - ux * ux - uz * uz));
	const float lift = radius * VEH_SMOKE_HEIGHT / VEH_SMOKE_RADIUS + 5 + fade * 28;
	const float centreY = y - VehSmoke_Height(cloud) + lift;
	const float eyeDistance = sqrtf((float)x * x + centreY * centreY + (float)z * z);
	const float inside = fminf(1, fmaxf(0, 2 - eyeDistance / radius));
	mesh.interiorOpacity = (int)(mesh.opacity * 0.54f * inside);
	mesh.skirtOpacity = (int)(mesh.opacity * (1 - inside));
	// Winding reverses when the view projection mirrors a screen axis.
	const float cx = m->m[0][1] * m->m[1][2] - m->m[0][2] * m->m[1][1];
	const float cy = m->m[0][2] * m->m[1][0] - m->m[0][0] * m->m[1][2];
	const float cz = m->m[0][0] * m->m[1][1] - m->m[0][1] * m->m[1][0];
	mesh.reflected = cx * m->m[2][0] + cy * m->m[2][1] + cz * m->m[2][2] > 0;
	const int columns = depth > 1800 ? SMOKE_COLUMNS / 2 : SMOKE_COLUMNS;
	const int bands = depth > 1800 ? 6 : 10;
	struct SmokeVertex row[2][SMOKE_COLUMNS + 1];
	float sine[SMOKE_COLUMNS], cosine[SMOKE_COLUMNS];
	for (int i = 0; i < columns; ++i)
	{
		sine[i] = MATH_Sin(4096 * i / columns) / 4096.0f;
		cosine[i] = MATH_Cos(4096 * i / columns) / 4096.0f;
	}
	for (int band = 0; band <= bands + 1; ++band)
	{
		const bool skirt = band > bands;
		// The bottom latitude is 23 degrees below the equator at a 70/180
		// height-to-radius ratio. The last ring extends along the road.
		const int angle = 1024 - 1284 * band / bands;
		const float width = skirt ? 1.48f : MATH_Cos(angle) / 4096.0f;
		const float ny = band >= bands ? -(float)VEH_SMOKE_HEIGHT / VEH_SMOKE_RADIUS : MATH_Sin(angle) / 4096.0f;
		struct SmokeVertex *current = row[band & 1], *previous = row[(band & 1) ^ 1];
		for (int i = 0; i < columns; ++i)
		{
			const float nx = width * sine[i], nz = width * cosine[i];
			const float dot = ux * nx + uz * nz;
			const float offset = ny - dot / (1 + uy);
			const float dx = x + radius * (nx + ux * offset);
			const float dy = centreY + radius * (uy * ny - dot);
			const float dz = z + radius * (nz + uz * offset);
			current[i] = (struct SmokeVertex){
				(m->m[0][0] * dx + m->m[0][1] * dy + m->m[0][2] * dz) / 4096.0f,
				(m->m[1][0] * dx + m->m[1][1] * dy + m->m[1][2] * dz) / 4096.0f,
				(m->m[2][0] * dx + m->m[2][1] * dy + m->m[2][2] * dz) / 4096.0f, nx, ny, nz};
		}
		current[columns] = current[0];
		if (band == 0) { continue; }
		for (int i = 0; i < columns; ++i)
		{
			const struct SmokeVertex *corners[] = {previous + i, previous + i + 1, current + i + 1, current + i};
			Smoke_DrawFace(&mesh, corners, skirt);
		}
	}
	// OT insertion prepends, so bind only once all faces have been queued.
	for (int i = 0; i < SMOKE_BUCKETS; ++i)
	{
		if (mesh.bind[i])
		{
			SetPsyXTexture(mesh.bind[i], texture, NATIVE_SMOKE_TEXTURE_SIZE, NATIVE_SMOKE_TEXTURE_SIZE);
			AddPrim(&pb->ptrOT[mesh.firstBucket + i], mesh.bind[i]);
		}
	}
}

static void Smoke_RenderScreens(struct GameTracker *game, int camera)
{
	for (int i = 0; i < (int)len(game->drivers); i++)
	{
		const struct Driver *driver = game->drivers[i];
		if (!driver)
		{
			continue;
		}
		for (int j = 0; j < (int)len(driver->raceItems.clouds); j++)
		{
			const struct RaceSmokeCloud *cloud = &driver->raceItems.clouds[j];
			if (!cloud->remainingMS)
			{
				continue;
			}
			// Give the deploying kart time to clear its own camera.
			if (i == camera && !driver->drivingAI.enabled && cloud->durationMS - cloud->remainingMS < 600)
			{
				continue;
			}
			Smoke_RenderCloud(cloud, &game->pushBuffer[camera], &game->backBuffer->primMem);
		}
	}
}
