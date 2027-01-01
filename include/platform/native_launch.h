#ifndef CTR_NATIVE_LAUNCH_H
#define CTR_NATIVE_LAUNCH_H
#include <stdbool.h>

struct NativeLaunchOptions
{
    bool skipIntro;
    bool normalStart;
    bool skipStartupIntro;
    bool testRace;
    bool testPodium;
    bool testCharacterSelect;
    bool testTrackMenu;
    bool captureViews;
    bool captureHud;
    bool windowed;
    bool spectate;
    bool spectateOnly;
    bool validationFast;
    bool validationNoPresent;
    bool validationTrial;
    bool validationSplit;
    int trialFieldSeed;
    int trafficFieldSeed; // Reproducible spectator validation with ordinary Arcade rules.
    bool perfectAI;
    int trialTechnique; // 0 uses the installed policy. Practice overrides are one-based.
    int trialMomentum;  // Optional linked-corner strategy for practice.
    int trialReserve;   // Optional reserve strategy for a perfect-AI validation field.
    bool trialProfiles; // Validation only, sampled Arcade abilities under isolated trial rules.
    bool swapProfileSkills; // Validation only. Reverse the skill assignment within a seeded grid.
    bool practiceFast;
    bool practiceField;
    bool racingGuide;
    bool disableManoeuvrePlanner;
    int previewPlayers;
    int track;
    int racers;
    int difficulty;
    char character[128];
    char twinRider[128];
    char twinProof[512];
    int twinLayout, twinBody;
    bool twinLocal, twinRide, twinTour, twinCheck;
    char trackIdentity[128];
    char previousTrack[128];
    bool frameCheck;
    char validationPrefix[512];
    char practicePlan[512];
    char benchmarkPrefix[512];
    char frameRoster[1024];
};

/* Unknown switches belong to the existing replay/performance parsers. */
bool NativeLaunch_Parse(int argc, char **argv);
const struct NativeLaunchOptions *NativeLaunch_Get(void);
bool NativeLaunch_TakePendingRace(void);
bool NativeLaunch_TakePendingCharacterSelect(void);
#endif
