#include <SDL3/SDL.h>
#include <shared/ctr_test.h>
#include <shared/ctr_test_scratch.h>
#include <platform/native_audio.c>

NativeConfig g_config;
void Platform_Log(const char *format, ...) { (void)format; }
// Synthetic two-channel XA fixture. The test can withdraw its backing
// files to prove that subsequent playback needs no metadata or sector I/O.
static const char *cueFile, *cueOverride;
static int lookups;
int NativeAssets_ReadBytes(const char *path, int mode, struct NativeAssetsByteBuffer *b)
{
    (void)mode;
    ++lookups;
    if (!cueFile || strcmp(path,"XA/ENG.XNF")) { return 0; }
    enum { ENTRY=72, TRACKS=6 };
    b->size=ENTRY+4*TRACKS;
    b->data=calloc(1,b->size);
    if (!b->data) { CtrTest_Bail("XA table allocation"); }
    memcpy(b->data,"XINF",4);
    b->data[4]=102;
    b->data[8]=3;
    b->data[12]=1;
    b->data[16]=b->data[44]=TRACKS;
    for (int i=4; i<=5; ++i)
    {
        b->data[ENTRY+4*i]=(u8)i;
        b->data[ENTRY+4*i+2]=2;
    }
    return 1;
}
int NativeAssets_ResolvePath(const char *path, char *dest, size_t size)
{
    ++lookups;
    if (!cueFile || strcmp(path,"XA/MUSIC/S00.XA") || strlen(cueFile)>=size) { return 0; }
    memcpy(dest,cueFile,strlen(cueFile)+1);
    return 1;
}
int NativeDiscImage_FindFileOn(enum NativeDiscImageId i, const char *p, struct NativeDiscImageFile *f) { (void)i; (void)p; (void)f; return 0; }
int NativeDiscImage_ReadFileBytesOn(enum NativeDiscImageId i, const char *p, int r, u8 **b, int *n) { (void)i; (void)p; (void)r; (void)b; (void)n; return 0; }
int NativeDiscImage_ReadRawSectorsOn(enum NativeDiscImageId i, const struct NativeDiscImageFile *f, u32 s, u32 n, void *d) { (void)i; (void)f; (void)s; (void)n; (void)d; return 0; }
int NativeLanguageDisc_PalXaIndex(int c, int i) { (void)c; (void)i; return -1; }
#ifdef CTR_INTERNAL
void NativePerf_BeginScope(enum NativePerfBucket b) { (void)b; }
void NativePerf_EndScope(enum NativePerfBucket b) { (void)b; }
#endif

static void WriteFixture(const char *path)
{
    /* Four stereo frames make the loop boundary observable in one render. */
    const u8 header[] = {'S','C','A',2,'R','I','F','F',52,0,0,0,'W','A','V','E',
        'f','m','t',' ',16,0,0,0,1,0,2,0,0x44,0xac,0,0,0x10,0xb1,2,0,4,0,16,0,
        'd','a','t','a',16,0,0,0};
    const s16 samples[] = {12000,-12000,6000,-6000,-8000,8000,-4000,4000};
    FILE *f=fopen(path,"wb");
    if (!f) { CtrTest_Bail("create music fixture"); }
    fwrite(header,1,sizeof(header),f);fwrite(samples,1,sizeof(samples),f);fclose(f);
}

static void WriteVoiceFixture(const char *path)
{
    const u8 magic[8] = {'C','T','R','V','0','0','0','1'};
    const u32 header[] = {1, 1000, 25000, 0, 0, 0, 4, 40};
    const s16 samples[] = {12000,-12000,6000,-6000,-8000,8000,-4000,4000};
    FILE *file = fopen(path, "wb");
    if (file == NULL) { CtrTest_Bail("create track speech fixture"); }
    fwrite(magic, 1, sizeof(magic), file);
    fwrite(header, 1, sizeof(header), file);
    fwrite(samples, 1, sizeof(samples), file);
    fclose(file);
}

