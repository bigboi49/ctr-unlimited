#include <chaos/chaos_fixture.h>

static struct Driver s_speakers[2];
static s16 s_clip = 7;

static void ResetVoices(void)
{
	SetupRace(CHAOS_TRIGGER_INTERVAL);
	GAME_CHARACTER_METADATA[0].name_Debug = "crash";
	struct NativeCharacterMetadata entry = {.identity = "custom-one", .base = "crash", .directory = "custom-voices",
	                                      .voices = NATIVE_CHARACTER_SOURCE_CUSTOM};
	for (int driver = 0; driver < 2; driver++)
	{
		data.characterIDs[driver] = 0;
		s_speakers[driver].driverID = driver;
		s_tracker.drivers[driver] = &s_speakers[driver];
		CustomCharacter_Select(driver, &entry);
	}
	Voiceline_PoolClear();
	sdata->boolCanPlayVoicelines = true;
	s_tracker.timer = 100;
	s_tracker.frameTimer_MainFrame_ResetDB = 100;
	data.voiceID[0] = data.voiceID[1] = data.voiceID[3] = 2;
	data.voiceID[2] = 0;
	data.voiceData[0].voiceSet[2].num = 1;
	data.voiceData[0].voiceSet[2].ptr = &s_clip;
	g_config.voiceLanguage = 1;
	s_testGameVoiceFails = false;
	s_testShortVoicePlays = 0;
	s_testShortVoiceResult = 1;
}

static void Request(int driver, int event)
{
	Voiceline_RequestPlayOwned(event, 0, 16, &s_speakers[driver]);
}

static int Pending(void)
{
	int count = 0;
	for (struct Item *item = sdata->Voiceline2.first; item != NULL; item = item->next) { count++; }
	return count;
}

static void PlayNext(void)
{
	// Release the shared stream to isolate the speaking driver's own cooldown.
	sdata->voicelineCooldown = 0;
	sdata->XA_State = XA_IDLE;
	s_testFallbackVoiceID = -1;
	Voiceline_Update();
}

int main(void)
{
	CTR_TEST_SECTION("custom speakers sharing a retail base have independent cooldowns and one pending event each");
	ResetVoices();
	sdata->timeSet2[0] = 100;
	Request(0, 0);
	Request(0, 1);
	CTR_TEST_CHECK_EQ(Pending(), 1, "a second action cannot stack another line for the same custom driver");
	Request(1, 0);
	CTR_TEST_CHECK_EQ(Pending(), 2, "another driver on the same retail base can queue its own voice");
	PlayNext();
	PlayNext();
	CTR_TEST_CHECK(sdata->customCharacterVoiceCooldowns[0].started && sdata->customCharacterVoiceCooldowns[1].started,
	               "both custom drivers actually play despite the retail base's recent timestamp");
	s_tracker.timer = 249;
	Request(0, 1);
	CTR_TEST_CHECK_EQ(Pending(), 0, "another event remains suppressed just before the five-second boundary");
	s_tracker.timer = 250;
	Request(0, 0);
	CTR_TEST_CHECK_EQ(Pending(), 0, "the same event cannot repeat after only five seconds");
	Request(0, 1);
	CTR_TEST_CHECK_EQ(Pending(), 1, "a different event is admitted at the five-second boundary");
	PlayNext();
	s_tracker.timer = 459;
	Request(0, 0);
	CTR_TEST_CHECK_EQ(Pending(), 0, "the first event remains suppressed just before twelve seconds");
	s_tracker.timer = 460;
	Request(0, 0);
	CTR_TEST_CHECK_EQ(Pending(), 1, "the first event may repeat at twelve seconds");
	PlayNext();

	CTR_TEST_SECTION("short reactions and queued speech share one cooldown, started only by successful playback");
	ResetVoices();
	sdata->audioRNG = 0;
	s_testShortVoiceResult = 0;
	Request(0, 2);
	CTR_TEST_CHECK_EQ(s_testShortVoicePlays, 1, "the request reaches the immediate short-sound playback path");
	CTR_TEST_CHECK(!sdata->customCharacterVoiceCooldowns[0].started, "a failed short sound does not consume a cooldown");
	sdata->audioRNG = 0;
	s_testShortVoiceResult = 1;
	Request(0, 2);
	CTR_TEST_CHECK(sdata->customCharacterVoiceCooldowns[0].started, "a successful short sound starts the speaker cooldown");
	Request(0, 0);
	CTR_TEST_CHECK_EQ(Pending(), 0, "queued speech cannot immediately follow the same driver's short reaction");
	s_tracker.timer = 460;
	Request(0, 0);
	sdata->audioRNG = 0;
	Request(0, 2);
	PlayNext();
	CTR_TEST_CHECK_EQ(s_testFallbackVoiceID, -1, "a queued event is dropped when a short reaction starts before it can play");
	CTR_TEST_CHECK_EQ(Pending(), 0, "the rejected queued event cannot remain to play late");

	ResetVoices();
	s_testGameVoiceFails = true;
	Request(0, 0);
	PlayNext();
	CTR_TEST_CHECK(!sdata->customCharacterVoiceCooldowns[0].started, "a failed XA start does not consume a cooldown");
	s_testGameVoiceFails = false;
	Request(0, 0);
	PlayNext();
	CTR_TEST_CHECK_EQ(s_testFallbackVoiceID, s_clip, "a failed event can be retried without waiting for a false cooldown");
	Voiceline_PoolClear();
	sdata->boolCanPlayVoicelines = true;
	Request(0, 0);
	CTR_TEST_CHECK_EQ(Pending(), 1, "race reset clears pending lines and speaker cooldowns together");

	CTR_TEST_SECTION("gameplay clock wrap and retail cooldown behavior");
	ResetVoices();
	s_tracker.timer = (int)(0xffffffffu - 49);
	Request(0, 0);
	PlayNext();
	s_tracker.timer = 100;
	Request(0, 1);
	CTR_TEST_CHECK_EQ(Pending(), 1, "unsigned gameplay tick differences preserve the gap across clock wrap");
	Voiceline_PoolClear();
	sdata->boolCanPlayVoicelines = true;
	CustomCharacter_Select(0, NULL);
	sdata->timeSet2[0] = s_tracker.frameTimer_MainFrame_ResetDB;
	Request(0, 0);
	CTR_TEST_CHECK_EQ(Pending(), 0, "retail drivers retain their existing timestamp gate");
	return CtrTest_Summary();
}
