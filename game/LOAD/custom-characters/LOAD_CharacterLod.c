// Called once per loaded import after relocation and animation transfer.
// Collapse connected edges to existing vertices, so every reduced vertex can
// follow an original animation trajectory. No edits to the source geometry.
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { LOD_MIN_FACES = 2200, LOD_MAX_POINTS = 8192, LOD_HASH_SLOTS = 16384 };

typedef struct
{
	float p[3];
	int parent, first, target;
	unsigned uv, newUV;
	float cost;
	bool seam, locked;
} CharacterLodPoint;

typedef struct
{
	int v[3], next[3];
	struct TextureLayout tex;
} CharacterLodFace;

static unsigned CharacterLod_UV(const struct TextureLayout *tex, int i)
{
	const u8 *uv = (const u8 *)tex + i*4;
	return uv[0] | ((unsigned)uv[1] << 8);
}

static void CharacterLod_SetUV(struct TextureLayout *tex, int i, unsigned value)
{
	u8 *uv = (u8 *)tex + i*4;
	uv[0] = (u8)value;
	uv[1] = (u8)(value >> 8);
}

static const u8 *CharacterLod_XYZ(const struct ModelFrame *frame, int vertex)
{
	return (const u8 *)frame + frame->vertexOffset + 3*vertex;
}

// Reconnect vertices that fell out of the original 192-slot transform cache.
// A coincident hand and wheel must remain distinct if they ever move apart.
static bool CharacterLod_Same(const struct ModelHeader *src, int a, int b)
{
	if (memcmp(CharacterLod_XYZ(src->ptrFrameData,a),CharacterLod_XYZ(src->ptrFrameData,b),3)) { return false; }
	for (u32 i=0; i<src->numAnimations; i++)
	{
		const struct ModelAnim *anim = src->ptrAnimations[i];
		for (int j=0; j<CharacterAnim_StoredFrames(anim); j++)
		{
			const struct ModelFrame *f = CharacterAnim_Frame(anim,j);
			if (memcmp(CharacterLod_XYZ(f,a),CharacterLod_XYZ(f,b),3)) { return false; }
		}
	}
	return true;
}

static void CharacterLod_Normal(const float *a, const float *b, const float *c, float *n)
{
	float x=b[0]-a[0], y=b[1]-a[1], z=b[2]-a[2];
	float u=c[0]-a[0], v=c[1]-a[1], w=c[2]-a[2];
	n[0]=y*w-z*v; n[1]=z*u-x*w; n[2]=x*v-y*u;
}

static float CharacterLod_Dot(const float *a, const float *b)
{
	return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
}

// Do not flip faces, collapse a disconnected patch, or move a texture seam.
// Each pass moves at most one corner of every surviving triangle.
static bool CharacterLod_Safe(CharacterLodPoint *points, CharacterLodFace *faces, int from, int to)
{
	int removed=0, kept=0;
	for (int edge=points[from].first; edge>=0; edge=faces[edge/3].next[edge%3])
	{
		CharacterLodFace *f=&faces[edge/3];
		int b=f->v[(edge+1)%3], c=f->v[(edge+2)%3];
		if (points[b].locked || points[c].locked) { return false; }
		if (b==to || c==to) { removed++; continue; }
		float n[3], next[3];
		CharacterLod_Normal(points[from].p,points[b].p,points[c].p,n);
		CharacterLod_Normal(points[to].p,points[b].p,points[c].p,next);
		float d=CharacterLod_Dot(n,next);
		if (CharacterLod_Dot(n,n)>0 && (d<=0 || d*d<0.32f*CharacterLod_Dot(n,n)*CharacterLod_Dot(next,next))) { return false; }
		kept++;
	}
	return kept && removed && removed<=2;
}

