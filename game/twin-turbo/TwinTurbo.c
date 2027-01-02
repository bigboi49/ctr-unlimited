// A team occupies exactly one race slot. The rider is a visual attachment
// with controls and an optional view of the same kart.
#include "TwinTurbo.h"
#include <game/custom-characters/character_skins.h>
#include <game/LOAD/LOAD_Roster.h>
#include <character_defaults.h>

TwinSession g_twin;
#include "TwinKarts.c"
enum { TWIN_RIG_POINTS=TWIN_KIT_MAX_POINTS+TWIN_TOOLS_POINTS+17, TWIN_RIG_FACES=TWIN_KIT_MAX_FACES+TWIN_TOOLS_FACES+20 };
#include "TwinRetail.c"
typedef struct
{
    char identity[NATIVE_CHARACTER_TEXT_BYTES];
    int base;
    struct PodiumPreview *model;
    float height,gripHeight;
    TwinPipeMask masks[4];
    u32 kartKey;
    struct NativeModelTextureLease *paint;
    NativeAttachmentHistory history[2],rigHistory[2];
    MATRIX projection[2];
    int rigCount[2];
    const struct InstDrawPerPlayer *projected[2];
    NativeAttachmentPoint prior[2][TWIN_RIG_POINTS];
} TwinActor;

static TwinActor s_twinActors[RACE_FIELD_CONFIG_MAX_RACERS];

static void Twin_CacheMask(TwinActor *actor,const struct ModelHeader *model)
{
    for (int k=0;k<len(actor->masks);k++)
    {
        TwinPipeMask *m=&actor->masks[k];
        if (m->model==model) { return; }
        if (!m->model)
        {
            m->model=model;
            m->commands=(const u32 *)model->ptrCommandList;
            m->omit=Twin_PipeMask(model);
            return;
        }
    }
}
static void Twin_PrepareBody(int slot,const struct Model *model)
{
    TwinActor *actor=&s_twinActors[slot];
    if (!actor->model || !model || !model->headers) { return; }
    for (int i=0;i<model->numHeaders;i++) { Twin_CacheMask(actor,model->headers+i); }
    if (!g_twin.racing) { return; }
    for (int i=0;i<len(sdata->customDriverModels);i++)
    {
        const struct CustomCharacterModelCache *cache=&sdata->customDriverModels[i];
        if (cache->model==model && cache->reduced) { Twin_CacheMask(actor,cache->reduced); break; }
    }
}
const u8 *Twin_OldExhausts(int slot,const struct InstDrawPerPlayer *draw)
{
    const TwinActor *actor=&s_twinActors[slot];
    for (int k=0;k<len(actor->masks);k++)
    {
        const TwinPipeMask *m=&actor->masks[k];
        if (m->model==draw->mh && m->commands==(const u32 *)draw->ptrCommandList) { return m->omit; }
    }
    return NULL;
}

