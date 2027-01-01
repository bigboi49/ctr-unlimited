#include <common.h>
#include "LeagueSession.h"
#include <game/LOAD/LOAD_Roster.h>
#include <game/Vehicle/VehAI.h>
#include <game/Vehicle/VehAIRoad.h>
#include <platform/config/native_config.h>
#include <game/Vehicle/VehItemOptions.h>
#include <spectator_race.h>
#include <text/content_text.h>
#include <level_info.h>
#include <platform/custom-tracks/native_track_registry.h>
#include <limits.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

typedef struct
{
	int id, rating;
} LeagueStanding;

static LeagueStanding s_standings[LEAGUE_MAX_AI + RACER_MAX_PROFILES];
static int s_total;
static LeagueEntry s_activeAI[LEAGUE_MAX_AI];
static int s_activeCount;
static char s_names[LEAGUE_MAX_AI][64];
// Presentation follows the same parent and palette as each minimap dot.
// Refresh when opening the menu, with no per-frame package lookups.
static uint32_t s_colors[LEAGUE_MAX_AI], s_profileColors[RACER_MAX_PROFILES];
static int s_engines[LEAGUE_MAX_AI];

uint32_t LeagueSession_Paint(int base, const struct NativeCharacterMetadata *custom)
{
	u32 rgb;
	if (custom && CustomCharacter_GetMapColor(custom,&rgb)) { return rgb; }
	enum { FIRST_KART_COLOR = 5 };
	if ((unsigned)base < GAME_CHARACTER_COUNT && data.ptrColor[base + FIRST_KART_COLOR])
	{
		return Character_ColorToRgb(ColorCode_Load(data.ptrColor[base + FIRST_KART_COLOR]));
	}
	return 0xffbf54;
}

uint32_t LeagueSession_Color(int member)
{
	if (member < 0 && member >= -RACER_MAX_PROFILES) { return s_profileColors[-1-member]; }
	return (unsigned)member < LEAGUE_MAX_AI && s_names[member][0] ? s_colors[member] : 0xc2cde2;
}

const char *LeagueSession_EngineName(int member)
{
	if (member < 0) { return member == LEAGUE_GUEST ? "GUEST" : "LOCAL PLAYER"; }
	if (member >= LEAGUE_MAX_AI || !s_names[member][0]) { return "INACTIVE"; }
	switch (s_engines[member])
	{
	case BALANCED: return "BALANCED";
	case ACCEL: return "ACCELERATION";
	case SPEED: return "SPEED";
	case TURN: return "TURNING";
	default: return "CUSTOM";
	}
}

static uint32_t LeagueSession_ProfileColor(const RacerProfile *p, const LeagueState *state)
{
	// The usage table is already sorted by starts with stable ties.
	if (p->characters.count)
	{
		const RacerUsage *best = p->characters.rows;
		const int id = League_Find(state,best->key);
		if (id >= 0 && s_names[id][0]) { return s_colors[id]; }
		const struct NativeCharacterMetadata *skin = NativeCharacterLibrary_Find(best->key);
		if (skin) { return LeagueSession_Paint(CustomCharacter_GetBaseID(skin->base),skin); }
	}
	return 0xffbf54;
}
static struct
{
	bool active, cupPending;
	uint8_t hits[RACE_FIELD_CONFIG_MAX_RACERS][RACE_FIELD_CONFIG_MAX_RACERS];
	SeasonSeat seats[RACE_FIELD_CONFIG_MAX_RACERS];
	int count, level;
	uint32_t round, raceSeed;
} s_grid;

static int LeagueSession_Compare(const void *lhs, const void *rhs)
{
	const LeagueStanding *a = lhs, *b = rhs;
	if (a->rating != b->rating) { return a->rating < b->rating ? 1 : -1; }
	return a->id - b->id;
}

static const char *LeagueSession_Key(const struct LOAD_RosterEntry *entry, char key[24])
{
	if (entry->custom) { return entry->custom->identity; }
	snprintf(key, 24, "#%d", entry->baseID);
	return key;
}

// Disabling a custom parent promotes installed skins to standalone
// entries. Keep the season reservation even during that temporary change.
static bool LeagueSession_HeldSkin(const LeagueState *state, const struct NativeCharacterMetadata *entry)
{
	if (!entry || !state->season || !entry->skinOf[0]) { return false; }
	const SeasonLineup *lineup=&state->season->lineup;
	for (unsigned i=0;i<lineup->count;i++)
	{
		const SeasonSeat *seat=&lineup->seats[i];
		if (!strcmp(entry->skinOf,state->opponents[seat->family].key) || !strcmp(entry->identity,seat->key)) { return true; }
	}
	return false;
}

// Only refresh at menu entry. All saved records survive a disabled package.
// Read the same class table as VehBirth_SetConstsForClass. No live
// Driver is allocated or overwritten, even for a future mixed class.
static LeagueEntry LeagueSession_Engine(int engine)
{
	LeagueEntry traits = {0};
	if ((unsigned)engine >= NUM_CLASSES) { return traits; }
	for (int i = 0; i < len(data.metaPhys); i++)
	{
		const struct MetaPhys *row = &data.metaPhys[i];
		switch (row->offset)
		{
		case SPEED_CLASS_STAT_OFFSET: traits.speed = row->value[engine] - row->value[BALANCED]; break;
		case TURN_RATE_OFFSET: traits.turning = row->value[engine] - row->value[BALANCED]; break;
		case TURN_DECREASE_RATE_OFFSET: traits.turnLoss = row->value[engine] - row->value[BALANCED]; break;
		case ACCEL_CLASS_STAT_OFFSET: traits.acceleration = row->value[engine] - row->value[BALANCED]; break;
		}
	}
	return traits;
}

