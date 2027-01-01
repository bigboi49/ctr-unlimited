/* Explicit --validate-race integration tests; never active in ordinary play.
 * Cases seed the human kart on real ground, then move it just beyond an edge.
 * Gravity, rescue, checkpoints, AI and finish logic remain the game's own. */
#include <common.h>
#include <spectator_race.h>
#include <game/twin-turbo/TwinTurbo.h>
#include <game/custom-characters/character_skins.h>
#include <character_defaults.h>
#include <game/custom-characters/character_records.h>
#include <platform/native_launch.h>
#include <platform/native_perf.h>
#include <platform/native_renderer.h>
#include <game/Vehicle/VehAI.h>
#include <game/Vehicle/VehAIItems.h>
#include <game/Vehicle/VehAIRoad.h>
#include <game/Vehicle/VehStages.h>
#include <platform/native_race_validation.h>
#include <platform/custom-tracks/native_track_hazards.h>
#include <platform/custom-tracks/native_track_registry.h>
#include <platform/custom-tracks/native_track_library.h>
#include <stdio.h>
#include <math.h>

enum { VALIDATION_MAX_CASES = 64, VALIDATION_CASE_TIMEOUT_MS = 20000,
    VALIDATION_RACE_TIMEOUT_MS = 1200000, VALIDATION_CHECKPOINT_TOLERANCE = 4,
    VALIDATION_AI_PICKUP_SWEEP = 2, VALIDATION_NAV_INSTANCE_COLLISION = 0x40,
    VALIDATION_FULL_CRATE_SCALE = 0x1000, VALIDATION_AI_SWEEP_STEPS = 8,
    VALIDATION_SURFACE_TRAVERSE = 3, VALIDATION_SUPER_PAD = 4, VALIDATION_NAV_SUPER_PAD = 0x100,
    VALIDATION_NAV_NORMAL_PAD = 1, VALIDATION_TRAVERSE_DOWN_FORCE = 1,
    VALIDATION_TRAVERSE_GRAVITY = 3 };
struct ValidationFall { int nav; int x, y, z; };
static struct
{
    FILE *log;
    bool initialized, failed, sawRescue, recordedTouchdown, detailed;
    unsigned primPeak, primCapacity;
    int lastSample, caseCount, caseIndex, phase, phaseStart, stableFrames;
    int expectedCheckpoint, expectedLap, passedFalls;
    int recoveryCheckpoint, recoveryLap, recoveryYawError;
    int interactionsPassed, interactionsTotal;
    int lastLap[RACE_FIELD_CONFIG_MAX_RACERS];
    int finishedAt[RACE_FIELD_CONFIG_MAX_RACERS];
    int lastSlideSuccess[RACE_FIELD_CONFIG_MAX_RACERS];
    int slideBoosts[RACE_FIELD_CONFIG_MAX_RACERS];
    int driftTicks[RACE_FIELD_CONFIG_MAX_RACERS];
    bool carriedTnt[RACE_FIELD_CONFIG_MAX_RACERS];
    bool airborne[RACE_FIELD_CONFIG_MAX_RACERS];
    int landingBoosts[RACE_FIELD_CONFIG_MAX_RACERS];
    int racingMs[RACE_FIELD_CONFIG_MAX_RACERS], reserveMs[RACE_FIELD_CONFIG_MAX_RACERS];
    int reserveChainMs[RACE_FIELD_CONFIG_MAX_RACERS], longestReserveMs[RACE_FIELD_CONFIG_MAX_RACERS];
    int itemInputs[RACE_FIELD_CONFIG_MAX_RACERS];
    struct TrialObservation
    {
        int brake, coast, wall, lost, brakedAway, triples, pad, itemFrames;
        int lastReserves;
        u32 previousInput;
        Vec3 start;
    } trials[RACE_FIELD_CONFIG_MAX_RACERS];
    int reverseMs[RACE_FIELD_CONFIG_MAX_RACERS], lowSpeedMs[RACE_FIELD_CONFIG_MAX_RACERS];
    int rescues[RACE_FIELD_CONFIG_MAX_RACERS], spinouts[RACE_FIELD_CONFIG_MAX_RACERS];
    int lastState[RACE_FIELD_CONFIG_MAX_RACERS];
    struct TrafficObservation
    {
        bool regainingSpeed, locked, shield, bomb;
        int attacks, missiles, bombs, boxes;
    } traffic[RACE_FIELD_CONFIG_MAX_RACERS];
    bool drifting[RACE_FIELD_CONFIG_MAX_RACERS];
    int roadAttempts[RACE_FIELD_CONFIG_MAX_RACERS], roadSuccesses[RACE_FIELD_CONFIG_MAX_RACERS], roadAborts[RACE_FIELD_CONFIG_MAX_RACERS];
    struct ValidationFall cases[VALIDATION_MAX_CASES];
} s_raceValidation;

static void Validation_MarkRunning(const char *prefix)
{
    char path[600];
    snprintf(path, sizeof(path), "%s.result.json", prefix);
    FILE *out = fopen(path, "w");
    if (out) { fputs("{\"status\":\"running\",\"passed\":false}\n", out); fclose(out); }
}

static void Validation_Event(struct GameTracker *g, const char *event, struct Driver *d)
{
    if (!s_raceValidation.log) { return; }
    int nav = -1;
    if (((d->actionsFlagSet & ACTION_BOT) || d->drivingAI.enabled) && d->botData.botNavFrame)
    {
        nav = (int)(d->botData.botNavFrame - sdata->NavPath_ptrNavFrameArray[d->botData.botPath]);
    }
    fprintf(s_raceValidation.log, "%d,%s,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%u,%d,%d,%d,%d,%u,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d",
        g->elapsedEventTime, event, s_raceValidation.caseIndex, d->driverID,
        d->lapIndex, d->checkpoint.currentIndex, nav, d->posCurr.x / 256,
        d->posCurr.y / 256, d->posCurr.z / 256, d->kartState,
        d->lastValid ? d->lastValid->checkpointIndex : -1, d->actionsFlagSet, d->angle, d->collisionFlags, d->speedApprox, d->drivingAI.steer, d->drivingAI.held, d->drivingAI.stuckTicks, d->drivingAI.reverseTicks, d->simpTurnState, d->const_TurnRate, d->buttonUsedToStartDrift, d->drivingAI.slideHopTicks, d->jump_LandingBoost, d->numberOfJumps, d->jump_CoyoteTimerMS, d->jump_CooldownMS, d->const_JumpForce, d->botData.botPath, d->drivingAI.noProgressTicks);
    const struct MineWeapon *tnt = d->instTntRecv && d->instTntRecv->thread ? d->instTntRecv->thread->object : NULL;
    fprintf(s_raceValidation.log, ",%d,%d,%u,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%s,%d,%d,%d,%d,%d,%d", d->drivingAI.tactic, d->drivingAI.skillBias, d->drivingAI.personaSeed, d->drivingAI.laneTarget, d->drivingAI.slideGoal, d->drivingAI.slideWindowPercent, d->driverRank, d->KartStates.Drifting.numBoostsSuccess,
        d->turbo_MeterRoomLeft, d->reserves, tnt ? tnt->jumpsRemaining : -1, tnt ? tnt->numFramesOnHead : -1, d->jumpMeter, d->heldItemID, d->numHeldItems, VehAI_SlideDecision(d), d->drivingAI.roadArea, d->drivingAI.roadPhase, d->drivingAI.roadLink, d->drivingAI.shortcutAttempts, d->drivingAI.shortcutSuccesses, d->drivingAI.shortcutAborts);
    const VehAIObservation observation = VehAI_Observe(d);
    fprintf(s_raceValidation.log, ",%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%d", observation.target.x, observation.target.y, observation.target.z,
        observation.further.x, observation.further.y, observation.further.z, observation.error, observation.bend, observation.guided, observation.previewBend, observation.previewDistance, observation.manoeuvre, observation.plannedSpeed);
    fprintf(s_raceValidation.log, ",%u,%u,%u,%d,%d,%d", d->drivingAI.routeChoice.index, d->drivingAI.routeChoice.option, d->drivingAI.routeChoice.active,
            d->numWumpas, d->numTimesHitWeaponBox, d->drivingAI.manoeuvre.count ? d->drivingAI.manoeuvre.selected : -1);
    fprintf(s_raceValidation.log, ",%d,%d,%d,%d,%d,%d,%d,%d,%d\n", VehAI_ForwardSpeed(d), d->velocity.x, d->velocity.y, d->velocity.z,
            d->fireSpeedCap, d->clockReceive, VehAIRoad_ShortcutCheck(d), d->drivingAI.arc.ticks ? d->drivingAI.arc.index : 0, d->drivingAI.arc.furthest);
    fflush(s_raceValidation.log);
}

