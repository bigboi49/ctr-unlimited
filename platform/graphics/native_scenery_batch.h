// Private to native_gpu.c. Batches operate on the final projected stream,
// after clipping and draw offsets. A compatible A B A B sequence can become
// A A B B only where the moved ranges cannot affect each other's pixels.
enum { SCENERY_BATCH_LIMIT = 48 };
typedef struct { float left, top, right, bottom; } SceneryRect;

static inline SceneryRect NativeGpu_SweptPoint(const NativeMeshRef *v)
{
	const NativeMeshPoint *p = NativeGpu_MeshPoint(v);
	const float x = p->x, y = p->y;
	const float px = p->px, py = p->py;
	return (SceneryRect){x < px ? x : px, y < py ? y : py, x > px ? x : px, y > py ? y : py};
}

static inline void NativeGpu_Extend(SceneryRect *box, SceneryRect point)
{
	if (point.left < box->left) { box->left = point.left; }
	if (point.top < box->top) { box->top = point.top; }
	if (point.right > box->right) { box->right = point.right; }
	if (point.bottom > box->bottom) { box->bottom = point.bottom; }
}

static inline SceneryRect NativeGpu_TriangleBounds(const NativeMeshRef *v)
{
	SceneryRect bounds = NativeGpu_SweptPoint(v);
	NativeGpu_Extend(&bounds, NativeGpu_SweptPoint(v + 1));
	NativeGpu_Extend(&bounds, NativeGpu_SweptPoint(v + 2));
	return bounds;
}

static bool NativeGpu_PassesRange(const NativeMeshRef *v, int count, const SceneryRect *box)
{
	// With positive perspective divisors the projected endpoints enclose
	// all interpolated views. Leave an extra logical pixel for raster rounding.
	for (int j = 0; j < count; j += 3)
	{
		SceneryRect a = NativeGpu_TriangleBounds(v + j);
		if (!(a.left > box->right + 1 || a.right < box->left - 1 ||
		      a.top > box->bottom + 1 || a.bottom < box->top - 1)) { return false; }
	}
	return true;
}

static inline bool NativeGpu_BatchCandidate(const GPUDrawSplit *s)
{
	return s->mesh && s->sceneryDepth && s->drawenv.dfe && s->texFormat == TF_32_BIT_RGBA &&
	       !s->psxTexturedSemiTrans && !s->debugText && s->numVerts > 0 && s->numVerts % 3 == 0;
}

static bool NativeGpu_SameState(const GPUDrawSplit *a, const GPUDrawSplit *b)
{
	return a->textureId == b->textureId && a->texFormat == b->texFormat && a->sceneryDepth == b->sceneryDepth &&
	       a->drawPrimMode == b->drawPrimMode && a->psxTextureOutputSTP == b->psxTextureOutputSTP &&
	       a->psxDrawMaskSet == b->psxDrawMaskSet && a->allowAnisotropic == b->allowAnisotropic &&
	       a->drawenv.tw.w == b->drawenv.tw.w && a->drawenv.tw.h == b->drawenv.tw.h &&
	       !memcmp(&a->drawenv.clip, &b->drawenv.clip, sizeof(a->drawenv.clip)) &&
	       !memcmp(&a->dispenv, &b->dispenv, sizeof(a->dispenv));
}

// Resolve after all load packets in this list and before recording the two
// presentations. If no colour can request PSX blending, the second pass
// discards every pixel. Keep the original vertex order, UVs and mask output.
// The next frame checks the palette again, including animated palette swaps.
static int NativeGpu_BatchIndexed(GPUDrawSplit *runs, int count, const GrVertex *vertices)
{
	const TextureID vram = NativeRenderer_GetVRAMTexture();
	int used = 0;
	bool previous = false;
	for (int i = 0; i < count; ++i)
	{
		GPUDrawSplit *s = &runs[i];
		// Offscreen draws can write back to palette memory during submission.
		if (!s->drawenv.dfe)
		{
			if (used != i) { memmove(runs+used, s, (count-i)*sizeof(*s)); }
			return used + count - i;
		}
		bool simple = false;
		if (s->psxTexturedSemiTrans && s->textureId == vram && s->psxTextureOutputSTP &&
		    s->allowAnisotropic && !s->mesh && !s->sceneryDepth && !s->debugText &&
		    (s->texFormat == TF_4_BIT || s->texFormat == TF_8_BIT) && (s->numVerts == 3 || s->numVerts == 6))
		{
			// One triangle or one triangulated quad. CLUT and page are flat
			// attributes, so a single decision covers the entire primitive.
			const GrVertex *v = vertices + s->startVertex;
			simple = (s->numVerts == 3 || v[0].clut == v[3].clut) &&
			         NativeRenderer_PaletteNoBlend(s->texFormat, (u16)v[0].clut);
		}
		if (simple)
		{
			s->psxTexturedSemiTrans = false;
			s->blendMode = BM_NONE;
			if (previous && runs[used-1].startVertex + runs[used-1].numVerts == s->startVertex &&
			    NativeGpu_SameState(&runs[used-1], s))
			{
				runs[used-1].numVerts += s->numVerts;
				continue;
			}
		}
		previous = simple;
		if (used != i) { runs[used] = *s; }
		++used;
	}
	return used;
}