// A skin takes the same seat and career as its parent.
// Preserve presentation at the time of the result. Only fill missing
// metadata when an older save first meets the installed roster.
static void LeagueSession_Honours(LeagueState *state)
{
	for (uint32_t i=0;i<state->hall.count;i++)
	{
		SeasonHonour *r=&state->hall.entries[i];
		for (uint32_t j=0;j<(r->count?r->count:1);j++)
		{
			SeasonMedal *m=&r->podium[j];
			int id=m->seat.member;
			if (id>=0 && !s_names[id][0]) { continue; }
			if (!m->name[0]) { ContentText_Copy(m->name,sizeof(m->name),LeagueSession_Name(id)); }
			if (!m->paint && m->seat.family>=0)
			{
				const struct NativeCharacterMetadata *skin=NativeCharacterLibrary_Find(m->seat.key);
				m->paint=skin ? LeagueSession_Paint(CustomCharacter_GetBaseID(skin->base),skin) : s_colors[m->seat.family];
			}
		}
	}
}

bool LeagueSession_Open(uint32_t seed)
{
	RacerBook *book = RacerSession_LeagueBook();
	if (!book) { return false; }
	// Returning to HQ after an abandoned race also retires its grid.
	if (!GAME_TRACKER || !GAME_TRACKER->leagueRace) { s_grid.active = false; }
	struct LOAD_Roster roster;
	LOAD_RosterPrepareAvailable(&roster, 0, true, false, NULL);
	if (!roster.count) { LOAD_RosterRelease(&roster); return false; }
	bool fresh = !book->league;
	if (fresh)
	{
		book->league = calloc(1, sizeof(LeagueState));
		if (!book->league) { LOAD_RosterRelease(&roster); return false; }
		book->league->data.seed = seed ? seed : 1;
		book->league->data.baseline = DIFFICULTY_ULTRA_HARD;
	}
	LeagueState *state = book->league;
	uint32_t before = state->data.count;
	LeagueEntry engines[NUM_CLASSES];
	for (int i = 0; i < NUM_CLASSES; i++) { engines[i] = LeagueSession_Engine(i); }
	s_total = s_activeCount = 0;
	memset(s_names, 0, sizeof(s_names));
	bool ok = true;
	for (int i = 0; i < roster.count; ++i)
	{
		const struct LOAD_RosterEntry *entry = &roster.entries[i];
		char key[24];
		int id = League_Register(state, LeagueSession_Key(entry, key));
		if (id < 0 || s_activeCount >= LEAGUE_MAX_AI) { ok = false; break; }
		const int engine = entry->custom ? CustomCharacter_GetEngine(entry->custom) : GAME_CHARACTER_METADATA[entry->baseID].engineID;
		s_colors[id] = LeagueSession_Paint(entry->baseID,entry->custom);
		s_engines[id] = engine;
		if (!LeagueSession_HeldSkin(state,entry->custom))
		{
			s_activeAI[s_activeCount] = engines[(unsigned)engine < NUM_CLASSES ? engine : BALANCED];
			s_activeAI[s_activeCount++].id = (uint16_t)id;
		}
		const char *label = entry->custom ? entry->custom->name :
		                    GAME_LANGUAGE_STRINGS[GAME_CHARACTER_METADATA[entry->baseID].name_LNG_long];
		ContentText_Copy(s_names[id], sizeof(s_names[id]), label);
		s_standings[s_total++] = (LeagueStanding){id, League_Rating(book, id)};
	}
	LOAD_RosterRelease(&roster);
	if (!ok || (state->data.count != before && !RacerSession_SaveLeague(false)))
	{
		state->data.count = before;
		if (fresh) { free(state->opponents); free(state); book->league = NULL; }
		s_total = s_activeCount = 0;
		return false;
	}
	for (int i = 0; i < (int)book->count; i++)
	{
		s_profileColors[i] = LeagueSession_ProfileColor(&book->profiles[i],state);
		int id = League_Human(i);
		if (state->season)
		{
			const SeasonLineup *lineup=&state->season->lineup;
			for (unsigned j=0;j<lineup->count;j++)
			{
				const SeasonSeat *seat=&lineup->seats[j];
				if (seat->member==id && s_names[seat->family][0])
				{
					const struct NativeCharacterMetadata *skin=NativeCharacterLibrary_Find(seat->key);
					s_profileColors[i]=skin ? LeagueSession_Paint(CustomCharacter_GetBaseID(skin->base),skin) : s_colors[seat->family];
				}
			}
		}
		s_standings[s_total++] = (LeagueStanding){id, League_Rating(book, id)};
	}
	LeagueSession_Honours(state);
	qsort(s_standings, s_total, sizeof(s_standings[0]), LeagueSession_Compare);
	return true;
}

int LeagueSession_Total(void) { return s_total; }
int LeagueSession_Member(int row) { return row >= 0 && row < s_total ? s_standings[row].id : LEAGUE_GUEST; }

const char *LeagueSession_Name(int member)
{
	if (member == LEAGUE_GUEST) { return "GUEST"; }
	if (member >= 0) { return member < LEAGUE_MAX_AI && s_names[member][0] ? s_names[member] : "INACTIVE"; }
	const RacerProfile *p = RacerSession_Get(-1-member);
	return p ? p->stats.name : "PLAYER";
}

int LeagueSession_Baseline(void)
{
	const RacerBook *book = RacerSession_LeagueBook();
	return book && book->league ? (int)book->league->data.baseline : DIFFICULTY_ULTRA_HARD;
}

// The lineup screen has already staged its candidate season in the book.
// Commit both choices in a single revision, even if the level is unchanged.
bool LeagueSession_SaveBaseline(enum DifficultyLevel difficulty)
{
	RacerBook *book = RacerSession_LeagueBook();
	if (!book || !book->league || s_grid.active || (unsigned)difficulty >= DIFFICULTY_COUNT) { return false; }
	LeagueHeader *header = &book->league->data;
	const uint32_t previous = header->baseline;
	header->baseline = difficulty;
	if (RacerSession_SaveLeague(false)) { return true; }
	header->baseline = previous;
	return false;
}

