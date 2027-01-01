// Included by TwinTurbo.c after the preview types. Shared local mesh space
// for the inspection model, its two occupants, rear axle and tailpipes.
typedef struct { s16 x,y,z; } TwinPoint;
typedef struct
{
    const TwinPoint *points;
    const PreviewFace *faces;
    int pointCount,faceCount;
} TwinMesh;
typedef struct { u8 x,y,w,h; u16 first; u32 palette[16]; } TwinTile;
typedef struct { u32 tint; int gain; } TwinPaint;
typedef struct { int body,pivot,lift,axle; } TwinBase;
#include "TwinKits.inc"

static TwinBase Twin_Base(void) { return s_twinMounts[g_twin.body]; }

int Twin_AxleHalf(void) { return s_twinAxleHalf[g_twin.body]; }
int Twin_AxleZ(void) { return Twin_Base().axle; }
int Twin_TailZ(void)
{
    return Twin_Base().body+(g_twin.body==TWIN_WING?-784:s_twinSockets[g_twin.body].z);
}
TwinSocket Twin_Exhaust(void)
{
    TwinSocket socket=s_twinSockets[g_twin.body];
    socket.z+=Twin_Base().body;
    return socket;
}

// Reuse the installed character colour so packs can stay independent.
static TwinPaint Twin_PaintScheme(struct CharacterReference driver)
{
    u32 rgb=0;
    if (driver.identity)
    {
        const struct NativeCharacterMetadata *d=NativeCharacterLibrary_Find(driver.identity);
        if (d) { CustomCharacter_GetMapColor(d,&rgb); }
    }
    if (!rgb && driver.baseID>0 && driver.baseID<GAME_CHARACTER_COUNT && data.ptrColor[driver.baseID+5])
    {
        rgb=Character_ColorToRgb(ColorCode_Load(data.ptrColor[driver.baseID+5]));
    }
    if (!rgb) { return (TwinPaint){0}; }
    return (TwinPaint){((rgb>>16)&255)|(rgb&0xff00)|((rgb&255)<<16),267};
}

static u32 Twin_Texture(const struct CharacterReference driver,struct NativeModelTextureLease **lease)
{
    u32 *pixels=calloc(PREVIEW_PAGE*PREVIEW_PAGE,sizeof(u32));
    if (!pixels) { return 0; }
    const TwinPaint paint=Twin_PaintScheme(driver);
    pixels[0]=0xffffffffu; // Flat colours for flashes, lamps and untextured rider faces.
    for (int i=0;i<len(s_twinTiles);i++)
    {
        const TwinTile *t=&s_twinTiles[i];
        u32 palette[16];
        for (int k=0;k<16;k++)
        {
            u32 c=t->palette[k];
            if (paint.gain && (c&0x80000000u))
            {
                unsigned value=(c>>16)&255;
                if (((c>>8)&255)>value) { value=(c>>8)&255; }
                if ((c&255)>value) { value=c&255; }
                value=value*paint.gain>>8;
                if (value>255) { value=255; }
                c=0;
                for (int shift=0;shift<=16;shift+=8)
                {
                    c|=((((paint.tint>>shift)&255)*value+127)/255)<<shift;
                }
            }
            palette[k]=0xff000000u|c;
        }
        int p=t->first;
        for (int y=0;y<t->h;y++)
        {
            u32 *row=pixels+(t->y+y)*PREVIEW_PAGE+t->x;
            for (int x=0;x<t->w;x++) { row[x]=palette[s_twinIndex[p++]]; }
        }
    }
    const u32 key=NativeModelTextures_PreviewPage((u8 *)pixels,lease);
    free(pixels);
    return key;
}

// Some models have an integral pair of exhausts in the passenger footwell.
// Match the original eight tip vertices in local space once per detail level.
// Match the complete pair before suppressing any faces. Never modify the model,
// texture data or strip commands, which are also used by ordinary Arcade.
typedef struct
{
    const u32 *commands;
    const struct ModelHeader *model;
    u8 *omit;
} TwinPipeMask;

static u8 *Twin_PipeMask(const struct ModelHeader *h)
{
    const u32 *commands=(const u32 *)h->ptrCommandList;
    if (!commands) { return NULL; }
    PreviewFrame frame={h->ptrFrameData,(const u32 *)h->unk3,NULL};
    if (h->numAnimations && h->ptrAnimations && h->ptrAnimations[0])
    {
        const struct ModelAnim *anim=h->ptrAnimations[0];
        frame=(PreviewFrame){(const struct ModelFrame *)(anim+1),anim->ptrDeltaArray,NULL};
    }
    if (!frame.frame) { return NULL; }
    commands++;
    int count=0,vertices=0;
    while (commands[count]!=UINT32_MAX)
    {
        const u32 cmd=commands[count++];
        if ((cmd>>16) && !(cmd&0x04000000)) { vertices++; }
        if (count>3*PREVIEW_MAX_TRIANGLES || vertices>PREVIEW_MAX_STREAM) { return NULL; }
    }
    if (vertices<8) { return NULL; }
    PreviewPoint *points=malloc(vertices*sizeof(*points));
    if (!points) { return NULL; }
    const PreviewPoint scale={h->scale.x,h->scale.y,h->scale.z};
    PodiumPreview_DecodeFrame(vertices,scale,frame,points);
    unsigned found=0;
    for (int i=0;i<vertices;i++)
    {
        const PreviewPoint p=points[i];
        unsigned mask=0;
        for (int j=0;j<len(s_originalNozzles);j++)
        {
            const TwinPoint v=s_originalNozzles[j];
            if (fabsf(p.x/256.f-v.x)<31 && fabsf(p.y/256.f-v.y)<31 && fabsf(p.z/256.f-v.z)<31)
            {
                mask=1u<<j;
                break;
            }
        }
        found|=mask;
        points[i].x=(float)mask;
    }
    u8 *omit=found==255?calloc(count,sizeof(*omit)):NULL;
    int removed=0;
    if (omit)
    {
        int lenStrip=0,n=0;
        unsigned stack[256]={0},strip[4]={0};
        for (int i=0;i<count;i++)
        {
            const u32 cmd=commands[i];
            if (!(cmd>>16)) { continue; }
            const int slot=(cmd>>16)&255;
            if (!(cmd&0x04000000)) { stack[slot]=(unsigned)points[n++].x; }
            strip[0]=strip[1]; strip[1]=strip[2]; strip[2]=strip[3]; strip[3]=stack[slot];
            if (cmd&0x80000000u) { lenStrip=0; }
            if (lenStrip>2 && (cmd&0x40000000)) { strip[1]=strip[0]; }
            if (++lenStrip>=3 && (strip[1]|strip[2]|strip[3])) { omit[i]=1; removed++; }
        }
        if (removed!=20) { free(omit); omit=NULL; }
    }
    free(points);
    return omit;
}
