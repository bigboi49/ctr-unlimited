// Host previews of the podium actors, detached from the Adventure hub.
// Bake strip topology once, keep the original clip timing, and share the
// retail bitstream decoder with RenderBucket. Only two poses are needed
// for projection, even on a long imported clip.
#include <game/LOAD/PodiumPreview.h>
#include <platform/graphics/native_scenery.h>

enum
{
	PREVIEW_PODIUM_VARIANT=1, PREVIEW_PAGE=256, PREVIEW_MAX_PAGES=64,
	PREVIEW_FRAME_TIME=32, PREVIEW_MAX_TRIANGLES=65535,
	PREVIEW_MAX_FRAMES=1200, PREVIEW_MAX_STREAM=8192,
};

typedef NativeAttachmentPoint PreviewPoint;
typedef NativeAttachmentCorner PreviewCorner;
typedef NativeAttachmentFace PreviewFace;
typedef struct
{
	const struct ModelFrame *frame;
	const u32 *delta;
	const struct ModelFrame *next;
} PreviewFrame;

struct PodiumPreview
{
	struct ModelHeader *reduced;
	void *buffer;
	struct NativeModelTextureLease *textures;
	struct { u32 src,key; struct NativeModelTextureLease *lease; } pages[PREVIEW_MAX_PAGES];
	int pageCount,vertexCount,frameCount;
	u32 faceCount,flatCount;
	PreviewFace *faces;
	PreviewFrame frames[PREVIEW_MAX_FRAMES];
	PreviewPoint *pose[2],*screen;
	PreviewPoint scale,center;
	float height,span;
};

void PodiumPreview_Free(struct PodiumPreview *actor)
{
	if (!actor) { return; }
	for (int j=0;j<actor->pageCount;j++) { NativeModelTextures_ReleasePreview(actor->pages[j].lease); }
	NativeModelTextures_ReleasePreview(actor->textures);
	free(actor->reduced);
	free(actor->faces);
	free(actor->pose[0]);
	free(actor->pose[1]);
	free(actor->screen);
	free(actor->buffer);
	free(actor);
}

static void *PodiumPreview_File(int index,u32 *size)
{
	struct BigHeader *big=sdata->ptrBigfile1;
	int capacity=big?LOAD_GetBigfileEntryBytes(big,index):0;
	if (capacity<=0 || capacity>LOAD_CHARACTER_MODEL_HOST_MAX_BYTES) { return NULL; }
	void *buffer=malloc(capacity);
	if (buffer && !LOAD_ReadFile_ex(big,LT_GETADDR,index,buffer,size,NULL)) { free(buffer); return NULL; }
	return buffer;
}

// Variant two is a single TIM. Resolve its indexed colours off-screen:
// the main menu already uses these VRAM addresses for UI artwork.
static u32 PodiumPreview_Page(struct PodiumPreview *actor,const struct VramHeader *tim,u16 page,u16 clut)
{
	u32 src=((u32)(page&~0x60)<<16)|clut;
	for (int i=0;i<actor->pageCount;i++)
	{
		if (actor->pages[i].src==src) { return actor->pages[i].key; }
	}
	if (!tim || actor->pageCount>=PREVIEW_MAX_PAGES || (page&0x180)) { return 0; }
	const u16 *pixels=(const u16 *)VRAMHEADER_GETPIXLES(tim);
	const RECT r=tim->rect;
	int x=(page&15)*64-r.x, y=(page&16)*16-r.y;
	int cx=(clut&63)*16-r.x, cy=(clut>>6)-r.y;
	if (x<0 || y<0 || x+PREVIEW_PAGE/4>r.w || y+PREVIEW_PAGE>r.h ||
	    cx<0 || cx+16>r.w || cy<0 || cy>=r.h) { return 0; }
	const u16 *palette=pixels+cy*r.w+cx;
	u32 colors[16];
	for (int i=0;i<16;i++)
	{
		u32 c=palette[i];
		colors[i]=c?0xff000000u|((c&31)*255/31)|((((c>>5)&31)*255/31)<<8)|((((c>>10)&31)*255/31)<<16):0;
	}
	u32 *image=malloc(PREVIEW_PAGE*PREVIEW_PAGE*sizeof(*image));
	if (!image) { return 0; }
	for (int j=0;j<PREVIEW_PAGE;j++)
	{
		const u16 *line=pixels+(y+j)*r.w+x;
		for (int i=0;i<PREVIEW_PAGE;i++)
		{
			image[j*PREVIEW_PAGE+i]=colors[(line[i/4]>>(4*(i&3)))&15];
		}
	}
	int k=actor->pageCount;
	u32 key=NativeModelTextures_PreviewPage((u8 *)image,&actor->pages[k].lease);
	free(image);
	if (key)
	{
		actor->pages[k].key=key;
		actor->pages[k].src=src;
		actor->pageCount++;
	}
	return key;
}