// A fresh launch can start with the same title-screen RNG every time.
// Advance only on a classified result, keeping retries reproducible.
uint32_t LeagueSession_DrawSeed(void)
{
	const RacerBook *book = RacerSession_LeagueBook();
	if (!book || !book->league) { return 0; }
	const LeagueHeader *h = &book->league->data;
	return h->seed ^ ((h->rounds + 1) * 0x9e3779b9u);
}

// Qualification locks the title seats for all four Finals events.
static bool LeagueSession_TitleField(const LeagueSeason *s, const int *players, int humans)
{
	return s && s->info.completed>=SEASON_CUT && (!humans || Season_Finalist(s,players[0]));
}

bool LeagueSession_IsFinal(int humans)
{
	const RacerBook *book = RacerSession_LeagueBook();
	const LeagueSeason *s = book && book->league ? book->league->season : NULL;
	const int first=League_Human(RacerSession_Player(0));
	return LeagueSession_TitleField(s,&first,humans);
}

bool LeagueSession_MixedField(int humans)
{
	const RacerBook *book = RacerSession_LeagueBook();
	const LeagueSeason *s = book && book->league ? book->league->season : NULL;
	if (!s || s->info.completed<SEASON_CUT) { return false; }
	const bool final = LeagueSession_IsFinal(humans);
	for (int i=1;i<humans;i++)
	{
		if (Season_Finalist(s,League_Human(RacerSession_Player(i)))!=final) { return true; }
	}
	return false;
}

static void LeagueSession_Qualify(const LeagueState *state, struct LOAD_Roster *pool, const int *players, int humans, int wanted)
{
	LeagueEntry field[LEAGUE_MAX_AI];
	uint16_t order[LEAGUE_MAX_AI];
	int count=0;
	for (int i=0;i<pool->count && count<LEAGUE_MAX_AI;i++)
	{
		char key[24];
		const int id=League_Find(state,LeagueSession_Key(&pool->entries[i],key));
		if (id<0 || Season_Reserved(state->season,id) || LeagueSession_HeldSkin(state,pool->entries[i].custom)) { continue; }
		order[count]=id;
		field[count]=(LeagueEntry){.id=id};
		pool->entries[count++]=pool->entries[i];
	}
	if (count<=wanted) { pool->count=count; return; }
	League_QualifyingGrid(state,field,count,players,humans,wanted);
	// Keep the loader's randomized starting order, never seed order.
	bool selected[LEAGUE_MAX_AI]={false};
	for (int i=0;i<wanted;i++) { selected[field[i].id]=true; }
	int n=0;
	for (int i=0;i<count;i++)
	{
		if (selected[order[i]]) { pool->entries[n++]=pool->entries[i]; }
	}
	pool->count=n;
}

static void LeagueSession_Group(const LeagueState *state, struct LOAD_Roster *pool, const int *players, int humans, int wanted)
{
	const LeagueSeason *s = state->season;
	if (!s || s->info.completed>=SEASON_ROUNDS) { pool->count=0; return; }
	if (s->info.completed<SEASON_CUT)
	{
		LeagueSession_Qualify(state,pool,players,humans,wanted);
		return;
	}
	const bool title = LeagueSession_TitleField(s,players,humans);
	int me = humans ? players[0] : LEAGUE_GUEST;
	int anchor = Season_Group(s,me);
	if (anchor==SEASON_CAP) { anchor=humans ? (int)s->info.rows/SEASON_FINALISTS : 0; }
	if (!title && anchor==0) { anchor=1; }

	// Keep a small sorted prefix of the nearest eligible opponents. Ties
	// within a seed group follow the loader's private shuffle.
	struct LOAD_RosterEntry picks[RACE_FIELD_CONFIG_MAX_RACERS];
	int cost[RACE_FIELD_CONFIG_MAX_RACERS], count=0;
	if (wanted>RACE_FIELD_CONFIG_MAX_RACERS) { wanted=RACE_FIELD_CONFIG_MAX_RACERS; }
	for (int i=0;i<pool->count;i++)
	{
		char key[24];
		const int id = League_Find(state,LeagueSession_Key(&pool->entries[i],key));
		if (id<0 || Season_Reserved(s,id) || LeagueSession_HeldSkin(state,pool->entries[i].custom) ||
		    Season_Finalist(s,id)!=title) { continue; }
		int distance = abs(Season_Group(s,id)-anchor);
		int j=count;
		while (j && distance<cost[j-1])
		{
			if (j<wanted) { cost[j]=cost[j-1]; picks[j]=picks[j-1]; }
			--j;
		}
		if (j<wanted)
		{
			cost[j]=distance;
			picks[j]=pool->entries[i];
			if (count<wanted) { ++count; }
		}
	}
	if (count) { memcpy(pool->entries,picks,count*sizeof(*picks)); }
	pool->count=count;
}

// The loader already shuffled unique families. Draw near the local players
// from random groups of three. Reserve every fourth seat for a wider draw.
void LeagueSession_Match(struct LOAD_Roster *available, int humans, int wanted)
{
	const RacerBook *book = RacerSession_LeagueBook();
	if (!book || !book->league || wanted < 1) { return; }
	if (GAME_TRACKER && GAME_TRACKER->leagueRace==LEAGUE_SCHEDULED)
	{
		if ((unsigned)humans>SEASON_LOCALS) { available->count=0; return; }
		int local[SEASON_LOCALS];
		for (int i=0;i<humans;i++) { local[i]=League_Human(RacerSession_Player(i)); }
		LeagueSession_Group(book->league,available,local,humans,wanted);
		return;
	}
	if (!humans) { return; }
	int target = 0, players = 0;
	for (int i = 0; i < humans; ++i)
	{
		int rating = League_CareerRating(book, League_Human(RacerSession_Player(i)));
		if (rating >= 0) { target += rating; players++; }
	}
	target = players ? target/players : LEAGUE_INITIAL_RATING;
	for (int i = 0; i < wanted && i < available->count; ++i)
	{
		if (i % 4 == 3) { continue; }
		int best = i, cost = INT_MAX;
		for (int k = 0; k < 3 && i + k * wanted < available->count; k++)
		{
			int j = i + k * wanted;
			char key[24];
			int id = League_Find(book->league, LeagueSession_Key(&available->entries[j], key));
			if (id < 0) { continue; }
			const LeagueOpponent *other = &book->league->opponents[id];
			int score = abs(other->rating - target) + (other->stats.starts ? 65 : 0);
			if (score < cost) { cost = score; best = j; }
		}
		struct LOAD_RosterEntry swap = available->entries[i];
		available->entries[i] = available->entries[best];
		available->entries[best] = swap;
	}
}

