#include "TwinTurbo.h"
#include <character_icon.h>
#include <math.h>

// Use the same logical 512-pixel canvas, icons and lettering as the adjoining
// timer and item. All state changes happen in the simulation, never here.
static void Twin_Rect(int x,int y,int w,int h,u32 rgb)
{
    if (w<=0 || h<=0) { return; }
    struct DB *db=GAME_TRACKER->backBuffer;
    RECT r={(s16)x,(s16)y,(s16)w,(s16)h};
    Color c=MakeColor(rgb>>16,rgb>>8,rgb);
    CTR_Box_DrawSolidBox(&r,&c,db->otMem.uiOT,&db->primMem);
}
static void Twin_Label(const char *text,int x,int y,int color,int scale)
{
    DecalFont_DrawLineScaledOT((char *)text,(s16)x,(s16)y,FONT_SMALL,JUSTIFY_CENTER|color,
                               scale,GAME_TRACKER->backBuffer->otMem.uiOT);
}
static void Twin_Rail(int x,int y,int width,int height,int value,int maximum,u32 rgb,int flash,int lip)
{
    Color color=MakeColor(rgb>>16,rgb>>8,rgb);
    Color rim=UI_NitroBlend(MakeColor(18,12,22),MakeColor(255,175,27),flash);
    UI_NitroRail(x,y,width,height,UI_NitroRatio(value,maximum),color,rim,flash,lip);
}
static void Twin_Meter(int x,int y,int width,int value,int maximum,u32 rgb)
{
    Twin_Rail(x,y,width,2,value,maximum,rgb,0,1);
}
// Project against the viewport currently being drawn. Do not change the
// GTE matrices used by the following native HUD or by the other seat.
typedef struct {int x,y,z;} TwinPixel;
static TwinPixel Twin_Project(const struct PushBuffer *pb,Vec3 p)
{
    const MATRIX *matrix=&pb->matrix_ViewProj;
    int v[3];
    for (int i=0;i<3;i++)
    {
        v[i]=matrix->t[i]+((matrix->m[i][0]*p.x+matrix->m[i][1]*p.y+matrix->m[i][2]*p.z)>>12);
    }
    int z=v[2]>1?v[2]:1;
    return (TwinPixel){pb->rect.x+pb->rect.w/2+v[0]*pb->distanceToScreen_PREV/z,
        pb->rect.y+pb->rect.h/2+v[1]*pb->distanceToScreen_PREV/z,v[2]};
}
static bool Twin_OnScreen(const RECT *r,TwinPixel p,int edge)
{
    return p.z>90 && p.x>=r->x+edge && p.y>=r->y+edge &&
        p.x<r->x+r->w-edge && p.y<r->y+r->h-edge;
}
static u32 Twin_Ink(const TwinMeter *m)
{
    if (m->recovering) { return 0x50d6ff; }
    return m->hp<=25?0xff4022:m->hp<=55?0xffb122:0x73e639;
}
static void Twin_Health(const TwinMeter *m,int x,int y,int width,bool local)
{
    if (m->shield && m->shieldMax)
    {
        const int strip=m->hp<TWIN_MAX_HP ? y-(local?5:4) : y;
        const u32 ink=m->shieldMax==TWIN_BLUE_SHIELD?0x25bfff:0x32f3d6;
        Twin_Rail(x,strip,width,2,m->shield,m->shieldMax,ink,0,1);
    }
    if (m->hp>=TWIN_MAX_HP) { return; }
    const int h=local?(g_twin.split?3:4):2;
    const int flash=m->hurt>128 ? (m->hurt-128)*4:0;
    if (local)
    {
        // A tiny red cross identifies HP when the driver has several bars.
        const int cx=x-6,cy=y+h/2;
        Twin_Rect(cx-1,cy-2,2,5,0xff3c1b);
        Twin_Rect(cx-3,cy,6,1,0xff5e28);
        Twin_Rect(cx-2,cy-3,4,7,0x160e18);
        Twin_Rect(cx-4,cy-1,8,3,0x160e18);
    }
    Twin_Rail(x,y,width,h,m->hp,TWIN_MAX_HP,Twin_Ink(m),flash,local?2:1);
}