static void CheckCrowd(const char *path)
{
    CTR_TEST_SECTION("Crowd playback and voice ducking");
    WriteVoiceFixture(path);
    s_audio.crowd.bank=NativeAudio_LoadTrackVoiceBank(path);
    if (!s_audio.crowd.bank) { CtrTest_Bail("crowd test bank"); }
    NativeAudio_PlayCrowd(0,0);
    NativeAudio_PlayCrowd(1,255);
    CTR_TEST_CHECK(!s_audio.crowd.volume,"muted and missing cheers remain silent");
    NativeAudio_PlayCrowd(0,255);
    s_audio.crowd.level=6000;
    int l=0,r=0;
    s_audio.xa.active=1;
    NativeAudio_MixCrowd(&l,&r);
    CTR_TEST_CHECK(l>0 && r<0 && s_audio.crowd.level<6000 && s_audio.xa.active,"speech ducks stereo cheers without losing XA");
    s_audio.xa.active=0;
    NativeAudio_MixCrowd(&l,&r);
    CTR_TEST_CHECK(s_audio.crowd.level>5996,"crowd returns between reactions");
    NativeAudio_FadeCrowd();
    NativeAudio_MixCrowd(&l,&r);
    NativeAudio_MixCrowd(&l,&r);
    NativeAudio_MixCrowd(&l,&r);
    CTR_TEST_CHECK(!s_audio.crowd.volume && !s_audio.crowd.level && s_audio.crowd.frame==4,"a cheer ends once without looping");
}

static void CheckSmokeDrop(void)
{
    CTR_TEST_SECTION("Smoke drop one-shot on the native mixer");
    static s16 samples[44100 * 2];
    NativeAudio_PlaySmokeDrop(0);
    NativeAudio_RenderFrames(samples, 512);
    int quiet = 0;
    for (int i = 0; i < 1024; i++) { quiet |= samples[i]; }
    CTR_TEST_CHECK_EQ(quiet, 0, "zero volume has no sound");
    NativeAudio_PlaySmokeDrop(215);
    NativeAudio_SetPausedVoices(0, true);
    NativeAudio_RenderFrames(samples, 512);
    for (int i = 0; i < 1024; i++) { quiet |= samples[i]; }
    CTR_TEST_CHECK_EQ(quiet, 0, "pause holds the effect");
    NativeAudio_SetPausedVoices(0, false);
    NativeAudio_RenderFrames(samples, 44100);
    int peak = 0, late = 0, tail = 0;
    for (int i = 0; i < 44100; i++)
    {
        int level = abs(samples[2 * i]);
        if (level > peak) { peak = level; }
        if (i > 8820 && i < 17640) { late |= level; }
        if (i >= 26460) { tail |= level; }
    }
    CTR_TEST_CHECK(peak > 3000 && peak < 32767 && late > 0, "audible pop and hiss without clipping");
    CTR_TEST_CHECK_EQ(tail, 0, "effect ends after 600 ms");
}

static const char *CueOverride(int category, int track)
{
    return category==0 && track==4 ? cueOverride : NULL;
}