static int LeagueSession_FamilyID(const LeagueState *state, int family)
{
	if (family == CUSTOM_CHARACTER_FAMILY_NONE) { return LEAGUE_GUEST; }
	struct LOAD_RosterEntry entry = {.baseID = (s16)family, .custom = CustomCharacter_FamilyParent(family)};
	char key[24];
	return League_Find(state, LeagueSession_Key(&entry, key));
}

static int LeagueSession_Resolve(const LeagueState *state, int slot)
{
	return LeagueSession_FamilyID(state,CustomCharacter_DriverFamily(slot));
}

static void LeagueSession_ReadSeat(const LeagueState *state, SeasonSeat *seat, int slot)
{
	seat->member=League_Human(RacerSession_Player(slot));
	seat->family=LeagueSession_Resolve(state,slot);
	if (CustomCharacter_IsSelected(slot))
	{
		snprintf(seat->key,sizeof(seat->key),"%s",sdata->customCharacters[slot].identity);
	}
	else { snprintf(seat->key,sizeof(seat->key),"#%d",data.characterIDs[slot]); }
}

bool LeagueSession_Capture(SeasonLineup *lineup, int count)
{
	const LeagueState *state=RacerSession_LeagueBook()->league;
	if ((unsigned)count>SEASON_LOCALS) { return false; }
	*lineup=(SeasonLineup){.locked=1,.count=count};
	for (int i=0;i<count;i++)
	{
		SeasonSeat *a=&lineup->seats[i];
		LeagueSession_ReadSeat(state,a,i);
		if ((unsigned)a->family>=state->data.count) { return false; }
		for (int j=0;j<i;j++)
		{
			const SeasonSeat *b=&lineup->seats[j];
			if (a->family==b->family || (a->member!=LEAGUE_GUEST && a->member==b->member)) { return false; }
		}
	}
	return true;
}

// Decode all choices before touching any driver. A missing package must not
// silently load the compatibility kart, or another skin of the same family.
static bool LeagueSession_Decode(const LeagueState *state, const SeasonSeat *seat, struct LOAD_RosterEntry *entry)
{
	const struct NativeCharacterMetadata *custom=NativeCharacterLibrary_Find(seat->key);
	if (custom)
	{
		if (!CustomCharacter_IsActive(custom)) { return false; }
		entry->custom=custom;
		entry->baseID=CustomCharacter_GetBaseID(custom->base);
	}
	else
	{
		entry->custom=NULL;
		entry->baseID=-1;
		for (int i=0;i<GAME_CHARACTER_COUNT;i++)
		{
			char key[24];
			snprintf(key,sizeof(key),"#%d",i);
			if (!strcmp(seat->key,key)) { entry->baseID=i; break; }
		}
	}
	return entry->baseID>=0 && LeagueSession_FamilyID(state,CustomCharacter_Family(entry->baseID,entry->custom))==seat->family;
}

struct CharacterReference LeagueSession_Character(const SeasonSeat *seat)
{
	struct LOAD_RosterEntry entry;
	if (!LeagueSession_Decode(RacerSession_LeagueBook()->league,seat,&entry))
	{
		return (struct CharacterReference){.baseID=-1};
	}
	return (struct CharacterReference){entry.baseID,entry.custom ? seat->key : NULL};
}

bool LeagueSession_SeatDrivers(unsigned mask)
{
	const LeagueState *state=RacerSession_LeagueBook()->league;
	const SeasonLineup *lineup=&state->season->lineup;
	struct LOAD_RosterEntry entries[SEASON_LOCALS];
	int count=0;
	if (!lineup->locked || (mask>>lineup->count)) { return false; }
	for (unsigned i=0;i<lineup->count;i++)
	{
		if ((mask&(1u<<i)) && !LeagueSession_Decode(state,&lineup->seats[i],&entries[count++])) { return false; }
	}
	for (int i=0;i<count;i++) { LOAD_RosterSelectDriver(&entries[i],i); }
	return true;
}

// Use the same seeded family shuffle and skin rolls for the map and the
// actual load. No global race RNG, controller assignments or driver writes.
static void LeagueSession_DrawBots(const LeagueState *state, const SeasonSeat *locals, int humans,
                                   int wanted, struct LOAD_Roster *bots)
{
	int players[SEASON_LOCALS];
	for (int i=0;i<humans;i++) { players[i]=locals[i].member; }
	LOAD_RosterPrepareAvailable(bots,0,true,false,NULL);
	// Preserve the original shuffled pool: remove attending families before
	// shuffling except for the title draw. Group filters *all* reservations.
	if (!LeagueSession_TitleField(state->season,players,humans) && humans)
	{
		int kept=0;
		for (int i=0;i<bots->count;i++)
		{
			char key[24];
			const char *identity=LeagueSession_Key(&bots->entries[i],key);
			bool present=false;
			for (int j=0;j<humans;j++)
			{
				const int id=locals[j].family;
				if ((unsigned)id<state->data.count && !strcmp(identity,state->opponents[id].key)) { present=true; break; }
			}
			if (!present) { bots->entries[kept++]=bots->entries[i]; }
		}
		bots->count=kept;
	}
	const uint32_t seed=LeagueSession_DrawSeed();
	struct RngDeadCoedState rng={seed,seed*0x85ebca6bu};
	LOAD_ShuffleRoster(bots,&rng);
	LeagueSession_Group(state,bots,players,humans,wanted);
	for (int i=0;i<bots->count;i++)
	{
		struct LOAD_RosterEntry *entry=&bots->entries[i];
		*entry=LOAD_RosterMember(entry,(uint32_t)RngDeadCoed(&rng) % (uint32_t)LOAD_RosterMemberCount(entry));
	}
}