// Tapered, flat-shaded streaks share the subpixel path used for the
// drift meter. The HUD draws front-to-back, with dark backing last.
static void Twin_Stroke(float x0,float y0,float x1,float y1,float r0,float r1,u32 color)
{
    const float dx=x1-x0,dy=y1-y0;
    const float len2=dx*dx+dy*dy;
    if (len2<.05f) { return; }
    const float inv=1.f/sqrtf(len2),nx=dy*inv,ny=-dx*inv;
    UI_NitroQuad((struct NitroPoint){x0+nx*r0,y0+ny*r0},(struct NitroPoint){x0-nx*r0,y0-ny*r0},
                 (struct NitroPoint){x1+nx*r1,y1+ny*r1},(struct NitroPoint){x1-nx*r1,y1-ny*r1},
                 MakeColor(color>>16,color>>8,color));
}

// Only the grenade landing marker follows a world point. The gun always
// uses the viewport centre, even during repairs and recovery.
static TwinPixel Twin_SightPixel(const struct PushBuffer *pb,const TwinTeam *t)
{
    const RECT *r=&pb->rect;
    if (t->meter.aiming && t->lineCount)
    {
        const TwinPixel end=Twin_Project(pb,t->arc[t->lineCount]);
        if (Twin_OnScreen(r,end,16)) { return end; }
    }
    return (TwinPixel){r->x+r->w/2,r->y+r->h/2,0};
}

static void Twin_SightMark(const struct PushBuffer *pb,const TwinTeam *t)
{
    const TwinMeter *m=&t->meter;
    const RECT *r=&pb->rect;
    const bool lob=m->aiming && t->lineCount;
    if (lob)
    {
        for (int k=1;k<t->lineCount;k++)
        {
            const TwinPixel p=Twin_Project(pb,t->arc[k]);
            if (!Twin_OnScreen(r,p,4)) { continue; }
            Twin_Rect(p.x-1,p.y-1,3,2,((k+t->clock/90)&3)?0xffad1b:0xffffe0);
            Twin_Rect(p.x-2,p.y-2,5,4,0x20112b);
        }
    }
    const TwinPixel p=Twin_SightPixel(pb,t);
    const bool ready=TwinRules_SightReady(&t->look,m);
    const bool target=ready && !lob && t->target>=0 && t->target<len(GAME_TRACKER->drivers) &&
        Twin_OnScreen(r,Twin_Project(pb,t->sight),16) &&
        Twin_Visible(GAME_TRACKER->drivers[0],GAME_TRACKER->drivers[t->target]);
    if (target)
    {
        const TwinMeter *rival=&g_twin.teams[t->target].meter;
        if (rival->hp>0) { Twin_Health(rival,p.x-12,p.y-14,24,false); }
    }
    const u32 color=m->hitMark ? (t->shotBlocked?0x50eaff:0xffed35) :
        lob ? 0xffab28 : !ready ? 0x96afc8 : target ? 0xff4824 : 0xfff5d0;
    const int size=lob?11:7;
    for (int sign=-1;sign<=1;sign+=2)
    {
        int x=p.x+sign*size,y=p.y+sign*(size-2);
        Twin_Rect(x-2,p.y,5,1,color);
        Twin_Rect(x-3,p.y-1,7,3,0x11091c);
        Twin_Rect(p.x-1,y-1,3,2,color);
        Twin_Rect(p.x-2,y-2,5,4,0x11091c);
    }
    Twin_Rect(p.x-1,p.y,3,1,color);
    Twin_Rect(p.x-2,p.y-1,5,3,0x11091c);
    if (m->hitMark)
    {
        for (int i=-1;i<=1;i+=2)
        {
            for (int j=-1;j<=1;j+=2)
            {
                const int radius=6+m->hitMark/44;
                Twin_Stroke(p.x+i*3,p.y+j*2,p.x+radius*i,p.y+(radius-1)*j,1.2f,.65f,color);
                Twin_Stroke(p.x+2*i,p.y+1.5f*j,p.x+(radius+1)*i,p.y+radius*j,1.8f,1.2f,0x200d1b);
            }
        }
    }
    if (!lob && (m->heat || m->overheat))
    {
        Twin_Meter(p.x-13,p.y+10,26,m->overheat?m->overheat:m->heat,
                   m->overheat?TWIN_COOL:TWIN_HOT,m->overheat?0xff3312:0xffae21);
    }
}
static void Twin_Spark(int x,int y,bool blocked,bool near)
{
    const u32 flare=blocked?0x43dfff:0xffa00d;
    const float r=near?7.f:4.5f;
    Twin_Rect(x-1,y-1,3,3,0xffffd5);
    for (int k=0;k<5;k++)
    {
        const int a=k*819+((x+y)&511);
        const float dx=MATH_Sin(a)/4096.f,dy=MATH_Cos(a)/4096.f;
        Twin_Stroke(x,y,x+dx*r*.77f,y+dy*r*.77f,1.25f,0,0xfffec4);
        Twin_Stroke(x,y,x+dx*r,y+dy*r,2.0f,0,flare);
    }
}