static void CheckFinishAudio(const char *path)
{
    CTR_TEST_SECTION("Resident finish audio");
    NativeAudio_PreloadMusicXA(4);
    CTR_TEST_CHECK(!NativeAudio_FindMusicCue(4),"an unavailable source can be retried later");
    FILE *out=fopen(path,"wb");
    if (!out) { CtrTest_Bail("XA fixture"); }
    for (int channel=4; channel<=5; ++channel)
    {
        u8 sector[XA_FORM2_SECTOR_SIZE]={1,(u8)channel,4};
        sector[XA_SUBHEADER_SIZE+16]=(u8)(channel==4 ? 1 : 15);
        fwrite(sector,sizeof(sector),1,out);
    }
    fclose(out);
    cueFile=path;
    s16 original[128], replay[128];
    CTR_TEST_CHECK(NativeAudio_PlayXATrack(0,4,16000,16000),"file-backed fallback plays before preload");
    NativeAudio_RenderFrames(original,64);
    NativeAudio_StopXA();
    NativeAudio_PreloadMusicXA(4);
    NativeAudio_PreloadMusicXA(5);
    CTR_TEST_CHECK(!NativeAudio_IsXAPlaying(),"preparation does not start audio");
    cueFile=NULL;
    const int before=lookups;
    NativeAudio_PreloadMusicXA(4);
    CTR_TEST_CHECK_EQ(NativeAudio_GetXATrackLength(0,4),2,"source length retains the full scan limit");
    for (int pass=0;pass<3;++pass)
    {
        CTR_TEST_CHECK(NativeAudio_PlayXATrack(0,4,16000,16000) && s_audio.xaStream.borrowed &&
                       s_audio.xaStream.sectorCount==1 && s_audio.xa.outputFrame==0,"fresh player for each race");
        NativeAudio_RenderFrames(replay,64);
        int signal=0;
        for (int i=0;i<128;++i) { signal|=original[i]; }
        CTR_TEST_CHECK(signal && !memcmp(original,replay,sizeof(original)),"decoded output matches file playback");
        CTR_TEST_CHECK(NativeAudio_PlayXATrack(0,5,8000,4000) && s_audio.xa.volumeRight==4000 &&
                       s_audio.xaStream.sectors && s_audio.xaStream.sectors[1]==5,"loss uses its own channel and current volume");
        NativeAudio_StopXA();
    }
    CTR_TEST_CHECK_EQ(lookups,before,"repeat play and length checks use no asset I/O");
    CTR_TEST_CHECK(!NativeAudio_PlayLocalizedXATrack(0,4,1,1) && !NativeAudio_PlayXATrack(2,4,1,1),
                   "localized and voice lookups cannot accidentally select a music cue");
    cueOverride=path;
    NativeAudio_SetXaOverrideResolver(CueOverride);
    CTR_TEST_CHECK(NativeAudio_PlayXATrack(0,4,1,1) && !s_audio.xaStream.borrowed &&
                   !strcmp(s_audio.xa.customSourcePath,path),"a live override still takes priority");
    NativeAudio_SetXaOverrideResolver(NULL);
    cueOverride=NULL;
    NativeAudio_StopXA();
}