static void Twin_Identity(int slot,struct CharacterReference rider)
{
    TwinActor *actor=&s_twinActors[slot];
    actor->base=rider.baseID;
    snprintf(actor->identity,sizeof(actor->identity),"%s",rider.identity ? rider.identity : "");
}
void Twin_ChooseRider(struct CharacterReference rider) { Twin_Identity(0,rider); }
struct CharacterReference Twin_Rider(int slot)
{
    const TwinActor *a=&s_twinActors[slot];
    return (struct CharacterReference){a->base,a->identity[0] ? a->identity : NULL};
}
bool Twin_Eligible(struct CharacterReference rider)
{
    if (!rider.identity) { return rider.baseID>=0 && rider.baseID<=NITROS_OXIDE; }
    const struct NativeCharacterMetadata *entry=NativeCharacterLibrary_Find(rider.identity);
    if (!entry || !strcmp(entry->wheels,"off")) { return false; }
    return NativeCharacterLibrary_ModelPath(entry,NATIVE_CHARACTER_MODEL_PODIUM_WIN) ||
           NativeCharacterLibrary_ModelPath(entry,NATIVE_CHARACTER_MODEL_PODIUM_WIN+1);
}
static void Twin_FreeActor(TwinActor *actor)
{
    PodiumPreview_Free(actor->model);
    actor->model=NULL;
    NativeModelTextures_ReleasePreview(actor->paint);
    actor->paint=NULL;
    actor->kartKey=0;
    for (int k=0;k<len(actor->masks);k++)
    {
        free(actor->masks[k].omit);
        actor->masks[k]=(TwinPipeMask){0};
    }
    for (int i=0;i<len(actor->history);i++)
    {
        free(actor->history[i].camera);
        actor->history[i]=(NativeAttachmentHistory){0};
        actor->rigHistory[i]=(NativeAttachmentHistory){0};
        actor->projected[i]=NULL;
    }
}
void Twin_EndGrid(void)
{
    if (!g_twin.crew && !g_twin.garage && !g_twin.racing) { return; }
    for (int i=0;i<len(s_twinActors);i++) { Twin_FreeActor(&s_twinActors[i]); }
    g_twin.inspect=false;
    g_twin.garage=g_twin.racing=false;
}
void Twin_Quit(void)
{
    Twin_EndGrid();
    g_twin=(TwinSession){0};
    memset(s_twinActors,0,sizeof(s_twinActors));
}
void Twin_Select(enum TwinCrew crew)
{
    Twin_Quit();
    g_twin.crew=crew;
    g_twin.body=TWIN_DECK;
    Twin_Identity(0,(struct CharacterReference){.baseID=NEO_CORTEX});
}
static struct PodiumPreview *Twin_LoadRacePoses(struct CharacterReference rider)
{
    if (!rider.identity) { return Twin_RetailSeat(rider.baseID); }
    const struct NativeCharacterMetadata *entry=NativeCharacterLibrary_Find(rider.identity);
    if (!entry) { return NULL; }
    char path[NATIVE_CHARACTER_PATH_BYTES];
    int length=snprintf(path,sizeof(path),"%s/models/twin.ctr",entry->directory);
    if (length<0 || length>=sizeof(path)) { return NULL; }
    struct NativeExternalFile *test=NativeExternalFile_Open(path);
    if (!test) { return NULL; }
    NativeExternalFile_Close(test);
    struct PodiumPreview *p=calloc(1,sizeof(*p));
    if (!p) { return NULL; }
    size_t size=0;
    unsigned char installedQuality = 0;
    p->buffer=LOAD_ReadCustomCharacterFileOwned(path,LOAD_CHARACTER_MODEL_HOST_MAX_BYTES,&size,&p->textures,&installedQuality);
    if (p->buffer && p->textures)
    {
        struct Model *model=LOAD_RelocateCustomCharacterModel(p->buffer);
        if (installedQuality == NATIVE_CHARACTER_QUALITY_LOW || g_config.characterDetail==CHARACTER_DETAIL_LOW) { p->reduced=CharacterLod_Build(model,-1); }
        const struct ModelHeader *h=p->reduced ? p->reduced : model->headers;
        if (PodiumPreview_Topology(p,h,NULL) && PodiumPreview_Clips(p,h) && (p->frameCount==1 || p->frameCount==2)) { return p; }
    }
    PodiumPreview_Free(p);
    return NULL;
}

float Twin_RiderHeight(void)
{
    return s_twinActors[0].height+Twin_Base().lift*.001f;
}

// Estimate the contact patch under the hips once, never from the lowest
// point of a boot, cape or tail. Rounded centimetre bins avoid a per-model sort.
static float Twin_SeatOffset(const struct PodiumPreview *p)
{
    int hips[59]={0},count=0;
    for (int i=0;i<p->vertexCount;i++)
    {
        const PreviewPoint v=p->pose[0][i];
        if (fabsf(v.x)>.25f || v.z<-.30f || v.z>.12f || v.y<0.f || v.y>=.58f) { continue; }
        hips[(int)(v.y*100.f+.5f)]++;
        count++;
    }
    if (!count) { return 0.f; }
    int target=(count-1)/10;
    for (int i=0;i<len(hips);i++)
    {
        if (target<hips[i]) { return fmaxf(-.075f,fminf(.137f,.266f-i*.01f)); }
        target-=hips[i];
    }
    return 0.f;
}

