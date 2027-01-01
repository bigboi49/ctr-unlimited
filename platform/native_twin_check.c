// End-to-end check for an explicit --twin-proof ... --twin-check run.
// Use controller snapshots at the normal input boundary. No race state,
// items, character positions or game timers are written here.
// Project a point on the gun's ray through the actual rendered passenger
// camera. This catches a reversed axis or bad camera basis even if all the
// stick arithmetic and the centre HUD marker are correct in isolation.
static int Platform_TwinAimError(const struct GameTracker *g,int view)
{
    const struct PushBuffer *pb=&g->pushBuffer[view];
    const TwinAimLine ray=Twin_AimLine(g->drivers[0],&g_twin.teams[0]);
    const Vec3 p=Twin_AimPoint(&ray,900);
    const MATRIX *m=&pb->matrix_ViewProj;
    int v[3];
    for (int i=0;i<3;++i)
    {
        v[i]=m->t[i]+((m->m[i][0]*p.x+m->m[i][1]*p.y+m->m[i][2]*p.z)>>12);
    }
    if (v[2]<=0) { return 999; }
    int dx=abs(v[0])*pb->distanceToScreen_PREV/v[2];
    int dy=abs(v[1])*pb->distanceToScreen_PREV/v[2];
    return dx>dy ? dx : dy;
}

