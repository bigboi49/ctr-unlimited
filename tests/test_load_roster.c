#include <shared/ctr_test.h>
#include <common.h>
#include <game/LOAD/LOAD_Roster.h>
#include <race_field.h>
#include <level_info.h>
struct LevelInfo LevelInfo_Lookup(int levelID) { (void)levelID; return (struct LevelInfo){0}; }
const char *LevelInfo_Title(const struct LevelInfo *info, char *const *strings)
{
	(void)info; (void)strings;
	return "LEAGUE TEST";
}
#include <platform/config/native_config.h>

struct sData sdata_static;
struct Data data;
NativeConfig g_config;
// More than the retail grid shows, so the roster is visibly not capped by it.
static struct NativeCharacterMetadata s_characters[CHARACTER_SELECT_EXTRA_SLOT_CAPACITY + 16];
static size_t s_characterCount;

size_t NativeCharacterLibrary_Count(void) { return s_characterCount; }
const struct NativeCharacterMetadata *NativeCharacterLibrary_Get(size_t index)
{
	return index < s_characterCount ? &s_characters[index] : NULL;
}

const char *NativeCharacterLibrary_ModelPath(const struct NativeCharacterMetadata *entry, int detail)
{
	return entry != NULL && detail == NATIVE_CHARACTER_MODEL_HI && entry->models[NATIVE_CHARACTER_MODEL_HI][0] != '\0' ? entry->models[NATIVE_CHARACTER_MODEL_HI] : NULL;
}

static b32 IsUnlocked(s16 characterID)
{
	return characterID < 8;
}

static const struct NativeCharacterMetadata *s_active[len(s_characters)];
static size_t s_activeCount;
void NativeCharacterLibrary_PrepareActive(int (*resolveBase)(const char *))
{
	s_activeCount = 0;
	for (size_t i = 0; i < s_characterCount; i++)
	{
		if (s_characters[i].active && resolveBase(s_characters[i].base) >= 0) { s_active[s_activeCount++] = &s_characters[i]; }
	}
}
size_t NativeCharacterLibrary_ActiveCount(void) { return s_activeCount; }
const struct NativeCharacterMetadata *NativeCharacterLibrary_GetActive(size_t index) { return s_active[index]; }
const struct NativeCharacterMetadata *NativeCharacterLibrary_Find(const char *identity)
{
	for (size_t i = 0; identity != NULL && i < s_characterCount; i++)
	{
		if (strcmp(s_characters[i].identity, identity) == 0) { return &s_characters[i]; }
	}
	return NULL;
}
size_t NativeCharacterLibrary_IndexOf(const struct NativeCharacterMetadata *entry)
{
	return entry != NULL && entry >= s_characters && entry < s_characters + s_characterCount ? (size_t)(entry - s_characters) : SIZE_MAX;
}
// The library's rule: an active skin of a retail name, or of an active custom that is no skin.
bool NativeCharacterLibrary_SkinParent(const struct NativeCharacterMetadata *entry, int *retailID,
                                       const struct NativeCharacterMetadata **custom)
{
	*retailID = -1;
	*custom = NULL;
	if (entry == NULL || !entry->active || entry->skinOf[0] == '\0') { return false; }
	const struct NativeCharacterMetadata *parent = NativeCharacterLibrary_Find(entry->skinOf);
	if (parent != NULL)
	{
		*custom = parent != entry && parent->active && parent->skinOf[0] == '\0' ? parent : NULL;
		return *custom != NULL;
	}
	*retailID = CustomCharacter_GetBaseID(entry->skinOf);
	return *retailID >= 0;
}

static int s_randomCalls;
s32 RngDeadCoed(struct RngDeadCoedState *state) { (void)state; s_randomCalls++; return 0; }
b32 MM_Characters_IsCharacterUnlocked(s16 characterID) { return IsUnlocked(characterID); }

// Exercise the actual loader selection loop, not a copy of its roster logic.
#include <game/LOAD/LOAD_RaceBots.c>
TwinSession g_twin;
void Twin_FilterRoster(struct LOAD_Roster *roster)
{
    (void)roster;
    CtrTest_Bail("ordinary race selection must not use the two-seat roster");
}
int VehAIRoad_ShortcutCount(int level, bool includeGates) { (void)level; return includeGates ? 2 : 1; }
static RacerBook s_leagueBook;
static int s_saves;
static bool s_rejectSave;
static int s_seats[2] = {0,1};
RacerBook *RacerSession_LeagueBook(void) { return &s_leagueBook; }
bool RacerSession_SaveLeague(bool retry) { (void)retry; s_saves++; return !s_rejectSave; }
const RacerProfile *RacerSession_Get(int index)
{
	return index >= 0 && index < (int)s_leagueBook.count ? &s_leagueBook.profiles[index] : NULL;
}
int RacerSession_Player(int seat) { return seat >= 0 && seat < 2 ? s_seats[seat] : RACER_GUEST; }
void VehAI_SetAbilities(struct Driver *driver, VehAIAbilities abilities)
{
	driver->drivingAI.abilities = abilities;
	driver->drivingAI.abilitiesReady = true;
}

// Each preparation allocates its entries, so release the previous ones first.
static void PrepareRoster(struct LOAD_Roster *roster, int occupiedDrivers, bool includeCustom, bool unlockedOnly, b32 (*isUnlocked)(s16))
{
	LOAD_RosterRelease(roster);
	LOAD_RosterPrepareAvailable(roster, occupiedDrivers, includeCustom, unlockedOnly, isUnlocked);
}

static int FindEntry(const struct LOAD_Roster *roster, int baseID, const char *identity)
{
	for (int i = 0; i < roster->count; i++)
	{
		const struct LOAD_RosterEntry *entry = &roster->entries[i];
		if (entry->baseID == baseID && (identity == NULL ? entry->custom == NULL :
		    entry->custom != NULL && strcmp(entry->custom->identity, identity) == 0)) { return i; }
	}
	return -1;
}

