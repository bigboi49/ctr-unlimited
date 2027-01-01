// Included after the expanded character grid. Two picks become one Arcade
// kart only after the team accepts the assembled model.
static int s_twinAngle,s_twinIdle,s_twinZoom;
static const char *MM_TwinSeat(int player)
{
    if (player) { return g_twin.crew==TWIN_LOCAL?"P2 RIDER":g_twin.crew==TWIN_RIDE?"P1 RIDER":"AI RIDER"; }
    return g_twin.crew==TWIN_RIDE?"AI DRIVER":"P1 DRIVER";
}
static bool MM_TwinOpen(void)
{
    const int cell=MM_CharactersExpanded_HoveredEntry(1);
    struct CharacterReference rider=MM_Characters_GetReference(cell);
    Twin_ChooseRider(rider);
    struct CharacterReference driver=MM_Characters_GetReference(MM_CharactersExpanded_HoveredEntry(0));
    const struct Model *kart=LOAD_GetCharacterPreviewModel(0,driver.baseID,driver.identity);
    if (!Twin_Eligible(rider) || !Twin_Preview(driver,kart))
    {
        MM_CHARACTER_SELECT_FLAGS&=~2;
        MM_CHARACTER_SELECT_MENU_STATE=IN_MENU;
        MM_CHARACTER_SELECT_EXITS_FORWARD=0;
        s_twinError=90;
        OtherFX_Play(2,1);
        return false;
    }
    MM_Characters_HideDrivers();
    MM_CHARACTER_SELECT_MENU_STATE=IN_MENU;
    MM_CHARACTER_SELECT_EXITS_FORWARD=0;
    s_twinAngle=1440;
    s_twinZoom=0;
    s_twinIdle=0;
    s_twinError=0;
    return true;
}