int LeagueSession_LoadBots(int humans, int limit)
{
	const RacerBook *book=RacerSession_LeagueBook();
	if (!book || !book->league || (unsigned)humans>SEASON_LOCALS || limit<=humans || limit>SEASON_FINALISTS) { return humans; }
	SeasonSeat locals[SEASON_LOCALS];
	for (int i=0;i<humans;i++) { LeagueSession_ReadSeat(book->league,&locals[i],i); }
	struct LOAD_Roster bots;
	LeagueSession_DrawBots(book->league,locals,humans,limit-humans,&bots);
	int count=humans;
	for (int i=0;i<bots.count;i++) { LOAD_RosterSelectDriver(&bots.entries[i],count++); }
	LOAD_RosterRelease(&bots);
	return count;
}

// Only the last scheduled race needs a standings snapshot. Nothing here is
// serialized or recomputed while driving. Work with member IDs, since a
// final or a sit-out can move a local profile to a different controller.
typedef struct
{
	uint16_t rank, previous;
	LeagueRival rivals[LEAGUE_RIVALS];
} LeaguePrevious;

struct LeagueResults
{
	uint32_t season, round, capacity;
	SeasonSeat live[SEASON_FINALISTS];
	int pads[SEASON_FINALISTS], clocks[SEASON_FINALISTS];
	uint8_t hits[SEASON_FINALISTS][SEASON_FINALISTS];
	LeaguePrevious *rows; // trailing array in the same allocation
};

static const LeagueRival *LeagueSession_Record(const LeagueRival *rivals, int other)
{
	if (!rivals || other==LEAGUE_GUEST) { return NULL; }
	for (int i=0;i<LEAGUE_RIVALS;i++)
	{
		if (rivals[i].heat && rivals[i].member==other) { return &rivals[i]; }
	}
	return NULL;
}

// Rival memories can expire independently. Show each pairing once, using
// the longer record from either side, oriented to the first named racer.
static void LeagueSession_Duels(const LeagueState *state, LeaguePreview *field, const struct LeagueResults *before)
{
	for (int a=0;a<field->count;a++)
	{
		for (int b=a+1;b<field->count;b++)
		{
			const int left=field->seats[a].member, right=field->seats[b].member;
			const LeagueCareer *lc=League_Career(state,left), *rc=League_Career(state,right);
			if (left==LEAGUE_GUEST || right==LEAGUE_GUEST) { continue; }
			const LeagueRival *l=LeagueSession_Record(lc?lc->rivals:NULL,right);
			const LeagueRival *r=LeagueSession_Record(rc?rc->rivals:NULL,left);
			if (!l && !r) { continue; }
			bool flip=!l || (r && r->ahead+r->behind>l->ahead+l->behind);
			const LeagueRival *record=flip ? r : l;
			LeaguePreviewDuel pair={.left=a,.right=b,.ahead=flip?record->behind:record->ahead,
			                 .behind=flip?record->ahead:record->behind,.close=record->close,.hits=record->hits};
			unsigned heat=l && (!r || l->heat>=r->heat) ? l->heat : r->heat;
			// Local contests first, then strongest AI rivalries. Stable on ties.
			pair.heat=heat;
			pair.priority=heat+(left<0 || right<0 ? 512 : 0);
			if (before)
			{
				const LeagueRival *pl=LeagueSession_Record(before->rows[RACER_MAX_PROFILES+left].rivals,right);
				const LeagueRival *pr=LeagueSession_Record(before->rows[RACER_MAX_PROFILES+right].rivals,left);
				const LeagueRival *prior=flip ? pr : pl;
				pair.previousHeat=pl ? pl->heat : 0;
				if (pr && pr->heat>pair.previousHeat) { pair.previousHeat=pr->heat; }
				if (prior && prior->heat<=1) { prior=NULL; }
				pair.hitsThisRace=record->hits-(prior && prior->hits<=record->hits ? prior->hits : 0);
				pair.closeThisRace=record->close>(prior ? prior->close : 0);
				// Prefer an actual development to a high but fading rivalry.
				if (!pair.previousHeat || heat>pair.previousHeat) { pair.priority+=110; }
				if (pair.closeThisRace || pair.hitsThisRace) { pair.priority+=45; }
			}
			int pos=field->duelCount++;
			while (pos && field->duels[pos-1].priority<pair.priority)
			{
				field->duels[pos]=field->duels[pos-1];
				--pos;
			}
			field->duels[pos]=pair;
		}
	}
}

