#include <shared/ctr_test.h>
#include <common.h>
#include <platform/music/xa/native_music_xa.h>

bool NativeMusicXa_Control(enum NativeMusicXaCommand command, int value)
{
	(void)command;
	(void)value;
	return false;
}

struct sData sdata_static;
struct Data data;
static int s_criticalDepth;

#include <game/LIST.c>
#include <game/HOWL/HOWL_InstrumentPitch.c>
#include <game/HOWL/HOWL_SongPool.c>
#include <game/HOWL/HOWL_CseqMusic.c>
#include <game/HOWL/HOWL_CseqOpcode.c>

static struct ChannelStats voices[2];

struct ChannelStats *Channel_AllocSlot(int type, int flags, struct ChannelAttr *attr)
{
	(void)flags;
	(void)attr;
	unsigned id = GAME_CHANNEL_TAKEN.count;
	if (id >= len(voices)) { return NULL; }
	struct ChannelStats *voice = &voices[id];
	voice->type = type;
	voice->channelID = id;
	LIST_AddBack(&GAME_CHANNEL_TAKEN, &voice->link.item);
	return voice;
}

void Channel_SetVolume(struct ChannelAttr *attr, int volume, int pan)
{
	(void)attr;
	(void)volume;
	(void)pan;
}

static void TestVoicePitch(void)
{
	CTR_TEST_SECTION("pitch bend across overlapping instruments");
	struct {
		struct CseqHeader header;
		struct SampleInstrument instruments[2];
	} pack = {.header = {.numLongSamples = 2}, .instruments = {{.basePitch = 512}, {.basePitch = 1024}}};
	struct SampleInstrument *instruments = pack.instruments;
	struct MusicSequence bank = {.song = (u8 *)&pack, .trim = MUSIC_GAIN_UNITY};
	struct MusicPlayback playback = {.sequence = &bank};
	s_retailMusic = &playback;
	sdata->vol_Music = 100;
	GAME_SONG_POOL[0].vol_Curr = 100;
	GAME_SONG_POOL[0].id = 1;
	u8 note[] = {5, 96, 100};
	struct SongSeq seq = {.currNote = note, .vol_Curr = 100, .distort = 128};
	cseq_opcode05_noteon(&seq);
	seq.instrumentID = 1;
	note[1] = 108;
	cseq_opcode05_noteon(&seq);
	note[1] = 129;
	cseq_opcode0a(&seq);
	CTR_TEST_CHECK(GAME_CHANNEL_ATTR_NEW[0].pitch == (s16)howl_InstrumentPitch(512, 96, 129) &&
	               GAME_CHANNEL_ATTR_NEW[1].pitch == (s16)howl_InstrumentPitch(1024, 108, 129),
	               "each voice bends relative to its own instrument");
	instruments[0].bendDown = instruments[0].bendUp = CSEQ_BEND_TAG;
	instruments[1].bendDown = CSEQ_BEND_TAG | 1;
	instruments[1].bendUp = CSEQ_BEND_TAG | 5;
	instruments[1].basePitch = 256;
	GAME_NOTE_FREQUENCY[98] = 36781;
	note[1] = 192;
	cseq_opcode0a(&seq);
	CTR_TEST_CHECK(GAME_CHANNEL_ATTR_NEW[0].pitch == 4096 &&
	               GAME_CHANNEL_ATTR_NEW[1].pitch == (s16)howl_InstrumentPitch(256, 110, 160),
	               "fixed percussion and a five-semitone range share one wheel");
	CTR_TEST_CHECK(VoicePitch(&instruments[1], 97, 0) == howl_InstrumentPitch(256, 96, 128),
	               "downward bend uses its own range");
	CTR_TEST_CHECK(howl_InstrumentPitch(512, 96, 129) > 4096, "fractional pitch above unity does not wrap");
	s_retailMusic = NULL;
	memset(sdata, 0, sizeof(*sdata));
}

u8 *howl_GetNextNote(u8 *note, int *length) { *length = *note; return note + 1; }
void Smart_EnterCriticalSection(void) { s_criticalDepth++; }
void Smart_ExitCriticalSection(void) { s_criticalDepth--; }