static void MM_TwinBadge(int index, int center)
{
    const int cell=MM_CharactersExpanded_HoveredEntry(index);
    const struct NativeCharacterMetadata *meta=MM_Characters_CustomEntry(cell);
    struct CharacterReference ref=MM_Characters_GetReference(cell);
    struct GameTracker *g=GAME_TRACKER;
    const char *name=meta ? meta->name : GAME_LANGUAGE_STRINGS[GAME_CHARACTER_METADATA[ref.baseID].name_LNG_long];
    const int scale=FP(1.4);
    Color tint=MM_CHARACTER_SELECT_NEUTRAL_COLOR;
    MM_RECTMENU_DRAW_POLY_GT4(LOAD_GetCharacterIcon(ref),center-FP_MULT(22,scale),60,
        &g->backBuffer->primMem,g->pushBuffer_UI.ptrOT,tint,tint,tint,tint,TRANS_50_DECAL,scale);
    MM_CharactersExpanded_Label(MM_TwinSeat(index),center,43,90,FP(.9),JUSTIFY_CENTER|ORANGE);
    MM_CharactersExpanded_Label(name,center,101,90,FP(.95),JUSTIFY_CENTER|WHITE);
    if (!index)
    {
        MM_CharactersExpanded_Label(UI_EngineStats_ClassName(Character_DriverEngine(0)),
            center,120,89,FP(.8),JUSTIFY_CENTER|ORANGE);
        UI_EngineStats_DrawRatings((RECT){center-44,134,88,28},Character_DriverEngine(0));
    }
    else
    {
        static const struct { int binding; const char *pad, *action; } controls[]={
            {NATIVE_CONTROLS_BIND_R2,"R2","GUN"},
            {NATIVE_CONTROLS_BIND_SQUARE,"SQUARE","FIX  2"},
            {NATIVE_CONTROLS_BIND_CIRCLE,"O","MINE  2"},
            {NATIVE_CONTROLS_BIND_L2,"L2","LOB  3"},
        };
        for (int i=0;i<len(controls);++i)
        {
            const int row=118+i*12;
            bool automatic=g_twin.crew==TWIN_WITH_AI;
            if (!automatic)
            {
                char button[18];
                MM_CharactersExpanded_Button(1,controls[i].binding,controls[i].pad,button,sizeof(button));
                MM_CharactersExpanded_Label(button,center-23,row,38,FP(.73),JUSTIFY_CENTER|WHITE);
            }
            MM_CharactersExpanded_Label(controls[i].action,center+(automatic?0:22),row,45,FP(.73),JUSTIFY_CENTER|ORANGE);
        }
    }
    RECT panel={center-48,36,96,132};
    RECTMENU_DrawInnerRect(&panel,MM_CHARACTER_SELECT_PANEL_NO_SHADOW,g->backBuffer->otMem.uiOT);
}
// Show bindings for the rider's actual device. Release the help button to
// return to the exact same crew preview without advancing the garage.
static void MM_TwinControls(void)
{
    const int device=NativeControls_GetPlayerDevice(MM_SeatPad(1));
    const bool keys=NativeControls_GetDeviceKind(device)==NATIVE_CONTROLS_DEVICE_KEYBOARD;
    char rear[18],reset[18],hint[128];
    MM_CharactersExpanded_Button(1,NATIVE_CONTROLS_BIND_L1,"L1",rear,sizeof(rear));
    MM_CharactersExpanded_Button(1,NATIVE_CONTROLS_BIND_TRIANGLE,"TRIANGLE",reset,sizeof(reset));
    MM_CharactersExpanded_Label("RIDER CONTROLS",256,32,265,FP(1.12f),JUSTIFY_CENTER|ORANGE);
    const struct { int binding; const char *pad,*description; } rows[]={
        {NATIVE_CONTROLS_BIND_R2,"R2","FIRE  /  RELEASE TO COOL"},
        {NATIVE_CONTROLS_BIND_SQUARE,"SQUARE","HOLD TO FIX  +25 HP   2 FRUIT"},
        {NATIVE_CONTROLS_BIND_CIRCLE,"O","DROP A MINE              2 FRUIT"},
        {NATIVE_CONTROLS_BIND_L2,"L2","AIM, RELEASE TO LOB   3 FRUIT"}
    };
    for (int i=0;i<len(rows);i++)
    {
        char button[18];
        MM_CharactersExpanded_Button(1,rows[i].binding,rows[i].pad,button,sizeof(button));
        MM_CharactersExpanded_Label(button,150,80+i*14,60,FP(.83),JUSTIFY_CENTER|ORANGE);
        MM_CharactersExpanded_Label(rows[i].description,287,80+i*14,206,FP(.83),JUSTIFY_CENTER|WHITE);
    }
    snprintf(hint,sizeof(hint),keys?"%s + ARROWS LOOK    %s FRONT":"RIGHT STICK LOOK    %s REAR    %s FRONT",rear,reset);
    MM_CharactersExpanded_Label(hint,256,49,266,FP(.86),JUSTIFY_CENTER|WHITE);
    snprintf(hint,sizeof(hint),keys?"%s REAR    ARROWS LEAN INTO TURNS":"LEAN WITH LEFT STICK    GREEN IS GOOD",rear);
    MM_CharactersExpanded_Label(hint,256,61,266,FP(.82),JUSTIFY_CENTER|WHITE);
    MM_CharactersExpanded_Label("START WITH 3 FRUIT. BOXES FEED BOTH.",256,145,264,FP(.85),JUSTIFY_CENTER|ORANGE);
    MM_CharactersExpanded_Label("DRIVER CONTROLS ALL RACE ITEMS",256,156,264,FP(.79),JUSTIFY_CENTER|WHITE);
    RECT panel={112,27,288,141};
    Color shade=MakeColor(17,11,32);
    CTR_Box_DrawSolidBox(&panel,&shade,GAME_TRACKER->backBuffer->otMem.uiOT,&GAME_TRACKER->backBuffer->primMem);
}