static int CharacterLod_Collapse(CharacterLodPoint *p, int count, CharacterLodFace *faces, int n, int goal)
{
	for (int pass=0; pass<14 && n>goal; pass++)
	{
		for (int i=0; i<count; i++)
		{
			p[i].first=-1; p[i].parent=i; p[i].locked=false; p[i].seam=false;
			p[i].cost=1e20f; p[i].target=-1;
		}
		for (int i=0; i<n; i++)
		{
			CharacterLodFace *f=faces+i;
			for (int j=0; j<3; j++)
			{
				CharacterLodPoint *a=&p[f->v[j]];
				unsigned uv=CharacterLod_UV(&f->tex,j);
				if (a->first>=0)
				{
					const struct TextureLayout *t=&faces[a->first/3].tex;
					if (a->uv!=uv || t->tpage!=f->tex.tpage || t->clut!=f->tex.clut) { a->seam=true; }
				}
				a->uv=uv;
				f->next[j]=a->first;
				a->first=3*i+j;
			}
		}
		for (int i=0; i<n; i++)
		{
			CharacterLodFace *f=faces+i;
			for (int j=0; j<3; j++)
			{
				CharacterLodPoint *a=&p[f->v[j]];
				if (a->seam) { continue; }
				for (int k=0; k<3; k++)
				{
					if (k==j) { continue; }
					const float *b=p[f->v[k]].p;
					float delta[3]={b[0]-a->p[0],b[1]-a->p[1],b[2]-a->p[2]};
					unsigned uv=CharacterLod_UV(&f->tex,k);
					float du=(int)(uv&255)-(int)(a->uv&255), dv=(int)(uv>>8)-(int)(a->uv>>8);
					float cost=CharacterLod_Dot(delta,delta)+0.12f*(du*du+dv*dv);
					if (cost<a->cost) { a->cost=cost; a->target=f->v[k]; a->newUV=uv; }
				}
			}
		}
		int expected=n;
		float radius=fminf(5.0f+pass*1.6f,18.0f);
		for (int i=0; i<count && expected>goal; i++)
		{
			int t=p[i].target;
			if (t<0 || p[i].locked || p[t].locked || p[i].cost>radius*radius ||
			    !CharacterLod_Safe(p,faces,i,t)) { continue; }
			p[i].parent=t;
			p[i].locked=p[t].locked=true;
			for (int edge=p[i].first; edge>=0; edge=faces[edge/3].next[edge%3])
			{
				CharacterLodFace *f=&faces[edge/3];
				if (f->v[(edge+1)%3]==t || f->v[(edge+2)%3]==t) { expected--; }
			}
		}
		int out=0;
		for (int i=0; i<n; i++)
		{
			CharacterLodFace *f=faces+i;
			for (int j=0; j<3; j++)
			{
				int a=f->v[j];
				if (p[a].parent!=a) { f->v[j]=p[a].parent; CharacterLod_SetUV(&f->tex,j,p[a].newUV); }
			}
			if (f->v[0]!=f->v[1] && f->v[1]!=f->v[2] && f->v[2]!=f->v[0]) { faces[out++]=*f; }
		}
		n=out;
	}
	return n;
}

static void CharacterLod_Frame(struct ModelFrame *out, const struct ModelFrame *src, const int *order, int n)
{
	*out=*src;
	out->vertexOffset=sizeof(*out);
	u8 *stream=(u8 *)(out+1);
	for (int i=0; i<n; i++) { memcpy(stream+3*i,CharacterLod_XYZ(src,order[i]),3); }
}

// Encode the reduced triangles back into the native format. The texture pixels,
// colours, physical size, clip order and animation timing are shared unchanged.
static struct ModelHeader *CharacterLod_Encode(const struct ModelHeader *src, CharacterLodFace *faces, int n,
                                              int originalPoints, int reserve, int *order, u32 *words)
{
	int slot[256], next=64, points=0;
	for (int i=0; i<256; i++) { slot[i]=-1; }
	// Reuse the most recent slot for each vertex until the ring overwrites it.
	int *where=calloc(originalPoints,sizeof(*where));
	if (!where) { return NULL; }
	for (int i=0; i<n*3; i++)
	{
		int v=faces[i/3].v[i%3], s=where[v];
		u32 flags=i%3 ? 0 : 0x80000000u;
		if (slot[s]==v) { flags|=0x04000000u; }
		else
		{
			if (points>=originalPoints) { free(where); return NULL; }
			s=next++;
			if (next==256) { next=64; }
			where[v]=s; slot[s]=v; order[points++]=v;
		}
		words[i+1]=flags|((u32)s<<16)|(i/3+1);
	}
	free(where);
	words[0]=1; words[3*n+1]=0xffffffffu;
	int frameBytes=(sizeof(struct ModelFrame)+3*points+3)&~3;
	int commandBytes=(n*3+2)*sizeof(u32);
	int bytes=sizeof(struct ModelHeader)+commandBytes+n*(sizeof(struct TextureLayout *)+sizeof(struct TextureLayout))
	          +frameBytes+src->numAnimations*(sizeof(struct ModelAnim *)+sizeof(struct ModelAnim));
	// Optional detail must never displace a driver or exceed the allocated pack.
	const int limit=4*1024*1024;
	for (u32 i=0; i<src->numAnimations; i++)
	{
		int frames=CharacterAnim_StoredFrames(src->ptrAnimations[i]);
		if (frames>(limit-bytes)/frameBytes) { return NULL; }
		bytes+=frames*frameBytes;
	}
	if (reserve>=0 && MEMPACK_GetFreeBytes()-reserve<(int)MEMPACK_ALIGN_SIZE(bytes)) { return NULL; }
	struct ModelHeader *h=reserve<0 ? malloc(bytes) : MEMPACK_AllocMem(bytes,"character detail");
	if (!h) { return NULL; }
	*h=*src;
	u8 *out=(u8 *)(h+1);
	h->ptrCommandList=(u32)(uintptr_t)out;
	memcpy(out,words,commandBytes); out+=commandBytes;
	h->ptrTexLayout=(struct TextureLayout **)out;
	out+=n*sizeof(*h->ptrTexLayout);
	for (int i=0; i<n; i++)
	{
		h->ptrTexLayout[i]=(struct TextureLayout *)out;
		*h->ptrTexLayout[i]=faces[i].tex;
		out+=sizeof(struct TextureLayout);
	}
	h->ptrFrameData=(struct ModelFrame *)out;
	CharacterLod_Frame(h->ptrFrameData,src->ptrFrameData,order,points);
	out+=frameBytes;
	h->ptrAnimations=src->numAnimations ? (struct ModelAnim **)out : NULL;
	out+=src->numAnimations*sizeof(*h->ptrAnimations);
	for (u32 i=0; i<src->numAnimations; i++)
	{
		const struct ModelAnim *clip=src->ptrAnimations[i];
		struct ModelAnim *dest=(struct ModelAnim *)out;
		h->ptrAnimations[i]=dest;
		*dest=*clip;
		dest->frameSize=(s16)frameBytes;
		out+=sizeof(*dest);
		for (int j=0; j<CharacterAnim_StoredFrames(clip); j++)
		{
			CharacterLod_Frame((struct ModelFrame *)out,CharacterAnim_Frame(clip,j),order,points);
			out+=frameBytes;
		}
	}
	return h;
}