static void TestRetailRoster(void)
{
	CTR_TEST_SECTION("retail roster availability and field prediction");
	const s16 humans[] = {0, 7, 12, 12};
	memcpy(data.characterIDs, humans, sizeof(humans));
	struct LOAD_Roster roster = {0};
	PrepareRoster(&roster, len(humans), true, false, IsUnlocked);
	CTR_TEST_CHECK_EQ(roster.count, 13, "duplicate human selections exclude only one retail candidate");
	CTR_TEST_CHECK(FindEntry(&roster, 0, NULL) < 0 && FindEntry(&roster, 12, NULL) < 0,
	               "human characters are unavailable to bots");
	CTR_TEST_CHECK(FindEntry(&roster, 9, NULL) >= 0, "Random All permits locked retail characters");
	int allBots = roster.count;
	PrepareRoster(&roster, len(humans), true, true, IsUnlocked);
	CTR_TEST_CHECK_EQ(roster.count, 6, "locked humans do not reduce the unlocked pool");
	CTR_TEST_CHECK(FindEntry(&roster, 9, NULL) < 0 && FindEntry(&roster, 1, NULL) >= 0,
	               "Random Unlocked filters only locked characters");
	int unlockedBots = roster.count;
	CTR_TEST_CHECK_EQ(RaceField_ConfiguredRacerCount(ARCADE_MODE, 0, 4, true, 16, unlockedBots), 10,
	                  "the unlocked field includes four humans and six bots");
	CTR_TEST_CHECK_EQ(RaceField_ConfiguredRacerCount(ARCADE_MODE, 0, 4, true, 16, allBots), 16,
	                  "the full roster fills the configured field");
	CTR_TEST_CHECK_EQ(RaceField_ConfiguredRacerCount(ARCADE_MODE, 0, 4, false, 16, allBots), 4,
	                  "retail four-player races remain bot-free");
	PrepareRoster(&roster, 2, true, true, IsUnlocked);
	CTR_TEST_CHECK_EQ(RaceField_ConfiguredRacerCount(ADVENTURE_MODE, 0, 2, true, 16, roster.count), 8,
	                  "the available pool also limits Adventure fields");
	CTR_TEST_CHECK_EQ(RaceField_ConfiguredRacerCount(ADVENTURE_MODE, 0, 2, false, 16, roster.count), 6,
	                  "the retail two-player cap remains unchanged");
	PrepareRoster(&roster, 0, true, true, IsUnlocked);
	CTR_TEST_CHECK_EQ(roster.count, 8, "all unlocked characters are available without humans");
	CTR_TEST_CHECK_EQ(RaceField_ConfiguredRacerCount(ARCADE_MODE, 0, 1, true, 16, 0), 1,
	                  "a player is retained when the pool supplies no bots");
	LOAD_RosterRelease(&roster);
}

static void TestCustomRoster(void)
{
	CTR_TEST_SECTION("shared active roster and identity-aware random pools");
	memset(sdata->customCharacters, 0, sizeof(sdata->customCharacters));
	data.MetaDataCharacters[POLAR].name_Debug = "polar";
	data.MetaDataCharacters[PAPU_PAPU].name_Debug = "papu";
	s_characterCount = len(s_characters);
	for (size_t i = 0; i < s_characterCount; i++)
	{
		snprintf(s_characters[i].identity, sizeof(s_characters[i].identity), "custom-%u", (unsigned)i);
		strcpy(s_characters[i].base, "papu");
		strcpy(s_characters[i].models[NATIVE_CHARACTER_MODEL_HI], "model.ctr");
		strcpy(s_characters[i].directory, "voices");
		s_characters[i].active = true;
	}
	strcpy(s_characters[0].base, "invalid");
	const struct NativeCharacterMetadata *active[len(s_characters) - 1];
	CTR_TEST_CHECK_EQ(CustomCharacter_PrepareAvailableCount(), len(active), "invalid bases are skipped from the active roster");
	for (size_t i = 0; i < len(active); i++) { active[i] = CustomCharacter_AvailableEntry((int)i); }
	CTR_TEST_CHECK(active[0] == &s_characters[1] && active[len(active) - 1] == &s_characters[len(active)],
	               "menu and opponents share every valid active entry, without a capacity");
	struct LOAD_Roster roster = {0};
	PrepareRoster(&roster, 0, true, true, IsUnlocked);
	CTR_TEST_CHECK_EQ(roster.count, 8 + len(active), "all active customs are unlocked even with a locked retail base");
	CTR_TEST_CHECK(FindEntry(&roster, PAPU_PAPU, NULL) < 0 && FindEntry(&roster, PAPU_PAPU, active[0]->identity) >= 0,
	               "custom unlock eligibility does not inherit the base's locked state");
	data.characterIDs[0] = PAPU_PAPU;
	CustomCharacter_Select(0, active[0]);
	data.characterIDs[1] = POLAR;
	data.characterIDs[2] = PAPU_PAPU;
	CustomCharacter_Select(2, active[0]);
	PrepareRoster(&roster, 3, true, false, IsUnlocked);
	CTR_TEST_CHECK_EQ(roster.count, GAME_CHARACTER_COUNT - 1 + len(active) - 1,
	                  "duplicate human customs exclude one identity, not their retail base");
	CTR_TEST_CHECK(FindEntry(&roster, PAPU_PAPU, NULL) >= 0 && FindEntry(&roster, PAPU_PAPU, active[0]->identity) < 0 &&
	               FindEntry(&roster, PAPU_PAPU, active[1]->identity) >= 0,
	               "retail bases and different customs sharing a base coexist in the pool");
	PrepareRoster(&roster, 3, true, true, IsUnlocked);
	CTR_TEST_CHECK_EQ(roster.count, 7 + len(active) - 1, "Random Unlocked excludes human customs by identity too");
	CTR_TEST_CHECK_EQ(RaceField_ConfiguredRacerCount(ARCADE_MODE, 0, 3, true, 16, roster.count), 16,
	                  "field prediction includes custom opponents instead of shrinking to the retail pool");

	CTR_TEST_SECTION("assignment, cup retention and stale opponent cleanup");
	CustomCharacter_BackupSelections();
	int index = FindEntry(&roster, PAPU_PAPU, active[1]->identity);
	LOAD_RosterSelectDriver(&roster.entries[index], 3);
	CTR_TEST_CHECK(CustomCharacter_IsSelected(3) &&
	               strcmp(sdata->customCharacters[3].modelPaths[NATIVE_CHARACTER_MODEL_HI], "model.ctr") == 0,
	               "assigning an AI prepares its identity and complete resource snapshot");
	int before = roster.count;
	CTR_TEST_CHECK(LOAD_RosterRetainDriver(&roster, 3) && roster.count == before - 1,
	               "later cup rounds retain the exact opponent and consume its candidate");
	CTR_TEST_CHECK(!LOAD_RosterRetainDriver(&roster, 3), "a retained custom cannot be selected again for another bot");
	CustomCharacter_RestoreSelections();
	CTR_TEST_CHECK(!CustomCharacter_IsSelected(3) && CustomCharacter_IsSelected(0) && CustomCharacter_IsSelected(2),
	               "returning to selection restores the backed-up human choices instead of AI assignments");
	PrepareRoster(&roster, 3, false, false, IsUnlocked);
	CTR_TEST_CHECK_EQ(roster.count, GAME_CHARACTER_COUNT - 1, "Vanilla never adds custom opponents");
	for (int i = 0; i < roster.count; i++)
	{
		CTR_TEST_CHECK(roster.entries[i].custom == NULL, "every Vanilla candidate is retail");
	}
	LOAD_RosterSelectDriver(&roster.entries[0], 3);
	CTR_TEST_CHECK(!CustomCharacter_IsSelected(3),
	               "retail reassignment clears custom resources");
	CustomCharacter_Select(3, active[1]);
	CustomCharacter_Select(len(sdata->customCharacters) - 1, active[2]);
	LOAD_RosterFinalize(3, 0);
	CTR_TEST_CHECK(!CustomCharacter_IsSelected(3) && sdata->customCharacters[len(sdata->customCharacters) - 1].identity[0] == '\0' &&
	               CustomCharacter_IsSelected(0) && sdata->loadedRaceFieldSize == 0,
	               "managed rosters discard stale custom opponents and reset the configured field without clearing humans");

	CTR_TEST_SECTION("roster finalization commits the admitted field once");
	struct CustomCharacterSelection saved = sdata->customCharacters[0];
	for (int driver = 3; driver < (int)len(sdata->customCharacters); driver++)
	{
		data.characterIDs[driver] = PAPU_PAPU;
		CustomCharacter_Select(driver, active[1]);
	}
	LOAD_RosterFinalize(3, 6);
	CTR_TEST_CHECK(sdata->loadedRaceFieldSize == 6 && CustomCharacter_IsSelected(3) && CustomCharacter_IsSelected(5),
	               "admitted opponents retain their custom resources in the published field");
	CTR_TEST_CHECK(!CustomCharacter_IsSelected(6) && !CustomCharacter_IsSelected(len(sdata->customCharacters) - 1),
	               "opponents excluded by the model queue are pruned using the final field, not the requested count");
	CTR_TEST_CHECK(memcmp(&saved, &sdata->customCharacters[0], sizeof(saved)) == 0,
	               "finalization leaves human resource snapshots unchanged");
	LOAD_RosterFinalize(3, 3);
	CTR_TEST_CHECK(sdata->loadedRaceFieldSize == 3 && !CustomCharacter_IsSelected(3) && CustomCharacter_IsSelected(2),
	               "a configured human-only field clears all former AI selections");
	LOAD_RosterFinalize(2, 0);
	CTR_TEST_CHECK(sdata->loadedRaceFieldSize == 0 && CustomCharacter_IsSelected(0) && !CustomCharacter_IsSelected(2),
	               "unconfigured modes preserve their explicit human count, including co-op hub slots");
	LOAD_RosterRelease(&roster);
}