static void Platform_TwinCheck(void)
{
    static int frames, title, garage, afterGarage, course, driving;
    static bool rear, lean, pauseSeen, inspectSeen, garageRear;
    static int selectedBody;
    static int heldYaw,heldPitch,previousYaw,previousPitch,aimError,projected;
    static bool right,up,leftRear,down,reset,badTurn,trim,high,low;
    static bool heldAim, ownView, launched, arcSeen, fired, money, facing;
    const struct GameTracker *g=GAME_TRACKER;
    const struct NativeLaunchOptions *launch=NativeLaunch_Get();
    const int passenger=launch->twinLocal?1:0;
    u16 pad[PLATFORM_INPUT_PAD_COUNT]={0};
    if (++frames>2300)
    {
        Platform_SaveView(999);
        Platform_LogWarn("[Twin check] No race. Garage %d, course %d, mode 0x%x\n",garage,course,g->gameMode1);
        exit(2);
    }
    if (g_twin.racing)
    {
        const TwinTeam *t=&g_twin.teams[0];
        if (g->gameMode1&PAUSE_ALL) { pauseSeen=true; }
        if (g->elapsedEventTime>0 && g->trafficLightsTimer<=0)
        {
            int n=++driving;
            if (!launch->twinRide) { pad[0]=RAW_BTN_CROSS; }
            if (launch->twinRide || launch->twinLocal)
            {
                // Sweep both axes, release while leaning, and pan left
                // through the back view. Use only the passenger's pad.
                if (n==55) { pad[passenger]|=RAW_BTN_L1; }
                if (n==104 || n==275 || n==346) { pad[passenger]|=RAW_BTN_TRIANGLE; }
                if (n>=32 && n<54) { pad[passenger]|=RAW_BTN_LEFT; }
                if (n>=77 && n<102) { pad[passenger]|=RAW_BTN_R2; }
                if (n>=112 && n<145) { pad[passenger]|=RAW_BTN_L2; }
                if (n>=155 && n<181) { pad[passenger]|=RAW_BTN_RIGHT|RAW_BTN_R2; }
                if (n==245) { pad[passenger]|=RAW_BTN_CIRCLE; }
                if (n>=280 && n<=287) { pad[passenger]|=RAW_BTN_L1|RAW_BTN_UP|RAW_BTN_RIGHT; }
                if (n==290)
                {
                    trim=t->pivot>3*TWIN_REAR/2 && t->look.elevation>0 && abs(t->lean)<64;
                }
                if (n==292) { pad[passenger]|=RAW_BTN_TRIANGLE; }
                high|=TwinRules_LookPitch(&t->look)==TWIN_AIM_HIGH;
                low|=TwinRules_LookPitch(&t->look)==TWIN_AIM_LOW;
                const struct PushBuffer *pb=&g->pushBuffer[passenger];
                int yaw=pb->rot.y;
                int pitch=pb->rot.x;
                int delta=((yaw-previousYaw+2048)&4095)-2048;
                if (n>=10 && n<=22)
                {
                    right|=delta<0;
                    badTurn|=delta>0 || delta< -92;
                    if (n>=14 && n<=18) { up|=pitch>previousPitch; }
                }
                if (n==32) { heldYaw=t->pivot; heldPitch=t->look.elevation; }
                if (n==53) { heldAim=heldYaw==t->pivot && heldPitch>0 && heldPitch==t->look.elevation; }
                if (n>=88 && n<=95)
                {
                    leftRear|=delta>0 && t->meter.rear;
                    badTurn|=delta<0 || delta>92;
                }
                if (n>=259 && n<=264) { down|=pitch<previousPitch; }
                if (n==366) { reset=t->pivot==0 && !t->look.elevation; }
                if (n>5 && !(g->gameMode1&(PAUSE_ALL|START_OF_RACE)) && g->drivers[0]->kartState!=KS_MASK_GRABBED)
                {
                    int error=Platform_TwinAimError(g,passenger);
                    if (error>aimError) { aimError=error; }
                    ++projected;
                }
                previousYaw=yaw;
                previousPitch=pitch;
                if (n>=69 && n<77 && t->pivot==TWIN_REAR && !t->look.elevation)
                {
                    facing=true;
                    if (!launch->twinLocal || (g->cameraDC[1].driverToFollow==g->drivers[0] &&
                        g->pushBuffer[1].rect.y>=g->pushBuffer[0].rect.h &&
                        !(g->cameraDC[0].flags&CAMERA_FLAG_REVERSE) &&
                        g->pushBuffer[1].rect.h==g->pushBuffer[0].rect.h)) { ownView=true; }
                }
                if (t->bullets && t->meter.rear) { fired=true; }
                if (t->lineCount && t->meter.aiming) { arcSeen=true; }
                if (t->throws) { launched=true; }
                if (t->meter.fruit==TWIN_START_FRUIT+t->fruitIn-
                    t->throws*TWIN_THROW_COST-t->mines*TWIN_MINE_COST-t->patches*TWIN_PATCH_COST && launched)
                { money=true; }
                if (n==185 || n==216) { pad[passenger]|=RAW_BTN_START; }
            }
            if (t->meter.rear) { rear=true; }
            if (t->lean < -300) { lean=true; }
            if (n==27 || n==48 || n==75 || n==112 || n==144 || n==171 || n==199 || n==247 || n==287 || n==313 || n==341 || n==362)
            {
                Platform_SaveView(400+n);
                Platform_LogWarn("[Twin check] Driving %d rear %d lean %d pause %d crew %d pads %d HP %d\n",
                    n,rear,lean,pauseSeen,g_twin.crew,GAMEPADS->numGamepadsConnected,t->meter.hp);
            }
            if (n>369)
            {
                bool human=launch->twinRide || launch->twinLocal;
                int automated=0;
                bool assignment=true;
                for (int i=0;i<len(g->drivers);++i)
                {
                    if (!g->drivers[i]) { continue; }
                    const bool passengerAI=g_twin.teams[i].ai.profile.seed!=0;
                    if (passengerAI) { ++automated; }
                    if (passengerAI!=(i!=0 || !human)) { assignment=false; }
                }
                Platform_LogWarn("[Twin check] AI crew %d roles %d local item skill %d\n",
                    automated,assignment,t->ai.profile.skills.talent.items);
                bool ok=assignment && g->numPlyrCurrGame==1 && Twin_Views(g)==(launch->twinLocal?2:1) &&
                    (!human || (rear && lean && pauseSeen && !(g->gameMode1&PAUSE_ALL) &&
                     heldAim && ownView && facing && fired && arcSeen && launched && money &&
                     right && up && leftRear && down && reset && trim && high && low && !badTurn && projected>200 && aimError<=2));
                if (human)
                {
                    Platform_LogWarn("[Twin check] Look right %d up %d left rear %d down %d reset %d reversal %d samples %d max error %d px\n",
                                     right,up,leftRear,down,reset,badTurn,projected,aimError);
                    Platform_LogWarn("[Twin check] Trim %d high %d low %d contacts %d hits %d gunHP %d\n",
                                     trim,high,low,t->contacts,t->hits,t->gunDamage);
                }
                Platform_LogWarn("[Twin check] views %d held %d own %d rear %d fired %d arc %d throws %d paid %d bullets %d\n",
                    Twin_Views(g),heldAim,ownView,facing,fired,arcSeen,t->throws,money,t->bullets);
                if (launch->testCharacterSelect)
                {
                    Platform_LogWarn("[Twin check] kart only %d, rear aim %d, carried body %d into race\n",
                        inspectSeen,garageRear,g_twin.body+1);
                    ok=ok && inspectSeen && garageRear && !g_twin.inspect &&
                        g_twin.body==selectedBody;
                }
                Platform_LogWarn("[Twin check] %s, seated, uses %d, boosts %d\n",ok?"PASS":"FAIL",t->uses,t->boosts);
                exit(ok?0:3);
            }
        }
    }
    else if (launch->testCharacterSelect && !launch->character[0] && !garage && !g_twin.garage &&
             (g->gameMode1&ARCADE_MODE))
    {
        int n=++title;
        if (n>=18 && n<=58 && ((n-18)%10)==0) { pad[0]=RAW_BTN_DOWN; }
        if (n==83 && launch->twinRide) { pad[0]=RAW_BTN_DOWN; }
        if (n==68 || n==95 || (n>105 && n%32==0)) { pad[0]=RAW_BTN_CROSS; }
        if (n>=159 && n%32==12 && launch->twinLocal) { pad[1]=RAW_BTN_CROSS; }
        if (n==65 || n==92 || n==116 || n==175 || n==240 || n==320 || n==390)
        {
            Platform_SaveView(800+n);
            Platform_LogWarn("[Twin check] Setup %d crew %d pads %d next %d\n",n,g_twin.crew,GAMEPADS->numGamepadsConnected,g->numPlyrNextGame);
        }
    }
    else if (g_twin.garage)
    {
        ++garage;
        if (garage==12) { pad[0]=RAW_BTN_TRIANGLE; }
        if (garage==15)
        {
            selectedBody=(g_twin.body+1)%TWIN_BODIES;
            if (g_twin.body!=TWIN_DECK) { Platform_LogWarn("[Twin check] Wrong default chassis\n"); exit(3); }
            pad[passenger]=RAW_BTN_SQUARE;
        }
        if (garage==19 || garage==24) { pad[passenger]=RAW_BTN_R2; }
        if (g_twin.inspect) { inspectSeen=true; }
        if (garage==22) { Platform_SaveView(22); }
        if (garage==27) { pad[passenger]=RAW_BTN_RIGHT; }
        if (garage>=30 && garage<40) { pad[passenger]=RAW_BTN_CIRCLE; }
        if (g_twin.teams[0].meter.rear) { garageRear=true; }
        if (garage==39) { Platform_SaveView(39); }
        if (garage>=39 && garage<=42) { pad[0]=RAW_BTN_L2; }
        if (garage==42) { Platform_SaveView(42); }
        if (garage==44) { pad[0]=RAW_BTN_CROSS; }
    }
    else if (garage && garage<44)
    {
        ++afterGarage;
        if (afterGarage==10) { Platform_SaveView(10); }
        if (afterGarage==14) { pad[0]=RAW_BTN_CROSS; }
        if (afterGarage==26 || afterGarage%60==0) { pad[passenger]=RAW_BTN_CROSS; }
        if (afterGarage==38 || afterGarage==125) { Platform_SaveView(afterGarage); }
    }
    else if (garage>=44)
    {
        ++course;
        if (course==55 || course==110 || course==175 || course==250) { Platform_SaveView(course); }
        if (course%41==38) { pad[0]=RAW_BTN_CROSS; }
    }
    struct PlatformInputPadSnapshot snapshot[PLATFORM_INPUT_PAD_COUNT]={0};
    for (int i=0;i<PLATFORM_INPUT_PAD_COUNT;i++)
    {
        bool connected=!i || (i==1 && launch->twinLocal);
        snapshot[i].connected=connected;
        snapshot[i].status=connected?0:0xff;
        snapshot[i].id=connected?0x73:0xff;
        snapshot[i].buttons[0]=(u8)~pad[i];
        snapshot[i].buttons[1]=(u8)~(pad[i]>>8);
        memset(snapshot[i].analog,128,sizeof(snapshot[i].analog));
    }
    if (launch->twinRide || launch->twinLocal)
    {
        if (driving>=6 && driving<=23) { snapshot[passenger].analog[0]=255; }
        if (driving>=11 && driving<=18) { snapshot[passenger].analog[1]=64; }
        if (driving>=33 && driving<=51) { snapshot[passenger].analog[0]=driving&1 ? 118 : 138; }
        if (driving>=84 && driving<=96) { snapshot[passenger].analog[0]=57; }
        if (driving>=255 && driving<=265) { snapshot[passenger].analog[1]=210; }
        if (driving>=297 && driving<=313) { snapshot[passenger].analog[1]=0; }
        if (driving>=317 && driving<=341) { snapshot[passenger].analog[1]=255; }
    }
    Platform_InputInstallPadSnapshots(snapshot,PLATFORM_INPUT_PAD_COUNT);
}