static void MM_TwinGarage(void)
{
    const int second=g_twin.crew==TWIN_LOCAL?1:0;
    u32 tap=MM_GAME_BUTTON_TAPS[0]|MM_GAME_BUTTON_TAPS[second];
    u32 held=sdata->buttonHeldPerPlayer[0]|sdata->buttonHeldPerPlayer[second];
    MM_GAME_BUTTON_TAPS[0]=MM_GAME_BUTTON_TAPS[1]=0;
    const bool help=(held&BTN_L2)!=0;
    if (help) { tap=held=0; }
    // In the garage Circle previews rear aim and Square changes the tail.
    // Avoid character select's additional Circle confirm / Square back aliases.
    if (tap&(BTN_TRIANGLE|BTN_CROSS_one))
    {
        bool onward=(tap&BTN_TRIANGLE)==0;
        Twin_EndGrid();
        MM_Characters_HideDrivers();
        OtherFX_Play(onward?1:2,1);
        if (!onward)
        {
            MM_CHARACTER_SELECT_FLAGS=g_twin.crew==TWIN_LOCAL?0:1;
            MM_Characters_SetMenuLayout();
            return;
        }
        MM_Characters_BackupIDs();
        GAME_TRACKER->numPlyrNextGame=1;
        CustomCharacter_ClearDriversFrom(1);
        MM_DESIRED_MENU=&MM_MENU_TRACK_SELECT;
        MM_TrackSelect_Init();
        return;
    }
    if (tap&BTN_SQUARE_one)
    {
        g_twin.body=(g_twin.body+1)%TWIN_BODIES;
        OtherFX_Play(0,1);
        s_twinIdle=0;
    }
    if (tap&BTN_R2)
    {
        g_twin.inspect=!g_twin.inspect;
        OtherFX_Play(0,1);
        s_twinIdle=0;
    }
    if (held&(BTN_LEFT|BTN_RIGHT|BTN_UP|BTN_DOWN))
    {
        if (held&BTN_LEFT) { s_twinAngle-=38; }
        if (held&BTN_RIGHT) { s_twinAngle+=38; }
        if ((held&BTN_UP) && s_twinZoom<150) { s_twinZoom+=5; }
        if ((held&BTN_DOWN) && s_twinZoom> -75) { s_twinZoom-=5; }
        s_twinIdle=0;
    }
    else if (!help && ++s_twinIdle>68) { s_twinAngle+=9; }
    s_twinAngle&=4095;
    TwinTeam *team=&g_twin.teams[0];
    int lean=(held&BTN_R1?1024:0)-(held&BTN_L1?1024:0);
    // The garage uses the same crew response as a race. No seat control
    // reaches the driving physics or changes the driver's character.
    team->meter.rear=(held&BTN_CIRCLE)!=0;
    team->meter.aiming=lean!=0 || team->meter.rear;
    if (g_twin.proofFrame)
    {
        // Six fixed inspection angles per combination. Keep the two
        // rear views identical so comparing seats is straightforward.
        const int angles[]={1450,1024,520,1450,850,1070};
        const int choice=(g_twin.proofFrame-1)/60;
        const int view=((g_twin.proofFrame-1)/10)%6;
        g_twin.body=choice%TWIN_BODIES;
        s_twinZoom=view<3?140:0;
        s_twinAngle=angles[view];
        g_twin.inspect=view<3;
        lean=view==5?-1024:0;
        team->meter.rear=false;
        team->meter.aiming=lean!=0;
        if (!lean) { team->lean=0; team->pivot=0; }
    }
    if (!help)
    {
        team->lean+=(lean-team->lean)/4;
        team->pivot=TwinRules_Pivot(team->pivot,team->lean,team->meter.rear,team->meter.aiming,32);
    }
    team->clock=(team->clock+32)%96000;
    const int cell=MM_CharactersExpanded_HoveredEntry(0);
    struct CharacterReference driver=MM_Characters_GetReference(cell);
    struct Model *model=LOAD_GetCharacterPreviewModel(0,driver.baseID,driver.identity);
    const RECT window={110,25,292,146};
    // Frame the pair as one object. Leave both local model scales alone.
    const float top=Twin_RiderHeight()+.14f;
    SVec3 pos={0,(s16)(fmaxf(1.91f,top)*21.2f),(s16)(463+fmaxf(0.f,top-2.68f)*122.f)};
    // Rotate about the full chassis instead of the front driver's hips.
    const float phase=s_twinAngle*(6.2831853f/4096.f);
    const float centre=(-Twin_TailZ()-974)*.023f;
    pos.x=(s16)(-sinf(phase)*centre);
    // Toggling occupants must not change focal length or camera angle.
    if (s_twinZoom>0)
    {
        pos.y=(s16)(pos.y+(25-pos.y)*s_twinZoom/150);
    }
    pos.z-=(s16)s_twinZoom;
    pos.z-=(s16)(cosf(phase)*centre);
    SVec3 rotation={0x800,(s16)s_twinAngle,0};
    MenuModelPreview_Present(0,&window,model,MM_Characters_PreviewHasWheels(0,driver.baseID),
                             &pos,&rotation,MM_CHARACTER_SELECT_DISTANCE_TO_SCREEN+322,true);
    struct Instance *kart=GAME_TRACKER->drivers[0]->instSelf;
    for (int i=0;i<3;i++)
    {
        const int y=kart->matrix.m[1][i],z=kart->matrix.m[2][i];
        const int ca=4035-(s_twinZoom>0?s_twinZoom*237/150:0);
        const int sa=702+(s_twinZoom>0?s_twinZoom*832/150:0);
        kart->matrix.m[1][i]=(s16)((y*ca-z*sa)>>12);
        kart->matrix.m[2][i]=(s16)((z*ca+y*sa)>>12);
    }
    if (help) { MM_TwinControls(); }
    MenuModelPreview_DrawFrame(&window,&s_filterGold);
    MenuModelPreview_DrawBackground(0,&window);
    MM_TwinBadge(0,55);
    MM_TwinBadge(1,457);
    static const char *bodies[TWIN_BODIES]={"FACTORY","HIGH PIPES","RACE WING","RAISED DECK"};
    char title[64],le[18],ri[18],go[18],back[18],aim[18],kit[18],view[18],guide[18],hint[192];
    snprintf(title,sizeof(title),"%s  /  SEATED SWIVEL",bodies[g_twin.body]);
    DecalFont_DrawLine("TWIN TURBO",256,4,FONT_BIG,JUSTIFY_CENTER|ORANGE);
    DecalFont_DrawLine(title,256,173,FONT_BIG,JUSTIFY_CENTER|ORANGE);
    MM_CharactersExpanded_Button(0,NATIVE_CONTROLS_BIND_SQUARE,"SQUARE",kit,sizeof(kit));
    MM_CharactersExpanded_Button(0,NATIVE_CONTROLS_BIND_R2,"R2",view,sizeof(view));
    MM_CharactersExpanded_Button(0,NATIVE_CONTROLS_BIND_CIRCLE,"O",aim,sizeof(aim));
    MM_CharactersExpanded_Button(0,NATIVE_CONTROLS_BIND_L1,"L1",le,sizeof(le));
    MM_CharactersExpanded_Button(0,NATIVE_CONTROLS_BIND_R1,"R1",ri,sizeof(ri));
    MM_CharactersExpanded_Button(0,NATIVE_CONTROLS_BIND_CROSS,"X",go,sizeof(go));
    MM_CharactersExpanded_Button(0,NATIVE_CONTROLS_BIND_TRIANGLE,"TRIANGLE",back,sizeof(back));
    MM_CharactersExpanded_Button(0,NATIVE_CONTROLS_BIND_L2,"L2",guide,sizeof(guide));
    snprintf(hint,sizeof(hint),"LEFT/RIGHT ROTATE    UP/DOWN ZOOM    %s BODY    %s %s",kit,view,g_twin.inspect?"SHOW CREW":"KART ONLY");
    MM_CharactersExpanded_Label(hint,256,193,484,FP(.87),JUSTIFY_CENTER|WHITE);
    snprintf(hint,sizeof(hint),"%s/%s AIM   %s REAR   HOLD %s HELP   %s TRACKS   %s BACK",le,ri,aim,guide,go,back);
    MM_CharactersExpanded_Label(hint,256,204,484,FP(.87),JUSTIFY_CENTER|WHITE);
}