bool LeagueSession_Preview(unsigned mask, LeaguePreview *field)
{
	const RacerBook *book=RacerSession_LeagueBook();
	const LeagueState *state=book ? book->league : NULL;
	const LeagueSeason *s=state ? state->season : NULL;
	if (!field || !s || !s->lineup.locked || s->info.completed>=SEASON_ROUNDS || mask>>s->lineup.count) { return false; }
	*field=(LeaguePreview){0};
	for (unsigned i=0;i<s->lineup.count;i++)
	{
		if (!(mask&(1u<<i))) { continue; }
		const SeasonSeat *seat=&s->lineup.seats[i];
		if (field->humans && Season_Finalist(s,field->seats[0].member)!=Season_Finalist(s,seat->member)) { return false; }
		if (LeagueSession_Character(seat).baseID<0) { return false; }
		field->seats[field->humans++]=*seat;
	}
	struct LOAD_Roster bots;
	field->count=field->humans;
	LeagueSession_DrawBots(state,field->seats,field->humans,SEASON_FINALISTS-field->humans,&bots);
	bool ok=bots.entries!=NULL;
	for (int i=0;i<bots.count;i++)
	{
		const struct LOAD_RosterEntry *entry=&bots.entries[i];
		SeasonSeat *seat=&field->seats[field->count++];
		seat->member=seat->family=LeagueSession_FamilyID(state,CustomCharacter_Family(entry->baseID,entry->custom));
		char key[24];
		snprintf(seat->key,sizeof(seat->key),"%s",LeagueSession_Key(entry,key));
		if (seat->member<0) { ok=false; }
	}
	LOAD_RosterRelease(&bots);
	if (!ok || field->count<2) { return false; }
	LeagueSession_Duels(state,field,NULL);
	return true;
}

static bool LeagueSession_Admitted(const LeagueState *state, const SeasonSeat *current)
{
	const SeasonLineup *lineup=&state->season->lineup;
	for (unsigned i=0;i<lineup->count;i++)
	{
		const SeasonSeat *seat=&lineup->seats[i];
		if (seat->member==current->member && seat->family==current->family && !strcmp(seat->key,current->key)) { return true; }
	}
	return false;
}


static bool LeagueSession_IsRace(const struct GameTracker *game)
{
	return game->leagueRace && !game->boolDemoMode && !game->trialFieldSeed && (game->gameMode1 & ARCADE_MODE) &&
	       !(game->gameMode1 & (MAIN_MENU | GAME_CUTSCENE | TIME_TRIAL | BATTLE_MODE | ADVENTURE_MODE | RELIC_RACE | CRYSTAL_CHALLENGE));
}

// Bind only admitted drivers, after the spectator camera's slot has joined.
// No roster searches, save access or league calculations during AI frames.
void LeagueSession_Grid(struct GameTracker *game)
{
	memset(&s_grid,0,sizeof(s_grid));
	if (!LeagueSession_IsRace(game)) { return; }
	// Loading a League grid replaces any prior event, including retries.
	// A zero draw stream marks these as career profiles, never Cup entrants.
	memset(&sdata->raceOpponents, 0, sizeof(sdata->raceOpponents));
	RacerBook *book = RacerSession_LeagueBook();
	if (!book || !book->league) { return; }
	const LeagueState *state = book->league;
	int humans = SpectatorRace_Active(game) ? 0 : game->numPlyrCurrGame;
	s_grid.count = 0;
	s_grid.level = game->levelID;
	s_grid.round = state->data.rounds;
	s_grid.raceSeed = (s_grid.round + 1) * 0x9e3779b9u ^ (uint32_t)game->levelID * 0x85ebca6bu;
	for (int i = 0; i < (int)len(game->drivers) && game->drivers[i]; ++i)
	{
		SeasonSeat *seat=&s_grid.seats[s_grid.count];
		LeagueSession_ReadSeat(state,seat,i);
		int id=i<humans ? seat->member : seat->family;
		if (i >= humans && (id < 0 || !game->drivers[i]->drivingAI.enabled)) { return; }
		if (game->leagueRace==LEAGUE_SCHEDULED && state->season && state->season->lineup.locked)
		{
			if (i<humans ? !LeagueSession_Admitted(state,seat) : Season_Reserved(state->season,id)) { return; }
		}
		seat->member=id;
		s_grid.count++;
	}
	for (int i = humans; i < s_grid.count; i++)
	{
		struct Driver *driver = game->drivers[i];
		const LeagueOpponent *ai = &state->opponents[s_grid.seats[i].member];
		LeagueDrive drive = League_RaceDriver(state, s_grid.seats[i].member, s_grid.raceSeed);
		for (int j = 0; ai->rival != LEAGUE_GUEST && j < s_grid.count; ++j)
		{
			if (s_grid.seats[j].member == ai->rival) { drive.style.rivalSlot = j+1; }
		}
		sdata->raceOpponents.slots[i] = drive.profile;
		VehAI_BindProfile(driver, &drive.profile, drive.abilities, drive.style);
	}
	s_grid.active = s_grid.count >= 2;
}