static int PodiumPreview_Material(const void *a,const void *b)
{
	const PreviewFace *l=a,*r=b;
	return (l->key>r->key)-(l->key<r->key);
}

// Decode the strip first. A caller can pack just the visible faces into a
// dedicated page before any retail palette is uploaded.
static bool PodiumPreview_Unpack(struct PodiumPreview *actor,const struct ModelHeader *h)
{
	const bool extended=(h->flags&NATIVE_MODEL_TEXTURE_INDEX16)!=0;
	const u32 *cmd=(const u32 *)h->ptrCommandList;
	if (!cmd || !h->ptrColors) { return false; }
	int corners=0;
	for (const u32 *p=cmd+1;*p!=UINT32_MAX;p++)
	{
		if ((*p>>16) && ++corners>3*PREVIEW_MAX_TRIANGLES) { return false; }
	}
	actor->faces=calloc(corners,sizeof(*actor->faces));
	if (!actor->faces) { return false; }
	u16 cache[RENDER_BUCKET_STACK_ENTRIES]={0};
	PreviewCorner strip[4]={0};
	int length=0;
	u32 first=0;
	while (*++cmd!=UINT32_MAX)
	{
		u32 c=*cmd;
		if (!(c>>16))
		{
			strip[1].color=strip[2].color=h->ptrColors[(c>>9)&127];
			strip[3].color=h->ptrColors[(c>>2)&127];
			continue;
		}
		unsigned flags=c>>24, slot=(c>>16)&255;
		if (!(flags&4))
		{
			if (actor->vertexCount>=PREVIEW_MAX_STREAM) { return false; }
			cache[slot]=(u16)actor->vertexCount++;
		}
		if (cache[slot]>=actor->vertexCount) { return false; }
		strip[0]=strip[1]; strip[1]=strip[2]; strip[2]=strip[3];
		strip[3]=(PreviewCorner){.vertex=cache[slot],.color=h->ptrColors[extended?0:(c>>9)&127]};
		if (flags&0x80) { length=0; }
		if (!length) { first=c; }
		if (length>2 && (flags&0x40)) { strip[1]=strip[0]; }
		if (++length<3) { continue; }
		if (actor->faceCount>=PREVIEW_MAX_TRIANGLES) { return false; }
		PreviewFace *f=actor->faces+actor->faceCount++;
		memcpy(f->corner,strip+1,sizeof(f->corner));
		int index=(length==3?first:c)&(extended?0xffff:0x1ff);
		const struct TextureLayout *tex=index && h->ptrTexLayout ? h->ptrTexLayout[index-1]:NULL;
		if (!tex) { actor->flatCount++; continue; }
		f->key=(u32)tex->tpage<<16|tex->clut;
		f->corner[0].u=tex->u0; f->corner[0].v=tex->v0;
		f->corner[1].u=tex->u1; f->corner[1].v=tex->v1;
		f->corner[2].u=tex->u2; f->corner[2].v=tex->v2;
	}
	return actor->faceCount && actor->vertexCount;
}

static bool PodiumPreview_Topology(struct PodiumPreview *actor,const struct ModelHeader *h,const struct VramHeader *tim)
{
	if (!PodiumPreview_Unpack(actor,h)) { return false; }
	for (u32 i=0;i<actor->faceCount;i++)
	{
		PreviewFace *f=actor->faces+i;
		if (!f->key || ((f->key>>16)&NATIVE_MODEL_HOST_TPAGE)) { continue; }
		f->key=PodiumPreview_Page(actor,tim,(u16)(f->key>>16),(u16)f->key);
		if (!f->key) { return false; }
	}
	qsort(actor->faces,actor->faceCount,sizeof(*actor->faces),PodiumPreview_Material);
	return true;
}

// A delta describes X, vertical, depth in the compressed stream. Its
// accumulators wrap at one byte, just as they do in RenderBucket.
static void PodiumPreview_DecodeFrame(int vertexCount,PreviewPoint k,PreviewFrame pose,PreviewPoint *positions)
{
	const struct ModelFrame *frame=pose.frame;
	const u8 *src=(const u8 *)frame+frame->vertexOffset;
	int bits=0,x=0,y=0,z=0;
	for (int i=0;i<vertexCount;i++)
	{
		if (pose.delta)
		{
			u32 d=pose.delta[i];
			RenderBucket_ReadDeltaComponentFromStream(src,&bits,(d>>6)&7,2*RenderBucket_SignExtendBits(d>>25,7),&x);
			RenderBucket_ReadDeltaComponentFromStream(src,&bits,(d>>3)&7,RenderBucket_SignExtendBits(d>>17,8),&y);
			RenderBucket_ReadDeltaComponentFromStream(src,&bits,d&7,RenderBucket_SignExtendBits(d>>9,8),&z);
		}
		else { x=src[0]; y=src[2]; z=src[1]; src+=3; }
		positions[i]=(PreviewPoint){(frame->pos.x+(u8)x)*k.x,(frame->pos.y+(u8)y)*k.y,(frame->pos.z+(u8)z)*k.z};
	}
}

