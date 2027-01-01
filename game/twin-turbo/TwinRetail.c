// The original race model combines a seated driver and the entire kart.
// Keep the original grip where the hands are baked into it. The front kart,
// rear deck and seat are rendered separately. Nothing here edits a driver.
enum { TWIN_TIM_PARTS=2, TWIN_KART_PAGE=110, TWIN_TRIM_PAGE=111 };
typedef struct
{
    const struct VramHeader *parts[TWIN_TIM_PARTS];
    u32 *pixels;
    int x,y,row;
} TwinAtlas;

// Shared racer textures and their palettes occupy two independent rectangles.
// Resolve them off-screen so the menu and track retain their own VRAM.
static bool Twin_ParseSheet(TwinAtlas *sheet,const u8 *file,size_t bytes)
{
    if (!file || bytes<4) { return false; }
    size_t offset=4;
    for (int i=0;i<TWIN_TIM_PARTS;i++)
    {
        if (bytes-offset<4) { return false; }
        u32 size;
        memcpy(&size,file+offset,sizeof(size));
        offset+=4;
        if (size<sizeof(struct VramHeader) || size>bytes-offset || (size&3)) { return false; }
        const struct VramHeader *v=(const struct VramHeader *)(file+offset);
        const RECT r=v->rect;
        if (r.w<=0 || r.h<=0 || (size-sizeof(*v))/2<(size_t)r.w*r.h) { return false; }
        sheet->parts[i]=v;
        offset+=size;
    }
    return true;
}
static const u16 *Twin_SheetSpan(const TwinAtlas *sheet,int x,int y,int width)
{
    for (int i=0;i<TWIN_TIM_PARTS;i++)
    {
        const struct VramHeader *v=sheet->parts[i];
        const RECT r=v->rect;
        if (x>=r.x && y>=r.y && x+width<=r.x+r.w && y<r.y+r.h)
        {
            return (const u16 *)VRAMHEADER_GETPIXLES(v)+(y-r.y)*r.w+(x-r.x);
        }
    }
    return NULL;
}

// Shared kart tiles in the NTSC-U high-detail sheet. A geometric cutoff
// here would remove shoes, Coco's hair or Roo's feet along with the chassis.
static bool Twin_KartTile(int page,int u,int v)
{
    if (page==TWIN_KART_PAGE)
    {
        return (v==170 && (u==176 || u==208)) || (v==186 && (u==192 || u==193 || u==224));
    }
    if (page!=TWIN_TRIM_PAGE) { return false; }
    return (u>=72 && u<88 && v>=96 && v<112) || (u>=96 && u<160 && v>=48 && v<64) ||
           (u>=152 && u<184 && v>=96 && v<112) || (u>=160 && u<224 && v>=24 && v<40);
}

// Pack a single 256-square texture per rider, rather than one page per
// palette. All UVs stay integral, as in the original driver textures.
static bool Twin_PackFace(TwinAtlas *sheet,PreviewFace *f,int left,int top,int right,int bottom)
{
    const int page=f->key>>16,clut=f->key&65535;
    const u16 *palette=Twin_SheetSpan(sheet,(clut&63)*16,clut>>6,16);
    if (!palette || (page&0x180)) { return false; }
    int w=right-left+1,h=bottom-top+1;
    if (sheet->x+w>PREVIEW_PAGE)
    {
        sheet->y+=sheet->row;
        sheet->x=sheet->row=0;
    }
    if (sheet->y+h>PREVIEW_PAGE) { return false; }
    for (int y=0;y<h;y++)
    {
        const u16 *line=Twin_SheetSpan(sheet,(page&15)*64+left/4,(page&16)*16+top+y,right/4-left/4+1);
        if (!line) { return false; }
        u32 *out=sheet->pixels+(sheet->y+y)*PREVIEW_PAGE+sheet->x;
        for (int x=0;x<w;x++)
        {
            int offset=(left&3)+x;
            const u32 c=palette[(line[offset/4]>>(4*(offset&3)))&15];
            out[x]=c?0xff000000u|((c&31)*255/31)|((((c>>5)&31)*255/31)<<8)|((((c>>10)&31)*255/31)<<16):0;
        }
    }
    for (int i=0;i<3;i++)
    {
        f->corner[i].u=(u8)(sheet->x+f->corner[i].u-left);
        f->corner[i].v=(u8)(sheet->y+f->corner[i].v-top);
    }
    sheet->x+=w;
    if (h>sheet->row) { sheet->row=h; }
    return true;
}
static bool Twin_RetailFaces(struct PodiumPreview *p,TwinAtlas *sheet)
{
    u32 kept=0;
    for (u32 i=0;i<p->faceCount;i++)
    {
        PreviewFace f=p->faces[i];
        if (f.key)
        {
            int left=255,top=255,right=0,bottom=0;
            for (int k=0;k<3;k++)
            {
                const PreviewCorner c=f.corner[k];
                if (c.u<left) { left=c.u; }
                if (c.v<top) { top=c.v; }
                if (c.u>right) { right=c.u; }
                if (c.v>bottom) { bottom=c.v; }
            }
            if (Twin_KartTile(f.key>>16,left,top)) { continue; }
            if (!Twin_PackFace(sheet,&f,left,top,right,bottom)) { return false; }
        }
        p->faces[kept++]=f;
    }
    // Reject a different texture layout instead of attaching a second kart.
    int omitted=(int)(p->faceCount-kept);
    if (omitted<73 || omitted>77 || !kept) { return false; }
    p->faceCount=kept;
    u32 key=NativeModelTextures_PreviewPage((u8 *)sheet->pixels,&p->textures);
    if (!key) { return false; }
    for (u32 i=0;i<kept;i++)
    {
        if (p->faces[i].key) { p->faces[i].key=key; }
    }
    return true;
}
static struct PodiumPreview *Twin_RetailSeat(int id)
{
    if (id<0 || id>=NITROS_OXIDE) { return NULL; }
    struct PodiumPreview *p=calloc(1,sizeof(*p));
    if (!p) { return NULL; }
    struct Model *model=NULL;
    p->buffer=LOAD_ReadRetailCharacterModel(id,0,&model);
    bool success=false;
    if (p->buffer && model && model->headers && model->numHeaders>0)
    {
        // Read just the neutral steering pose. The complete driving clip
        // belongs to the driver, not to the rotating passenger socket.
        struct ModelHeader h=model->headers[0];
        const u32 *delta;
        h.ptrFrameData=CharacterAnim_RestFrame(&h,&delta);
        h.unk3=(u32)(uintptr_t)delta;
        h.numAnimations=0;
        h.ptrAnimations=NULL;
        if (h.ptrFrameData && PodiumPreview_Unpack(p,&h) && PodiumPreview_Clips(p,&h))
        {
            u32 size=0;
            u8 *page=PodiumPreview_File(BI_SHAREDMPKVRM,&size);
            TwinAtlas sheet={.pixels=calloc(PREVIEW_PAGE*PREVIEW_PAGE,sizeof(u32))};
            if (sheet.pixels && Twin_ParseSheet(&sheet,page,size)) { success=Twin_RetailFaces(p,&sheet); }
            free(sheet.pixels);
            free(page);
        }
    }
    if (!success)
    {
        Platform_LogWarn("[Twin Turbo] Driver %d needs the alternate seated pose\n",id);
        PodiumPreview_Free(p);
        return NULL;
    }
    return p;
}