// Sample the course once, using its authored navigation data. The simulation
// never allocates karts, requests models or runs a second physics world.
static LeagueRound LeagueSession_Conditions(const struct GameTracker *game)
{
	LeagueRound race = {
		.entries = s_activeAI, .count = s_activeCount, .raceSeed = s_grid.raceSeed,
		.laps = game->numLaps, .corners = 32,
	};
	// Clocks, TNT and orbs can disrupt a rival but cannot open a shortcut gate.
	const bool shots = VehRaceItems_Enabled(HELD_ITEM_MISSILE_1X) || VehRaceItems_Enabled(HELD_ITEM_MISSILE_3X) ||
	                   VehRaceItems_Enabled(HELD_ITEM_BOMB_1X) || VehRaceItems_Enabled(HELD_ITEM_BOMB_3X);
	if (shots) { race.items |= LEAGUE_SHOT; }
	if (VehRaceItems_Enabled(HELD_ITEM_POTION) || VehRaceItems_Enabled(HELD_ITEM_TNT)) { race.items |= LEAGUE_TRAP; }
	if (VehRaceItems_Enabled(HELD_ITEM_SHIELD) || VehRaceItems_Enabled(HELD_ITEM_SMOKE)) { race.items |= LEAGUE_COVER; }
	if (VehRaceItems_Enabled(HELD_ITEM_TURBO) || VehRaceItems_Enabled(HELD_ITEM_TURBO_3X) ||
	    VehRaceItems_Enabled(HELD_ITEM_WUMPA_DRIP) || VehRaceItems_Enabled(HELD_ITEM_MASK)) { race.items |= LEAGUE_BOOST; }
	if (VehRaceItems_Enabled(HELD_ITEM_WARPBALL) || VehRaceItems_Enabled(HELD_ITEM_CLOCK)) { race.items |= LEAGUE_DISRUPT; }
	race.shortcuts = VehAIRoad_ShortcutCount(game->levelID, false);
	if (race.items && VehAIRoad_ShortcutCount(game->levelID, true) > race.shortcuts)
	{
		// A potion can open a door, TNT in the same family cannot.
		if (shots) { race.gateItems |= LEAGUE_SHOT; }
		if (VehRaceItems_Enabled(HELD_ITEM_POTION)) { race.gateItems |= LEAGUE_TRAP; }
		if (VehRaceItems_Enabled(HELD_ITEM_SHIELD)) { race.gateItems |= LEAGUE_COVER; }
		if (VehRaceItems_Enabled(HELD_ITEM_MASK)) { race.gateItems |= LEAGUE_BOOST; }
	}
	if (race.shortcuts > LEAGUE_SHORTCUT_LIMIT) { race.shortcuts = LEAGUE_SHORTCUT_LIMIT; }

	const struct TrackStages *stages = VehStages_Get(game);
	const struct NavHeader *header = sdata->NavPath_ptrHeader[0];
	const struct NavFrame *path = sdata->NavPath_ptrNavFrameArray[0];
	// Staged courses make a single pass through the navigation path.
	if (VehStages_IsStaged(game)) { race.laps = 1; }
	if (!header || !path || header->numPoints < 2) { return race; }
	int heading = 0, distance = 0;
	bool onRamp = false;
	for (int i = 0; i < header->numPoints; ++i)
	{
		const struct NavFrame *frame = &path[i];
		bool ramp = (frame->flags & VEH_AI_NAV_JUMP) || (frame->specialBits & VEH_AI_NAV_RAMP);
		if (ramp && !onRamp && race.ramps < LEAGUE_RAMP_LIMIT) { ++race.ramps; }
		onRamp = ramp;
		if (VehStages_Discontinuity(stages,i) || frame->distToNextNavXZ <= 0) { continue; }
		const int next = (i+1) % header->numPoints;
		const int delta = abs(frame->rot[1] - path[next].rot[1]);
		heading += delta > 128 ? 256-delta : delta;
		distance += frame->distToNextNavXZ;
	}
	if (distance > 0)
	{
		// A full revolution per 100 metres is the technical end of the scale.
		enum { UNITS_PER_100M = 6250, YAW_UNITS_PER_TURN = 256 };
		const int load = (int)((int64_t)heading * 100 * UNITS_PER_100M / ((int64_t)YAW_UNITS_PER_TURN * distance));
		race.corners = load > 100 ? 100 : load;
	}
	return race;
}

// The retail quip counters are eight seats wide. This transient grid
// also covers local humans and the upper half of a sixteen-kart field.
void LeagueSession_Hit(unsigned attacker, unsigned victim)
{
	if (!s_grid.active || attacker >= (unsigned)s_grid.count || victim >= (unsigned)s_grid.count || attacker == victim) { return; }
	uint8_t *hits = &s_grid.hits[victim][attacker];
	if (*hits < UINT8_MAX) { ++*hits; }
}

void LeagueSession_Cup(struct GameTracker *game, int winner, const char *title)
{
	if (!s_grid.cupPending || !game->leagueRace || !(game->gameMode2 & CUP_ANY_KIND) ||
	    game->levelID != s_grid.level || (unsigned)winner >= (unsigned)s_grid.count) { return; }
	s_grid.cupPending = false;
	char cup[64];
	ContentText_Copy(cup,sizeof(cup),title ? title : "");
	RacerBook *book = RacerSession_LeagueBook();
	if (book && book->league && book->league->data.rounds == s_grid.round+1 &&
	    League_Champion(book,s_grid.seats[winner].member,cup)) { RacerSession_SaveLeague(true); }
}

static void LeagueSession_Ranks(const LeagueState *state, struct LeagueResults *results, bool before)
{
	SeasonStanding table[SEASON_CAP];
	int n=Season_Standings(state->season,-1,-1,table);
	for (int i=0;i<n;i++)
	{
		LeaguePrevious *entry=&results->rows[RACER_MAX_PROFILES+table[i].id];
		if (before) { entry->previous=i+1; }
		else { entry->rank=i+1; }
	}
}

static struct LeagueResults *LeagueSession_Before(const LeagueState *state, const LeagueFinish *order)
{
	if (!state->season) { return NULL; }
	unsigned n=RACER_MAX_PROFILES+state->data.count;
	struct LeagueResults *results=calloc(1,sizeof(*results)+n*sizeof(LeaguePrevious));
	if (!results) { return NULL; }
	results->rows=(LeaguePrevious *)(results+1);
	results->capacity=n;
	results->season=state->season->info.number;
	for (int i=0;i<s_grid.count;i++)
	{
		int slot=order[i].slot;
		results->live[i]=s_grid.seats[slot];
		results->clocks[i]=order[i].clock;
		for (int j=0;j<s_grid.count;j++) { results->hits[i][j]=order[i].received[order[j].slot]; }
		if (order[i].member<0) { results->pads[i]=slot+1; }
	}
	for (unsigned i=0;i<n;i++)
	{
		const LeagueCareer *c=League_Career(state,(int)i-RACER_MAX_PROFILES);
		if (c) { memcpy(results->rows[i].rivals,c->rivals,sizeof(c->rivals)); }
	}
	LeagueSession_Ranks(state,results,true);
	return results;
}

bool LeagueSession_HasResults(const LeagueState *state)
{
	const struct LeagueResults *r=state ? state->results : NULL;
	return r && state->season && state->season->info.completed && r->season==state->season->info.number &&
	       r->round==state->data.rounds && r->round==state->season->info.lastRound;
}