static void PodiumPreview_Decode(const struct PodiumPreview *actor,PreviewFrame pose,PreviewPoint *positions)
{
	PodiumPreview_DecodeFrame(actor->vertexCount,actor->scale,pose,positions);
}

static bool PodiumPreview_Clips(struct PodiumPreview *actor,const struct ModelHeader *h)
{
	actor->scale=(PreviewPoint){h->scale.x,h->scale.y,h->scale.z};
	for (u32 i=0;i<h->numAnimations;i++)
	{
		const struct ModelAnim *a=h->ptrAnimations[i];
		if (!a) { continue; }
		int count=a->numFrames&0x7fff;
		// Retail interpolated clips store one pose every two ticks.
		bool half=(a->numFrames&0x8000)!=0;
		if (count>PREVIEW_MAX_FRAMES-actor->frameCount) { return false; }
		const u8 *start=(const u8 *)(a+1);
		for (int j=0;j<count;j++)
		{
			const u8 *p=start+(j>>half)*(u16)a->frameSize;
			const struct ModelFrame *frame=(const struct ModelFrame *)p;
			const struct ModelFrame *next=half && (j&1)?(const struct ModelFrame *)(p+(u16)a->frameSize):NULL;
			actor->frames[actor->frameCount++]=(PreviewFrame){frame,a->ptrDeltaArray,next};
		}
	}
	if (!actor->frameCount && h->ptrFrameData)
	{
		actor->frames[actor->frameCount++]=(PreviewFrame){h->ptrFrameData,(const u32 *)h->unk3,NULL};
	}
	if (!actor->frameCount) { return false; }
	size_t bytes=actor->vertexCount*sizeof(PreviewPoint);
	actor->pose[0]=malloc(bytes);
	actor->pose[1]=malloc(bytes);
	actor->screen=malloc(bytes);
	if (!actor->pose[0] || !actor->pose[1] || !actor->screen) { return false; }
	// A single fit for the entire performance. Jumping changes neither
	// the foot anchor nor the scale. A wide gesture needs room on its step.
	PreviewPoint lo={INFINITY,INFINITY,INFINITY}, hi={-INFINITY,-INFINITY,-INFINITY};
	for (int j=0;j<actor->frameCount;j++)
	{
		PreviewFrame frame=actor->frames[j];
		if (frame.next && j+1<actor->frameCount && frame.next==actor->frames[j+1].frame) { continue; }
		PodiumPreview_Decode(actor,frame,actor->pose[0]);
		for (int i=0;i<actor->vertexCount;i++)
		{
			PreviewPoint p=actor->pose[0][i];
			lo.x=fminf(lo.x,p.x); lo.y=fminf(lo.y,p.y); lo.z=fminf(lo.z,p.z);
			hi.x=fmaxf(hi.x,p.x); hi.y=fmaxf(hi.y,p.y); hi.z=fmaxf(hi.z,p.z);
		}
	}
	actor->center=(PreviewPoint){(lo.x+hi.x)*.5f,lo.y,(lo.z+hi.z)*.5f};
	actor->height=hi.y-lo.y;
	actor->span=fmaxf(hi.x-lo.x,(hi.z-lo.z)*.68f);
	return actor->height>0 && actor->span>0;
}