static bool Twin_LoadModel(int slot,struct CharacterReference driver)
{
    TwinActor *a=&s_twinActors[slot];
    struct CharacterReference rider=Twin_Rider(slot);
    struct PodiumPreview *p=Twin_LoadRacePoses(rider);
    const bool fitted=p!=NULL;
    if (!p) { p=PodiumPreview_Load(rider,true); }
    if (!p) { return false; }
    a->model=p;
    a->kartKey=Twin_Texture(driver,&a->paint);
    // Interpolation must not blend the driver's previous screen position
    // into a passenger looking backwards.
    for (int i=0;i<(g_twin.split?2:1);i++)
    {
        a->history[i].camera=malloc(p->vertexCount*sizeof(PreviewPoint));
        if (!a->kartKey || !a->history[i].camera) { Twin_FreeActor(a); return false; }
        a->history[i].capacity=p->vertexCount;
        a->rigHistory[i].camera=a->prior[i];
        a->rigHistory[i].capacity=len(a->prior[i]);
    }
    // Existing two-pose packages end on the seated pose. New packages
    // contain just that pose, in the same coordinates used for driving.
    PodiumPreview_Decode(p,p->frames[fitted?p->frameCount-1:0],p->pose[0]);
    a->height=0.f;
    static const float retailStature[]={1.98f,1.91f,2.45f,1.78f,1.77f,2.15f,1.13f,1.08f,
        2.05f,2.38f,1.74f,1.88f,2.46f,1.08f,2.03f,1.93f};
    const float scale=fitted || rider.identity ? 1.f/256000.f : retailStature[rider.baseID]/p->height;
    for (int i=0;i<p->vertexCount;i++)
    {
        PreviewPoint v=p->pose[0][i];
        if (!fitted)
        {
            v.x-=p->center.x; v.y-=p->center.y; v.z-=p->center.z;
        }
        PreviewPoint q={v.x*scale,v.y*scale,v.z*scale};
        if (!fitted)
        {
            const float thigh=p->height*scale*.37f;
            if (q.y<thigh)
            {
                float drop=thigh-q.y;
                float c=fminf(.46f,.14f/fmaxf(.01f,thigh));
                q.z+=drop*sqrtf(1.f-c*c);
                q.y+=drop*(1.f-c);
            }
            q.y+=.38f-thigh;
            q.z-=.16f;
        }
        a->height=fmaxf(q.y,a->height);
        p->pose[0][i]=q;
    }
    // The retail karts all have the same 17 cm pan. Imports can have a
    // different hip height even when the hands meet the same steering disc.
    const float rise=!fitted?-.059f:!rider.identity?.1f:Twin_SeatOffset(p);
    a->height+=rise;
    a->gripHeight=.635f+rise;
    for (int i=0;i<p->vertexCount;i++)
    {
        p->pose[0][i].y+=rise;
        p->pose[0][i].z+=.135f;
    }
    return true;
}
static bool Twin_LoadActor(int slot)
{
    return Twin_LoadModel(slot,Character_FromDriver(slot));
}
bool Twin_Preview(struct CharacterReference driver,const struct Model *model)
{
    Twin_EndGrid();
    if (!g_twin.crew || !model || !Twin_LoadModel(0,driver)) { Twin_EndGrid(); return false; }
    Twin_PrepareBody(0,model);
    g_twin.garage=true;
    g_twin.teams[0]=(TwinTeam){.meter=TwinRules_Fresh()};
    return true;
}

// Run on the predicted field and the actual draw. Keep all skins of the
// chosen passenger reserved when there are spare drivers. A self-contained
// car has no seat attachment.
void Twin_FilterRoster(struct LOAD_Roster *roster)
{
    struct CharacterReference rider=Twin_Rider(0);
    const struct NativeCharacterMetadata *meta=rider.identity ? NativeCharacterLibrary_Find(rider.identity) : NULL;
    const int family=CustomCharacter_Family(rider.baseID,meta);
    struct LOAD_RosterEntry passenger={.baseID=-1};
    int count=0;
    for (int i=0;i<roster->count;i++)
    {
        const struct LOAD_RosterEntry entry=roster->entries[i];
        if (entry.custom && !strcmp(entry.custom->wheels,"off")) { continue; }
        if (CustomCharacter_Family(entry.baseID,entry.custom)==family)
        {
            passenger=entry;
            continue;
        }
        roster->entries[count++]=entry;
    }
    // A stock installation has sixteen drivers for thirty-two seats.
    // Reuse the passenger as a CPU driver only if this fills the last slot.
    // The human driver is already excluded by LOAD_RosterPrepareAvailable.
    if (passenger.baseID>=0 && count+2==g_config.raceKartCount)
    {
        roster->entries[count++]=passenger;
    }
    roster->count=count;
}

