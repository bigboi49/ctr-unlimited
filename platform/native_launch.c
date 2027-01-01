#include <platform/native_launch.h>
#include <difficulty.h>
#include <game/twin-turbo/TwinRules.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct NativeLaunchOptions s_launch;
static bool s_pendingRace;
static bool s_pendingCharacterSelect;

static bool NativeLaunch_Number(const char *text, int low, int high, int *out)
{
    char *end;
    errno = 0;
    long value = strtol(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' || value < low || value > high) { return false; }
    *out = (int)value;
    return true;
}

bool NativeLaunch_Parse(int argc, char **argv)
{
    s_launch = (struct NativeLaunchOptions){.track = 3, .racers = 8, .previewPlayers = 1, .difficulty = ARCADE_DIFFICULTY_NORMAL};
    bool fieldSizeSpecified = false;
    bool difficultySpecified = false;
    s_pendingRace = false;
    s_pendingCharacterSelect = false;
    for (int i = 1; i < argc; i++)
    {
        const char *arg = argv[i];
        if (strcmp(arg, "--skip-intro") == 0) { s_launch.skipIntro = true; }
        else if (strcmp(arg, "--normal-start") == 0) { s_launch.normalStart = true; }
        else if (strcmp(arg, "--skip-startup-intro") == 0) { s_launch.skipStartupIntro = true; }
        else if (strcmp(arg, "--racing-guide") == 0) { s_launch.racingGuide = true; }
        else if (strcmp(arg, "--no-racing-guide") == 0) { s_launch.racingGuide = false; }
        else if (strcmp(arg, "--no-manoeuvre-planner") == 0) { s_launch.disableManoeuvrePlanner = true; }
        else if (strcmp(arg, "--windowed") == 0) { s_launch.windowed = true; }
        else if (strcmp(arg, "--test-character-select") == 0) { s_launch.testCharacterSelect = true; s_launch.skipIntro = true; }
        else if (strcmp(arg, "--preview-players") == 0)
        {
            if (++i >= argc || !NativeLaunch_Number(argv[i], 1, 4, &s_launch.previewPlayers))
            {
                fprintf(stderr, "--preview-players requires 1..4\n");
                return false;
            }
        }
        else if (strcmp(arg, "--test-race") == 0) { s_launch.testRace = true; s_launch.skipIntro = true; }
        else if (strcmp(arg, "--practice-section") == 0 || strcmp(arg, "--practice-field") == 0)
        {
            if (++i >= argc || argv[i][0] == '\0' || strlen(argv[i]) >= sizeof(s_launch.practicePlan) || s_launch.practicePlan[0])
            {
                fprintf(stderr, "Practice requires a single plan path\n");
                return false;
            }
            s_launch.practiceField = strcmp(arg, "--practice-field") == 0;
            strcpy(s_launch.practicePlan, argv[i]);
        }
        else if (strcmp(arg, "--frame-roster") == 0)
        {
            if (++i >= argc || !argv[i][0] || strlen(argv[i]) >= sizeof(s_launch.frameRoster)) { return false; }
            strcpy(s_launch.frameRoster, argv[i]);
        }
        else if (strcmp(arg, "--validate-race") == 0 || strcmp(arg, "--frame-check") == 0)
        {
            if (s_launch.validationPrefix[0]) { return false; }
            s_launch.frameCheck = strcmp(arg, "--frame-check") == 0;
            if (++i >= argc || argv[i][0] == '\0' || strlen(argv[i]) >= sizeof(s_launch.validationPrefix))
            {
                fprintf(stderr, "Race validation requires an output prefix\n");
                return false;
            }
            strcpy(s_launch.validationPrefix, argv[i]);
        }
        else if (strcmp(arg, "--test-track-menu") == 0) { s_launch.testTrackMenu = true; }
        else if (strcmp(arg, "--test-after-track") == 0)
        {
            if (++i >= argc || !argv[i][0] || strlen(argv[i]) >= sizeof(s_launch.previousTrack)) { return false; }
            strcpy(s_launch.previousTrack,argv[i]);
            s_launch.testTrackMenu = true;
        }
        else if (strcmp(arg, "--capture-views") == 0) { s_launch.captureViews = true; }
        else if (strcmp(arg, "--capture-hud") == 0)
        {
            s_launch.captureViews = true;
            s_launch.captureHud = true;
        }
        else if (strcmp(arg, "--benchmark-route") == 0)
        {
            if (++i >= argc || argv[i][0] == '\0' || strlen(argv[i]) >= sizeof(s_launch.benchmarkPrefix))
            {
                fprintf(stderr, "--benchmark-route requires an output prefix\n");
                return false;
            }
            strcpy(s_launch.benchmarkPrefix, argv[i]);
        }
        else if (strcmp(arg, "--validate-fast") == 0) { s_launch.validationFast = true; }
        else if (strcmp(arg, "--validate-no-present") == 0) { s_launch.validationNoPresent = true; }
        else if (strcmp(arg, "--practice-fast") == 0) { s_launch.practiceFast = true; }
        else if (!strcmp(arg, "--trial-technique") || !strcmp(arg, "--trial-reserve") || !strcmp(arg, "--trial-momentum"))
        {
            static const char *const techniques[] = {"standard", "sequence", "sweep", "charge", NULL};
            static const char *const reserves[] = {"normal", "coast", "bank", "link", "guard", "touch", NULL};
            static const char *const momentum[] = {"normal", "lead", "carry", "roll", "exit", "round", NULL};
            const bool corners = !strcmp(arg, "--trial-momentum");
            const bool reserve = !strcmp(arg, "--trial-reserve");
            const char *const *choices = corners ? momentum : reserve ? reserves : techniques;
            int *option = corners ? &s_launch.trialMomentum : reserve ? &s_launch.trialReserve : &s_launch.trialTechnique;
            if (++i >= argc || *option) { return false; }
            for (int k = 0; choices[k]; ++k)
            {
                if (!strcmp(argv[i], choices[k])) { *option = k + 1; break; }
            }
            if (!*option) { return false; }
        }
        else if (strcmp(arg, "--perfect-ai") == 0) { s_launch.perfectAI = true; }
        else if (strcmp(arg, "--trial-profiles") == 0) { s_launch.trialProfiles = true; }
        else if (strcmp(arg, "--validate-swap-skills") == 0) { s_launch.swapProfileSkills = true; }
        else if (strcmp(arg, "--trial-field") == 0)
        {
            if (!s_launch.trialFieldSeed) { s_launch.trialFieldSeed = 1; }
            s_launch.spectate = s_launch.spectateOnly = true;
        }
        else if (strcmp(arg, "--traffic-field-seed") == 0)
        {
            if (++i >= argc || !NativeLaunch_Number(argv[i], 1, 65535, &s_launch.trafficFieldSeed))
            {
                fprintf(stderr, "--traffic-field-seed requires 1..65535\n");
                return false;
            }
        }
        else if (strcmp(arg, "--trial-field-seed") == 0)
        {
            if (++i >= argc || !NativeLaunch_Number(argv[i], 1, 65535, &s_launch.trialFieldSeed))
            {
                fprintf(stderr, "--trial-field-seed requires 1..65535\n");
                return false;
            }
            s_launch.spectate = s_launch.spectateOnly = true;
        }
        else if (strcmp(arg, "--validate-split") == 0)
        {
            s_launch.validationSplit = true;
            s_launch.spectateOnly = true;
        }
        else if (strcmp(arg, "--validate-time-trial") == 0) { s_launch.validationTrial = true; }
        else if (strcmp(arg, "--spectate") == 0) { s_launch.spectate = true; }
        else if (strcmp(arg, "--spectate-only") == 0) { s_launch.spectate = s_launch.spectateOnly = true; }
        else if (strcmp(arg, "--race-difficulty") == 0)
        {
            static const char *names[] = {"easy", "normal", "hard", "super-hard", "ultra-hard"};
            static const int values[] = {ARCADE_DIFFICULTY_EASY, ARCADE_DIFFICULTY_NORMAL, ARCADE_DIFFICULTY_HARD,
                                         ARCADE_DIFFICULTY_SUPER_HARD, ARCADE_DIFFICULTY_ULTRA_HARD};
            if (++i >= argc) { fprintf(stderr, "Missing value after --race-difficulty\n"); return false; }
            difficultySpecified = true;
            bool found = false;
            for (int j=0; j<sizeof(values)/sizeof(values[0]); j++)
            {
                if (!strcmp(argv[i],names[j])) { s_launch.difficulty=values[j]; found=true; break; }
            }
            if (!found) { fprintf(stderr, "--race-difficulty expects easy, normal, hard, super-hard or ultra-hard\n"); return false; }
        }
        else if (strcmp(arg, "--test-podium") == 0)
        {
            s_launch.testPodium = true;
            s_launch.testRace = true;
            s_launch.skipIntro = true;
        }
        else if (strcmp(arg, "--twin-proof") == 0)
        {
            if (++i>=argc || !argv[i][0] || strlen(argv[i])>=sizeof(s_launch.twinProof)) { return false; }
            strcpy(s_launch.twinProof,argv[i]);
        }
        else if (strcmp(arg, "--twin-rider") == 0)
        {
            if (++i>=argc || !argv[i][0] || strlen(argv[i])>=sizeof(s_launch.twinRider)) { return false; }
            strcpy(s_launch.twinRider,argv[i]);
        }
        else if (strcmp(arg, "--twin-layout") == 0)
        {
            // Accept old preview shortcuts. Every historical seat now opens the bucket.
            if (++i>=argc || !NativeLaunch_Number(argv[i],1,3,&s_launch.twinLayout)) { return false; }
        }
        else if (strcmp(arg, "--twin-body") == 0)
        {
            if (++i>=argc || !NativeLaunch_Number(argv[i],1,TWIN_BODIES,&s_launch.twinBody)) { return false; }
        }
        else if (strcmp(arg, "--twin-local") == 0) { s_launch.twinLocal=true; }
        else if (strcmp(arg, "--twin-ride") == 0) { s_launch.twinRide=true; }
        else if (strcmp(arg, "--twin-check") == 0) { s_launch.twinCheck=true; }
        else if (strcmp(arg, "--twin-tour") == 0) { s_launch.twinTour=true; }
        else if (strcmp(arg, "--race-character") == 0 || strcmp(arg, "--race-track") == 0 || strcmp(arg, "--race-racers") == 0)
        {
            if (++i >= argc) { fprintf(stderr, "Missing value after %s\n", arg); return false; }
            const char *value = argv[i];
            if (strcmp(arg, "--race-racers") == 0) { fieldSizeSpecified = true; }
            bool valid = true;
            if (strcmp(arg, "--race-character") == 0)
            {
                valid = value[0] != '\0' && strlen(value) < sizeof(s_launch.character);
                if (valid) { memcpy(s_launch.character, value, strlen(value) + 1); }
            }
            else if (strcmp(arg, "--race-track") == 0)
            {
                const char *separator = strchr(value, ':');
                if (separator != NULL)
                {
                    valid = separator != value && separator[1] != '\0' && strlen(value) < sizeof(s_launch.trackIdentity);
                    if (valid) { memcpy(s_launch.trackIdentity, value, strlen(value) + 1); }
                }
                else
                {
                    valid = NativeLaunch_Number(value, 0, 17, &s_launch.track);
                    if (valid) { s_launch.trackIdentity[0] = '\0'; }
                }
            }
            else { valid = NativeLaunch_Number(value, 2, 16, &s_launch.racers); }
            if (!valid) { fprintf(stderr, "Invalid value for %s: %s\n", arg, value); return false; }
        }
    }
    if ((s_launch.normalStart && s_launch.skipStartupIntro) ||
        ((s_launch.normalStart || s_launch.skipStartupIntro) && s_launch.skipIntro))
    {
        fprintf(stderr, "Choose one play mode: --normal-start or --skip-startup-intro; neither can be combined with --skip-intro or a test destination\n");
        return false;
    }
    if ((s_launch.twinRider[0] || s_launch.twinLayout || s_launch.twinBody || s_launch.twinLocal || s_launch.twinRide || s_launch.twinTour || s_launch.twinCheck || s_launch.twinProof[0]) &&
        ((!s_launch.testRace && !s_launch.testCharacterSelect) || !s_launch.twinRider[0] || s_launch.testPodium ||
         (s_launch.twinLocal && s_launch.twinRide) || ((s_launch.twinLocal || s_launch.twinRide) && s_launch.spectate && !s_launch.validationSplit) ||
          ((s_launch.twinTour || s_launch.twinCheck) && !s_launch.twinProof[0]) ||
         (s_launch.twinCheck && (s_launch.twinTour || s_launch.validationPrefix[0] || s_launch.spectate)) ||
         s_launch.validationTrial || (s_launch.validationSplit && !s_launch.twinLocal) || s_launch.trialFieldSeed || s_launch.practicePlan[0] ||
         s_launch.benchmarkPrefix[0] || s_launch.testTrackMenu || s_launch.previewPlayers!=1))
    {
        fprintf(stderr, "Twin Turbo requires a single Arcade test race or character selection and --twin-rider.\n");
        return false;
    }
    if (s_launch.previewPlayers != 1 && !s_launch.testCharacterSelect)
    {
        fprintf(stderr, "--preview-players requires --test-character-select\n");
        return false;
    }
    if (s_launch.testCharacterSelect && s_launch.testRace)
    {
        fprintf(stderr, "Choose one test destination: character select, race or podium\n");
        return false;
    }
    if (s_launch.validationPrefix[0] && (!s_launch.testRace || s_launch.testPodium))
    {
        fprintf(stderr, "--validate-race requires --test-race\n");
        return false;
    }
    if (s_launch.benchmarkPrefix[0] && (!s_launch.testRace || s_launch.testPodium || s_launch.validationPrefix[0]))
    {
        fprintf(stderr, "--benchmark-route requires --test-race and cannot run with --validate-race\n");
        return false;
    }
    if (s_launch.spectate && (!s_launch.testRace || s_launch.testPodium || s_launch.benchmarkPrefix[0]))
    {
        fprintf(stderr, "--spectate requires --test-race and cannot tour or preview a podium\n");
        return false;
    }
    if (s_launch.swapProfileSkills && !s_launch.trafficFieldSeed && !s_launch.trialProfiles)
    {
        fprintf(stderr, "--validate-swap-skills requires seeded traffic validation or --trial-profiles\n");
        return false;
    }
    if (s_launch.trialProfiles && (!s_launch.trialFieldSeed || !s_launch.validationPrefix[0] || s_launch.perfectAI ||
                                    s_launch.practicePlan[0] || s_launch.previousTrack[0]))
    {
        fprintf(stderr, "--trial-profiles requires a standalone validation trial field without --perfect-ai or a practice plan\n");
        return false;
    }
    if ((s_launch.trialTechnique || s_launch.trialReserve || s_launch.trialMomentum) &&
        (!s_launch.perfectAI || !s_launch.validationPrefix[0] || s_launch.practicePlan[0]))
    {
        fprintf(stderr, "Practice overrides require a separate perfect-AI validation field\n");
        return false;
    }
    if (s_launch.perfectAI && (!s_launch.trialFieldSeed || (difficultySpecified && s_launch.difficulty != ARCADE_DIFFICULTY_ULTRA_HARD)))
    {
        fprintf(stderr, "--perfect-ai requires an Ultra Hard trial field\n");
        return false;
    }
    if (s_launch.trialFieldSeed)
    {
        if (!s_launch.testRace || s_launch.testCharacterSelect || s_launch.benchmarkPrefix[0] || s_launch.validationTrial)
        {
            fprintf(stderr, "A trial field requires a dedicated test race\n");
            return false;
        }
        if (s_launch.character[0] && strcmp(s_launch.character, "crash") != 0)
        {
            fprintf(stderr, "Trial fields use the original roster and cannot override a single driver\n");
            return false;
        }
        if (!fieldSizeSpecified) { s_launch.racers = 16; }
        if (!difficultySpecified) { s_launch.difficulty = ARCADE_DIFFICULTY_ULTRA_HARD; }
    }
    if (s_launch.frameRoster[0] && !s_launch.frameCheck) { return false; }
    if (s_launch.frameCheck && (!s_launch.spectateOnly || s_launch.validationFast || s_launch.validationNoPresent ||
                                (s_launch.captureViews && !(s_launch.validationSplit && s_launch.captureHud)) ||
                                s_launch.trialFieldSeed || s_launch.validationTrial ||
                                s_launch.testTrackMenu || s_launch.previousTrack[0] || s_launch.practicePlan[0]))
    {
        fprintf(stderr, "--frame-check requires a rendered --spectate-only or --validate-split race\n");
        return false;
    }
    if (s_launch.validationSplit && (!s_launch.validationPrefix[0] || s_launch.trialFieldSeed ||
                                     s_launch.validationTrial || s_launch.testTrackMenu || s_launch.practicePlan[0]))
    {
        fprintf(stderr, "--validate-split requires a standalone Arcade validation race\n");
        return false;
    }
    if (s_launch.trafficFieldSeed && (!s_launch.validationPrefix[0] || !s_launch.spectateOnly || s_launch.trialFieldSeed ||
                                      s_launch.validationTrial || s_launch.previousTrack[0] || s_launch.practicePlan[0]))
    {
        fprintf(stderr, "--traffic-field-seed requires a standalone --spectate-only Arcade validation race\n");
        return false;
    }
    if ((s_launch.practicePlan[0] || s_launch.practiceFast) &&
        ((!s_launch.perfectAI && !s_launch.trafficFieldSeed && !s_launch.trialProfiles) || !s_launch.validationNoPresent || !s_launch.validationPrefix[0] ||
         !s_launch.spectateOnly || s_launch.previousTrack[0]))
    {
        fprintf(stderr, "Fast practice requires an isolated trial or seeded traffic validation without presentation\n");
        return false;
    }
    if (s_launch.validationNoPresent && !s_launch.validationFast)
    {
        fprintf(stderr, "--validate-no-present requires --validate-fast\n");
        return false;
    }
    if (s_launch.validationFast && !s_launch.validationPrefix[0])
    {
        fprintf(stderr, "--validate-fast is restricted to explicit race validation\n");
        return false;
    }
    if (s_launch.validationTrial)
    {
        if (!s_launch.validationPrefix[0] || s_launch.spectate || s_launch.trackIdentity[0])
        {
            fprintf(stderr, "--validate-time-trial requires an original-track validation race without spectator mode\n");
            return false;
        }
        s_launch.racers = 1;
    }
    if ((s_launch.captureViews || s_launch.testTrackMenu) && !s_launch.benchmarkPrefix[0] && !(s_launch.validationSplit && s_launch.captureHud))
    {
        fprintf(stderr, "Menu probes and view capture require --benchmark-route\n");
        return false;
    }
    s_pendingRace = s_launch.testRace;
    s_pendingCharacterSelect = s_launch.testCharacterSelect;
    return true;
}

const struct NativeLaunchOptions *NativeLaunch_Get(void) { return &s_launch; }
bool NativeLaunch_TakePendingRace(void)
{
    bool pending = s_pendingRace;
    s_pendingRace = false;
    return pending;
}

bool NativeLaunch_TakePendingCharacterSelect(void)
{
    bool pending = s_pendingCharacterSelect;
    s_pendingCharacterSelect = false;
    return pending;
}