int main(void)
{
    char dir[512],path[600];
    CtrTestScratch_Open(dir,sizeof(dir),"test_native_track_music","track.sca");
    snprintf(path,sizeof(path),"%strack.sca",dir);WriteFixture(path);
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER,"dummy");
    NativeAudio_SetDeterministicRenderMode(1);
    NativeAudio_SpuInit();
    CheckFinishAudio(path);
    CheckSmokeDrop();
    CheckCrowd(path);
    WriteFixture(path);
    CTR_TEST_SECTION("Native track music lifecycle");
    CTR_TEST_CHECK(NativeAudio_PrepareTrackMusic(path),"SCA v2 prepares independently of disc and voice audio");
    NativeAudio_PlayTrackMusic(255);NativeAudio_SetTrackMusicDuck(255);
    s16 first[16],second[16],silent[16];
    NativeAudio_RenderFrames(first,8);
    CTR_TEST_CHECK(first[0]>0 && first[1]<0 && first[4]<0,"both stereo channels retain the original waveform");
    CTR_TEST_CHECK(memcmp(first,first+8,8*sizeof(s16))==0,"music loops without reading past its final frame");
    NativeAudio_SetTrackMusicVolume(0);NativeAudio_RenderFrames(silent,8);
    s16 zero[16]={0};
    CTR_TEST_CHECK(memcmp(silent,zero,sizeof(zero))==0,"the music slider mutes only the music bus");
    NativeAudio_SetTrackMusicVolume(255);NativeAudio_PauseTrackMusic(1);
    NativeAudio_RenderFrames(silent,8);
    CTR_TEST_CHECK(memcmp(silent,zero,sizeof(zero))==0,"pause silences the bus without unloading the track");
    NativeAudio_PauseTrackMusic(0);
    NativeAudio_RenderFrames(first,1); /* Capture away from the loop boundary. */
    int size=NativeAudio_GetStateSize();void *snapshot=malloc(size);
    CTR_TEST_CHECK(snapshot && NativeAudio_CaptureState(snapshot,size),"music participates in audio checkpoint capture");
    NativeAudio_RenderFrames(first,8);
    NativeAudio_SetTrackMusicVolume(60);NativeAudio_PauseTrackMusic(1);
    NativeAudio_ClearTrackMusic();
    CTR_TEST_CHECK(NativeAudio_RestoreState(snapshot,size),"restore reloads the owned PCM buffer before playback");
    NativeAudio_RenderFrames(second,8);
    CTR_TEST_CHECK(memcmp(first,second,sizeof(first))==0,"restored playback resumes at the exact sample and gain");
    NativeAudio_StopTrackMusic();NativeAudio_RenderFrames(silent,8);
    CTR_TEST_CHECK(memcmp(silent,zero,sizeof(zero))==0,"stopped music remains silent");
    NativeAudio_ClearTrackMusic();
    CTR_TEST_CHECK(!NativeAudio_HasTrackMusic(),"leaving a custom track releases its PCM buffer");
    FILE *staged=fopen(path,"r+b");
    if (!staged) { CtrTest_Bail("open stage fixture"); }
    const u32 riffSize=136;
    const u32 cues[21]={0x20657563,76,3,0x43545201,0,0x61746164,0,0,0,
                       0x43545202,1,0x61746164,0,0,1,0x43545203,3,0x61746164,0,0,3};
    fseek(staged,8,SEEK_SET);fwrite(&riffSize,4,1,staged);
    fseek(staged,0,SEEK_END);fwrite(cues,sizeof(cues),1,staged);fclose(staged);
    CTR_TEST_CHECK(NativeAudio_PrepareTrackMusic(path),"stage cues prepare");
    NativeAudio_PlayTrackMusic(255);
    NativeAudio_RenderFrames(first,7);
    CTR_TEST_CHECK_EQ(s_audio.music.frame,0,"stage one loops until portal");
    NativeAudio_SetTrackMusicStage(1);
    NativeAudio_RenderFrames(first,7);
    CTR_TEST_CHECK_EQ(s_audio.music.frame,2,"second stage loops within its segment");
    NativeAudio_SetTrackMusicStage(1);
    CTR_TEST_CHECK_EQ(s_audio.music.frame,2,"a repeated cue does not restart playback");
    NativeAudio_SetTrackMusicStage(2);
    NativeAudio_RenderFrames(first,8);
    CTR_TEST_CHECK_EQ(s_audio.music.frame,3,"last stage never wraps into stage one");
    NativeAudio_ClearTrackMusic();
    FILE *bad=fopen(path,"wb");fputs("SCA\2bad",bad);fclose(bad);
    CTR_TEST_CHECK(!NativeAudio_PrepareTrackMusic(path),"malformed PCM falls back without enabling playback");
    CTR_TEST_SECTION("Nearby track speech");
    WriteVoiceFixture(path);
    CTR_TEST_CHECK(NativeAudio_PrepareTrackVoice(path), "a bounded PCM speech bank loads");
    CTR_TEST_CHECK(NativeAudio_TrackVoiceGain(0,0,0)==255 && NativeAudio_TrackVoiceGain(1000,0,0)==0,
                   "speech is full volume nearby and silent outside its radius");
    CTR_TEST_CHECK(NativeAudio_TrackVoiceGain(INT_MAX,INT_MIN,0)==0, "extreme listener positions remain safely outside");
    NativeAudio_TickTrackVoice(9000,0,255);NativeAudio_RenderFrames(silent,8);
    CTR_TEST_CHECK(memcmp(silent,zero,sizeof(zero))==0, "distant players do not trigger speech");
    s_audio.xa.active = true;
    NativeAudio_TickTrackVoice(9000,255,255);
    CTR_TEST_CHECK(!s_audio.trackVoice.playing, "speech waits for an existing racer voice");
    s_audio.xa.active = false;
    NativeAudio_TickTrackVoice(9000,255,255);NativeAudio_RenderFrames(first,1);
    CTR_TEST_CHECK(first[0]>0 && first[1]<0, "speech reaches the native stereo mixer");
    CTR_TEST_CHECK(NativeAudio_CaptureState(snapshot,size), "speech sample position and cooldown are captured");
    NativeAudio_RenderFrames(first,8);
    CTR_TEST_CHECK(first[6]==0 && first[7]==0, "speech ends without looping or reading past its final sample");
    NativeAudio_ClearTrackVoice();
    CTR_TEST_CHECK(NativeAudio_RestoreState(snapshot,size), "speech reloads its owned bank on checkpoint restore");
    NativeAudio_RenderFrames(second,8);
    CTR_TEST_CHECK(memcmp(first,second,sizeof(first))==0, "restored speech resumes at the same sample and volume");
    NativeAudio_TickTrackVoice(10000,255,255);NativeAudio_RenderFrames(silent,8);
    CTR_TEST_CHECK(memcmp(silent,zero,sizeof(zero))==0, "the 25-second cooldown prevents repeated lines");
    NativeAudio_TickTrackVoice(34000,255,0);NativeAudio_RenderFrames(silent,8);
    CTR_TEST_CHECK(memcmp(silent,zero,sizeof(zero))==0, "the voice slider mutes encounter speech");
    NativeAudio_TickTrackVoice(34000,255,255);
    NativeAudio_SetPausedVoices(0,true);NativeAudio_RenderFrames(silent,8);
    CTR_TEST_CHECK(memcmp(silent,zero,sizeof(zero))==0 && s_audio.trackVoice.frame==0, "pause freezes encounter speech");
    NativeAudio_SetPausedVoices(0,false);NativeAudio_StopTrackVoice();
    NativeAudio_RenderFrames(silent,8);
    CTR_TEST_CHECK(memcmp(silent,zero,sizeof(zero))==0, "ending the race stops encounter speech");
    CTR_TEST_SECTION("Multiple room emitters");
    const u32 multiHeader[]={2,625,10000,0,0,0, 1,88,1250,19000,0,0,0, 1,92,1250,19000,4000,0,0};
    const s16 pcm[]={8192,-8192,-8192,8192};
    FILE *multi=fopen(path,"wb");
    fwrite("CTRV0002",1,8,multi);
    fwrite(multiHeader,1,sizeof(multiHeader),multi);
    fwrite(pcm,1,sizeof(pcm),multi);fclose(multi);
    CTR_TEST_CHECK(NativeAudio_PrepareTrackVoice(path),"positional bank loads");
    unsigned emitter=0;
    CTR_TEST_CHECK(NativeAudio_TrackEmitterGain(4000,0,0,&emitter)==255 && emitter==1,"second room picks its own sound");
    NativeAudio_TickTrackEmitter(200,255,255,emitter);
    NativeAudio_RenderFrames(first,1);
    CTR_TEST_CHECK(first[0]<0 && first[1]>0,"second clip is audible");
    NativeAudio_TickTrackEmitter(300,255,255,emitter);
    CTR_TEST_CHECK(!s_audio.trackVoice.playing,"stay silent during cooldown");
    NativeAudio_TickTrackEmitter(400,255,255,0);
    CTR_TEST_CHECK(s_audio.trackVoice.playing && s_audio.trackVoice.clip==0,"another room can respond immediately");
    CTR_TEST_SECTION("Dialogue follows the same leader stage as street props");
    const u32 stagedHeader[]={2,625,10000,0,0,0, 1,96,1250,19000,0,0,0,0x1010001, 1,100,1250,19000,0,0,0,0x1030003};
    multi=fopen(path,"wb");
    fwrite("CTRV0003",1,8,multi);fwrite(stagedHeader,1,sizeof(stagedHeader),multi);
    fwrite(pcm,1,sizeof(pcm),multi);fclose(multi);
    CTR_TEST_CHECK(NativeAudio_PrepareTrackVoice(path),"staged bank loads");
    CTR_TEST_CHECK(NativeAudio_StageEmitterGain(0,0,0,1,&emitter)==255 && emitter==0,"first scene has only the first cue");
    NativeAudio_TickTrackEmitter(200,255,255,emitter);
    NativeAudio_TickTrackEmitter(232,0,255,0);
    CTR_TEST_CHECK(s_audio.trackVoice.playing,"a triggered line finishes beyond the radius");
    NativeAudio_RenderFrames(first,1);
    CTR_TEST_CHECK(!NativeAudio_StageEmitterGain(0,0,0,1,&emitter),"dialogue plays once per scene");
    CTR_TEST_CHECK(!NativeAudio_StageEmitterGain(0,0,0,2,&emitter),"inactive scenes are silent");
    CTR_TEST_CHECK(NativeAudio_StageEmitterGain(0,0,0,3,&emitter)==255 && emitter==1,"final scene becomes audible");
    CTR_TEST_SECTION("Shatter cues wait for impact, independent of track dialogue");
    const u32 impacts[]={2,625,10000,0,0,0, 1,96,1250,19000,0,0,0,0x2030001, 1,100,1250,19000,0,0,0,0x4030001};
    multi=fopen(path,"wb");
    fwrite("CTRV0003",1,8,multi);fwrite(impacts,1,sizeof(impacts),multi);
    fwrite(pcm,1,sizeof(pcm),multi);fclose(multi);
    CTR_TEST_CHECK(NativeAudio_PrepareTrackVoice(path),"load impact bank");
    CTR_TEST_CHECK(!NativeAudio_StageEmitterGain(0,0,0,2,&emitter),"approaching a wall does not shatter it");
    NativeAudio_PlayTrackImpact(TRACK_IMPACT_ICICLE,255,0);
    NativeAudio_RenderFrames(first,1);
    CTR_TEST_CHECK(!first[0] && !first[1],"muted effects remain silent");
    NativeAudio_PlayTrackImpact(TRACK_IMPACT_ICICLE,255,255);
    NativeAudio_RenderFrames(first,1);
    CTR_TEST_CHECK(first[0]>0 && first[1]<0,"icicle strike produces its PCM sample");
    NativeAudio_PlayTrackImpact(TRACK_IMPACT_ICE_WALL,255,255);
    NativeAudio_RenderFrames(first,1);
    CTR_TEST_CHECK(first[0]<0 && first[1]>0,"wall break has its own sample");
    NativeAudio_RenderFrames(first,1);
    CTR_TEST_CHECK(!first[0] && !first[1],"impact does not loop");
    CTR_TEST_SECTION("Larger city stages preserve dialogue over nearby ambience");
    const u32 cityHeader[]={16,625,10000,0,0,0};
    multi=fopen(path,"wb");
    fwrite("CTRV0003",1,8,multi);
    fwrite(cityHeader,1,sizeof(cityHeader),multi);
    for (u32 i=0;i<16;i++)
    {
        const u32 source[]={1,544,1250,19000,0,0,0,i==15 ? 0x1030003u : 0x30001u};
        fwrite(source,1,sizeof(source),multi);
    }
    fwrite(pcm,1,sizeof(pcm),multi);
    fclose(multi);
    CTR_TEST_CHECK(NativeAudio_PrepareTrackVoice(path),"sixteen staged sources load");
    CTR_TEST_CHECK(NativeAudio_StageEmitterGain(0,0,0,3,&emitter)==255 && emitter==15,"dialogue beats ambience at equal gain");
    NativeAudio_TickStageEmitter(400,255,220,120,emitter);
    NativeAudio_RenderFrames(first,1);
    CTR_TEST_CHECK(NativeAudio_StageEmitterGain(0,0,0,3,&emitter)==255 && emitter==0,"ambience resumes after a high-index line finishes");
    multi=fopen(path,"r+b");
    const u32 overLimit=17;
    fseek(multi,8,SEEK_SET);
    fwrite(&overLimit,1,sizeof(overLimit),multi);
    fclose(multi);
    CTR_TEST_CHECK(!NativeAudio_PrepareTrackVoice(path),"reject an oversized staged table");
    FILE *truncated=fopen(path,"wb");fputs("CTRV0001bad",truncated);fclose(truncated);
    CTR_TEST_CHECK(!NativeAudio_PrepareTrackVoice(path) && s_audio.trackVoiceBank==NULL, "a malformed replacement clears the previous encounter bank");
    free(snapshot);
    CTR_TEST_CHECK(NativeAudio_PlayXATrack(0,4,1,1),"stop while a cached cue is active");
    NativeAudio_Shutdown();
    CTR_TEST_CHECK(!NativeAudio_FindMusicCue(4) && !NativeAudio_FindMusicCue(5),"shutdown releases both cached streams");
    CtrTestScratch_Remove("test_native_track_music","track.sca");
    return CtrTest_Summary();
}