// A traffic field runs the ordinary race. Keep the experiment in validation:
// never infer an avoidable mistake from a rescue during a forced animation.
static void Validation_TrafficTick(struct GameTracker *g, struct Driver *d, int i)
{
    struct TrafficObservation *a = &s_raceValidation.traffic[i];
    if (VehAI_Observe(d).waitingForFruit)
    {
        Validation_Event(g, "wait_fruit", d);
    }
    const int last = s_raceValidation.lastState[i];
    const int state = d->kartState;
    if (last != state && (state == KS_BLASTED || state == KS_SPINNING))
    {
        Validation_Event(g, state == KS_BLASTED ? "blast" : "spin", d);
        a->regainingSpeed = false;
    }
    if (last != state && (last == KS_BLASTED || last == KS_SPINNING) &&
        (state == KS_NORMAL || state == KS_DRIFTING))
    {
        Validation_Event(g, "control_return", d);
        a->regainingSpeed = true;
    }
    if (state == KS_MASK_GRABBED)
    {
        a->regainingSpeed = false;
    }
    if (a->regainingSpeed && VehAI_ForwardSpeed(d) >= d->const_Speed_ClassStat * 3 / 4)
    {
        Validation_Event(g, "speed_return", d);
        a->regainingSpeed = false;
    }
    if (a->attacks != d->numTimesAttacking)
    {
        Validation_Event(g, "hit_other", d);
        a->attacks = d->numTimesAttacking;
    }
    if (a->missiles != d->numTimesMissileHitYou)
    {
        Validation_Event(g, "missile_hit", d);
        a->missiles = d->numTimesMissileHitYou;
    }
    if (a->bombs != d->numTimesBombHitYou)
    {
        Validation_Event(g, "bomb_hit", d);
        a->bombs = d->numTimesBombHitYou;
    }
    // Match the live HUD queue. A driver with no viewport does not refresh
    // thTrackingMe on every frame, especially when several missiles overlap.
    const struct Thread *th = RB_GetThread_ClosestTracker(d);
    const bool locked = th && th->inst->model && th->inst->model->id == DYNAMIC_ROCKET;
    if (locked != a->locked)
    {
        Validation_Event(g, locked ? "rocket_warning" : "rocket_clear", d);
        a->locked = locked;
    }
    const bool pressed = (d->drivingAI.held & ~d->drivingAI.previousHeld & BTN_CIRCLE) != 0;
    if (pressed && (a->bomb || a->shield))
    {
        Validation_Event(g, a->bomb ? "remote_press" : "shield_press", d);
    }
    if (d->actionsFlagSet & ACTION_WEAPON_FIRE_REQUEST)
    {
        Validation_Event(g, "weapon_request", d);
        if (d->stepFlagSet & COLL_STEP_TRIGGER_TURBO_PAD_MASK) { Validation_Event(g, "on_pad", d); }
        if (locked) { Validation_Event(g, "under_lock", d); }
    }
    if (d->instBubbleHold && !a->shield)
    {
        Validation_Event(g, "shield_on", d);
    }
    if (!d->instBubbleHold && a->shield)
    {
        Validation_Event(g, !pressed && d->invincibleTimer ? "shield_block" : "shield_end", d);
    }
    a->shield = d->instBubbleHold != NULL;
    if (d->instBombThrow && !a->bomb)
    {
        Validation_Event(g, "bomb_thrown", d);
    }
    a->bomb = d->instBombThrow != NULL;
    if (a->boxes != d->numTimesHitWeaponBox)
    {
        Validation_Event(g, "item_box", d);
        a->boxes = d->numTimesHitWeaponBox;
    }
}

static void Validation_StopMotion(struct Driver *d)
{
    d->speed = d->speedApprox = d->baseSpeed = d->fireSpeed = 0;
    d->xSpeed = d->ySpeed = d->zSpeed = 0;
    d->velocity = (Vec3){0};
    d->accel = (SVec3){0};
    VehFire_SetReserves(d, 0);
    d->underDriver = NULL;
    d->currBlockTouching = NULL;
    d->collisionFlags = 0;
    d->stepFlagSet = 0;
}

static void Validation_Move(struct GameTracker *g, struct Driver *d, Vec3 pos)
{
    Validation_StopMotion(d);
    d->posCurr = d->posPrev = pos;
    d->instSelf->matrix.t[0] = pos.x / 256;
    d->instSelf->matrix.t[1] = pos.y / 256;
    d->instSelf->matrix.t[2] = pos.z / 256;
    g->cameraDC[0].flags |= CAMERA_FLAG_DIRECTION_CHANGED | CAMERA_FLAG_RESET_RAIN_POS;
}

static bool Validation_PlaceAtNav(struct GameTracker *g, struct Driver *d, int nav)
{
    struct NavHeader *header = sdata->NavPath_ptrHeader[0];
    if (!header || nav < 0 || nav >= header->numPoints)
    {
        return false;
    }
    const struct NavFrame *frame = &sdata->NavPath_ptrNavFrameArray[0][nav];
    VehPhysProc_Driving_Init(d->instSelf->thread, d);
    d->lastValid = NULL;
    d->actionsFlagSet &= ~(ACTION_BEHIND_START_LINE | ACTION_CHECKPOINT_BRANCH_PENDING | ACTION_DRIVING_WRONG_WAY);
    d->checkpoint.currentIndex = frame->goBackCount;
    d->distanceToFinish_curr = g->level1->ptr_restart_points[frame->goBackCount].distToFinish * 8;
    d->distanceToFinish_checkpoint = d->distanceToFinish_curr;
    d->normalVecUP = d->AxisAngle1_normalVec = d->AxisAngle2_normalVec = d->AxisAngle3_normalVec = (SVec3){0,4096,0};
    d->angle = (int)frame->rot[1] * 16;
    d->rotCurr = (SVec3Slot){0,d->angle,0,0};
    d->rotPrev = d->rotCurr;
    VehPhysForce_RotAxisAngle(&d->matrixMovingDir, CTR_VECTOR_DATA(&d->AxisAngle2_normalVec), d->angle);
    d->matrixFacingDir = d->matrixMovingDir;
    Validation_Move(g, d, (Vec3){frame->pos.x * 256,(frame->pos.y + 12) * 256,frame->pos.z * 256});
    return true;
}

static bool Validation_PlaceCase(struct GameTracker *g, struct Driver *d)
{
    if (!Validation_PlaceAtNav(g, d, s_raceValidation.cases[s_raceValidation.caseIndex].nav)) { return false; }
    const struct TrackStages *course = VehStages_Get(g);
    if (course && course->format == TRACK_STAGES)
    {
        const int nav = s_raceValidation.cases[s_raceValidation.caseIndex].nav;
        for (int stage = 0; stage < course->count; ++stage)
        {
            if (nav >= course->gates[stage].first && nav <= course->gates[stage].last) { d->lapIndex = stage; break; }
        }
    }
    s_raceValidation.phaseStart = g->elapsedEventTime;
    s_raceValidation.stableFrames = 0;
    s_raceValidation.sawRescue = false;
    s_raceValidation.recordedTouchdown = false;
    s_raceValidation.phase = 1;
    Validation_Event(g, "place", d);
    return true;
}

static int s_captureRouteView = -1;
static bool Validation_Benchmark(struct GameTracker *g)
{
    enum { VIEW_COUNT = 32, VIEW_FRAMES = 60, WARMUP_FRAMES = 30 };
    static FILE *views;
    static int tick;
    // Optional camera samples for inspecting lap-gated scenery. Restricted
    // to --capture-views, never used for race validation or frame timings.
    static struct { int nav, lap, timeMs; } shots[VIEW_COUNT];
    static int shotCount;
    const char *prefix = NativeLaunch_Get()->benchmarkPrefix;
    const struct NativeLaunchOptions *launch = NativeLaunch_Get();
    if (launch->previousTrack[0])
    {
        static int previousFrames;
        int from, to;
        if (!NativeTrackRegistry_Find(NativeTrackLibrary_Current(), launch->previousTrack, &from) ||
            !NativeTrackRegistry_Find(NativeTrackLibrary_Current(), launch->trackIdentity, &to) || from == to) { return true; }
        if (g->levelID == from)
        {
            if (++previousFrames==90)
            {
                fprintf(stderr,"Arcade change level %d -> %d, humans %d\n",from,to,g->numPlyrCurrGame);
                GhostTape_Destroy();
                g->currLEV = to;
                sdata->mainMenuState = MAIN_MENU_TRACK_SELECT;
                sdata->Loading.OnBegin.AddBitsConfig0 |= MAIN_MENU;
                MainRaceTrack_RequestLoad(MAIN_MENU_LEVEL);
            }
            return previousFrames>400;
        }
        if (g->levelID != to || previousFrames<90) { return true; }
    }
    // Internal spot check: time a live start before any teleports, hidden
    // racers or glReadPixels. Then take just four views around the track.
    static int gridTick;
    static int quick = -1;
    if (quick < 0)
    {
        const char *setting = getenv("CTR_QUICK_TRACK_CHECK");
        quick = launch->captureViews && setting && !strcmp(setting, "1");
    }
    if (quick && gridTick < 96)
    {
        ++gridTick;
        if (gridTick == 94) { s_captureRouteView = 4; }
        return false;
    }
    const int viewCount = quick ? 4 : VIEW_COUNT;
    if (!views)
    {
        Validation_MarkRunning(prefix);
        char path[600];
        snprintf(path, sizeof(path), "%s.views.csv", prefix);
        views = fopen(path, "w");
        if (!views) { fprintf(stderr, "Cannot open benchmark: %s\n", path); return true; }
        fprintf(views, "view,nav,first_frame,last_frame\n");
        if (launch->captureViews)
        {
            snprintf(path, sizeof(path), "%s.shots.csv", prefix);
            FILE *file = fopen(path, "r");
            if (file)
            {
                int nav, lap, ms;
                while (shotCount < VIEW_COUNT && fscanf(file, "%d,%d,%d", &nav, &lap, &ms) == 3)
                {
                    if (nav < 0 || lap < 1 || lap > 3 || ms < 0 || ms > 1200000) { break; }
                    shots[shotCount].nav = nav;
                    shots[shotCount].lap = lap;
                    shots[shotCount++].timeMs = ms;
                }
                fclose(file);
            }
        }
    }
    const bool capture = NativeLaunch_Get()->captureViews;
    const int frames = capture ? 18 : VIEW_FRAMES;
    const int view = tick / frames;
    const int phase = tick % frames;
    if (view == viewCount)
    {
        fclose(views);
        char path[600];
        snprintf(path, sizeof(path), "%s.result.json", prefix);
        FILE *out = fopen(path, "w");
        if (out) { fprintf(out, "{\"completed\":true,\"views\":%d}\n", viewCount); fclose(out); }
        return true;
    }
    const struct NavHeader *header = sdata->NavPath_ptrHeader[0];
    if (!header || header->numPoints <= 0)
    {
        fprintf(stderr, "Route benchmark requires an AI navigation path\n");
        fclose(views);
        return true;
    }
    int nav = quick ? (2 * view + 1) * header->numPoints / (2 * viewCount)
                    : view * header->numPoints / viewCount;
    if (capture && view < shotCount && shots[view].nav < header->numPoints)
    {
        nav = shots[view].nav;
        g->drivers[0]->lapIndex = shots[view].lap - 1;
        g->elapsedEventTime = shots[view].timeMs;
    }
    if (phase == 0 && !Validation_PlaceAtNav(g, g->drivers[0], nav)) { return true; }
    if (capture)
    {
        for (int i=0; i<RACE_FIELD_CONFIG_MAX_RACERS; i++)
        {
            struct Driver *d = g->drivers[i];
            if (d && d->instSelf) { d->instSelf->flags |= HIDE_MODEL; }
        }
        if (phase == 15) { s_captureRouteView = view; }
    }
    if (phase == (capture ? 12 : WARMUP_FRAMES))
    {
        fprintf(views, "%d,%d,%u,%u\n", view, nav, sdata->frameCounter, sdata->frameCounter + frames - phase - 1);
        fflush(views);
    }
    tick++;
    return false;
}