static bool NativeGpu_SameSurface(const GPUDrawSplit *a, const GPUDrawSplit *b)
{
	return NativeGpu_BatchCandidate(b) && NativeGpu_SameState(a,b);
}

static SceneryRect NativeGpu_ProjectedBounds(const GrVertex *v, int count)
{
	SceneryRect box = {v->x, v->y, v->x, v->y};
	for (int i=0;i<count;i++)
	{
		const GrVertex *p=&v[i];
		NativeGpu_Extend(&box,(SceneryRect){p->x,p->y,p->x,p->y});
		if (p->w>0 && p->previousW>0)
		{
			NativeGpu_Extend(&box,(SceneryRect){p->previousX,p->previousY,p->previousX,p->previousY});
		}
	}
	return box;
}

// On regular PSX surfaces the solid and STP parts of a textured primitive
// are normally separate draws. Only combine consecutive identical states,
// and only when neither pass can touch pixels in an earlier primitive.
static void NativeGpu_BatchTwoPass(GPUDrawSplit *runs, int count, const GrVertex *vertices)
{
	GPUDrawSplit *group=NULL;
	SceneryRect bounds={0};
	bool measured=false;
	for (int i=0;i<count;i++)
	{
		GPUDrawSplit *next=&runs[i];
		if (!next->psxTexturedSemiTrans || next->mesh || !next->drawenv.dfe || next->debugText ||
		    next->numVerts<=0 || next->numVerts>NATIVE_GPU_MAX_VERTICES_PER_PRIMITIVE)
		{
			group=NULL;
			continue;
		}
		if (group && group->blendMode==next->blendMode && group->startVertex+group->numVerts==next->startVertex &&
		    NativeGpu_SameState(group,next))
		{
			if (!measured) { bounds=NativeGpu_ProjectedBounds(vertices+group->startVertex,group->numVerts); }
			SceneryRect box=NativeGpu_ProjectedBounds(vertices+next->startVertex,next->numVerts);
			if (box.left>bounds.right+1 || box.right<bounds.left-1 || box.top>bounds.bottom+1 || box.bottom<bounds.top-1)
			{
				NativeGpu_Extend(&bounds,box);
				group->numVerts+=next->numVerts;
				next->joined=true;
				measured=true;
				continue;
			}
			bounds=box;
			measured=true;
		}
		else { measured=false; }
		group=next;
	}
}

static void NativeGpu_JoinRange(GPUDrawSplit **tail, GPUDrawSplit *next)
{
	(*tail)->nextRange = (int)(next - *tail);
	next->joined = true;
	*tail = next;
}

static void NativeGpu_BatchScenery(GPUDrawSplit *runs, int count, const NativeMeshRef *vertices)
{
	for (int i = 0; i + 2 < count; ++i)
	{
		GPUDrawSplit *a = &runs[i], *b = a + 1;
		if (!NativeGpu_BatchCandidate(a) || !NativeGpu_SameSurface(a, b) ||
		    a->blendMode == b->blendMode || !NativeGpu_SameSurface(a, b + 1)) { continue; }
		GPUDrawSplit *lastA = a, *lastB = b;
		SceneryRect box = NativeGpu_SweptPoint(vertices + b->startVertex);
		int end = i + 2, pending = i + 1;
		while (end < count && end - i < SCENERY_BATCH_LIMIT)
		{
			GPUDrawSplit *next = &runs[end];
			if (!NativeGpu_SameSurface(a, next)) { break; }
			if (next->blendMode == a->blendMode)
			{
				if (pending >= 0)
				{
					const GPUDrawSplit *s = &runs[pending];
					// Bound the CPU work for large runs of opaque terrain.
					if (s->numVerts > 96) { break; }
					for (int v = 0; v < s->numVerts; ++v)
					{
						NativeGpu_Extend(&box, NativeGpu_SweptPoint(vertices + s->startVertex + v));
					}
					pending = -1;
				}
				if (!NativeGpu_PassesRange(vertices + next->startVertex, next->numVerts, &box)) { break; }
				NativeGpu_JoinRange(&lastA, next);
			}
			else if (next->blendMode == b->blendMode && pending < 0)
			{
				NativeGpu_JoinRange(&lastB, next);
				pending = end;
			}
			else { break; }
			++end;
		}
		if (end > i + 2) { i = end - 1; }
	}
}