static void TestSkinRoster(void)
{
	CTR_TEST_SECTION("skins join their parent's family");
	memset(sdata->customCharacters, 0, sizeof(sdata->customCharacters));
	struct NativeCharacterMetadata *polarSkin = &s_characters[2], *customSkin = &s_characters[3];
	struct NativeCharacterMetadata *chained = &s_characters[4], *parent = &s_characters[1];
	struct NativeCharacterMetadata *secondPolarSkin = &s_characters[5];
	strcpy(polarSkin->skinOf, "polar");
	strcpy(customSkin->skinOf, parent->identity);
	strcpy(chained->skinOf, customSkin->identity);
	strcpy(secondPolarSkin->skinOf, "polar");
	int active = CustomCharacter_PrepareAvailableCount();
	struct LOAD_Roster roster = {0};
	PrepareRoster(&roster, 0, true, false, IsUnlocked);
	CTR_TEST_CHECK_EQ(roster.count, GAME_CHARACTER_COUNT + active - 3, "skins are not families of their own");
	CTR_TEST_CHECK_EQ(CustomCharacter_RosterCount(), roster.count, "the roster count counts families");
	CTR_TEST_CHECK(FindEntry(&roster, PAPU_PAPU, chained->identity) >= 0, "a skin of a skin is standalone");
	int polar = FindEntry(&roster, POLAR, NULL);
	CTR_TEST_CHECK(polar >= 0 && LOAD_RosterMemberCount(&roster.entries[polar]) == 3, "a retail family lists its skins");
	struct LOAD_RosterEntry member = LOAD_RosterMember(&roster.entries[polar], 1);
	CTR_TEST_CHECK(member.custom == polarSkin && member.baseID == PAPU_PAPU, "a skin member keeps its own base");
	member = LOAD_RosterMember(&roster.entries[polar], 0);
	CTR_TEST_CHECK(member.custom == NULL && member.baseID == POLAR, "member 0 is the parent");
	CTR_TEST_CHECK(LOAD_RosterMember(&roster.entries[polar], 1).custom == polarSkin &&
	               LOAD_RosterMember(&roster.entries[polar], 2).custom == secondPolarSkin &&
	               CustomCharacter_FamilySkin(POLAR, 2) == NULL,
	               "family members follow the parent in active library order");
	int custom = FindEntry(&roster, PAPU_PAPU, parent->identity);
	CTR_TEST_CHECK(custom >= 0 && LOAD_RosterMember(&roster.entries[custom], 1).custom == customSkin,
	               "a custom family lists its skin");

	data.characterIDs[0] = PAPU_PAPU;
	CustomCharacter_Select(0, polarSkin);
	PrepareRoster(&roster, 1, true, false, IsUnlocked);
	CTR_TEST_CHECK(FindEntry(&roster, POLAR, NULL) < 0 && FindEntry(&roster, PAPU_PAPU, NULL) >= 0,
	               "a human's skin excludes its family, not its compatibility base");
	PrepareRoster(&roster, 1, true, true, IsUnlocked);
	CTR_TEST_CHECK(FindEntry(&roster, POLAR, NULL) < 0, "Random Unlocked also excludes the family");
	data.characterIDs[3] = PAPU_PAPU;
	CustomCharacter_Select(3, customSkin);
	struct CustomCharacterSelection retained = sdata->customCharacters[3];
	int before = roster.count;
	CTR_TEST_CHECK(LOAD_RosterRetainDriver(&roster, 3) && roster.count == before - 1 &&
	               FindEntry(&roster, PAPU_PAPU, parent->identity) < 0,
	               "a retained skin consumes its family");
	CTR_TEST_CHECK(memcmp(&retained, &sdata->customCharacters[3], sizeof(retained)) == 0 &&
	               strcmp(sdata->customCharacters[3].identity, customSkin->identity) == 0 && data.characterIDs[3] == PAPU_PAPU,
	               "cup retention preserves the exact skin and its resource snapshot");

	PrepareRoster(&roster, 1, false, false, IsUnlocked);
	CTR_TEST_CHECK(FindEntry(&roster, POLAR, NULL) < 0 && roster.count == GAME_CHARACTER_COUNT - 1,
	               "the retail-only pool excludes the human's whole family even with skins installed");
	for (int i = 0; i < roster.count; i++)
	{
		CTR_TEST_CHECK(roster.entries[i].custom == NULL, "the predetermined pool contains only retail candidates");
	}
	struct GameTracker tracker = {0};
	sdata->gGT = &tracker;
	g_config.botSelectionMode = BOT_SELECTION_PREDETERMINED;
	s_randomCalls = 0;
	CustomCharacter_Select(1, customSkin);
	int selected = LOAD_SelectRaceBots(1, 5, 0);
	CTR_TEST_CHECK(selected == 5 && s_randomCalls == 0,
	               "predetermined selection fills the field without drawing random family members");
	for (int driver = 1; driver < selected; driver++)
	{
		CTR_TEST_CHECK(!CustomCharacter_IsSelected(driver) && data.characterIDs[driver] == driver - 1,
		               "predetermined selection assigns retail racers in roster order and clears stale skins");
	}
	CTR_TEST_CHECK(strcmp(sdata->customCharacters[0].identity, polarSkin->identity) == 0,
	               "predetermined opponents do not change the human's selected skin");
	CTR_TEST_SECTION("AI-only cup roster includes slot zero across rounds");
	g_config.botSelectionMode = BOT_SELECTION_RANDOM_ALL;
	tracker.gameMode1 = ARCADE_MODE;
	tracker.gameMode2 = CUP_ANY_KIND;
	sdata->raceOpponents.seed = 27;
	sdata->raceOpponents.slots[0].overall = 90;
	selected = LOAD_SelectRaceBots(0, 6, 0);
	LOAD_RosterFinalize(0, selected);
	CTR_TEST_CHECK(!sdata->raceOpponents.seed && !sdata->raceOpponents.slots[0].overall,
	               "the opening round clears previous event profiles even with the same roster");
	s16 identities[6];
	struct CustomCharacterSelection selections[6];
	for (int i = 0; i < 6; i++)
	{
		identities[i] = data.characterIDs[i];
		selections[i] = sdata->customCharacters[i];
	}
	CTR_TEST_CHECK_EQ(selected, 6, "zero human slots still populate the requested field");
	sdata->raceOpponents.seed = 91;
	sdata->raceOpponents.slots[0].overall = 89;
	tracker.cup.trackIndex = 1;
	s_randomCalls = 0;
	CTR_TEST_CHECK_EQ(LOAD_SelectRaceBots(0, 6, selected), 6, "the next cup round retains the full AI field");
	for (int i = 0; i < 6; i++)
	{
		CTR_TEST_CHECK(data.characterIDs[i] == identities[i] && !memcmp(&selections[i], &sdata->customCharacters[i], sizeof(selections[i])),
		               "cup points keep their exact racer and skin, including slot zero");
	}
	CTR_TEST_CHECK_EQ(s_randomCalls, 0, "advancing a spectator cup does not reroll its roster");
	LOAD_RosterFinalize(0, selected);
	CTR_TEST_CHECK(sdata->raceOpponents.seed == 91 && sdata->raceOpponents.slots[0].overall == 89,
	               "a later Cup round retains the spectator field and its skills");
	g_config.botSelectionMode = BOT_SELECTION_PREDETERMINED;
	LOAD_RosterFinalize(1, 5);
	CTR_TEST_CHECK_EQ(sdata->raceOpponents.seed, 91, "fixed character selection retains Cup skills too");
	tracker.gameMode2 = 0;
	LOAD_RosterFinalize(1, 5);
	CTR_TEST_CHECK(!sdata->raceOpponents.seed && !sdata->raceOpponents.slots[0].overall,
	               "Arcade clears Cup profiles even with an old track index");
	g_config.botSelectionMode = BOT_SELECTION_RANDOM_ALL;
	sdata->gGT = NULL;

	parent->active = false;
	CustomCharacter_PrepareAvailableCount();
	CTR_TEST_CHECK(!CustomCharacter_IsSkin(customSkin), "a skin of an inactive parent is standalone");
	parent->active = true;
	polarSkin->skinOf[0] = customSkin->skinOf[0] = chained->skinOf[0] = secondPolarSkin->skinOf[0] = '\0';
	LOAD_RosterRelease(&roster);
}