// Heat zero is the race on screen. Background races have no physical
// drivers, so their portrait uses the family entered by the simulator.
bool LeagueSession_Results(const RacerBook *book, int heat, LeagueResultHeat *out)
{
	const LeagueState *state=book ? book->league : NULL;
	if (!out || !LeagueSession_HasResults(state) || heat<0 || heat>League_HeatCount(state)) { return false; }
	const struct LeagueResults *r=state->results;
	const LeagueHeat group=League_HeatAt(state,heat-1);
	*out=(LeagueResultHeat){0};
	LeaguePreview *field=&out->field;
	field->count=heat ? group.count : (int)state->data.lastCount;
	for (int i=0;i<field->count;i++)
	{
		SeasonSeat *seat=&field->seats[i];
		if (heat)
		{
			seat->family=seat->member=state->otherOrder[group.start+i];
			snprintf(seat->key,sizeof(seat->key),"%s",state->opponents[seat->family].key);
		}
		else { *seat=r->live[i]; }
		const int id=seat->member;
		LeagueResultRow *row=&out->rows[i];
		row->pad=heat ? 0 : r->pads[i];
		row->clock=heat ? 0 : r->clocks[i];
		if (row->pad) { ++field->humans; }
		if (id==LEAGUE_GUEST) { continue; }
		unsigned index=RACER_MAX_PROFILES+id;
		if (index>=r->capacity) { return false; }
		const LeaguePrevious *old=&r->rows[index];
		const SeasonRow *season=Season_Row(state->season,id);
		const LeagueStats *stats=League_Stats(book,id);
		if (!season || !stats) { return false; }
		row->rank=old->rank;
		row->previous=old->previous;
		row->rating=League_Rating(book,id);
		row->delta=stats->change;
		if (state->season->info.completed>SEASON_CUT && Season_Finalist(state->season,id))
		{
			row->earned=Season_Points(season->places[state->season->info.completed-1]);
			row->points=season->points;
		}
	}
	LeagueSession_Duels(state,field,r);
	if (!heat)
	{
		// A new rivalry can replace an older memory on either side. For
		// the live race, use the actual hit counters, even after a reset.
		for (int i=0;i<field->duelCount;i++)
		{
			LeaguePreviewDuel *pair=&field->duels[i];
			int a=pair->left, b=pair->right;
			pair->hitsThisRace=r->hits[a][b]+r->hits[b][a];
		}
	}
	return true;
}

bool LeagueSession_Finish(struct GameTracker *game)
{
	if (!s_grid.active || !LeagueSession_IsRace(game) || game->levelID != s_grid.level) { return false; }
	s_grid.active = false;
	RacerBook *book = RacerSession_LeagueBook();
	if (!book || !book->league || s_grid.round != book->league->data.rounds) { return false; }
	LeagueFinish order[RACE_FIELD_CONFIG_MAX_RACERS] = {0};
	bool used[RACE_FIELD_CONFIG_MAX_RACERS] = {0};
	int crossings = 0;
	bool finished = false;
	bool localLast = false;
	for (int i = 0; i < s_grid.count; i++)
	{
		const struct Driver *d = game->drivers[i];
		if (!d || (unsigned)d->driverRank >= (unsigned)s_grid.count || used[d->driverRank]) { return false; }
		const int id = s_grid.seats[i].member;
		if (id >= 0 && !d->drivingAI.style.enabled) { return false; }
		if (id < 0 && id != League_Human(RacerSession_Player(i))) { return false; }
		used[d->driverRank] = true;
		LeagueFinish *entry = &order[d->driverRank];
		*entry = (LeagueFinish){.member=id, .hits=d->numTimesAttacking, .spinTime=d->timeSpentSpinningOut,
		                       .shortcuts=d->drivingAI.shortcutSuccesses, .attempts=d->drivingAI.shortcutAttempts, .slot=i};
		memcpy(entry->received,s_grid.hits[i],sizeof(entry->received));
		if (game->numLaps && d->lapIndex >= game->numLaps)
		{
			crossings++;
			if (d->timeElapsedInRace > 0) { entry->clock = d->timeElapsedInRace; }
			if (id < 0 || SpectatorRace_Active(game)) { finished = true; }
		}
		else if (id < 0 && d->driverRank == s_grid.count - 1 && (d->actionsFlagSet & ACTION_RACE_FINISHED))
		{
			localLast = true;
		}
	}
	// Auto End classifies the last kart without crossing the line. Require
	// the other karts' real laps so a quit or a debug skip cannot score it.
	const bool classified = localLast && crossings == s_grid.count - 1 && g_config.autoEndRaceWhenOthersFinish &&
	                        (game->gameMode1 & END_OF_RACE) && !SpectatorRace_Active(game);
	if (!finished && !classified) { return false; }
	LeagueRound race = LeagueSession_Conditions(game);
	const struct LevelInfo info = LevelInfo_Lookup(game->levelID);
	char key[24], title[64];
	snprintf(key,sizeof(key),"#%d",game->levelID);
	const char *name = LevelInfo_Title(&info,sdata->lngStrings);
	ContentText_Copy(title,sizeof(title),name ? name : key);
	race.trackKey = info.custom ? info.custom->identity : key;
	race.trackTitle = title;
	race.scheduled = game->leagueRace == LEAGUE_SCHEDULED;
	struct LeagueResults *results=race.scheduled ? LeagueSession_Before(book->league,order) : NULL;
	if (!League_Score(book,order,s_grid.count,&race)) { free(results); return false; }
	if (race.scheduled && book->league->season->info.completed==SEASON_ROUNDS) { LeagueSession_Honours(book->league); }
	if (results)
	{
		results->round=book->league->data.rounds;
		LeagueSession_Ranks(book->league,results,false);
	}
	free(book->league->results);
	book->league->results=results;
	s_grid.cupPending = (game->gameMode2 & CUP_ANY_KIND) != 0;
	return true;
}