static bool Twin_Used(struct GameTracker *game,struct CharacterReference c,int slot)
{
    const struct NativeCharacterMetadata *meta=c.identity ? NativeCharacterLibrary_Find(c.identity) : NULL;
    int family=CustomCharacter_Family(c.baseID,meta);
    for (int i=0;i<len(game->drivers);i++)
    {
        if (game->drivers[i] && CustomCharacter_DriverFamily(i)==family) { return true; }
        if (i<slot)
        {
            struct CharacterReference chosen=Twin_Rider(i);
            if (CustomCharacter_Family(chosen.baseID,chosen.identity ? NativeCharacterLibrary_Find(chosen.identity) : NULL)==family)
            { return true; }
        }
    }
    return false;
}

void Twin_Start(struct GameTracker *game)
{
    if (!g_twin.crew) { return; }
    Twin_EndGrid();
    if (!(game->gameMode1&ARCADE_MODE) || game->leagueRace || game->boolDemoMode ||
        game->gameMode1&(ADVENTURE_MODE|BATTLE_MODE|TIME_TRIAL|RELIC_RACE|CRYSTAL_CHALLENGE|MAIN_MENU|GAME_CUTSCENE|ADVENTURE_ARENA) ||
        game->gameMode2&(CUP_ANY_KIND|TOKEN_RACE) || game->numPlyrCurrGame!=1 || !game->drivers[0]) { return; }
    g_twin.racing=true;
    g_twin.nearAudio=0;
    // A private draw keeps regular Arcade's opponent and item streams intact.
    struct RngDeadCoedState rng=sdata->advRng;
    struct LOAD_Roster roster;
    LOAD_RosterPrepareAvailable(&roster,0,true,false,NULL);
    LOAD_ShuffleRoster(&roster,&rng);
    int next=0;
    for (int i=0;i<len(game->drivers);i++)
    {
        if (!game->drivers[i]) { continue; }
        g_twin.teams[i]=(TwinTeam){.meter=TwinRules_Fresh(),.target=-1,.aiTarget=-1,.seed=(unsigned)RngDeadCoed(&rng)|1u};
        if (!i && Twin_LoadActor(i)) { continue; }
        while (next<roster.count)
        {
            const struct LOAD_RosterEntry candidate=roster.entries[next++];
            const struct CharacterReference c={candidate.baseID,candidate.custom ? candidate.custom->identity : NULL};
            if (!Twin_Eligible(c) || Twin_Used(game,c,i)) { continue; }
            Twin_Identity(i,c);
            if (Twin_LoadActor(i)) { break; }
        }
        if (!s_twinActors[i].model)
        {
            Twin_Identity(i,(struct CharacterReference){(GAME_CHARACTER_IDS[i]+1)%LOAD_DEFAULT_CHARACTER_COUNT,NULL});
            Twin_LoadActor(i);
        }
    }
    LOAD_RosterRelease(&roster);
    Twin_AssignPassengers(game);
    // Riders do not occupy Driver slots. Warm their icon bindings explicitly
    // so a late overtake cannot draw the fallback character in the top four.
    for (int i=0;i<len(game->drivers);i++)
    {
        if (game->drivers[i] && game->drivers[i]->instSelf)
        {
            Twin_PrepareBody(i,game->drivers[i]->instSelf->model);
        }
        if (game->drivers[i] && s_twinActors[i].identity[0])
        { LOAD_PrepareCharacterMetadataIcon(NativeCharacterLibrary_Find(s_twinActors[i].identity)); }
    }
}
#include "TwinRider.c"