// Only operates on validated, relocated triangle lists produced by our importer.
// Compressed, multi-part, small or unsupported models use the original unchanged.
static struct ModelHeader *CharacterLod_Build(const struct Model *model, int reserve)
{
	if (!model || model->numHeaders!=1 || !model->headers) { return NULL; }
	const struct ModelHeader *src=model->headers;
	if (src->flags!=NATIVE_MODEL_TEXTURE_INDEX16 || src->unk3 || src->animtex || !src->ptrFrameData ||
	    !src->ptrCommandList || !src->ptrTexLayout || src->numAnimations>32 ||
	    (src->numAnimations && !src->ptrAnimations)) { return NULL; }
	const u32 *cmd=(const u32 *)(uintptr_t)src->ptrCommandList + 1;
	int corners=0, points=0;
	for (; cmd[corners]!=0xffffffffu; corners++)
	{
		u32 c=cmd[corners];
		if (corners>=65535*3 || ((c>>24)&~4u)!=(corners%3 ? 0u : 128u) ||
		    ((c>>16)&255)<64 || !(c&65535) || !src->ptrTexLayout[(c&65535)-1]) { return NULL; }
		if (!(c&0x04000000u)) { points++; }
	}
	if (corners%3 || corners<3*LOD_MIN_FACES || !points || points>LOD_MAX_POINTS) { return NULL; }
	for (u32 i=0; i<src->numAnimations; i++)
	{
		const struct ModelAnim *clip=src->ptrAnimations[i];
		if (!clip || clip->ptrDeltaArray || clip->frameSize<(int)sizeof(struct ModelFrame)+points*3) { return NULL; }
	}
	int n=corners/3, slot[256], index=0;
	struct ModelHeader *result=NULL;
	CharacterLodFace *faces=malloc(n*sizeof(*faces));
	CharacterLodPoint *p=calloc(points,sizeof(*p));
	int *hash=calloc(LOD_HASH_SLOTS,sizeof(*hash));
	u32 *words=malloc((corners+2)*sizeof(*words));
	if (!faces || !p || !hash || !words) { goto done; }
	for (int i=0; i<256; i++) { slot[i]=-1; }
	const float scale[3]={src->scale.x,src->scale.z,src->scale.y};
	const float unit=fmaxf(1,fmaxf(scale[0],fmaxf(scale[1],scale[2])));
	for (int i=0; i<corners; i++)
	{
		const u32 c=cmd[i];
		int s=(c>>16)&255;
		if (!(c&0x04000000u))
		{
			const u8 *xyz=CharacterLod_XYZ(src->ptrFrameData,index);
			u32 key=(xyz[0]|(xyz[1]<<8)|(xyz[2]<<16))*2654435761u;
			int h=key>>18;
			while (hash[h] && !CharacterLod_Same(src,index,hash[h]-1)) { h=(h+1)&(LOD_HASH_SLOTS-1); }
			if (!hash[h]) { hash[h]=index+1; }
			slot[s]=hash[h]-1;
			for (int k=0;k<3;k++) { p[index].p[k]=xyz[k]*scale[k]/unit; }
			index++;
		}
		if (slot[s]<0) { goto done; }
		faces[i/3].v[i%3]=slot[s];
		if (!(i%3)) { faces[i/3].tex=*src->ptrTexLayout[(c&65535)-1]; }
	}
	// Keep at least 1350 faces and roughly one third on the heaviest imports.
	int goal=n/3>1350 ? n/3 : 1350;
	int reduced=CharacterLod_Collapse(p,points,faces,n,goal);
	// The last interior edge removes two faces, so an odd target can
	// legitimately finish one triangle under the requested count.
	if (reduced>=goal-1 && reduced<n*9/10)
	{
		result=CharacterLod_Encode(src,faces,reduced,points,reserve,hash,words);
	}
done:
	free(words); free(hash); free(p); free(faces);
	return result;
}