static void Validation_Falls(struct GameTracker *g)
{
    struct Driver *d = g->drivers[0];
    if (s_raceValidation.caseIndex >= s_raceValidation.caseCount || s_raceValidation.failed)
    {
        return;
    }
    if (s_raceValidation.phase == 0)
    {
        if (!Validation_PlaceCase(g, d)) { s_raceValidation.failed = true; }
        return;
    }
    if (g->elapsedEventTime - s_raceValidation.phaseStart > VALIDATION_CASE_TIMEOUT_MS)
    {
        Validation_Event(g, "fall_timeout", d);
        s_raceValidation.failed = true;
        return;
    }
    const bool grounded = (d->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) != 0;
    if (s_raceValidation.phase == 1)
    {
        s_raceValidation.stableFrames = grounded && d->lastValid && d->kartState == KS_NORMAL ?
            s_raceValidation.stableFrames + 1 : 0;
        if (s_raceValidation.stableFrames < 30) { return; }
        s_raceValidation.expectedCheckpoint = d->lastValid->checkpointIndex;
        s_raceValidation.expectedLap = d->lapIndex;
        const struct ValidationFall *test = &s_raceValidation.cases[s_raceValidation.caseIndex];
        Validation_Move(g, d, (Vec3){test->x * 256,test->y * 256,test->z * 256});
        s_raceValidation.phase = 2;
        s_raceValidation.phaseStart = g->elapsedEventTime;
        s_raceValidation.stableFrames = 0;
        Validation_Event(g, "fall", d);
        return;
    }
    if (d->kartState == KS_MASK_GRABBED && !s_raceValidation.sawRescue)
    {
        s_raceValidation.sawRescue = true;
        Validation_Event(g, "mask_grab", d);
    }
    s_raceValidation.stableFrames = s_raceValidation.sawRescue && grounded && d->kartState == KS_NORMAL ?
        s_raceValidation.stableFrames + 1 : 0;
    if (s_raceValidation.recordedTouchdown && d->kartState == KS_MASK_GRABBED)
    {
        Validation_Event(g, "repeat_rescue", d);
        s_raceValidation.failed = true;
        return;
    }
    if (s_raceValidation.stableFrames == 1 && !s_raceValidation.recordedTouchdown)
    {
        // Judge the rescue touchdown, not where a nearby turbo pad carries
        // the kart during the following one-second stability observation.
        s_raceValidation.recordedTouchdown = true;
        s_raceValidation.recoveryCheckpoint = d->checkpoint.currentIndex;
        s_raceValidation.recoveryLap = d->lapIndex;
        const struct NavFrame *nearest = BOTS_FindClosestNavFrame(0, &d->posCurr);
        s_raceValidation.recoveryYawError = nearest ? abs(((d->angle - nearest->rot[1] * 16 + 2048) & 4095) - 2048) : 2048;
        Validation_Event(g, "recovery_contact", d);
    }
    if (s_raceValidation.stableFrames < 30) { return; }
    int difference = abs(s_raceValidation.recoveryCheckpoint - s_raceValidation.expectedCheckpoint);
    const int count = g->level1->cnt_restart_points;
    if (!VehStages_Get(g) && difference > count / 2) { difference = count - difference; }
    const bool passed = difference <= VALIDATION_CHECKPOINT_TOLERANCE &&
        s_raceValidation.recoveryLap == s_raceValidation.expectedLap && s_raceValidation.recoveryYawError < 1024;
    Validation_Event(g, passed ? "recovered" : "wrong_recovery", d);
    if (!passed) { s_raceValidation.failed = true; return; }
    s_raceValidation.passedFalls++;
    s_raceValidation.caseIndex++;
    s_raceValidation.phase = 0;
}

static void Validation_RaceProfile(FILE *out, const struct Driver *d, int slot)
{
    const VehAIRaceProfile *r = VehAI_RaceProfile(d);
    if (!r) { return; }
    const VehAIRaceSkills *s = &r->skills;
    const VehAIAbilities t = s->talent;
    fprintf(out, "\"%s\":{\"overall\":%u,\"profile_seed\":%u,\"turning\":%u,\"line\":%u,"
                 "\"powerslide\":%u,\"boost_timing\":%u,\"jumps\":%u,\"shortcuts\":%u,"
                 "\"traffic\":%u,\"awareness\":%u,\"items\":%u,\"defence\":%u,"
                 "\"consistency\":%u,\"recovery\":%u,\"composure\":%u,"
                 "\"aggression\":%u,\"risk\":%u,\"patience\":%u,\"adaptability\":%u,"
                 "\"slide_chance\":%u,\"double_chance\":%u,\"triple_chance\":%u,\"cut_chance\":%u,"
                 "\"expert_turn\":%d,\"expert_slide\":%d},",
            GAME_TRACKER->leagueRace ? "league" : "arcade", r->overall, r->seed, t.turning, s->line, t.powerslide, t.boostTiming, t.jumps, t.shortcuts,
            t.traffic, s->awareness, t.items, s->defence, t.consistency, s->recovery, s->composure,
            r->aggression, r->risk, r->patience, r->adaptability, r->entryChance, r->doubleChance, r->tripleChance,
            d->drivingAI.style.shortcutIntent, VehAI_ExpertTurn(d), VehAI_ExpertSlide(d));
    if (!NativeLaunch_Get()->trialFieldSeed)
    {
        fprintf(out, "\"triple_slides\":%d,", s_raceValidation.trials[slot].triples);
    }
}

static void Validation_TwinReport(FILE *out, const struct GameTracker *g)
{
    if (!g_twin.racing) { return; }
    bool first = true;
    fprintf(out,"  \"views\": %d, \"playerKarts\": %d,\n",Twin_Views(g),g->numPlyrCurrGame);
    fputs("  \"teams\": [\n", out);
    for (int i=0; i<len(g->drivers); ++i)
    {
        if (!g->drivers[i]) { continue; }
        const TwinTeam *t=&g_twin.teams[i];
        const struct CharacterReference r=Twin_Rider(i);
        const int rider=CustomCharacter_Family(r.baseID, r.identity ? NativeCharacterLibrary_Find(r.identity) : NULL);
        fprintf(out,"%s    {\"slot\":%d,\"driver\":%d,\"passenger\":%d,\"uses\":%d,\"shields\":%d,"
                    "\"absorbed\":%d,\"shieldBreaks\":%d,\"shieldShots\":%d,\"dents\":%d,\"breaks\":%d,"
                    "\"patches\":%d,\"boosts\":%d,\"syncs\":%d,\"hp\":%d,"
                    "\"fruit\":%d,\"fruitIn\":%d,\"bullets\":%d,\"hits\":%d,\"gunDamage\":%d,"
                    "\"gunKOs\":%d,\"mines\":%d,\"grenades\":%d,"
                    "\"grenadeHits\":%d,\"mineHits\":%d,\"repaired\":%d,\"comebacks\":%d,"
                    "\"lostHP\":%d,\"gunHP\":%d,\"mineHP\":%d,\"grenadeHP\":%d,"
                    "\"bursts\":%d,\"overheats\":%d,\"contacts\":%d,\"closeContacts\":%d,\"strayContacts\":%d",
                first ? "" : ",\n",i,CustomCharacter_DriverFamily(i),rider,t->uses,t->shields,
                t->absorbed,t->shieldBreaks,t->shieldShots,t->dents,t->breaks,t->patches,t->boosts,t->syncs,
                t->meter.hp,t->meter.fruit,t->fruitIn,t->bullets,t->hits,t->gunDamage,t->gunKOs,t->mines,t->throws,
                t->grenadeHits,t->mineHits,t->repaired,t->comebacks,
                t->lostHP,t->gunHP,t->mineHP,t->grenadeHP,
                t->bursts,t->overheats,t->contacts,t->closeContacts,t->strayContacts);
        const TwinRiderAI *a=&t->ai;
        const VehAIRaceProfile *p=&a->profile;
        if (p->seed)
        {
            fprintf(out,",\"riderAI\":{\"seed\":%u,\"overall\":%d,\"items\":%d,\"awareness\":%d,"
                        "\"defence\":%d,\"consistency\":%d,\"composure\":%d,\"recovery\":%d,"
                        "\"aggression\":%d,\"risk\":%d,\"patience\":%d,\"adaptability\":%d,"
                        "\"lean\":%d,\"shotChances\":%d,\"mineChances\":%d,\"lobChances\":%d,\"repairChances\":%d}",
                    p->seed,p->overall,p->skills.talent.items,p->skills.awareness,p->skills.defence,
                    p->skills.talent.consistency,p->skills.composure,p->skills.recovery,
                    p->aggression,p->risk,p->patience,p->adaptability,TwinAI_LeanChance(p),
                    a->shotsOffered,a->minesOffered,a->lobsOffered,a->repairsOffered);
        }
        fputc('}',out);
        first=false;
    }
    fputs("\n  ],\n",out);
}