static void Twin_TracePixels(const struct PushBuffer *pb,const TwinTeam *t)
{
    const TwinPixel a=Twin_Project(pb,t->traceStart),b=Twin_Project(pb,t->traceEnd);
    if (a.z<85 || b.z<85) { return; }
    const bool local=t==g_twin.teams;
    if (t->shotHit && t->muzzle<=TWIN_RATE/3 && Twin_OnScreen(&pb->rect,b,9))
    { Twin_Spark(b.x,b.y,t->shotBlocked,local); }
    const float dx=(float)(b.x-a.x),dy=(float)(b.y-a.y);
    const float len2=dx*dx+dy*dy;
    // Travel over the three driving ticks of a round. Limit the streak
    // length on close crossings so the pack never forms a wall of lasers.
    float u=1.f-((float)(t->muzzle-TWIN_RATE/3)/TWIN_RATE);
    if (u>1) { u=1; }
    const float x=a.x+dx*u,y=a.y+dy*u;
    const TwinPixel tip={(int)x,(int)y,100};
    if (!Twin_OnScreen(&pb->rect,tip,5)) { return; }
    const float width=local?1.6f:1.08f;
    Twin_Rect(tip.x-1,tip.y-1,3,2,0xfffce2);
    if (len2<6.f) { Twin_Rect(tip.x-2,tip.y-2,5,4,0xff9411); return; }
    float span=fminf(.32f,(local?28.f:19.f)/sqrtf(len2));
    const RECT *r=&pb->rect;
    float x0=x-dx*span,y0=y-dy*span;
    if (x0<r->x+3 || x0>r->x+r->w-3 || y0<r->y+3 || y0>r->y+r->h-3) { span=0; }
    if (!span) { return; }
    Twin_Stroke(x0+dx*span*.18f,y0+dy*span*.18f,x,y,.22f,width*.74f,0xfffecd);
    Twin_Stroke(x0,y0,x,y,.23f,width+.63f,0xffa008);
    Twin_Stroke(x0,y0,x,y,.65f,width+1.16f,0x973319);
}