int Twin_Views(const struct GameTracker *game)
{
    return g_twin.split ? 2 : game->numPlyrCurrGame;
}

// The boom can shorten against a wall without changing the centre ray.
// Distances along this line use the same horizontal units as weapon range.
TwinAimLine Twin_AimLine(const struct Driver *d,const TwinTeam *team)
{
    int pivot=TwinRules_LookPivot(&team->look,team->pivot,d->angle-team->lastYaw);
    const int yaw=(d->angle+pivot)&(TWIN_FULL_TURN-1);
    const int pitch=TwinRules_LookPitch(&team->look);
    return (TwinAimLine){
        .origin={d->posCurr.x/256,d->posCurr.y/256+TWIN_AIM_PIVOT,d->posCurr.z/256},
        .step={MATH_Sin(yaw),MATH_Sin(pitch)*4096/MATH_Cos(pitch),MATH_Cos(yaw)},
        .yaw=yaw,.pitch=pitch
    };
}
Vec3 Twin_AimPoint(const TwinAimLine *line,int distance)
{
    return (Vec3){line->origin.x+line->step.x*distance/4096,
                  line->origin.y+line->step.y*distance/4096,
                  line->origin.z+line->step.z*distance/4096};
}

// A second camera thread would run countdown, intro and transition logic
// twice. Reuse the primary camera's road and visibility state once per frame,
// keeping the second viewport's projection, draw list and fog independent.
void Twin_PrepareViews(struct GameTracker *g)
{
    struct Driver *d=g->drivers[0];
    if (!d || !Twin_HumanRider(d)) { return; }
    const int id=g_twin.split ? 1:0;
    struct CameraDC *camera=&g->cameraDC[id];
    struct PushBuffer *view=&g->pushBuffer[id];
    if (id)
    {
        *camera=g->cameraDC[0];
        camera->cameraID=id;
        camera->pushBuffer=view;
        camera->driverToFollow=d;
        view->pos=g->pushBuffer[0].pos;
        view->rot=g->pushBuffer[0].rot;
    }
    if (!g->level1 || (g->gameMode1&(END_OF_RACE|MAIN_MENU|GAME_CUTSCENE|START_OF_RACE)) ||
        (d->actionsFlagSet&ACTION_RACE_FINISHED) || d->kartState==KS_MASK_GRABBED) { return; }
    const TwinAimLine line=Twin_AimLine(d,&g_twin.teams[0]);
    enum { SOLO_BOOM=480, SPLIT_BOOM=590, MIN_HEIGHT=64 };
    int boom=(id ? SPLIT_BOOM : SOLO_BOOM)+(int)fmaxf(0.f,(Twin_RiderHeight()-1.65f)*78.f);
    int distance=boom*MATH_Cos(line.pitch)/4096;
    if (line.step.y>0 && line.step.y*distance>(TWIN_AIM_PIVOT-MIN_HEIGHT)*4096)
    {
        distance=(TWIN_AIM_PIVOT-MIN_HEIGHT)*4096/line.step.y;
    }
    const Vec3 pos=Twin_AimPoint(&line,-distance);
    const SVec3 focus={(s16)line.origin.x,(s16)line.origin.y,(s16)line.origin.z};
    SVec3 eye={(s16)Spectator_Clamp(pos.x,-32700,32700),
               (s16)Spectator_Clamp(pos.y,-32700,32700),
               (s16)Spectator_Clamp(pos.z,-32700,32700)};
    eye=Spectator_ClipEye(focus,eye);
    view->pos=eye;
    view->rot=(SVec3){ANG_PI+line.pitch,(line.yaw+ANG_PI)&(ANG_TWO_PI-1),0};
    camera->cameraPos=(Vec3){eye.x,eye.y,eye.z};
    camera->flags&=~CAMERA_FLAG_REVERSE;
    if (d->underDriver && d->underDriver->pvs)
    {
        const struct PVS *cell=d->underDriver->pvs;
        camera->ptrQuadBlock=d->underDriver;
        camera->visLeafSrc=cell->visLeafSrc;
        camera->visFaceSrc=cell->visFaceSrc;
        camera->visInstSrc=cell->visInstSrc;
    }
}