int main(void)
{
	static struct GameTracker tracker;
	CTR_TEST_SECTION("imported notes outside the retail pitch table");
	GAME_NOTE_FREQUENCY[96] = 0x8000;
	GAME_NOTE_FREQUENCY[10] = 0xe4;
	GAME_DISTORT_CONST_MUSIC[1] = 0x3b2;
	CTR_TEST_CHECK(howl_InstrumentPitch(512, 96, 128) == 4096 &&
	               howl_InstrumentPitch(512, 108, 128) == 8192 &&
	               howl_InstrumentPitch(512, 108, 129) > 8192 &&
	               howl_InstrumentPitch(512, 120, 128) == 16384, "extended octaves retain tuning");
	CTR_TEST_CHECK(howl_InstrumentPitch(4096, 0, 0) == 0x72, "bend below the first note");
	TestVoicePitch();
	sdata->gGT = &tracker;
	CTR_TEST_SECTION("unsigned sequence offsets and full-width tempo changes");
	static union { u32 alignment; char bytes[0x10000]; } songs;
	s16 offset = (s16)0x8000;
	struct CseqSongHeader *header = (void *)(songs.bytes + 0x8000);
	header->bpm = 120;
	header->tpqn = 60;
	sdata->ptrCseqSongData = songs.bytes;
	sdata->ptrCseqSongStartOffset = &offset;
	CTR_TEST_CHECK(GetCseqSongHeader(0) == header, "song offsets above 32767 advance from the data base instead of before it");
	struct Song *song = &sdata->songPool[0];
	SongPool_Start(song, 0, 0x10005, true, NULL, 0);
	CTR_TEST_CHECK(song->bpm == 125 && song->tpqn == 60, "the BPM store truncates only after adding the full tempo delta");
	CTR_TEST_CHECK_EQ((u32)song->tempo, SongPool_CalculateTempo(60, 60, 125), "starting a song computes its fixed-point tempo");
	SongPool_ChangeTempo(song, -20);
	CTR_TEST_CHECK_EQ(song->bpm, 100, "tempo changes are relative to the header BPM rather than the previous change");
	CTR_TEST_CHECK_EQ(SongPool_CalculateTempo(60, 60, 120), (120u << 16) / 60, "tempo calculation keeps the resident integer divisions");

	CTR_TEST_SECTION("music allocation gates and balanced critical sections");
	struct CseqHeader cseq = {.numSongs = 1};
	sdata->ptrCseqHeader = &cseq;
	CTR_TEST_CHECK(!CseqMusic_Start(0, 0, NULL, 0, false), "disabled audio does not allocate a music pool");
	sdata->boolAudioEnabled = 1;
	CTR_TEST_CHECK(!CseqMusic_Start(0, 0, NULL, 0, false), "missing retail bank prevents playback");
	union { u32 align; u8 bytes[40]; } privateSong = {0};
	struct MusicSequence retail = {.song = privateSong.bytes, .trim = MUSIC_GAIN_UNITY};
	struct MusicPlayback residentPlayback = {.sequence = &retail};
	s_retailMusic = &residentPlayback;
	CTR_TEST_CHECK(!CseqMusic_Start(1, 0, NULL, 0, false), "out-of-range songs do not allocate a music pool");
	sdata->songPool[0].flags = 0;
	CTR_TEST_CHECK(CseqMusic_Start(0, 0, NULL, 0, false), "the first free music pool accepts a valid song");
	CTR_TEST_CHECK(CseqMusic_Start(0, 0, NULL, 0, false), "the second free music pool accepts a valid song");
	CTR_TEST_CHECK(!CseqMusic_Start(0, 0, NULL, 0, false), "a full music pool rejects a third song");
	CTR_TEST_CHECK_EQ(s_criticalDepth, 0, "successful and rejected starts both leave their critical sections");

	CTR_TEST_SECTION("stopping a sequence recycles only its music channels");
	struct SongSeq seq = {.soundID = 5, .flags = 1};
	struct ChannelStats matching = {.type = HOWL_CHANNEL_TYPE_MUSIC, .soundID = 5, .channelID = 0, .flags = 1};
	struct ChannelStats other = {.type = HOWL_CHANNEL_TYPE_MUSIC, .soundID = 6, .channelID = 1, .flags = 1};
	LIST_AddBack(&sdata->channelTaken, &matching.link.item);
	LIST_AddBack(&sdata->channelTaken, &other.link.item);
	sdata->ChannelUpdateFlags[0] = HOWL_CHANNEL_UPDATE_KEY_ON;
	struct MusicLoop jump = {.resume = privateSong.bytes + 36, .delay = 4};
	SongPool_Jump(&seq, &jump);
	CTR_TEST_CHECK((seq.flags & 1) && seq.currNote == jump.resume && seq.NoteLength == jump.delay &&
	               sdata->channelFree.first == &matching.link.item, "custom cut releases sustained voices and resumes the sequence");
	SongPool_StopCseq(&seq);
	CTR_TEST_CHECK(sdata->channelFree.first == &matching.link.item && sdata->channelTaken.first == &other.link.item,
	               "sequence stop moves only matching channels to the free list");
	CTR_TEST_CHECK((sdata->ChannelUpdateFlags[0] & (HOWL_CHANNEL_UPDATE_OFF | HOWL_CHANNEL_UPDATE_KEY_ON)) == HOWL_CHANNEL_UPDATE_OFF,
	               "recycled channels request key-off and clear pending key-on");
	CTR_TEST_CHECK(!(seq.flags & 1), "a stopped sequence is marked inactive");
	CTR_TEST_SECTION("private level soundfont and resident cues");
	privateSong.bytes[4] = 1;
	privateSong.bytes[9] = 123;
	privateSong.bytes[21] = 99;
	struct MusicSequence prepared = {.song = privateSong.bytes, .header = 28, .trim = MUSIC_GAIN_MAX};
	s_levelBank = s_levelSequence = &prepared;
	prepared.sampleOffsets[1] = CTR_SPU_BYTES + 16;
	song->id = CSEQ_SONG_LEVEL;
	CTR_TEST_CHECK(GetCseqSongHeader(0) == (void *)(privateSong.bytes + 28) &&
	               MusicBinding_Volume(&seq, 256) == MUSIC_GAIN_MAX && MusicBinding_Instruments(&seq)->volume == 123 && MusicBinding_Drums(&seq)->volume == 99 &&
	               MusicBinding_Address(&seq, 1) == (void *)(2 * CTR_SPU_BYTES + 16), "level resolves private instruments and drums");
	song->id = 1;
	CTR_TEST_CHECK(MusicBinding_Address(&seq, 0) == (void *)CTR_MUSIC_RETAIL_BASE &&
	               MusicBinding_Instruments(&seq)->volume == 123, "mask songs use the original native bank");
	song->id = CSEQ_SONG_LEVEL;
	CTR_TEST_CHECK(MusicBinding_Bank(&seq) == &prepared, "assignment replaces only the level bank");
	s_retailMusic = NULL;
	song->id = CSEQ_SONG_AKU;
	struct MusicLoop loop = {.program = 2, .pan = 80, .volume = 70, .bend = 128, .delay = 9, .resume = privateSong.bytes + 36};
	MusicBinding_Loop(&seq, &loop);
	CTR_TEST_CHECK(seq.currNote == loop.resume && seq.NoteLength == 9 && seq.instrumentID == 2 &&
	               seq.LR == 80 && seq.vol_Curr == 70 && seq.distort == 128, "loop restores controls and partial delay");
	CTR_TEST_SECTION("selected adventure mix overrides the playback location");
	u8 layers[] = {1, 2, 3};
	sdata->advHubSongSet = (struct SongSet){.numSeqs = 3, .ptrSongSetBits = layers};
	memset(privateSong.bytes, 0, sizeof(privateSong.bytes));
	prepared.header = 0;
	struct CseqSongHeader *hub = (void *)privateSong.bytes;
	hub->numSeqs = 3;
	hub->bpm = 120;
	hub->tpqn = 60;
	prepared.hubMask = 2;
	song->flags = 0;
	cseq.numSongs = CSEQ_SONG_AKU + 1;
	CTR_TEST_CHECK(!CseqMusic_Start(CSEQ_SONG_AKU, 0, NULL, 0, true), "mask requires the retail bank");
	CTR_TEST_CHECK(CseqMusic_Start(CSEQ_SONG_LEVEL, 0, NULL, 0, true), "assignment works without retail samples");
	CTR_TEST_CHECK(song->numSequences == 3 && !song->CseqSequences[0]->vol_Curr &&
	               song->CseqSequences[1]->vol_Curr && song->CseqSequences[2]->vol_Curr,
	               "preview enables only the selected hub and shared layers");
	SongPool_StopAllCseq(song);
	SongPool_Start(song, CSEQ_SONG_LEVEL, 0, true, &sdata->advHubSongSet, 1);
	CTR_TEST_CHECK(song->songSetActiveBits == 2 && !song->CseqSequences[0]->vol_New &&
	               song->CseqSequences[1]->vol_New, "an assignment can play another hub's mix");
	SongPool_StopAllCseq(song);
	prepared.hubMask = 0;
	SongPool_Start(song, CSEQ_SONG_LEVEL, 0, true, &sdata->advHubSongSet, 1);
	CTR_TEST_CHECK(song->CseqSequences[1]->vol_Curr, "ordinary assignments ignore the destination hub mask");
	SongPool_StopAllCseq(song);
	prepared.range = (struct MusicLoopPoints){20, 100};
	for (int i = 0; i < hub->numSeqs; i++) { prepared.loops[i] = loop; }
	SongPool_Start(song, CSEQ_SONG_LEVEL, 0, true, NULL, 0);
	CTR_TEST_CHECK(song->CseqSequences[0]->currNote == loop.resume && song->CseqSequences[0]->NoteLength == 9 &&
	               song->CseqSequences[0]->instrumentID == 2, "SCA starts directly at the custom cursor");
	SongPool_StopAllCseq(song);
	s_levelBank = s_levelSequence = NULL;
	CTR_TEST_CHECK(GetCseqSongHeader(0) == header, "detach restores resident level sequence");
	return CtrTest_Summary();
}