// Each camera gets a short arc on the side that took fire. No full-screen
// flash, arrows or suggested steering input. Shield impacts use cool blue.
static void Twin_Incoming(const struct PushBuffer *pb,const TwinTeam *t)
{
    if (!t->impact || !t->directed) { return; }
    const int bearing=t->hitBearing-(pb->rot.y-ANG_PI);
    const float intensity=t->impact/(float)(TWIN_SECOND*3/10);
    const float x=pb->rect.x+pb->rect.w*.5f,y=pb->rect.y+pb->rect.h*.50f;
    const float ry=pb->rect.h*.24f+intensity*3.f,rx=52.f+intensity*5.f;
    const u32 ink=t->blocked?0x46cbff:intensity>.45f?0xff3724:0xf6681a;
    const u32 shine=t->blocked?0xc6fcff:0xffcf69;
    const int span=64+(int)(44*intensity);
    for (int k=-2;k<2;k++)
    {
        const int a=bearing+k*span,b=a+span;
        const float ax=x-MATH_Sin(a)*rx/4096.f,ay=y-MATH_Cos(a)*ry/4096.f;
        const float bx=x-MATH_Sin(b)*rx/4096.f,by=y-MATH_Cos(b)*ry/4096.f;
        const float h1=(2-abs(k))*(.21f+.6f*intensity);
        const float h2=(2-abs(k+1))*(.21f+.6f*intensity);
        Twin_Stroke(ax,ay-.3f,bx,by-.3f,h1*.31f,h2*.31f,shine);
        Twin_Stroke(ax,ay,bx,by,h1,h2,ink);
        Twin_Stroke(ax,ay,bx,by,h1+.62f,h2+.62f,0x251223);
    }
}
static void Twin_Rivals(struct GameTracker *g,const struct PushBuffer *pb)
{
    const struct Driver *d=g->drivers[0];
    // Keep a full starting pack readable. Give the nearest visible crews
    // priority, independently in each camera, without relying on grid order.
    const TwinTeam *user=&g_twin.teams[0];
    const bool rider=Twin_HumanRider(d) && (!g_twin.split || pb==&g->pushBuffer[1]);
    const bool crosshair=rider && g->elapsedEventTime;
    const bool throwing=user->meter.aiming && user->lineCount;
    const TwinPixel sight=Twin_SightPixel(pb,user);
    enum { MAX_BARS=4 };
    struct TwinBar { TwinPixel p; int slot,width; } bars[RACE_FIELD_CONFIG_MAX_RACERS];
    int count=0;
    for (int i=0;i<len(g->drivers);i++)
    {
        const struct Driver *other=g->drivers[i];
        const TwinTeam *t=&g_twin.teams[i];
        if (!other || !other->instSelf || (other->actionsFlagSet&ACTION_RACE_FINISHED)) { continue; }
        if (!i)
        {
            if (t->muzzle) { Twin_TracePixels(pb,t); }
            continue;
        }
        if (t->meter.hp==TWIN_MAX_HP && t->meter.shield==t->meter.shieldMax && !t->muzzle) { continue; }
        Vec3 top={other->posCurr.x>>8,(other->posCurr.y>>8)+127,other->posCurr.z>>8};
        TwinPixel p=Twin_Project(pb,top);
        if (p.z<250 || p.z>2120 || !Twin_OnScreen(&pb->rect,p,15) || !Twin_Visible(d,other)) { continue; }
        const int w=p.z<1050?20:14;
        bool show=(t->meter.hp<TWIN_MAX_HP || t->meter.shield) && t->meter.hp>0;
        if (p.x>pb->rect.w-106 && p.y<pb->rect.y+30) { show=false; }
        if (abs(p.x-pb->rect.w/2)<27 && p.y>pb->rect.y+pb->rect.h*3/4) { show=false; }
        if (p.x<85 && p.y<pb->rect.y+80) { show=false; }
        if (t->muzzle) { Twin_TracePixels(pb,t); }
        if (!show) { continue; }
        if (crosshair && ((!throwing && i==user->target) ||
            (abs(sight.x-p.x)<26 && abs(sight.y-p.y)<19))) { continue; }
        int j=count++;
        while (j && bars[j-1].p.z>p.z)
        {
            bars[j]=bars[j-1];
            j--;
        }
        bars[j]=(struct TwinBar){p,i,w};
    }
    int used=0;
    for (int i=0;i<count && used<MAX_BARS;i++)
    {
        const struct TwinBar bar=bars[i];
        bool clear=true;
        for (int j=0;j<used;j++)
        {
            if (abs(bar.p.x-bars[j].p.x)<(bar.width+bars[j].width)/2+3 &&
                abs(bar.p.y-bars[j].p.y)<9) { clear=false; break; }
        }
        if (!clear) { continue; }
        bars[used++]=bar;
        Twin_Health(&g_twin.teams[bar.slot].meter,bar.p.x-bar.width/2,bar.p.y,bar.width,false);
    }
}