static void MM_TwinPick(void)
{
    if (g_twin.crew==TWIN_LOCAL)
    {
        MM_CharactersExpanded_HandleInput(0);
        MM_CharactersExpanded_HandleInput(1);
    }
    else if (MM_Characters_IsConfirmed(0))
    {
        MM_GAME_BUTTON_TAPS[1]=MM_GAME_BUTTON_TAPS[0];
        MM_GAME_BUTTON_TAPS[0]=0;
        if ((MM_GAME_BUTTON_TAPS[1]&MM_CHARACTER_SELECT_INPUT_BACK) && !s_expandedPlayers[1].filterOpen &&
            !s_expandedPlayers[1].skinsOpen && !s_expandedPlayers[1].rollFrames)
        {
            MM_CHARACTER_SELECT_FLAGS=0;
            MM_GAME_BUTTON_TAPS[1]=0;
            OtherFX_Play(2,1);
        }
        else { MM_CharactersExpanded_HandleInput(1); }
    }
    else { MM_CharactersExpanded_HandleInput(0); }
    if (g_twin.garage || MM_CHARACTER_SELECT_MENU_STATE!=IN_MENU) { return; }
    if (g_twin.quickGarage)
    {
        g_twin.quickGarage=false;
        MM_CHARACTER_SELECT_FLAGS=3;
    }
    if (MM_CHARACTER_SELECT_FLAGS==3) { MM_TwinOpen(); }
}