static void Validation_Report(struct GameTracker *g, bool passed)
{
    char path[600];
    snprintf(path, sizeof(path), "%s.result.json", NativeLaunch_Get()->validationPrefix);
    FILE *out = fopen(path, "w");
    if (out)
    {
        fputs("{\n", out);
        Validation_TwinReport(out,g);
        if (NativeLaunch_Get()->trafficFieldSeed)
        {
            fprintf(out, "  \"road_network\": %s,\n", VehAIRoad_HasNetwork() ? "true" : "false");
        }
        const struct NativeLaunchOptions *launch = NativeLaunch_Get();
        if (launch->trafficFieldSeed || launch->trialProfiles)
        {
            fprintf(out, "  \"profile_field\": {\"seed\":%d,\"difficulty\":\"%s\",\"level\":%d,\"isolated\":%s},\n",
                    launch->trialProfiles ? launch->trialFieldSeed : launch->trafficFieldSeed,
                    VehAI_DifficultyName(), g->levelID, launch->trialProfiles ? "true" : "false");
        }
        if (launch->swapProfileSkills) { fputs("  \"swapped_skills\": true,\n", out); }
        if (NativePractice_SplitField()) { fputs("  \"split_practice\": true,\n", out); }
        fprintf(out, "  \"passed\": %s, \"elapsed_ms\": %d, \"laps_required\": %d,\n  \"falls_passed\": %d, \"falls_total\": %d,\n  \"interactions_passed\": %d, \"interactions_total\": %d,\n  \"ai\": [\n",
            passed ? "true" : "false", g->elapsedEventTime, g->numLaps, s_raceValidation.passedFalls, s_raceValidation.caseCount,
            s_raceValidation.interactionsPassed, s_raceValidation.interactionsTotal);
        bool first = true;
        for (int i = (NativeLaunch_Get()->spectateOnly || NativeLaunch_Get()->validationTrial) ? 0 : g->numPlyrCurrGame; i < RACE_FIELD_CONFIG_MAX_RACERS; i++)
        {
            struct Driver *d = g->drivers[i];
            if (!d) { continue; }
            fprintf(out, "%s    {\"driver\":%d,", first ? "" : ",\n", i);
            Validation_RaceProfile(out, d, i);
            if (NativeLaunch_Get()->trafficFieldSeed)
            {
                fprintf(out, "\"character_id\":%d,\"engine\":%d,\"seed\":%u,\"traffic_seed\":%d,",
                        GAME_CHARACTER_IDS[i], Character_DriverEngine(i), d->drivingAI.personaSeed, NativeLaunch_Get()->trafficFieldSeed);
                // Many imports share a retail base. Include the same stable identity as a ghost.
                fprintf(out, "\"custom_record\":\"%016llx\",", (unsigned long long)CustomCharacter_DriverRecordIdentity(i));
                const VehAIItemSkills skills = VehAIItem_Skills(d->drivingAI.abilities, &d->drivingAI.style);
                fprintf(out, "\"item_skills\":{\"aim\":%d,\"defence\":%d,\"awareness\":%d,\"composure\":%d,\"guard\":%d},",
                        skills.aim, skills.defence, skills.awareness, skills.composure, VehAIItem_Guard(skills));
                // Use the engine's credited attacks for totals. The CSV is a
                // timeline and can coalesce several contacts on the same tick.
                fprintf(out, "\"attacks\":{\"total\":%u,\"missile\":%u,\"bomb_or_shield\":%u,\"moving_potion\":%u},",
                        (unsigned)d->numTimesAttacking, (unsigned)d->numTimesMissileHitSomeone,
                        (unsigned)d->numTimesBombsHitSomeone, (unsigned)d->numTimesMovingPotionHitSomeone);
            }
            if (NativeLaunch_Get()->trialFieldSeed)
            {
                const struct TrialObservation *a = &s_raceValidation.trials[i];
                fprintf(out, "\"character_id\":%d,\"engine\":%d,\"seed\":%u,\"start\":[%d,%d,%d],"
                             "\"brake_ms\":%d,\"coast_ms\":%d,\"wall_ms\":%d,\"pad_ms\":%d,\"lost_chains\":%d,"
                             "\"lost_on_brake\":%d,\"triple_slides\":%d,\"item_frames\":%d,",
                        GAME_CHARACTER_IDS[i], Character_DriverEngine(i), d->drivingAI.personaSeed, a->start.x, a->start.y, a->start.z,
                        a->brake, a->coast, a->wall, a->pad, a->lost, a->brakedAway, a->triples, a->itemFrames);
            }
            fprintf(out, "\"laps\":%d,\"finished\":%s,\"finish_ms\":%d,\"slide_boosts\":%d,\"drift_ticks\":%d,\"landing_boosts\":%d,\"racing_ms\":%d,\"reserve_ms\":%d,\"longest_reserve_ms\":%d,\"item_inputs\":%d,\"shortcut_attempts\":%d,\"shortcut_successes\":%d,\"shortcut_aborts\":%d,\"race_clock_units\":%d,\"reverse_ms\":%d,\"low_speed_ms\":%d,\"rescues\":%d,\"spinouts\":%d}",
                d ? d->lapIndex : -1, d && (d->actionsFlagSet & ACTION_RACE_FINISHED) ? "true" : "false",
                s_raceValidation.finishedAt[i], s_raceValidation.slideBoosts[i], s_raceValidation.driftTicks[i], s_raceValidation.landingBoosts[i],
                s_raceValidation.racingMs[i], s_raceValidation.reserveMs[i], s_raceValidation.longestReserveMs[i], s_raceValidation.itemInputs[i], s_raceValidation.roadAttempts[i], s_raceValidation.roadSuccesses[i], s_raceValidation.roadAborts[i], d->timeElapsedInRace,
                s_raceValidation.reverseMs[i], s_raceValidation.lowSpeedMs[i], s_raceValidation.rescues[i], s_raceValidation.spinouts[i]);
            first = false;
        }
        fprintf(out, "  ],\n  \"primitive_peak_bytes\":%u, \"primitive_capacity_bytes\":%u\n}\n", s_raceValidation.primPeak, s_raceValidation.primCapacity);
        fclose(out);
    }
    if (s_raceValidation.log)
    {
        fclose(s_raceValidation.log);
        s_raceValidation.log = NULL;
    }
}

// Optional exported sweep fixtures exercise the real BSP, collision response
// and crate callbacks. They are only read by the explicit validation launch.
static void Validation_Interactions(struct GameTracker *g, const char *prefix)
{
    char path[600];
    snprintf(path, sizeof(path), "%s.interactions.csv", prefix);
    FILE *file = fopen(path, "r");
    if (!file) { return; }
    struct Driver *d = g->drivers[0];
    int kind, nav, x, y, z, vx, vy, vz, instance;
    while (fscanf(file, "%d,%d,%d,%d,%d,%d,%d,%d,%d", &kind,&nav,&x,&y,&z,&vx,&vy,&vz,&instance) == 9)
    {
        s_raceValidation.interactionsTotal++;
        if (!Validation_PlaceAtNav(g,d,nav)) { s_raceValidation.failed = true; break; }
        if (kind == 1)
        {
            COLL_FIXED_PlayerSearch(d->instSelf->thread,d);
        }
        Validation_Move(g,d,(Vec3){x*256,y*256,z*256});
        d->heldItemID = HELD_ITEM_NONE;
        d->numHeldItems = d->noItemTimer = d->clockReceive = d->numWumpas = 0;
        d->velocity = (Vec3){vx*256,vy*256,vz*256};
        bool traverseSafe = true;
        int groundedSteps = 0;
        int movedQuad = -1, movedFraction = 0, movedHitbox = 0;
        SVec3 movedNormal = {0};
        if (kind == VALIDATION_SURFACE_TRAVERSE)
        {
            // Side lanes can have a different camber from the navigation point.
            // Get the actual start contact after moving to the requested lane.
            COLL_FIXED_PlayerSearch(d->instSelf->thread,d);
            bool onGround = (d->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) != 0;
            if (!onGround || (d->collisionFlags & DRIVER_COLL_FLAG_MASK_GRAB_REQUEST)) { traverseSafe = false; }
            int fallingVelocity = 0;
            for (int step = 0; step < instance; step++)
            {
                d->posPrev = d->posCurr;
                // Keep the driver's speed/contact state consistent with the
                // imposed sweep, as the normal driving tick does. Zero speed
                // otherwise invokes the stationary edge-depenetration branch.
                d->speedApprox = (int)(sqrt((double)vx*vx + (double)vz*vz)*256);
                if (onGround) { d->actionsFlagSetPrevFrame |= ACTION_TOUCH_GROUND; }
                else { d->actionsFlagSetPrevFrame &= ~ACTION_TOUCH_GROUND; }
                d->collisionFlags = 0;
                d->currBlockTouching = NULL;
                const int tangentVertical = d->normalVecUP.y > 0 ?
                    -(vx*d->normalVecUP.x+vz*d->normalVecUP.z)/d->normalVecUP.y : 0;
                fallingVelocity = onGround ? tangentVertical-VALIDATION_TRAVERSE_DOWN_FORCE :
                    fallingVelocity-VALIDATION_TRAVERSE_GRAVITY;
                d->velocity = (Vec3){vx*256,fallingVelocity*256,vz*256};
                COLL_MOVED_PlayerSearch(d->instSelf->thread,d);
                const struct ScratchpadStruct *sweep = CTR_SCRATCHPAD_PTR(struct ScratchpadStruct, 0x108);
                movedQuad = sweep->boolDidTouchQuadblock && !sweep->boolDidTouchHitbox ?
                    (int)(sweep->hit.ptrQuadblock-g->level1->ptr_mesh_info->ptrQuadBlockArray) : -1;
                movedFraction = sweep->hitFraction;
                movedHitbox = sweep->boolDidTouchHitbox;
                movedNormal = sweep->hit.plane.normal;
                COLL_FIXED_PlayerSearch(d->instSelf->thread,d);
                if (d->collisionFlags & DRIVER_COLL_FLAG_MASK_GRAB_REQUEST) { traverseSafe = false; }
                onGround = (d->collisionFlags & DRIVER_COLL_FLAG_GROUNDED) != 0;
                if (onGround) { groundedSteps++; }
            }
        }
        else if (kind == VALIDATION_AI_PICKUP_SWEEP && instance >= 0 && instance < (int)g->level1->numInstances)
        {
            struct Instance *crate = g->level1->ptrInstDefs[instance].ptrInstance;
            // Replay the same fixture through the bots' own swept search.
            // The preceding human sweep has already broken this crate.
            if (crate)
            {
                crate->scale.x = crate->scale.y = crate->scale.z = VALIDATION_FULL_CRATE_SCALE;
                if (crate->thread && crate->thread->object)
                {
                    struct Crate *state = crate->thread->object;
                    state->cooldown = state->boolPauseCooldown = 0;
                }
            }
            // Bots resolve one touch box per tick. Advance at normal tick-sized
            // intervals so neighbouring boxes cannot replace the target merely
            // because the fixture spans several metres in a single search.
            for (int step = 1; step <= VALIDATION_AI_SWEEP_STEPS; step++)
            {
                d->posPrev = d->posCurr;
                d->posCurr = (Vec3){x * 256 + vx * 256 * step / VALIDATION_AI_SWEEP_STEPS,
                    y * 256 + vy * 256 * step / VALIDATION_AI_SWEEP_STEPS,
                    z * 256 + vz * 256 * step / VALIDATION_AI_SWEEP_STEPS};
                BOTS_LevInstColl(d->instSelf->thread);
            }
        }
        else
        {
            COLL_MOVED_PlayerSearch(d->instSelf->thread,d);
        }
        bool passed = false;
        if (kind == VALIDATION_SURFACE_TRAVERSE)
        {
            const Vec3 delta = {d->posCurr.x-x*256,d->posCurr.y-y*256,d->posCurr.z-z*256};
            const double traveled = (double)delta.x*vx + (double)delta.z*vz;
            const double requested = ((double)vx*vx+(double)vz*vz)*256*instance;
            passed = traverseSafe && traveled > requested*.8 && groundedSteps >= instance*3/4;
        }
        else if ((kind == 0 || kind == VALIDATION_AI_PICKUP_SWEEP) && instance >= 0 && instance < (int)g->level1->numInstances)
        {
            struct Instance *crate = g->level1->ptrInstDefs[instance].ptrInstance;
            passed = crate && crate->scale.x == 0;
            if (kind == VALIDATION_AI_PICKUP_SWEEP)
            {
                passed = passed && (sdata->NavPath_ptrNavFrameArray[0][nav].specialBits & VALIDATION_NAV_INSTANCE_COLLISION) != 0;
                if (!passed)
                {
                    struct ScratchpadStruct *collision = CTR_SCRATCHPAD_PTR(struct ScratchpadStruct, 0x108);
                    fprintf(stderr, "AI pickup target %d scale %d flags %x touch %d actual %d navbits %x\n",
                        instance, crate ? crate->scale.x : -1, crate ? crate->flags : 0,
                        collision->boolDidTouchHitbox,
                        collision->boolDidTouchHitbox && collision->bspHitbox ?
                            (int)(collision->bspHitbox->data.hitbox.instDef - g->level1->ptrInstDefs) : -1,
                        sdata->NavPath_ptrNavFrameArray[0][nav].specialBits);
                }
            }
        }
        else if (kind == VALIDATION_SUPER_PAD)
        {
            const int flags = sdata->NavPath_ptrNavFrameArray[0][nav].flags;
            passed = (d->stepFlagSet & COLL_STEP_TRIGGER_SUPER_TURBO_PAD) != 0 &&
                (flags & VALIDATION_NAV_SUPER_PAD) != 0 && (flags & VALIDATION_NAV_NORMAL_PAD) == 0;
        }
        else if (kind == 1)
        {
            const Vec3 delta = {d->posCurr.x-x*256,d->posCurr.y-y*256,d->posCurr.z-z*256};
            const double traveled = (double)delta.x*vx + (double)delta.y*vy + (double)delta.z*vz;
            const double requested = ((double)vx*vx+(double)vy*vy+(double)vz*vz)*256;
            passed = (d->collisionFlags & DRIVER_COLL_FLAG_SURFACE_PUSHBACK) &&
                !(d->collisionFlags & DRIVER_COLL_FLAG_MASK_GRAB_REQUEST) && traveled < requested*.8;
            // A solid impact can still trigger a rescue on the following
            // ground/checkpoint search, especially beside opposing lanes.
            COLL_FIXED_PlayerSearch(d->instSelf->thread,d);
            passed = passed && !(d->collisionFlags & DRIVER_COLL_FLAG_MASK_GRAB_REQUEST);
        }
        if (passed) { s_raceValidation.interactionsPassed++; }
        else { s_raceValidation.failed = true; }
        if (!passed && (kind == 1 || kind == VALIDATION_SURFACE_TRAVERSE))
        {
            fprintf(stderr,"Traverse safe %d grounded %d/%d\n",traverseSafe,groundedSteps,instance);
            fprintf(stderr,"Last sweep quad %d fraction %d hitbox %d normal %d %d %d\n",movedQuad,movedFraction,movedHitbox,movedNormal.x,movedNormal.y,movedNormal.z);
            fprintf(stderr,"Surface failure nav %d navcp %d lastcp %d groundcp %d touchcp %d start %d %d %d\n",
                nav,sdata->NavPath_ptrNavFrameArray[0][nav].goBackCount,
                d->lastValid ? d->lastValid->checkpointIndex : -1,
                d->underDriver ? d->underDriver->checkpointIndex : -1,
                d->currBlockTouching ? d->currBlockTouching->checkpointIndex : -1,x,y,z);
        }
        fprintf(stderr,"Interaction %d kind %d passed %d flags %x position %d %d %d\n",
            s_raceValidation.interactionsTotal,kind,passed,d->collisionFlags,d->posCurr.x/256,d->posCurr.y/256,d->posCurr.z/256);
        Validation_Event(g,passed ? "interaction_pass" : "interaction_fail",d);
    }
    fclose(file);
    Validation_StopMotion(d);
}