// Small exhaust glints appear only for a successful lean. Gold marks the
// moment reserves actually increase. Do not prescribe a direction to lean.
static void Twin_LeanLight(const struct PushBuffer *pb,const TwinTeam *t)
{
    const TwinMeter *m=&t->meter;
    if ((!m->correct && !m->earned) || m->recovering) { return; }
    const struct Driver *d=GAME_TRACKER->drivers[0];
    TwinPixel centre=Twin_Project(pb,(Vec3){d->posCurr.x>>8,(d->posCurr.y>>8)+66,d->posCurr.z>>8});
    const int x=pb->rect.x+pb->rect.w/2;
    int y=pb->rect.y+pb->rect.h*78/100;
    if (centre.z>125 && abs(centre.y-y)<pb->rect.h/4) { y=centre.y; }
    if (y>pb->rect.y+pb->rect.h-13) { y=pb->rect.y+pb->rect.h-13; }
    for (int i=0;i<4;i++)
    {
        const int u=(t->clock+109*i)%432;
        const float phase=u/432.f;
        const float wave=4.f*phase*(1.f-phase);
        const float px=x+(i&1?1:-1)*((g_twin.split?15:22)+phase*9);
        const float py=y-(i<2?0:3)-11*phase;
        const float radius=wave*(m->earned?5.5f:3.6f);
        const u32 ink=m->earned?0xffaf12:0x3ef36b;
        for (int k=-1;k<=1;k+=2)
        {
            Twin_Stroke(px,py,px,py+radius*k,.65f,.02f,0xfffee1);
            Twin_Stroke(px,py,px+radius*.8f*k,py,.65f,.02f,0xfffee1);
            Twin_Stroke(px,py,px,py+1.45f*radius*k,1.7f,.03f,ink);
            Twin_Stroke(px,py,px+radius*1.27f*k,py,1.7f,.03f,ink);
        }
    }
}
static void Twin_RiderPanel(struct GameTracker *g,const struct PushBuffer *pb,const TwinTeam *t)
{
    const TwinMeter *m=&t->meter;
    const int y=g_twin.split?pb->rect.y+8:pb->rect.y+pb->rect.h-25;
    const int x=g_twin.split ? 19:113;
    char count[8];
    snprintf(count,sizeof(count),"x%d",m->fruit);
    Twin_Label(count,x+30,y+4,m->fruitFlash?WHITE:ORANGE,FP(.95f));
    struct Icon **icons=ICONGROUP_GETICONS(g->iconGroup[0xB]);
    DecalHUD_DrawPolyFT4(icons[0],x,y,&g->backBuffer->primMem,g->pushBuffer_UI.ptrOT,0,FP(.6f));
    if (m->hp<TWIN_MAX_HP || m->shield) { Twin_Health(m,x+57,y+3,45,true); }
    if (m->patchTime) { Twin_Meter(x+57,y+10,45,m->patchTime,TWIN_PATCH,0x69f3ff); }

    const int cx=pb->rect.x+pb->rect.w/2;
    const int cy=pb->rect.y+pb->rect.h-23;
    static const char *const event[]={"","HIT","CRASH","","","","","FIXED",
                                      "NEED FRUIT","MINE","LOB","K.O.","BLOCKED"};
    const char *status=m->patchTime?"REPAIR":m->recovering?"RECOVER":m->overheat?"HOT":m->aiming?"LOB":
        m->feedback?event[m->lastAction]:"";
    if (*status) { Twin_Label(status,g_twin.split?157:cx,g_twin.split?y+2:cy-5,m->overheat && !m->patchTime?RED:m->correct?WHITE:ORANGE,FP(.72f)); }
    if (t->rearWarn)
    {
        Twin_Label("ROCKET",cx+t->warningSide*43,pb->rect.y+9,t->rearWarn==3?WHITE:ORANGE,FP(.75f));
    }
    if (g->elapsedEventTime) { Twin_SightMark(pb,t); }
}
void Twin_Hud(struct GameTracker *g)
{
    const struct Driver *d=g->drivers[0];
    if (!g_twin.racing || !d || (d->actionsFlagSet&ACTION_RACE_FINISHED) ||
        (g->gameMode1&(END_OF_RACE|PAUSE_ALL|MAIN_MENU|GAME_CUTSCENE|START_OF_RACE))) { return; }
    const TwinTeam *t=&g_twin.teams[0];
    for (int view=0;view<Twin_Views(g);view++)
    {
        struct PushBuffer *pb=&g->pushBuffer[view];
        if (view || g_twin.crew==TWIN_RIDE) { Twin_RiderPanel(g,pb,t); }
        else if (t->meter.hp<TWIN_MAX_HP || t->meter.shield)
        {
            const int hx=g_twin.split?333:150;
            Twin_Health(&t->meter,hx,14,47,true);
            if (t->meter.recovering) { Twin_Label("RECOVER",hx+24,23,ORANGE,FP(.68f)); }
            if (t->meter.patchTime) { Twin_Meter(hx,21,47,t->meter.patchTime,TWIN_PATCH,0x69f3ff); }
        }
        Twin_LeanLight(pb,t);
        Twin_Incoming(pb,t);
        Twin_Rivals(g,pb);
    }
}