struct PodiumPreview *PodiumPreview_Load(struct CharacterReference racer,bool win)
{
	if (racer.baseID<0 || racer.baseID>NITROS_OXIDE) { return NULL; }
	struct PodiumPreview *a=calloc(1,sizeof(*a));
	if (!a) { return NULL; }
	struct VramHeader *tim=NULL;
	unsigned char installedQuality = 0;
	if (racer.identity)
	{
		const struct NativeCharacterMetadata *entry=NativeCharacterLibrary_Find(racer.identity);
		const char *path=NULL;
		int role=win?NATIVE_CHARACTER_MODEL_PODIUM_WIN:NATIVE_CHARACTER_MODEL_PODIUM_LOSE;
		for (int i=0;i<2 && !path;i++) { path=NativeCharacterLibrary_ModelPath(entry,role+1-i); }
		if (!path && !win) { path=NativeCharacterLibrary_ModelPath(entry,NATIVE_CHARACTER_MODEL_PODIUM_WIN); }
		size_t bytes;
		if (path) { a->buffer=LOAD_ReadCustomCharacterFileOwned(path,LOAD_CHARACTER_MODEL_HOST_MAX_BYTES,&bytes,&a->textures,&installedQuality); }
	}
	else
	{
		// The disc has only one performance for Oxide.
		int base=win && racer.baseID!=NITROS_OXIDE ? BI_DANCEMODELWIN:BI_DANCEMODELLOSE;
		u32 size=0;
		a->buffer=PodiumPreview_File(base+racer.baseID*LOAD_PODIUM_MODEL_FILE_STRIDE+PREVIEW_PODIUM_VARIANT,&size);
		if (a->buffer && !NativeCharacterModel_Validate(a->buffer,size)) { free(a->buffer); a->buffer=NULL; }
	}
	if (a->buffer && !a->textures)
	{
		u32 size=0;
		tim=PodiumPreview_File(BI_PODIUMVRMS+PREVIEW_PODIUM_VARIANT,&size);
		if (!tim || size<sizeof(*tim) || tim->rect.w<=0 || tim->rect.h<=0 ||
		    (size-sizeof(*tim))/2<(u32)tim->rect.w*tim->rect.h) { free(tim); tim=NULL; }
	}
	bool ok=false;
	if (a->buffer)
	{
		struct Model *model=LOAD_RelocateCustomCharacterModel(a->buffer);
		if (racer.identity && (installedQuality == NATIVE_CHARACTER_QUALITY_LOW || g_config.characterDetail==CHARACTER_DETAIL_LOW)) { a->reduced=CharacterLod_Build(model,-1); }
		const struct ModelHeader *h=a->reduced ? a->reduced : model->headers;
		ok=PodiumPreview_Topology(a,h,tim) && PodiumPreview_Clips(a,h);
	}
	free(tim);
	if (!ok) { PodiumPreview_Free(a); return NULL; }
	return a;
}

static void PodiumPreview_Batch(const struct PodiumPreview *actor,u32 start,u32 count,bool textured)
{
	struct DB *db=GAME_TRACKER->backBuffer;
	NativeSceneryTriangle *batch=NativeScenery_MenuBatch(count,textured,&db->primMem,db->otMem.uiOT);
	if (!batch) { return; }
	for (u32 i=0;i<count;i++)
	{
		const PreviewFace *face=&actor->faces[start+i];
		NativeSceneryTriangle *triangle=batch+i;
		triangle->tpage=(u16)(face->key>>16);
		triangle->clut=(u16)face->key;
		for (int j=0;j<3;j++)
		{
			const PreviewCorner *c=&face->corner[j];
			const PreviewPoint p=actor->screen[c->vertex];
			GrVertex *v=&triangle->vertices[j];
			v->x=p.x; v->y=p.y; v->sceneryDepth=p.z;
			v->r=(u8)c->color; v->g=(u8)(c->color>>8); v->b=(u8)(c->color>>16); v->a=255;
			v->u=c->u; v->v=c->v; v->bright=textured?2:1;
		}
	}
}

void PodiumPreview_Draw(struct PodiumPreview *a,int x,int floor,int width,int height,float yaw,int age)
{
	if (!a || age<0 || width<=0 || height<=0) { return; }
	int frame=age/PREVIEW_FRAME_TIME%a->frameCount;
	PreviewFrame first=a->frames[frame],second=a->frames[(frame+1)%a->frameCount];
	float fraction=(age%PREVIEW_FRAME_TIME)/(float)PREVIEW_FRAME_TIME;
	if (first.next)
	{
		second=(PreviewFrame){first.next,first.delta,NULL};
		fraction=.5f+.5f*fraction;
	}
	else if (second.next)
	{
		second.frame=second.next;
		fraction*=.5f;
	}
	PodiumPreview_Decode(a,first,a->pose[0]);
	PodiumPreview_Decode(a,second,a->pose[1]);
	const float aspect=(16.f/9.f)*Widescreen_GetFactor()/1000.f;
	const float scale=fminf(height/a->height,width/(aspect*a->span));
	const float cs=-cosf(yaw),sn=-sinf(yaw);
	for (int i=0;i<a->vertexCount;i++)
	{
		const PreviewPoint u=a->pose[0][i],v=a->pose[1][i];
		float dx=(u.x+(v.x-u.x)*fraction-a->center.x)*scale;
		float dy=(u.y+(v.y-u.y)*fraction-a->center.y)*scale;
		float dz=(u.z+(v.z-u.z)*fraction-a->center.z)*scale;
		float depth=sn*dx+cs*dz;
		a->screen[i]=(PreviewPoint){x+aspect*(cs*dx-sn*dz),floor-dy-.095f*depth,
		                           32.f/(1.f+(.095f*dy-depth)/220.f)};
	}
	PodiumPreview_Batch(a,0,a->flatCount,false);
	PodiumPreview_Batch(a,a->flatCount,a->faceCount-a->flatCount,true);
}