static void Validation_Hazards(struct GameTracker *g)
{
    if (g->levelID < NATIVE_TRACK_CUSTOM_ID_BASE || !g->level1->null1 || !g->drivers[1]) { return; }
    struct NativeTrackHazards *header = g->level1->null1;
    struct NativeHazardZone *zones = (void *)(header+1);
    struct Driver *human = g->drivers[0], *bot = g->drivers[1];
    const struct Driver savedHuman = *human, savedBot = *bot;
    const MATRIX humanMatrix = human->instSelf->matrix, botMatrix = bot->instSelf->matrix;
    const int savedTime = g->elapsedEventTime;
    const int savedAudioEnabled = sdata->boolAudioEnabled;
    uint32_t authoredDelays[NATIVE_HAZARD_MAX_ZONES];
    for (uint32_t i=0; i<header->zoneCount; i++) { authoredDelays[i]=zones[i].delayMs; }
    /* Synthetic clock/position probes must not consume encounter speech cooldowns. */
    sdata->boolAudioEnabled = 0;
    for (uint32_t i=0; i<header->zoneCount; i++)
    {
        /* Probe each zone independently; overlapping permanent poison must not
           turn a different mushroom's harmless warning into a false failure. */
        for (uint32_t j=0; j<header->zoneCount; j++) { zones[j].delayMs=j==i ? authoredDelays[j] : 60000; }
        struct NativeHazardZone *zone = &zones[i];
		struct NativeHazardBehavior *behavior = NativeTrackHazards_Behavior(header,zone);
        int x=0,z=0;
        for (uint32_t p=0; p<zone->pointCount; p++) { x+=zone->points[p][0]; z+=zone->points[p][1]; }
        x/=(int)zone->pointCount; z/=(int)zone->pointCount;
		if (behavior)
		{
			bool checks[6] = {false};
			g->elapsedEventTime = (int)(zone->delayMs+zone->warningMs+32);
			int offset[3];
			NativeTrackHazards_Movement(behavior,zone,g->elapsedEventTime,offset);
			*human=savedHuman; *bot=savedBot;
			human->actionsFlagSet &= ~(ACTION_MASK_WEAPON | ACTION_RACE_FINISHED);
			bot->actionsFlagSet &= ~(ACTION_MASK_WEAPON | ACTION_RACE_FINISHED);
			human->invincibleTimer=bot->invincibleTimer=0;
			human->instBubbleHold=bot->instBubbleHold=NULL;
			Validation_PlaceAtNav(g,human,0);
			const Vec3 center = {(x+offset[0])*256,(zone->minY+48+offset[1])*256,(z+offset[2])*256};
			Validation_Move(g,human,center); bot->posCurr=bot->posPrev=center;
			if (behavior->kind == NATIVE_HAZARD_ICE_WALL)
			{
				const int step = zone->warningMs + zone->activeMs + zone->restMs;
				int pulse;
				int warn = zone->delayMs;
				for (unsigned j=0; j<(zone->sectorCount & NATIVE_HAZARD_SECTOR_MASK) &&
				     NativeTrackHazards_Phase(zone,warn,&pulse) != NATIVE_HAZARD_WARNING; ++j) { warn += step; }
				const int point[3] = {x, zone->minY + 48, z};
				const int above[3] = {x, zone->maxY + 64, z};
				g->elapsedEventTime = warn + 10;
				zone->lastPulse = -1;
				zone->hitMask = 0;
				bot->kartState = KS_NORMAL;
				bot->botData.botFlags &= ~BOT_FLAG_DAMAGE_ACTIVE;
				TrackHazards_Tick(g);
				checks[0] = !zone->hitMask && !NativeTrackHazards_Intersects(header,zone,point,point,g->elapsedEventTime);
				g->elapsedEventTime = warn + zone->warningMs + 64;
				checks[1] = NativeTrackHazards_Intersects(header,zone,point,point,g->elapsedEventTime) &&
				            !NativeTrackHazards_Intersects(header,zone,above,above,g->elapsedEventTime);
				TrackHazards_Tick(g);
				checks[2] = zone->hitMask == 1 && human->funcPtrs[DRIVER_FUNC_INIT] == VehStuckProc_Tumble_Init;
				checks[3] = !NativeTrackHazards_Intersects(header,zone,point,point,g->elapsedEventTime + 32);
				human->posCurr = human->posPrev = savedHuman.posCurr;
				g->elapsedEventTime += step;
				TrackHazards_Tick(g);
				checks[4] = !zone->hitMask && !NativeTrackHazards_Intersects(header,zone,point,point,g->elapsedEventTime);
				for (unsigned j=0; j<2*(zone->sectorCount & NATIVE_HAZARD_SECTOR_MASK) &&
				     NativeTrackHazards_Phase(zone,g->elapsedEventTime,&pulse) != NATIVE_HAZARD_ERUPTION; ++j)
				{
					g->elapsedEventTime += step;
				}
				TrackHazards_Tick(g);
				checks[5] = zone->hitMask == 2 && (!bot->drivingAI.enabled || bot->funcPtrs[DRIVER_FUNC_INIT] == VehStuckProc_Tumble_Init);
			}
			else if (behavior->kind == NATIVE_HAZARD_GLASS)
			{
				const int now = g->elapsedEventTime;
				const int point[3] = {x, zone->minY + 48, z};
				const DriverFunc before = human->funcPtrs[DRIVER_FUNC_INIT];
				const DriverFunc other = bot->funcPtrs[DRIVER_FUNC_INIT];
				zone->hitMask = 0;
				zone->lastPulse = -1;
				checks[0] = NativeTrackHazards_Intersects(header, zone, point, point, now);
				TrackHazards_Tick(g);
				checks[1] = zone->hitMask == 1 && zone->lastPulse == now;
				checks[2] = before == human->funcPtrs[DRIVER_FUNC_INIT] && other == bot->funcPtrs[DRIVER_FUNC_INIT];
				checks[3] = TrackHazards_GripForDriver(human, 100) == 100 && TrackHazards_SpeedForDriver(human, 10000) == 10000;
				checks[4] = !NativeTrackHazards_Intersects(header, zone, point, point, now + 1);
				checks[5] = !NativeTrackHazards_Intersects(header, zone, point, point, now + (int)behavior->travelMs + 1);
				zone->hitMask = 0;
				zone->lastPulse = -1;
			}
			else if (behavior->kind == NATIVE_HAZARD_CRITTER)
			{
				const int now = g->elapsedEventTime;
				const int point[3] = {x, zone->minY + 48, z};
				const int above[3] = {x, zone->maxY + 20, z};
				int pulse;
				zone->hitMask = 0;
				zone->lastPulse = -1;
				memset(behavior->nextHitMs, 0, sizeof(behavior->nextHitMs));
				bot->kartState = KS_NORMAL;
				TrackHazards_Tick(g);
				checks[0] = zone->hitMask == 1 && TrackHazards_GripForDriver(human, 100) == (int)behavior->speedPercent;
				checks[1] = TrackHazards_GripForDriver(bot, 100) == 100 &&
				            NativeTrackHazards_ZonePhase(header, zone, now, &pulse) == NATIVE_HAZARD_WARNING;
				checks[2] = !NativeTrackHazards_Intersects(header, zone, point, point, now + 1);
				g->elapsedEventTime = now + (int)behavior->cooldownMs;
				checks[3] = TrackHazards_GripForDriver(human, 100) == 100 &&
				            !NativeTrackHazards_Intersects(header, zone, point, point, g->elapsedEventTime);
				g->elapsedEventTime = now + (int)behavior->travelMs;
				checks[4] = !NativeTrackHazards_Intersects(header, zone, above, above, g->elapsedEventTime);
				human->posCurr.y = human->posPrev.y = above[1] * 256;
				TrackHazards_Tick(g);
				checks[5] = zone->hitMask == (UINT32_C(1) << bot->driverID) &&
				            TrackHazards_GripForDriver(bot, 100) == (int)behavior->speedPercent;
				memset(behavior->nextHitMs, 0, sizeof(behavior->nextHitMs));
				zone->hitMask = 0;
				zone->lastPulse = -1;
			}
			else if (behavior->kind == NATIVE_HAZARD_SPORES || behavior->kind == NATIVE_HAZARD_POISON_AURA)
			{
				checks[0]=TrackHazards_SpeedForDriver(human,10000)==(int)behavior->speedPercent*100;
				checks[1]=TrackHazards_SpeedForDriver(bot,10000)==(int)behavior->speedPercent*100;
				g->elapsedEventTime=(int)zone->delayMs-(behavior->kind==NATIVE_HAZARD_POISON_AURA ? 1 : 0);
				checks[2]=TrackHazards_SpeedForDriver(human,10000)==10000;
				g->elapsedEventTime=(int)(zone->delayMs+zone->warningMs+32);
				human->posCurr.y=(zone->maxY+32)*256;
				checks[3]=TrackHazards_SpeedForDriver(human,10000)==10000;
				human->posCurr=center;human->invincibleTimer=1000;
				checks[4]=TrackHazards_SpeedForDriver(human,10000)==10000;
				human->invincibleTimer=0;human->posCurr.x+=4000*256;
				checks[5]=TrackHazards_SpeedForDriver(human,10000)==10000;
			}
			else
			{
				memset(behavior->nextHitMs,0,sizeof(behavior->nextHitMs));
				bot->kartState=KS_NORMAL;bot->botData.botFlags &= ~BOT_FLAG_DAMAGE_ACTIVE;
				TrackHazards_Tick(g);
				checks[0]=human->funcPtrs[DRIVER_FUNC_INIT]==VehPhysProc_SpinFirst_Init;
				checks[1]=bot->drivingAI.enabled ? bot->funcPtrs[DRIVER_FUNC_INIT]==VehPhysProc_SpinFirst_Init : bot->botData.aiDamageState==BOTS_DAMAGE_STATE_SPIN;
				human->NoInputTimer=123;TrackHazards_Tick(g);
				checks[2]=human->NoInputTimer==123;
				const int above[3]={x+offset[0],zone->maxY+offset[1]+32,z+offset[2]};
				checks[3]=!NativeTrackHazards_Intersects(header,zone,above,above,g->elapsedEventTime);
				const int outside[3]={x+offset[0]+4000,zone->minY+48,z+offset[2]};
				checks[4]=!NativeTrackHazards_Intersects(header,zone,outside,outside,g->elapsedEventTime);
				checks[5]=behavior->nextHitMs[0]==(uint32_t)g->elapsedEventTime+behavior->cooldownMs;
			}
			for (int check=0;check<6;check++)
			{
				s_raceValidation.interactionsTotal++;
				if (checks[check]) { s_raceValidation.interactionsPassed++; }
				else { s_raceValidation.failed=true; }
				fprintf(stderr,"Obstacle zone %u kind %u check %d passed %d\n",i+1,behavior->kind,check,checks[check]);
			}
			memset(behavior->nextHitMs,0,sizeof(behavior->nextHitMs));
			if (behavior->kind == NATIVE_HAZARD_SPORE_BURST)
			{
				bool burstChecks[6];
				*human=savedHuman; *bot=savedBot;
				human->posCurr=human->posPrev=bot->posCurr=bot->posPrev=center;
				human->invincibleTimer=bot->invincibleTimer=0;
				human->instBubbleHold=bot->instBubbleHold=NULL;
				human->actionsFlagSet &= ~(ACTION_MASK_WEAPON | ACTION_RACE_FINISHED);
				bot->actionsFlagSet &= ~(ACTION_MASK_WEAPON | ACTION_RACE_FINISHED);
				bot->kartState=KS_NORMAL; bot->botData.botFlags &= ~BOT_FLAG_DAMAGE_ACTIVE;
				const DriverFunc initial=human->funcPtrs[DRIVER_FUNC_INIT];
				zone->lastPulse=-1;
				g->elapsedEventTime=(int)zone->delayMs;
				TrackHazards_Tick(g);
				burstChecks[0]=zone->hitMask==0 && human->funcPtrs[DRIVER_FUNC_INIT]==initial && !(bot->botData.botFlags&BOT_FLAG_DAMAGE_ACTIVE);
				g->elapsedEventTime=(int)(zone->delayMs+zone->warningMs+zone->activeMs);
				TrackHazards_Tick(g);
				burstChecks[1]=zone->hitMask==0;
				g->elapsedEventTime=(int)(zone->delayMs+zone->warningMs+32);
				human->invincibleTimer=1000;
				TrackHazards_Tick(g);
				burstChecks[2]=(zone->hitMask&1)==0;
				human->invincibleTimer=0;
				TrackHazards_Tick(g);
				burstChecks[3]=(zone->hitMask&1)!=0 && TrackHazards_SpeedForDriver(human,10000)==10000;
				/* A long active burst must not re-hit a racer after the ordinary cooldown. */
				behavior->nextHitMs[0]=0;
				human->NoInputTimer=123;
				TrackHazards_Tick(g);
				burstChecks[4]=human->NoInputTimer==123;
				g->elapsedEventTime+=(int)(zone->warningMs+zone->activeMs+zone->restMs);
				TrackHazards_Tick(g);
				burstChecks[5]=behavior->nextHitMs[0]==(uint32_t)g->elapsedEventTime+behavior->cooldownMs;
				for (int check=0;check<6;check++)
				{
					s_raceValidation.interactionsTotal++;
					if (burstChecks[check]) { s_raceValidation.interactionsPassed++; }
					else { s_raceValidation.failed=true; }
					fprintf(stderr,"Spore burst zone %u check %d passed %d\n",i+1,check,burstChecks[check]);
				}
				memset(behavior->nextHitMs,0,sizeof(behavior->nextHitMs));
			}
			*human=savedHuman;*bot=savedBot;
			continue;
		}
        const Vec3 position = {x*256,(zone->minY+48)*256,z*256};
        *human=savedHuman;
        Validation_PlaceAtNav(g,human,0);
        human->actionsFlagSet &= ~(ACTION_MASK_WEAPON | ACTION_RACE_FINISHED);
        human->invincibleTimer=0; human->instBubbleHold=NULL;
        Validation_Move(g,human,position);
        const DriverFunc initial = human->funcPtrs[DRIVER_FUNC_INIT];
        const uint32_t interval = zone->warningMs+zone->activeMs+zone->restMs;
        g->elapsedEventTime = zone->delayMs + zone->sectorIndex*interval;
        if (zone->sectorCount & NATIVE_HAZARD_RANDOM_CIRCLE)
        {
            int pulse;
            g->elapsedEventTime = zone->delayMs;
            for (int attempt=0; attempt<3 && NativeTrackHazards_Phase(zone,g->elapsedEventTime,&pulse)!=NATIVE_HAZARD_WARNING; ++attempt)
                g->elapsedEventTime += interval;
        }
        TrackHazards_Tick(g);
        bool checks[6];
        checks[0] = human->funcPtrs[DRIVER_FUNC_INIT] == initial && zone->hitMask == 0;
        g->elapsedEventTime += zone->warningMs+32;
        TrackHazards_Tick(g);
        checks[1] = human->funcPtrs[DRIVER_FUNC_INIT] == VehPhysProc_SpinFirst_Init && (zone->hitMask&1);
        human->NoInputTimer=123;
        TrackHazards_Tick(g);
        checks[2] = human->NoInputTimer == 123;
        *human=savedHuman;
        human->actionsFlagSet &= ~(ACTION_MASK_WEAPON | ACTION_RACE_FINISHED);
        human->invincibleTimer=0; human->instBubbleHold=NULL;
        human->posCurr=human->posPrev=(Vec3){position.x,(zone->maxY+32)*256,position.z};zone->hitMask=0;
        TrackHazards_Tick(g);
        checks[3] = zone->hitMask == 0;
        human->posCurr=human->posPrev=position;human->invincibleTimer=1000;
        TrackHazards_Tick(g);
        checks[4] = zone->hitMask == 0;
        *human=savedHuman;*bot=savedBot;
        bot->posCurr=bot->posPrev=position;bot->kartState=KS_NORMAL;bot->botData.botFlags &= ~BOT_FLAG_DAMAGE_ACTIVE;
        bot->actionsFlagSet &= ~ACTION_RACE_FINISHED;
        TrackHazards_Tick(g);
        checks[5] = (zone->hitMask&2) && (bot->drivingAI.enabled ? bot->funcPtrs[DRIVER_FUNC_INIT]==VehPhysProc_SpinFirst_Init : bot->botData.aiDamageState == BOTS_DAMAGE_STATE_SPIN);
        *bot=savedBot;
        for (int check=0; check<6; check++)
        {
            s_raceValidation.interactionsTotal++;
            if (checks[check]) { s_raceValidation.interactionsPassed++; }
            else { s_raceValidation.failed=true; }
            fprintf(stderr,"Hazard sector %u check %d passed %d\n",i+1,check,checks[check]);
        }
    }
    *human=savedHuman;*bot=savedBot;
    human->instSelf->matrix=humanMatrix;bot->instSelf->matrix=botMatrix;
    g->elapsedEventTime=savedTime;
    sdata->boolAudioEnabled=savedAudioEnabled;
    for (uint32_t i=0; i<header->zoneCount; i++)
    {
        zones[i].delayMs=authoredDelays[i];zones[i].lastPulse=-1;zones[i].hitMask=0;
    }
    TrackHazards_Tick(g);
}