static void TestLeagueGrid(void)
{
	CTR_TEST_SECTION("Persistent family identity and League isolation");
	static char *names[] = {"RETAIL"};
	static struct GameTracker race;
	static struct Driver drivers[16];
	sdata->gGT = &race;
	sdata->lngStrings = names;
	memset(sdata->customCharacters, 0, sizeof(sdata->customCharacters));
	RacerProfiles_Name(&s_leagueBook, 0, "FIRST");
	RacerProfiles_Name(&s_leagueBook, 1, "SECOND");
	strcpy(s_characters[3].skinOf, s_characters[1].identity);
	s_characters[4].active = false;
	static u32 paint[4] = {0x00814915};
	data.ptrColor[5] = paint;
	strcpy(s_characters[1].name,"TEST KART");
	strcpy(s_characters[1].mapColor,"A5301C");
	if (!LeagueSession_Open(777)) { CtrTest_Bail("league setup"); }
	LeagueState *league = s_leagueBook.league;
	int first = League_Find(league,s_characters[1].identity);
	CTR_TEST_CHECK(LeagueSession_Color(first) == 0xa5301c && LeagueSession_Color(0) == 0x154981 &&
	               LeagueSession_Color(League_Human(0)) == 0xffbf54 && LeagueSession_Color(LEAGUE_GUEST) == 0xc2cde2,
	               "League reads custom and stock minimap colours plus unassigned profile defaults");
	strcpy(s_characters[1].mapColor,"08B8CE");
	const RacerResult use = {.characterKey=s_characters[1].identity,.characterTitle="TEST",.trackKey="#2",.trackTitle="TEST",.complete=true};
	if (!RacerProfiles_AddResult(&s_leagueBook.profiles[0],&use)) { CtrTest_Bail("player colour"); }
	CTR_TEST_CHECK(LeagueSession_Open(777) && LeagueSession_Color(first) == 0x08b8ce &&
	               LeagueSession_Color(League_Human(0)) == 0x08b8ce && s_saves == 1,
	               "palette edits and a player's favourite update without rewriting a league");
	struct LOAD_RosterEntry sample[12] = {0};
	for (int i = 0; i < 12; i++)
	{
		sample[i].baseID = i;
		league->opponents[i].rating = i < 4 ? 1750 : i < 8 ? 1350 : 1000;
	}
	struct LOAD_Roster drawPool = {.entries=sample, .count=12};
	LeagueSession_Match(&drawPool, 2, 4);
	CTR_TEST_CHECK(sample[0].baseID == 4 && sample[1].baseID == 5 && sample[2].baseID == 6 && sample[3].baseID == 3,
	               "unranked players start with nearby candidates and a wildcard");
	s_leagueBook.profiles[0].stats.leagueRating = 1000;
	LeagueSession_Match(&drawPool, 2, 4);
	CTR_TEST_CHECK(sample[0].baseID == 8 && sample[3].baseID == 3, "matchmaking follows a rated local player");
	s_leagueBook.profiles[0].stats.leagueRating = RACER_UNRANKED;
	CTR_TEST_CHECK(first >= 0 && League_Find(league,s_characters[3].identity) == -1, "a skin never generates a separate opponent");
	CTR_TEST_CHECK_EQ(LeagueSession_Baseline(), DIFFICULTY_ULTRA_HARD, "start on Ultra Hard");
	if (first < 0) { CtrTest_Bail("missing standalone racer"); }
	LeagueOpponent original = league->opponents[first];
	s_characters[4].active = true;
	CTR_TEST_CHECK(LeagueSession_Open(888) && League_Find(league,s_characters[4].identity) >= 0 &&
	               !memcmp(&original,&league->opponents[first],sizeof(original)), "adding a new driver preserves existing careers");
	CTR_TEST_CHECK(LeagueSession_Open(999) && s_saves == 2 && league->data.seed == 777, "returning to the menu does not reroll or rewrite the league");
	race.gameMode1 = ARCADE_MODE;
	race.numLaps = 3;
	race.numPlyrCurrGame = 2;
	for (int i = 0; i < 16; i++)
	{
		race.drivers[i] = &drivers[i];
		drivers[i].driverRank = i;
		drivers[i].driverID = i;
		drivers[i].lapIndex = 3;
		drivers[i].drivingAI.enabled = i >= 2;
		data.characterIDs[i] = i;
	}
	data.characterIDs[2] = PAPU_PAPU;
	CustomCharacter_Select(2, &s_characters[3]);
	LeagueSession_Grid(&race);
	CTR_TEST_CHECK(!drivers[2].drivingAI.style.enabled && !LeagueSession_Finish(&race), "an existing league leaves Arcade input and results alone");
	const LeagueOpponent unchanged = league->opponents[first];
	const uint32_t nextSeed = LeagueSession_DrawSeed();
	CTR_TEST_CHECK(!LeagueSession_SaveBaseline(DIFFICULTY_COUNT) && s_saves == 2, "reject an invalid baseline before saving");
	s_rejectSave = true;
	CTR_TEST_CHECK(!LeagueSession_SaveBaseline(DIFFICULTY_NORMAL) && LeagueSession_Baseline() == DIFFICULTY_ULTRA_HARD,
	               "failed baseline writes keep the previous level");
	s_rejectSave = false;
	CTR_TEST_CHECK(LeagueSession_SaveBaseline(DIFFICULTY_EASY) && LeagueSession_Baseline() == DIFFICULTY_EASY &&
	               LeagueSession_DrawSeed() == nextSeed && !memcmp(&unchanged, &league->opponents[first], sizeof(unchanged)),
	               "setting difficulty never rerolls a career or advances the draw");
	race.leagueRace = true;
	LeagueSession_Grid(&race);
	const VehAIRaceProfile easy = sdata->raceOpponents.slots[2];
	CTR_TEST_CHECK(!sdata->raceOpponents.seed && !sdata->raceOpponents.slots[1].raceSeed && easy.seed == unchanged.seed &&
	               easy.raceSeed == drivers[2].drivingAI.personaSeed && !easy.entryChance && !drivers[2].drivingAI.abilities.powerslide &&
	               !drivers[2].drivingAI.style.shortcutIntent && !LeagueSession_SaveBaseline(DIFFICULTY_HARD),
	               "only admitted AI receive the career snapshot and the level is locked for the heat");
	LeagueSession_Grid(&race);
	CTR_TEST_CHECK(!memcmp(&easy, &sdata->raceOpponents.slots[2], sizeof(easy)), "a League restart keeps the same form and decisions");
	CTR_TEST_CHECK(!drivers[1].drivingAI.style.enabled && drivers[2].drivingAI.style.enabled && drivers[15].drivingAI.abilitiesReady,
	               "all AI slots get profiles and neither player does");
	s_seats[1] = RACER_GUEST;
	CTR_TEST_CHECK(!LeagueSession_Finish(&race) && !league->data.rounds, "changed seat cannot collect another player's result");
	s_seats[1] = 1;
	LeagueSession_Grid(&race);
	const uint32_t draw = LeagueSession_DrawSeed();
	CTR_TEST_CHECK(LeagueSession_Finish(&race) && !LeagueSession_Finish(&race), "one official result per grid");
	CTR_TEST_CHECK(LeagueSession_DrawSeed() != draw, "each completed round changes the next draw across restarts");
	CTR_TEST_CHECK(league->data.rounds == 1 && league->data.lastOrder[2] == first &&
	               league->opponents[first].stats.starts == 1 && league->opponents[first].rival == League_Human(1),
	               "a skin credits its parent and remembers its nearest rival");
	CTR_TEST_CHECK(League_Rating(&s_leagueBook, League_Human(0)) > LEAGUE_INITIAL_RATING && league->data.humans[1].starts == 1,
	               "both saved local players participate in ratings");
	CTR_TEST_CHECK(league->otherCount == league->data.count - 14 && League_Valid(&s_leagueBook),
	               "split screen leaves only non-grid AI in the other heats");
	uint16_t background = league->otherOrder[0];
	LeagueOpponent paused = league->opponents[background];
	const LeagueOpponent developed = league->opponents[first];
	const LeagueCareer history = *League_Career(league, first);
	CTR_TEST_CHECK(LeagueSession_SaveBaseline(DIFFICULTY_ULTRA_HARD) && league->data.rounds == 1 &&
	               !memcmp(&developed, &league->opponents[first], sizeof(developed)) &&
	               !memcmp(&history, League_Career(league, first), sizeof(history)) &&
	               !memcmp(&paused, &league->opponents[background], sizeof(paused)),
	               "the next level preserves live and simulated training, history and rivals");
	LeagueSession_Grid(&race);
	const VehAIRaceProfile expert = sdata->raceOpponents.slots[2];
	CTR_TEST_CHECK(expert.seed == easy.seed && expert.entryChance >= 80 && expert.precision >= 94 &&
	               drivers[2].drivingAI.style.risk == developed.risk && drivers[2].drivingAI.style.flair == developed.flair,
	               "same career uses the expert gates together with its newly developed personality");
	CTR_TEST_CHECK_EQ(drivers[2].drivingAI.style.rivalSlot, 2, "rival ID resolves to the current seat at the next grid");
	drivers[0].lapIndex = drivers[1].lapIndex = 0;
	CTR_TEST_CHECK(!LeagueSession_Finish(&race), "an abandoned round is not classified");
	race.numPlyrCurrGame = 1;
	race.spectatorRace = true;
	drivers[0].drivingAI.enabled = drivers[1].drivingAI.enabled = true;
	drivers[0].lapIndex = drivers[1].lapIndex = 3;
	race.trialFieldSeed = 99;
	LeagueSession_Grid(&race);
	CTR_TEST_CHECK(!drivers[0].drivingAI.style.enabled && !LeagueSession_Finish(&race), "benchmark never joins a league");
	CTR_TEST_CHECK(!memcmp(&paused,&league->opponents[background],sizeof(paused)) && league->data.rounds == 1,
	               "abandoned events and time trials cannot advance off-screen opponents");
	race.trialFieldSeed = 0;
	g_config.botSelectionMode = BOT_SELECTION_PREDETERMINED;
	CTR_TEST_CHECK_EQ(LOAD_SelectRaceBots(0,16,0), 16, "full spectator field");
	LeagueSession_Grid(&race);
	CTR_TEST_CHECK(drivers[0].drivingAI.style.enabled && LeagueSession_Finish(&race) &&
	               league->data.humans[0].starts == 1, "spectator grid rates slot zero without crediting a viewer");
	CTR_TEST_CHECK(league->otherCount == league->data.count - 16 && league->opponents[background].stats.starts == 2 &&
	               League_Valid(&s_leagueBook), "spectator races advance the rest of the AI field exactly once");
	CTR_TEST_CHECK(LeagueSession_Open(999) && League_Rating(&s_leagueBook,LeagueSession_Member(0)) >=
	               League_Rating(&s_leagueBook,LeagueSession_Member(1)), "standings sorted on return");
	race.gameMode2 |= CUP_ANY_KIND;
	LeagueSession_Grid(&race);
	LeagueSession_Hit(15,0);
	LeagueSession_Hit(15,0);
	LeagueSession_Hit(0,15);
	drivers[0].timeElapsedInRace = 100800;
	drivers[15].timeElapsedInRace = 102400;
	drivers[15].lapIndex = 2;
	if (!LeagueSession_Finish(&race)) { CtrTest_Bail("spectator Cup finish"); }
	const int firstID = league->data.lastOrder[0], lastID = league->data.lastOrder[15];
	const LeagueCareer *winner = League_Career(league,lastID);
	if (!winner) { CtrTest_Bail("upper seat career"); }
	CTR_TEST_CHECK(winner->rivals[0].member == firstID && winner->rivals[0].hits == 3,
	               "hits in both directions across all sixteen seats can outweigh finishing proximity");
	const LeagueTrack *track = &league->archive.tracks[0];
	CTR_TEST_CHECK(League_TrackRecord(track,firstID)->bestTime == 100800 && !League_TrackRecord(track,lastID)->bestTime,
	               "only finished laps set a real personal best");
	int savesBefore = s_saves;
	LeagueSession_Cup(&race,15,"CUP");
	LeagueSession_Cup(&race,15,"CUP");
	CTR_TEST_CHECK(winner->titles == 1 && !strcmp(winner->lastCup,"CUP") && s_saves == savesBefore+1 &&
	               League_Valid(&s_leagueBook), "the official standing saves just one title for its actual seat");
	drivers[15].lapIndex = 3;
	LeagueSession_Grid(&race);
	CTR_TEST_CHECK_EQ(drivers[15].drivingAI.style.rivalSlot,1,"a remembered attacker is a preferred target in the next race");

	CTR_TEST_SECTION("Season roster and Finals grid eligibility");
	int entrants[SEASON_CAP];
	for (int i=0;i<LeagueSession_Total();i++) { entrants[i]=LeagueSession_Member(i); }
	LeagueCircuit course={.key="#0",.title="TEST CIRCUIT"};
	LeagueSeason *season=league->season=Season_Create(&s_leagueBook,&course,1,entrants,LeagueSession_Total());
	if (!season) { CtrTest_Bail("season roster"); }
	race.leagueRace=LEAGUE_SCHEDULED;
	race.gameMode2=0;
	struct LOAD_Roster preview;
	// A guest reserves a family too. Restoring just P2 must compact the
	// driver slots while keeping P1's character out of the entire draw.
	s_seats[1]=RACER_GUEST;
	data.characterIDs[0]=POLAR;
	CustomCharacter_Select(0,NULL);
	data.characterIDs[1]=PAPU_PAPU;
	CustomCharacter_Select(1,&s_characters[3]);
	CTR_TEST_CHECK(LeagueSession_Capture(&season->lineup,2) && season->lineup.seats[1].family==first &&
	               season->lineup.seats[1].member==LEAGUE_GUEST && Season_Reserved(season,first) &&
	               Season_Reserved(season,League_Find(league,"#6")) && League_Valid(&s_leagueBook),
	               "a local character and a guest skin each reserve their career family");
	LeaguePreview field, repeat;
	const struct RngDeadCoedState rngBefore=sdata->advRng;
	const struct CustomCharacterSelection savedSeat=sdata->customCharacters[1];
	const uint32_t roundsBefore=league->data.rounds;
	bool previewOK=LeagueSession_Preview(3,&field) && field.count==16 && field.humans==2 &&
	               field.seats[0].member==League_Human(0) && field.seats[1].member==LEAGUE_GUEST &&
	               !strcmp(field.seats[1].key,s_characters[3].identity);
	CTR_TEST_CHECK(previewOK && LeagueSession_Preview(3,&repeat) && !memcmp(&field,&repeat,sizeof(field)) &&
	               !memcmp(&rngBefore,&sdata->advRng,sizeof(rngBefore)) && league->data.rounds==roundsBefore &&
	               !memcmp(&savedSeat,&sdata->customCharacters[1],sizeof(savedSeat)) && !LeagueSession_Preview(4,&repeat),
	               "preview is repeatable without changing the draw, profiles, driver selections or race RNG");
	if (!previewOK) { CtrTest_Bail("missing preview"); }
	bool match=LOAD_SelectRaceBots(2,16,0)==field.count;
	for (int i=2;i<field.count;i++)
	{
		const SeasonSeat *seat=&field.seats[i];
		struct CharacterReference ref=LeagueSession_Character(seat);
		match &= !Season_Reserved(season,seat->member) && seat->family==seat->member &&
		         ref.baseID==data.characterIDs[i] && (ref.identity ?
		         !strcmp(ref.identity,sdata->customCharacters[i].identity) : !CustomCharacter_IsSelected(i));
	}
	CTR_TEST_CHECK(match,"previewed opponents and skins match every loader slot in a split-screen heat");
	// Give the confirmed local an opponent whose longer memory points back
	// at the player. Neither the guest nor the player's reserved AI can pair.
	LeagueCareer *localCareer=&league->archive.careers[RACER_MAX_PROFILES-1];
	LeagueCareer *aiCareer=&league->archive.careers[RACER_MAX_PROFILES+field.seats[2].member];
	const LeagueCareer localBefore=*localCareer, aiBefore=*aiCareer;
	localCareer->rivals[0]=(LeagueRival){.heat=58,.member=field.seats[2].member,.ahead=1,.behind=2};
	aiCareer->rivals[0]=(LeagueRival){.heat=62,.member=League_Human(0),.ahead=4,.behind=3,.hits=5};
	bool duelOK=LeagueSession_Preview(3,&repeat) && repeat.duelCount && repeat.duels[0].left==0 &&
	            repeat.duels[0].right==2 && repeat.duels[0].ahead==3 && repeat.duels[0].behind==4 && repeat.duels[0].hits==5;
	for (int k=1;k<repeat.duelCount;k++)
	{
		const LeaguePreviewDuel *pair=&repeat.duels[k];
		duelOK &= !(pair->left==0 && pair->right==2) && pair->left!=1 && pair->right!=1;
	}
	*localCareer=localBefore;
	*aiCareer=aiBefore;
	CTR_TEST_CHECK(duelOK,"show a shared rivalry once with the local's head-to-head record facing the right way");
	CTR_TEST_CHECK(LeagueSession_Preview(2,&repeat) && repeat.humans==1 && repeat.seats[0].member==LEAGUE_GUEST &&
	               LeagueSession_Preview(0,&repeat) && !repeat.humans && repeat.count==16,
	               "one guest can sit in the first slot or everyone can watch");
	CTR_TEST_CHECK(LeagueSession_SeatDrivers(2) && !strcmp(sdata->customCharacters[0].identity,s_characters[3].identity) &&
	               data.characterIDs[0]==PAPU_PAPU,"an attending guest keeps their exact custom skin on controller one");
	SeasonLineup duplicate;
	CTR_TEST_CHECK(!LeagueSession_Capture(&duplicate,2),"two players cannot register the same family");
	s_characters[3].active=false;
	CTR_TEST_CHECK(!LeagueSession_SeatDrivers(3) && CustomCharacter_IsSelected(0) && LeagueSession_SeatDrivers(1) &&
	               !CustomCharacter_IsSelected(0) && data.characterIDs[0]==POLAR,
	               "a missing skin cannot silently substitute another driver or block a different seat");
	s_characters[3].active=true;
	struct LOAD_RosterEntry limited[]={{.baseID=POLAR},{.custom=&s_characters[1],.baseID=PAPU_PAPU},{.baseID=PAPU_PAPU}};
	struct LOAD_Roster restricted={.entries=limited,.count=3};
	LeagueSession_Match(&restricted,0,16);
	CTR_TEST_CHECK(restricted.count==1 && !restricted.entries[0].custom && restricted.entries[0].baseID==PAPU_PAPU,
	               "spectator draw excludes both families and retains the custom compatibility base");
	s_characters[1].active=false;
	if (!LeagueSession_Open(999)) { CtrTest_Bail("disabled family"); }
	struct LOAD_RosterEntry orphan={.custom=&s_characters[3],.baseID=PAPU_PAPU};
	struct LOAD_Roster orphanPool={.entries=&orphan,.count=1};
	LeagueSession_Match(&orphanPool,0,16);
	CTR_TEST_CHECK(!orphanPool.count && !LeagueSession_SeatDrivers(2),"disabling a parent cannot release its selected skin to AI");
	s_characters[1].active=true;
	season->lineup=(SeasonLineup){0};
	if (!LeagueSession_Open(999)) { CtrTest_Bail("re-enabled family"); }
	s_seats[1]=1;
	PrepareRoster(&preview,0,true,false,IsUnlocked);
	LeagueSession_Match(&preview,0,16);
	CTR_TEST_CHECK_EQ(preview.count,16,"mixed spectator preview admits a full qualifying grid");
	bool same=LOAD_SelectRaceBots(0,16,0)==16;
	for (int i=0;i<16;i++) { same &= LOAD_RosterRetainDriver(&preview,i); }
	CTR_TEST_CHECK(same && !preview.count,"loader shuffle keeps the same predicted qualifying families");
	LOAD_RosterRelease(&preview);
	const LeagueRound event={.scheduled=true,.trackKey="#0",.trackTitle="TEST CIRCUIT",.laps=3};
	LeagueFinish members[16]={0};
	// Give the rotating fixture a head start over the inactive bench.
	// Equal turns at the front alone no longer guarantee a Finals seat.
	for (int i=0;i<16;i++)
	{
		members[i].member=i?i-1:League_Human(0);
		members[i].slot=i;
		season->ladder[RACER_MAX_PROFILES+members[i].member].rating=1700;
	}
	for (int i=0;i<SEASON_CUT;i++)
	{
		LeagueFinish front=members[0];
		memmove(members,members+1,15*sizeof(*members));
		members[15]=front;
		if (!League_Score(&s_leagueBook,members,16,&event)) { CtrTest_Bail("season seeding"); }
	}
	race.leagueRace=LEAGUE_SCHEDULED;
	race.spectatorRace=false;
	race.gameMode2=0;
	race.numPlyrCurrGame=1;
	drivers[0].drivingAI.enabled=false;
	data.characterIDs[0]=0;
	CustomCharacter_Select(0,NULL);
	CTR_TEST_CHECK(LeagueSession_IsFinal(1) && LeagueSession_MixedField(2) && !LeagueSession_MixedField(1),
	               "local players on different sides of the cut cannot share a title grid");
	CTR_TEST_CHECK(LeagueSession_Capture(&season->lineup,1) && LeagueSession_Preview(0,&field) &&
	               field.count==14 && LOAD_SelectRaceBots(0,16,0)==field.count,
	               "watching a Finals grid holds out the human and the reserved family");
	season->lineup=(SeasonLineup){0};
	CTR_TEST_CHECK_EQ(LOAD_SelectRaceBots(1,16,0),16,"unbound v5 fixture retains its original finalists");
	static SeasonStanding ranks[SEASON_CAP];
	static int oldRank[SEASON_CAP], newRank[SEASON_CAP], oldRating[SEASON_CAP];
	int priorCount=Season_Standings(season,-1,-1,ranks);
	for (int i=0;i<priorCount;i++)
	{
		const int id=ranks[i].id;
		oldRank[RACER_MAX_PROFILES+id]=i+1;
		oldRating[RACER_MAX_PROFILES+id]=League_Rating(&s_leagueBook,id);
	}
	// Finish out of controller order in the first title heat. The placing
	// shown on the recap must still point to the right profile and skin.
	drivers[0].driverRank=1;
	drivers[1].driverRank=0;
	drivers[1].timeElapsedInRace=100600;
	LeagueSession_Grid(&race);
	for (int j=0;j<3;j++) { LeagueSession_Hit(0,1); }
	bool finalOK=LeagueSession_Finish(&race);
	drivers[0].driverRank=0;
	drivers[1].driverRank=1;
	int newCount=Season_Standings(season,-1,-1,ranks);
	for (int i=0;i<newCount;i++) { newRank[RACER_MAX_PROFILES+ranks[i].id]=i+1; }
	LeagueResultHeat result={0};
	bool statsOK=LeagueSession_HasResults(league) && LeagueSession_Results(&s_leagueBook,0,&result) &&
	    result.rows[1].pad==1 && result.field.seats[1].member==League_Human(0) &&
	    result.rows[1].earned==20 && result.rows[1].points==20 && result.rows[1].clock==100800;
	bool rivalry=false;
	for (int i=0;i<result.field.duelCount;i++)
	{
		const LeaguePreviewDuel *d=&result.field.duels[i];
		if (d->left==0 && d->right==1 && d->hitsThisRace==3 && d->closeThisRace==1) { rivalry=true; }
	}
	CTR_TEST_CHECK(rivalry,"a finish inside one second and hits are counted only for this event");
	int entries=0;
	for (int h=0;h<=League_HeatCount(league);h++)
	{
		if (!LeagueSession_Results(&s_leagueBook,h,&result)) { statsOK=false; break; }
		LeagueHeat other=League_HeatAt(league,h-1);
		for (int i=0;i<result.field.count;i++)
		{
			const int id=result.field.seats[i].member;
			const int index=RACER_MAX_PROFILES+id;
			const LeagueResultRow *r=&result.rows[i];
			statsOK &= id==(h ? league->otherOrder[other.start+i] : league->data.lastOrder[i]) &&
			           r->previous==oldRank[index] && r->rank==newRank[index] &&
			           r->rating==League_Rating(&s_leagueBook,id) && r->rating-r->delta==oldRating[index] &&
			           r->earned==(Season_Finalist(season,id) ? Season_Points(i+1) : 0) && (h ? !r->pad : true);
			entries++;
		}
	}
	CTR_TEST_CHECK(statsOK && entries==(int)(league->data.lastCount+league->otherCount) &&
	               !LeagueSession_Results(&s_leagueBook,League_HeatCount(league)+1,&result) &&
	               !LeagueSession_Finish(&race) && LeagueSession_HasResults(league),
	               "every live and background change matches global ranks, awarded points and rating exchange");
	for (int i=0;i<16;i++) { finalOK &= Season_Finalist(season,league->data.lastOrder[i]); }
	CTR_TEST_CHECK(finalOK && season->info.completed==17 && !season->info.otherFinal && League_Valid(&s_leagueBook),
	               "the live grid consists of all 16 finalists and advances one leg");
	s_seats[0]=1;
	// With only 26 AI families installed, 15 are locked into the title
	// heat. The remaining 11 can race the second local player.
	s_characterCount=12;
	CTR_TEST_CHECK_EQ(LOAD_SelectRaceBots(1,16,0),12,"small fields never borrow finalists to fill placement slots");
	s_characterCount=len(s_characters);
	CTR_TEST_CHECK_EQ(LOAD_SelectRaceBots(1,16,0),16,"non-qualifier receives a full placement race");
	LeagueSession_Grid(&race);
	bool placementOK=LeagueSession_Finish(&race);
	CTR_TEST_CHECK(LeagueSession_Results(&s_leagueBook,1,&result) && result.field.count==15 &&
	               result.rows[0].rank<=16 && result.rows[0].earned==25 &&
	               LeagueSession_Results(&s_leagueBook,0,&result) && result.rows[0].rank>16 &&
	               !result.rows[0].earned && !result.rows[0].points,
	               "the simulated title heat and live placement heat use their own correct tables");
	for (int i=0;i<16;i++) { placementOK &= !Season_Finalist(season,league->data.lastOrder[i]); }
	CTR_TEST_CHECK(placementOK && season->info.otherFinal==15 && League_HeatAt(league,0).count==15 &&
	               Season_Row(season,League_Human(0))->places[17]==0 && League_Valid(&s_leagueBook),
	               "separate title heat leaves an absent qualified player unscored");
	CTR_TEST_SECTION("Auto End classifies a League driver in last place exactly once");
	const unsigned completed = season->info.completed;
	g_config.autoEndRaceWhenOthersFinish = true;
	drivers[0].lapIndex = 2;
	drivers[0].driverRank = 15;
	drivers[0].timeElapsedInRace = 44000;
	for (int i = 1; i < 16; i++)
	{
		drivers[i].driverRank = i - 1;
		drivers[i].lapIndex = race.numLaps;
		drivers[i].actionsFlagSet |= ACTION_RACE_FINISHED;
	}
	LeagueSession_Grid(&race);
	CTR_TEST_CHECK(!LeagueSession_Finish(&race) && season->info.completed == completed, "leaving without classification does not score");
	drivers[0].actionsFlagSet |= ACTION_RACE_FINISHED;
	race.gameMode1 |= END_OF_RACE;
	drivers[4].lapIndex = 2;
	LeagueSession_Grid(&race);
	CTR_TEST_CHECK(!LeagueSession_Finish(&race) && season->info.completed == completed, "a forced skip with unfinished opponents does not score");
	drivers[4].lapIndex = race.numLaps;
	LeagueSession_Grid(&race);
	CTR_TEST_CHECK(LeagueSession_Finish(&race) && season->info.completed == completed + 1 &&
	               !LeagueSession_Finish(&race) && league->data.lastOrder[15] == League_Human(1) &&
	               LeagueSession_Results(&s_leagueBook, 0, &result) && !result.rows[15].clock && League_Valid(&s_leagueBook),
	               "all 15 opponents finished, so a classified last place advances one round");
	for (int i = 0; i < 16; i++)
	{
		drivers[i].driverRank = i;
		drivers[i].lapIndex = race.numLaps;
		drivers[i].actionsFlagSet &= ~ACTION_RACE_FINISHED;
	}
	race.gameMode1 &= ~END_OF_RACE;
	g_config.autoEndRaceWhenOthersFinish = false;
	const SeasonHeader before=season->info;
	race.leagueRace=LEAGUE_EXHIBITION;
	LeagueSession_Grid(&race);
	CTR_TEST_CHECK(LeagueSession_Finish(&race) && season->info.completed==before.completed &&
	               season->info.lastRound==before.lastRound && !season->info.otherFinal && League_Valid(&s_leagueBook) &&
	               !LeagueSession_HasResults(league),
	               "a rated exhibition cannot advance the calendar or retain the prior title heat boundary");
	RacerProfiles_Free(&s_leagueBook);
}

int main(void)
{
	TestRetailRoster();
	TestCustomRoster();
	TestSkinRoster();
	TestLeagueGrid();
	return CtrTest_Summary();
}
