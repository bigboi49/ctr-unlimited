#include <shared/ctr_test.h>
#include <platform/native_launch.h>
#include <string.h>
#include <difficulty.h>

int main(void)
{
    char *plain[] = {"ctr"};
    char *startupOnly[] = {"ctr", "--skip-startup-intro"};
    CTR_TEST_CHECK(NativeLaunch_Parse(2, startupOnly) && NativeLaunch_Get()->skipStartupIntro &&
                   !NativeLaunch_Get()->skipIntro && !NativeLaunch_Get()->testRace && !NativeLaunch_TakePendingRace(),
                   "startup-only play is separate from quick test launches");
    char *startupConflict[] = {"ctr", "--skip-startup-intro", "--test-podium"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(3, startupConflict) && !NativeLaunch_TakePendingRace(),
                   "startup-only play rejects test destinations");
    char *twoPlayModes[] = {"ctr", "--normal-start", "--skip-startup-intro"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(3, twoPlayModes), "contradictory play modes are rejected");
    char *normal[] = {"ctr", "--normal-start"};
    CTR_TEST_CHECK(NativeLaunch_Parse(2, normal) && NativeLaunch_Get()->normalStart &&
                   !NativeLaunch_Get()->skipIntro && !NativeLaunch_TakePendingRace(),
                   "normal launcher explicitly overrides saved quick-start preferences");
    char *normalConflict[] = {"ctr", "--normal-start", "--test-race"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(3, normalConflict) && !NativeLaunch_TakePendingRace(),
                   "normal and test launches cannot be combined");
    char *skipConflict[] = {"ctr", "--skip-intro", "--normal-start"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(3, skipConflict), "normal startup rejects intro skipping in either argument order");
    CTR_TEST_CHECK(NativeLaunch_Parse(1, plain) && !NativeLaunch_Get()->skipIntro && !NativeLaunch_TakePendingRace(),
                   "ordinary launch keeps normal startup");
    char *four[] = {"ctr", "--test-character-select", "--preview-players", "4"};
    CTR_TEST_CHECK(NativeLaunch_Parse(4, four) && NativeLaunch_Get()->previewPlayers == 4,
                   "shared roster preview supports four local cursors");
    char *tooMany[] = {"ctr", "--test-character-select", "--preview-players", "5"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(4, tooMany), "preview count is restricted to local controller slots");
    char *notPreview[] = {"ctr", "--test-race", "--preview-players", "2"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(4, notPreview), "preview option cannot alter the test race physics setup");
    char *practice[] = {"ctr", "--practice-section", "local.plan", "--test-race", "--trial-field-seed", "21",
                        "--perfect-ai", "--validate-race", "timing", "--validate-fast", "--validate-no-present", "--spectate-only"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(3, practice) && !NativeLaunch_Parse(10, practice), "practice cannot run in play or presented validation");
    CTR_TEST_CHECK(NativeLaunch_Parse(12, practice) && strcmp(NativeLaunch_Get()->practicePlan, "local.plan") == 0,
                   "section practice accepts only isolated perfect trials");
    practice[1] = "--practice-field";
    CTR_TEST_CHECK(!NativeLaunch_Parse(3, practice) && !NativeLaunch_Parse(10, practice) &&
                   NativeLaunch_Parse(12, practice) && NativeLaunch_Get()->practiceField &&
                   strcmp(NativeLaunch_Get()->practicePlan, "local.plan") == 0,
                   "whole-race approaches are restricted to isolated perfect trials");
    char *fastPractice[] = {"ctr", "--practice-fast", "--test-race", "--trial-field-seed", "23", "--perfect-ai",
                            "--validate-race", "timing", "--validate-fast", "--validate-no-present", "--spectate-only"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(2, fastPractice) && !NativeLaunch_Parse(9, fastPractice),
                   "no geometry shortcut in normal play or in a visible trial");
    CTR_TEST_CHECK(NativeLaunch_Parse(10, fastPractice) && NativeLaunch_Get()->spectateOnly &&
                   NativeLaunch_Parse(11, fastPractice) && NativeLaunch_Get()->practiceFast &&
                   !NativeLaunch_Get()->practicePlan[0], "silent trial can run to completion without a section");
    char *twice[] = {"ctr", "--practice-section", "a", "--practice-section", "b"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(5, twice), "one plan per process");
    CTR_TEST_CHECK(NativeLaunch_Parse(1, plain) && !NativeLaunch_Get()->practiceFast && !NativeLaunch_Get()->practiceField &&
                   !NativeLaunch_Get()->practicePlan[0],
                   "normal launch clears practice state");
    twice[3] = "--practice-field";
    CTR_TEST_CHECK(!NativeLaunch_Parse(5, twice), "cannot mix whole-race and section practice");
    char *test[] = {"ctr", "--test-race", "--race-character", "local:murloc", "--race-track", "0", "--race-racers", "8"};
    CTR_TEST_CHECK(NativeLaunch_Parse(8, test) && NativeLaunch_Get()->skipIntro && NativeLaunch_Get()->racers == 8 &&
                   strcmp(NativeLaunch_Get()->character, "local:murloc") == 0, "test launch retains character and grid preferences");
    CTR_TEST_CHECK(NativeLaunch_TakePendingRace() && !NativeLaunch_TakePendingRace(), "automatic race request is consumed only once");
    char *missing[] = {"ctr", "--race-character"};
    char *podium[] = {"ctr", "--test-podium", "--race-character", "local:arthas"};
    CTR_TEST_CHECK(NativeLaunch_Parse(4, podium) && NativeLaunch_Get()->testPodium && NativeLaunch_Get()->skipIntro &&
                   NativeLaunch_TakePendingRace(), "podium preview uses one automatic title transition");
    CTR_TEST_CHECK(NativeLaunch_Parse(1, plain) && !NativeLaunch_Get()->testPodium, "normal launch clears preview state");
    CTR_TEST_CHECK(!NativeLaunch_Parse(2, missing), "missing argument is rejected");
    char *invalid[] = {"ctr", "--race-track", "-1"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(3, invalid), "invalid track is rejected");
    char *custom[] = {"ctr", "--test-race", "--race-track", "local:traverse-town"};
    CTR_TEST_CHECK(NativeLaunch_Parse(4, custom) && strcmp(NativeLaunch_Get()->trackIdentity, "local:traverse-town") == 0,
                   "custom test tracks retain a stable identity instead of a scan-order ID");
    char *emptyIdentity[] = {"ctr", "--race-track", "local:"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(3, emptyIdentity), "empty custom track identities are rejected");
    char *lastTrack[] = {"ctr", "--race-track", "local:traverse-town", "--race-track", "3"};
    CTR_TEST_CHECK(NativeLaunch_Parse(5, lastTrack) && NativeLaunch_Get()->trackIdentity[0] == '\0' && NativeLaunch_Get()->track == 3,
                   "a later retail track option replaces the custom identity");
    char *suffix[] = {"ctr", "--race-racers", "8x"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(3, suffix), "partial numeric values are rejected");
    char *skip[] = {"ctr", "--skip-intro", "--record"};
    CTR_TEST_CHECK(NativeLaunch_Parse(3, skip) && NativeLaunch_Get()->skipIntro && !NativeLaunch_Get()->testRace,
                   "intro skip coexists with the replay parser");
    char *select[] = {"ctr", "--test-character-select", "--race-character", "local:kaelthas", "--windowed"};
    CTR_TEST_CHECK(NativeLaunch_Parse(5, select) && NativeLaunch_Get()->skipIntro && NativeLaunch_Get()->windowed &&
                   !NativeLaunch_Get()->testRace && strcmp(NativeLaunch_Get()->character, "local:kaelthas") == 0,
                   "character-select preview retains its character and window preference without starting a race");
    CTR_TEST_CHECK(NativeLaunch_TakePendingCharacterSelect() && !NativeLaunch_TakePendingCharacterSelect() &&
                   !NativeLaunch_TakePendingRace(), "character-select request is consumed once and cannot launch a race later");
    char *conflict[] = {"ctr", "--test-character-select", "--test-podium"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(3, conflict) && !NativeLaunch_TakePendingRace() &&
                   !NativeLaunch_TakePendingCharacterSelect(), "conflicting test destinations leave no pending launch");
    CTR_TEST_CHECK(NativeLaunch_Parse(1, plain) && !NativeLaunch_Get()->testCharacterSelect && !NativeLaunch_Get()->windowed,
                   "a normal launch resets all test-only options");
    char *validation[] = {"ctr", "--test-race", "--validate-race", "test-output"};
    CTR_TEST_CHECK(NativeLaunch_Parse(4, validation) && strcmp(NativeLaunch_Get()->validationPrefix, "test-output") == 0,
                   "runtime validation is explicitly enabled for a test race");
    char *unsafeValidation[] = {"ctr", "--validate-race", "test-output"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(3, unsafeValidation), "validation cannot alter an ordinary game session");
    char *missingValidation[] = {"ctr", "--test-race", "--validate-race"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(3, missingValidation), "validation requires an explicit output location");
    CTR_TEST_CHECK(NativeLaunch_Parse(1, plain) && !NativeLaunch_Get()->validationPrefix[0],
                   "ordinary startup clears runtime validation");
    char *benchmark[] = {"ctr", "--test-race", "--benchmark-route", "tour"};
    CTR_TEST_CHECK(NativeLaunch_Parse(4, benchmark) && !strcmp(NativeLaunch_Get()->benchmarkPrefix,"tour"),
                   "route benchmarking is opt-in for a test race");
    char *hud[] = {"ctr", "--test-race", "--benchmark-route", "tour", "--capture-hud"};
    CTR_TEST_CHECK(NativeLaunch_Parse(5, hud) && NativeLaunch_Get()->captureViews && NativeLaunch_Get()->captureHud,
                   "a HUD inspection uses the route capture camera with race overlays");
    CTR_TEST_CHECK(NativeLaunch_Parse(4, benchmark) && !NativeLaunch_Get()->captureHud,
                   "the next benchmark clears the inspection HUD");
    char *unsafeBenchmark[] = {"ctr", "--benchmark-route", "tour"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(3, unsafeBenchmark), "benchmarking cannot move a normal player");
    char *both[] = {"ctr", "--test-race", "--benchmark-route", "tour", "--validate-race", "falls"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(6, both), "two test controllers cannot move the same kart");
    char *spectate[] = {"ctr", "--test-race", "--spectate", "--race-racers", "16"};
    CTR_TEST_CHECK(NativeLaunch_Parse(5, spectate) && NativeLaunch_Get()->spectate && NativeLaunch_Get()->racers == 16,
                   "spectator test launch retains the full field");
    char *unsafeSpectate[] = {"ctr", "--spectate"};
    char *only[] = {"ctr", "--test-race", "--spectate-only"};
    CTR_TEST_CHECK(NativeLaunch_Parse(3, only) && NativeLaunch_Get()->spectateOnly && NativeLaunch_Get()->spectate,
                   "an AI-only test race also enables the spectator camera");
    CTR_TEST_CHECK(!NativeLaunch_Parse(2, unsafeSpectate), "spectator autostart is limited to explicit race tests");
    CTR_TEST_CHECK(NativeLaunch_Parse(1, plain) && !NativeLaunch_Get()->spectate, "ordinary startup clears spectator preference");
    char *fast[] = {"ctr", "--test-race", "--validate-race", "run", "--validate-fast"};
    CTR_TEST_CHECK(NativeLaunch_Parse(5, fast) && NativeLaunch_Get()->validationFast, "accelerated validation is explicit");
    char *unsafeFast[] = {"ctr", "--test-race", "--validate-fast"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(3, unsafeFast), "normal races cannot silently lose frame pacing");
    char *noPresent[] = {"ctr", "--test-race", "--validate-race", "run", "--validate-no-present", "--validate-fast"};
    CTR_TEST_CHECK(NativeLaunch_Parse(6, noPresent) && NativeLaunch_Get()->validationNoPresent,
                   "accelerated driving validation can skip the graphics submission");
    CTR_TEST_CHECK(!NativeLaunch_Parse(5, noPresent), "a paced validation race must present frames");
    CTR_TEST_CHECK(NativeLaunch_Parse(1, plain) && !NativeLaunch_Get()->validationNoPresent,
                   "a normal session always resets the presentation switch");
    char *trial[] = {"ctr", "--test-race", "--validate-race", "trial", "--validate-time-trial"};
    CTR_TEST_CHECK(NativeLaunch_Parse(5, trial) && NativeLaunch_Get()->validationTrial && NativeLaunch_Get()->racers == 1,
                   "an explicit time-trial check admits one AI-controlled kart");
    char *unsafeTrial[] = {"ctr", "--test-race", "--validate-time-trial"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(3, unsafeTrial), "time-trial autopilot cannot affect an ordinary play session");
    char *field[] = {"ctr", "--test-race", "--trial-field"};
    CTR_TEST_CHECK(NativeLaunch_Parse(3, field) && NativeLaunch_Get()->trialFieldSeed == 1 && NativeLaunch_Get()->spectateOnly &&
                   NativeLaunch_Get()->racers == 16 && !NativeLaunch_Get()->validationTrial &&
                   NativeLaunch_Get()->difficulty == ARCADE_DIFFICULTY_ULTRA_HARD, "trial fields default to sixteen Ultra Hard spectator karts");
    char *training[] = {"ctr", "--race-difficulty", "normal", "--test-race", "--trial-field"};
    CTR_TEST_CHECK(NativeLaunch_Parse(5, training) && NativeLaunch_Get()->difficulty == ARCADE_DIFFICULTY_NORMAL,
                   "a specific difficulty still wins in trial fields");
    char *replaceDriver[] = {"ctr", "--test-race", "--trial-field", "--race-character", "coco"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(5, replaceDriver), "a trial cannot silently replace a driver on its reference grid");
    char *seeded[] = {"ctr", "--race-racers", "8", "--test-race", "--trial-field-seed", "322"};
    CTR_TEST_CHECK(NativeLaunch_Parse(6, seeded) && NativeLaunch_Get()->trialFieldSeed == 322 && NativeLaunch_Get()->racers == 8,
                   "test size and personality seed can vary independently");
    seeded[5] = "0";
    CTR_TEST_CHECK(!NativeLaunch_Parse(6, seeded), "zero cannot start an ambiguous field");
    char *noRaceField[] = {"ctr", "--trial-field"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(2, noRaceField), "independent karts are limited to explicitly launched races");
    CTR_TEST_CHECK(NativeLaunch_Parse(1, plain) && !NativeLaunch_Get()->trialFieldSeed, "a normal launch has no trial override");
    char *traffic[] = {"ctr", "--test-race", "--traffic-field-seed", "141", "--validate-race", "traffic", "--spectate-only",
                       "--validate-fast", "--validate-no-present", "--practice-fast", "--trial-field"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(4, traffic) && !NativeLaunch_Parse(6, traffic),
                   "traffic seeds cannot affect play or a validation run with a player");
    CTR_TEST_CHECK(NativeLaunch_Parse(7, traffic) && NativeLaunch_Get()->trafficFieldSeed == 141 &&
                   !NativeLaunch_Get()->trialFieldSeed && !NativeLaunch_Get()->perfectAI,
                   "a repeatable traffic race keeps ordinary items, contact and driver variation");
    CTR_TEST_CHECK(NativeLaunch_Parse(10, traffic) && NativeLaunch_Get()->practiceFast && !NativeLaunch_Get()->trialFieldSeed,
                   "a silent traffic validation can skip drawing without becoming a time trial");
    CTR_TEST_CHECK(!NativeLaunch_Parse(11, traffic), "traffic and non-contact trials are mutually exclusive");
    traffic[3] = "0";
    CTR_TEST_CHECK(!NativeLaunch_Parse(7, traffic), "zero is reserved for ordinary unseeded play");
    CTR_TEST_CHECK(NativeLaunch_Parse(1, plain) && !NativeLaunch_Get()->trafficFieldSeed, "traffic seeds are not persistent");
    char *profiles[] = {"ctr", "--test-race", "--trial-profiles", "--trial-field-seed", "411", "--validate-race",
                        "balance", "--validate-fast", "--validate-no-present", "--practice-fast", "--perfect-ai"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(3, profiles) && !NativeLaunch_Parse(5, profiles),
                   "profile trials require both an isolated field and race validation");
    CTR_TEST_CHECK(NativeLaunch_Parse(10, profiles) && NativeLaunch_Get()->trialProfiles &&
                   NativeLaunch_Get()->trialFieldSeed == 411 && !NativeLaunch_Get()->perfectAI,
                   "a silent isolated validation can benchmark the regular Arcade skills");
    CTR_TEST_CHECK(!NativeLaunch_Parse(11, profiles) && NativeLaunch_Parse(1, plain) && !NativeLaunch_Get()->trialProfiles,
                   "sampled profiles cannot override perfect practice or leak into normal play");
    char *swapped[] = {"ctr", "--test-race", "--validate-swap-skills", "--validate-race", "balance",
                       "--trial-field", "--trial-profiles"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(3, swapped) && !NativeLaunch_Parse(6, swapped) &&
                   NativeLaunch_Parse(7, swapped) && NativeLaunch_Get()->swapProfileSkills,
                   "a skill swap can only run during explicit profile validation");
    char *crowdedTrial[] = {"ctr", "--test-race", "--validate-race", "trial", "--validate-time-trial", "--spectate-only"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(6, crowdedTrial), "a solo comparison cannot silently become a crowded spectator race");
    const char *difficulties[]={"easy","normal","hard","super-hard","ultra-hard"};
    const int coefficients[]={ARCADE_DIFFICULTY_EASY,ARCADE_DIFFICULTY_NORMAL,ARCADE_DIFFICULTY_HARD,ARCADE_DIFFICULTY_SUPER_HARD,ARCADE_DIFFICULTY_ULTRA_HARD};
    for(int i=0;i<5;i++)
    {
        char *args[]={"ctr","--test-race","--race-difficulty",(char *)difficulties[i]};
        CTR_TEST_CHECK(NativeLaunch_Parse(4,args) && NativeLaunch_Get()->difficulty==coefficients[i],"all five launcher choices map to the existing difficulty selection");
    }
    char *badDifficulty[]={"ctr","--race-difficulty","faster"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(3,badDifficulty),"unknown difficulty cannot silently start a different test");
    CTR_TEST_CHECK(NativeLaunch_Parse(1,plain) && NativeLaunch_Get()->difficulty==ARCADE_DIFFICULTY_NORMAL,"fresh test settings default to Normal");
    char *guide[]={"ctr","--racing-guide"};
    CTR_TEST_CHECK(NativeLaunch_Parse(2,guide) && NativeLaunch_Get()->racingGuide,"preferred curve testing is explicit");
    char *noGuide[]={"ctr","--no-racing-guide"};
    CTR_TEST_CHECK(NativeLaunch_Parse(2,noGuide) && !NativeLaunch_Get()->racingGuide,"guide comparison can disable only the preferred curve");
    CTR_TEST_CHECK(NativeLaunch_Parse(1,plain) && !NativeLaunch_Get()->racingGuide,"ordinary startup retains established road steering");
    char *noPlanner[]={"ctr","--no-manoeuvre-planner"};
    CTR_TEST_CHECK(NativeLaunch_Parse(2,noPlanner) && NativeLaunch_Get()->disableManoeuvrePlanner,"same-build comparisons can explicitly disable manoeuvre planning");
    CTR_TEST_CHECK(NativeLaunch_Parse(1,plain) && !NativeLaunch_Get()->disableManoeuvrePlanner,"a fresh launch restores the pilot planner default");
    char *split[] = {"ctr", "--validate-split", "--test-race", "--validate-race", "field", "--traffic-field-seed", "11", "--capture-hud"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(3, split), "a split validation cannot take over normal play");
    CTR_TEST_CHECK(NativeLaunch_Parse(8, split) && NativeLaunch_Get()->validationSplit && NativeLaunch_Get()->spectateOnly,
                   "a repeatable split test drives both local seats and keeps HUD capture available");
    split[7] = "--validate-time-trial";
    CTR_TEST_CHECK(!NativeLaunch_Parse(8, split), "the split validation cannot override a time trial");
    char *frameCheck[] = {"ctr", "--test-race", "--frame-check", "check", "--validate-split", "--validate-fast"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(4,frameCheck), "require a self-driving frame check");
    CTR_TEST_CHECK(NativeLaunch_Parse(5,frameCheck) && NativeLaunch_Get()->frameCheck &&
                   NativeLaunch_Get()->validationSplit, "benchmark both local cameras at normal speed");
    CTR_TEST_CHECK(!NativeLaunch_Parse(6,frameCheck), "fast validation cannot measure pacing");
    char *lineup[] = {"ctr","--test-race","--frame-check","check","--validate-split","--frame-roster","local:one,local:two"};
    CTR_TEST_CHECK(NativeLaunch_Parse(7,lineup) && !strcmp(NativeLaunch_Get()->frameRoster,lineup[6]),
                   "an explicit list can be selected for a frame check");
    char *pictures[] = {"ctr","--test-race","--frame-check","check","--validate-split","--capture-hud"};
    CTR_TEST_CHECK(NativeLaunch_Parse(6,pictures) && NativeLaunch_Get()->captureHud,
                   "separate capture runs can inspect the two cameras");
    lineup[2] = "--validate-race";
    CTR_TEST_CHECK(!NativeLaunch_Parse(7,lineup), "the test lineup never overrides a normal validation");
    char *technique[] = {"ctr","--test-race","--validate-race","field","--trial-field-seed","42","--trial-technique","sweep","--perfect-ai"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(8,technique), "practice overrides require a perfect-AI trial");
    CTR_TEST_CHECK(NativeLaunch_Parse(9,technique) && NativeLaunch_Get()->trialTechnique == 3,
                   "paired practice can evaluate one controller approach for the whole field");
    technique[7] = "unknown";
    CTR_TEST_CHECK(!NativeLaunch_Parse(9,technique), "reject unknown practice techniques");
    CTR_TEST_CHECK(NativeLaunch_Parse(1,plain) && !NativeLaunch_Get()->trialTechnique, "normal games use saved techniques");
    char *reserve[] = {"ctr","--test-race","--validate-race","field","--trial-field-seed","42",
                       "--trial-reserve","link","--perfect-ai","--trial-reserve","guard"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(8,reserve), "reserve comparisons require maximum skill");
    CTR_TEST_CHECK(NativeLaunch_Parse(9,reserve) && NativeLaunch_Get()->trialReserve == 4 &&
                   !NativeLaunch_Get()->trialTechnique, "compare reserve planning independently of technique");
    CTR_TEST_CHECK(!NativeLaunch_Parse(11,reserve), "reject duplicate reserve preferences");
    reserve[7] = "unknown";
    CTR_TEST_CHECK(!NativeLaunch_Parse(9,reserve), "reject unknown reserve preferences");
    CTR_TEST_CHECK(NativeLaunch_Parse(1,plain) && !NativeLaunch_Get()->trialReserve, "keep live reserve decisions");
    char *momentum[] = {"ctr","--test-race","--validate-race","field","--trial-field-seed","42",
                        "--trial-momentum","carry","--perfect-ai","--trial-momentum","lead"};
    CTR_TEST_CHECK(!NativeLaunch_Parse(8,momentum), "corner comparisons require maximum skill");
    CTR_TEST_CHECK(NativeLaunch_Parse(9,momentum) && NativeLaunch_Get()->trialMomentum == 3, "test linked turns");
    CTR_TEST_CHECK(!NativeLaunch_Parse(11,momentum), "reject duplicate corner policies");
    momentum[7] = "roll";
    CTR_TEST_CHECK(NativeLaunch_Parse(9,momentum) && NativeLaunch_Get()->trialMomentum == 4, "test carrying a bank");
    momentum[7] = "exit";
    CTR_TEST_CHECK(NativeLaunch_Parse(9,momentum) && NativeLaunch_Get()->trialMomentum == 5, "test throttle on exit");
    momentum[7] = "round";
    CTR_TEST_CHECK(NativeLaunch_Parse(9,momentum) && NativeLaunch_Get()->trialMomentum == 6, "test rounded entry");
    momentum[7] = "unknown";
    CTR_TEST_CHECK(!NativeLaunch_Parse(9,momentum), "reject unknown corner policies");
    CTR_TEST_CHECK(NativeLaunch_Parse(1,plain) && !NativeLaunch_Get()->trialMomentum, "ordinary races use practised corners");
    return CtrTest_Summary();
}