static void Validation_TrialTick(const struct GameTracker *g, const struct Driver *d, int i)
{
    struct TrialObservation *a = &s_raceValidation.trials[i];
    if (!s_raceValidation.racingMs[i])
    {
        a->start = (Vec3){d->posCurr.x / 256, d->posCurr.y / 256, d->posCurr.z / 256};
    }
    const u32 input = d->drivingAI.held;
    a->brake += input & BTN_SQUARE ? g->elapsedTimeMS : 0;
    a->coast += input & (BTN_SQUARE | BTN_CROSS) ? 0 : g->elapsedTimeMS;
    a->wall += d->actionsFlagSet & ACTION_DRIVING_AGAINST_WALL ? g->elapsedTimeMS : 0;
    a->pad += d->stepFlagSet & COLL_STEP_TRIGGER_TURBO_PAD_MASK ? g->elapsedTimeMS : 0;
    if (a->lastReserves > 0 && d->reserves <= 0)
    {
        a->lost++;
        a->brakedAway += ((input | a->previousInput) & BTN_SQUARE) != 0;
    }
    a->lastReserves = d->reserves;
    a->previousInput = input;
    if (!SpectatorRace_TrialField(g) || !d->drivingAI.enabled || d->numWumpas || d->numTimesHitWeaponBox ||
        d->heldItemID != HELD_ITEM_NONE || d->numHeldItems || (input & BTN_CIRCLE))
    {
        a->itemFrames++;
        s_raceValidation.failed = true;
    }
}

/* Optional straight-line road checks, for --validate-race in an isolated
 * test package with player one's ordinary AutoAccelerate enabled. Each
 * row seeds just a start pose and its progress anchor. No input, velocity,
 * collision or position is changed during the actual drive. */
static bool Validation_DriveChecks(struct GameTracker *g, const char *prefix)
{
    static FILE *cases, *trace;
    static int startTime, sequence, active, ticks;
    static double dx, dz, length, px, pz;
    struct Driver *d = g->drivers[0];
    if (!sequence)
    {
        char file[600];
        snprintf(file, sizeof(file), "%s.drives.csv", prefix);
        cases = fopen(file, "r");
        snprintf(file, sizeof(file), "%s.crossings.csv", prefix);
        trace = fopen(file, "w");
        if (!cases || !trace) {
            if (cases) { fclose(cases); }
            if (trace) { fclose(trace); }
            return true;
        }
        fprintf(trace, "case,elapsed,x,y,z,speed,progress,lateral,checkpoint,stage,actions,state,collision\n");
    }
    if (!active)
    {
        int nav, x, y, z, yaw, endX, endZ;
        if (sequence == VALIDATION_MAX_CASES ||
            fscanf(cases, "%d,%d,%d,%d,%d,%d,%d", &nav,&x,&y,&z,&yaw,&endX,&endZ) != 7 ||
            x < -32768 || x > 32767 || y < -32768 || y > 32767 || z < -32768 || z > 32767 ||
            !Validation_PlaceAtNav(g,d,nav))
        {
            fclose(cases);
            fclose(trace);
            return true;
        }
        const struct TrackStages *course = VehStages_Get(g);
        if (course && course->format == TRACK_STAGES)
        {
            for (int i = 0; i < course->count; ++i)
            {
                if (nav >= course->gates[i].first && nav <= course->gates[i].last) { d->lapIndex = i; break; }
            }
        }
        d->angle = yaw & 4095;
        d->rotCurr = (SVec3Slot){0,d->angle,0,0};
        d->rotPrev = d->rotCurr;
        VehPhysForce_RotAxisAngle(&d->matrixMovingDir, CTR_VECTOR_DATA(&d->AxisAngle2_normalVec), d->angle);
        d->matrixFacingDir = d->matrixMovingDir;
        Validation_Move(g,d,(Vec3){x*256,y*256,z*256});
        px = x;
        pz = z;
        dx = endX-px;
        dz = endZ-pz;
        length = sqrt(dx*dx+dz*dz);
        if (length < 1.0) { fclose(cases); fclose(trace); return true; }
        dx /= length;
        dz /= length;
        startTime = g->elapsedEventTime;
        ++sequence;
        ticks = 0;
        active = 1;
    }
    /* A finished field stops the event clock. Close an incomplete
     * batch instead of spinning on a frozen timer forever. */
    if (++ticks > 1024 || (d->actionsFlagSet & ACTION_RACE_FINISHED))
    {
        fprintf(stderr, "Aborted drive check %d after %d ticks\n", sequence, ticks);
        fclose(cases);
        fclose(trace);
        return true;
    }
    const double x = d->posCurr.x / 256.0, z = d->posCurr.z / 256.0;
    const double progress = (x-px)*dx+(z-pz)*dz, lateral = (z-pz)*dx-(x-px)*dz;
    const int elapsed = g->elapsedEventTime - startTime;
    fprintf(trace,"%d,%d,%.2f,%.2f,%.2f,%d,%.2f,%.2f,%d,%d,%u,%d,%u\n",
            sequence,elapsed,x,d->posCurr.y/256.0,z,(int)d->speed,progress,lateral,
            (int)d->checkpoint.currentIndex,(int)d->lapIndex,(unsigned)d->actionsFlagSet,
            (int)d->kartState,(unsigned)d->collisionFlags);
    if (progress>=length || elapsed>11000 || (elapsed>250 && d->kartState==KS_MASK_GRABBED))
    {
        active = 0;
    }
    return false;
}

bool NativeRaceValidation_Tick(struct GameTracker *g)
{
    const char *prefix = NativeLaunch_Get()->validationPrefix;
    if ((!prefix[0] && !NativeLaunch_Get()->benchmarkPrefix[0]) || (g->gameMode1 & (MAIN_MENU | LOADING | START_OF_RACE | PAUSE_ALL)) ||
        g->trafficLightsTimer > 0 || !g->level1 || !g->drivers[0]) { return false; }
    if (NativeLaunch_Get()->validationSplit && NativeLaunch_Get()->captureHud)
    {
        static int view;
        const int times[] = {1200, 4500, 9200, 13500};
        if (view < (int)len(times) && g->elapsedEventTime >= times[view])
        {
            s_captureRouteView = view++;
        }
        else if (g_twin.split && g_twin.racing)
        {
            // One still per naturally occurring event. Keep driver inputs
            // and equipment rolls identical to an uncaptured validation.
            static unsigned seen;
            const TwinTeam *team=&g_twin.teams[0];
            int event=0;
            if (team->meter.patchTime>180 && !(seen & 1u)) { event=1; }
            else if (team->meter.hitMark && team->muzzle && !(seen & 2u)) { event=2; }
            else if (team->impact && !team->blocked && !(seen & 4u)) { event=3; }
            else if (team->meter.shield && !(seen & 8u)) { event=4; }
            else if (team->meter.recovering && team->meter.hp>30 && !(seen & 16u)) { event=5; }
            else if (team->meter.aiming && team->lineCount>8 && !(seen & 32u)) { event=6; }
            if (event)
            {
                seen|=1u<<(event-1);
                s_captureRouteView=4+event;
            }
        }
    }
    if (NativeLaunch_Get()->frameCheck)
    {
        int racers = 0;
        for (int i = 0; i < RACE_FIELD_CONFIG_MAX_RACERS; ++i) { racers += g->drivers[i] != NULL; }
        static int imports = -1, reduced = 0;
        if (imports < 0)
        {
            imports = 0;
            const char *requested = NativeLaunch_Get()->frameRoster;
            const bool forced = requested[0] != '\0';
            for (int i=0; i<racers; ++i)
            {
                // Count only exact matches. A missing local asset can leave a
                // randomly chosen custom field in place of the requested one.
                if (forced)
                {
                    const char *end = strchr(requested, ',');
                    if ((end != NULL) != (i+1 < racers)) { break; }
                    const size_t bytes = end ? (size_t)(end-requested) : strlen(requested);
                    if (!bytes || strlen(sdata->customCharacters[i].identity)!=bytes ||
                        memcmp(requested,sdata->customCharacters[i].identity,bytes)) { break; }
                    requested = end ? end+1 : requested+bytes;
                }
                if (!CustomCharacter_IsSelected(i)) { continue; }
                for (size_t j=0; j<len(sdata->customDriverModels); ++j)
                {
                    const struct CustomCharacterModelCache *cached = &sdata->customDriverModels[j];
                    if (cached->model && !strcmp(cached->identity, sdata->customCharacters[i].identity))
                    {
                        ++imports;
                        if (cached->reduced) { ++reduced; }
                        break;
                    }
                }
            }
        }
        return NativePerf_FrameCheckTick(prefix, racers, g->numPlyrCurrGame,
                                         g_config.performanceMode, NativeRenderer_HasTexelBlend(), imports,
                                         g_config.characterDetail == CHARACTER_DETAIL_FULL ? "Full" :
                                         g_config.characterDetail == CHARACTER_DETAIL_LOW ? "Low" :
                                         g_config.characterDetail == CHARACTER_DETAIL_BALANCED ? "Balanced" : "Auto", reduced) != 0;
    }
    if (NativeLaunch_Get()->benchmarkPrefix[0]) { return Validation_Benchmark(g); }
    if (NativeLaunch_Get()->validationFast && !NativeLaunch_Get()->spectateOnly)
    {
        const char *drives = getenv("CTR_VALIDATION_DRIVES");
        if (drives && !strcmp(drives,"1")) { return Validation_DriveChecks(g, prefix); }
    }
    if (NativeLaunch_Get()->practicePlan[0])
    {
        if (!NativeLaunch_Get()->practiceField) { return NativePractice_Tick(g); }
        if (!s_raceValidation.initialized && !NativePractice_BeginField(g)) { return true; }
    }
    if (!s_raceValidation.initialized)
    {
        s_raceValidation.initialized = true;
        const char *trace = getenv("CTR_AI_TRACE");
        s_raceValidation.detailed = trace && *trace && strcmp(trace, "0") != 0;
        Validation_MarkRunning(prefix);
        char path[600];
        // Summary-only checks need no event file. Analysis runners request
        // a trace for the duration of their work and retire it after reporting.
        const char *keep = getenv("CTR_KEEP_RACE_CSV");
        if (keep && strcmp(keep, "1") == 0)
        {
            snprintf(path, sizeof(path), "%s.csv", prefix);
            s_raceValidation.log = fopen(path, "w");
            if (!s_raceValidation.log) { fprintf(stderr, "Cannot open race validation log: %s\n", path); return true; }
            fprintf(s_raceValidation.log, "ms,event,case,driver,laps,checkpoint,nav,x,y,z,state,last_valid,actions,yaw,collision,speed,steer,held,stuck,reverse,simple_turn,turn_rate,drift_button,hop_ticks,airtime,jumps,coyote,jump_cooldown,jump_force,path,no_progress,tactic,skill_bias,persona_seed,lane_target,slide_goal,slide_window,rank,slide_success,meter_left,reserves,tnt_hops_remaining,tnt_fuse,jump_meter,item,item_count,slide_decision,road_area,road_phase,road_link,shortcut_attempts,shortcut_successes,shortcut_aborts,target_x,target_y,target_z,further_x,further_y,further_z,aim_error,bend,guided,preview_bend,preview_distance,manoeuvre,planned_speed,route_split,route_option,route_active,wumpa,weapon_boxes,manoeuvre_choice,forward_speed,velocity_x,velocity_y,velocity_z,fire_cap,clock,shortcut_check,arc,segment\n");
        }
        snprintf(path, sizeof(path), "%s.cases.csv", prefix);
        FILE *cases = fopen(path, "r");
        if (cases)
        {
            struct ValidationFall test;
            while (s_raceValidation.caseCount < VALIDATION_MAX_CASES &&
                fscanf(cases, "%d,%d,%d,%d", &test.nav, &test.x, &test.y, &test.z) == 4)
            {
                s_raceValidation.cases[s_raceValidation.caseCount++] = test;
            }
            fclose(cases);
        }
        for (int i = 0; i < RACE_FIELD_CONFIG_MAX_RACERS; i++) { s_raceValidation.lastLap[i] = -1; }
        Validation_Interactions(g,prefix);
        // Real-time spectator telemetry should only observe the race.
        if (!NativeLaunch_Get()->spectateOnly || NativeLaunch_Get()->validationFast) { Validation_Hazards(g); }
    }
    for (int buffer = 0; buffer < 2; buffer++)
    {
        const struct PrimMem *arena = &g->db[buffer].primMem;
        const unsigned used = (unsigned)((const char *)arena->cursor - (const char *)arena->start);
        if (used > s_raceValidation.primPeak) { s_raceValidation.primPeak = used; }
        s_raceValidation.primCapacity = arena->capacityBytes;
    }
    Validation_Falls(g);
    bool allFinished = true;
    int botsObserved = 0;
    // A full sixteen-driver batch otherwise logs every active airborne link.
    // Keep the full-rate counters and discrete events in both modes. Only
    // the optional trajectory inspector needs frame-by-frame coordinates.
    const bool compactField = NativeLaunch_Get()->trialFieldSeed && !s_raceValidation.detailed;
    const bool sample = g->elapsedEventTime - s_raceValidation.lastSample >=
                        (NativeLaunch_Get()->spectateOnly && !compactField ? 250 : 1000);
    for (int i = 0; i < RACE_FIELD_CONFIG_MAX_RACERS; i++)
    {
        struct Driver *d = g->drivers[i];
        if (!d) { continue; }
        if (!s_raceValidation.finishedAt[i])
        {
            if (d->drivingAI.shortcutAttempts != s_raceValidation.roadAttempts[i]) { Validation_Event(g, "shortcut_takeoff", d); s_raceValidation.roadAttempts[i] = d->drivingAI.shortcutAttempts; }
            if (d->drivingAI.shortcutSuccesses != s_raceValidation.roadSuccesses[i]) { Validation_Event(g, "shortcut_landed", d); s_raceValidation.roadSuccesses[i] = d->drivingAI.shortcutSuccesses; }
            if (d->drivingAI.shortcutAborts != s_raceValidation.roadAborts[i]) { Validation_Event(g, "shortcut_abort", d); s_raceValidation.roadAborts[i] = d->drivingAI.shortcutAborts; }
            if (d->drivingAI.roadPhase && !compactField) { Validation_Event(g, "link_sample", d); }
            else if (d->drivingAI.enabled && s_raceValidation.detailed) { Validation_Event(g, "control_sample", d); }
        }
        const bool carryingTnt = d->instTntRecv != NULL;
        if (carryingTnt != s_raceValidation.carriedTnt[i])
        {
            Validation_Event(g, carryingTnt ? "tnt_attached" : "tnt_released", d);
            s_raceValidation.carriedTnt[i] = carryingTnt;
        }
        if (!(d->actionsFlagSet & ACTION_RACE_FINISHED))
        {
            if (NativeLaunch_Get()->trafficFieldSeed) { Validation_TrafficTick(g, d, i); }
            if (NativeLaunch_Get()->trialFieldSeed) { Validation_TrialTick(g, d, i); }
            s_raceValidation.reverseMs[i] += d->drivingAI.reverseTicks ? g->elapsedTimeMS : 0;
            s_raceValidation.lowSpeedMs[i] += abs(d->speedApprox) < d->const_Speed_ClassStat / 2 ? g->elapsedTimeMS : 0;
            if (d->kartState != s_raceValidation.lastState[i])
            {
                s_raceValidation.rescues[i] += d->kartState == KS_MASK_GRABBED;
                s_raceValidation.spinouts[i] += d->kartState == KS_SPINNING;
                if (d->kartState == KS_MASK_GRABBED) { Validation_Event(g, "rescue", d); }
            }
            s_raceValidation.lastState[i] = d->kartState;
            if ((d->drivingAI.held & ~d->drivingAI.previousHeld & (BTN_L1 | BTN_R1)) && strcmp(VehAI_SlideDecision(d), "TERRAIN_HOP") == 0)
            {
                Validation_Event(g, "terrain_hop", d);
            }
            const bool drifting = d->kartState == KS_DRIFTING;
            if (s_raceValidation.drifting[i] && !drifting) { Validation_Event(g, "slide_end", d); }
            s_raceValidation.drifting[i] = drifting;
            s_raceValidation.racingMs[i] += g->elapsedTimeMS;
            if (d->reserves > 0)
            {
                s_raceValidation.reserveMs[i] += g->elapsedTimeMS;
                s_raceValidation.reserveChainMs[i] += g->elapsedTimeMS;
                if (s_raceValidation.reserveChainMs[i] > s_raceValidation.longestReserveMs[i])
                { s_raceValidation.longestReserveMs[i] = s_raceValidation.reserveChainMs[i]; }
            }
            else { s_raceValidation.reserveChainMs[i] = 0; }
            if ((d->drivingAI.held & ~d->drivingAI.previousHeld & BTN_CIRCLE) != 0)
            {
                s_raceValidation.itemInputs[i]++;
                Validation_Event(g, "item_input", d);
                if (strcmp(VehAI_SlideDecision(d), "GATE_FIRE") == 0) { Validation_Event(g, "gate_fire", d); }
            }
            const bool airborne = (d->actionsFlagSet & ACTION_AIRBORNE) != 0;
            // Hidden-driver UI has already awarded the normal landing reward.
            if (s_raceValidation.airborne[i] && !airborne && d->jumpMeter >= 640)
            {
                s_raceValidation.landingBoosts[i]++;
                Validation_Event(g, "landing_boost", d);
            }
            s_raceValidation.airborne[i] = airborne;
            const int success = d->kartState == KS_DRIFTING ? d->KartStates.Drifting.numBoostsSuccess : 0;
            if (success > s_raceValidation.lastSlideSuccess[i])
            {
                s_raceValidation.slideBoosts[i] += success - s_raceValidation.lastSlideSuccess[i];
                if (success == 3) { s_raceValidation.trials[i].triples++; }
                Validation_Event(g, "slide_boost", d);
            }
            s_raceValidation.lastSlideSuccess[i] = success;
            s_raceValidation.driftTicks[i] += d->kartState == KS_DRIFTING;
        }
        const bool lapChanged = s_raceValidation.lastLap[i] != d->lapIndex;
        if (sample || lapChanged) { Validation_Event(g, lapChanged ? "lap" : "sample", d); }
        s_raceValidation.lastLap[i] = d->lapIndex;
        if (NativeLaunch_Get()->spectateOnly || NativeLaunch_Get()->validationTrial || i >= g->numPlyrCurrGame)
        {
            botsObserved++;
            if (d->lapIndex < g->numLaps || !(d->actionsFlagSet & ACTION_RACE_FINISHED)) { allFinished = false; }
            else if (!s_raceValidation.finishedAt[i]) { s_raceValidation.finishedAt[i] = g->elapsedEventTime; }
        }
    }
    allFinished = allFinished && botsObserved == NativeLaunch_Get()->racers - ((NativeLaunch_Get()->spectateOnly || NativeLaunch_Get()->validationTrial) ? 0 : g->numPlyrCurrGame);
    if (sample) { s_raceValidation.lastSample = g->elapsedEventTime; }
    if (s_raceValidation.failed || g->elapsedEventTime > VALIDATION_RACE_TIMEOUT_MS ||
        (allFinished && s_raceValidation.caseIndex == s_raceValidation.caseCount))
    {
        Validation_Report(g, !s_raceValidation.failed && allFinished && s_raceValidation.caseIndex == s_raceValidation.caseCount);
        return true;
    }
    return false;
}
