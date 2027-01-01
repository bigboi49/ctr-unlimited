#include "League.h"
#include <stdlib.h>
#include <string.h>

_Static_assert(SEASON_FINALISTS == RACE_FIELD_CONFIG_MAX_RACERS, "The title heat must fit the live grid");
_Static_assert(SEASON_CAP < UINT16_MAX, "Seed storage is 16-bit");

static unsigned Season_Index(int id) { return (unsigned)(id + RACER_MAX_PROFILES); }

bool Season_Reserved(const LeagueSeason *s, int id)
{
	if (!s || !s->lineup.locked || id<0) { return false; }
	for (unsigned i=0;i<s->lineup.count;i++)
	{
		if (s->lineup.seats[i].family==id) { return true; }
	}
	return false;
}

bool Season_Entered(const LeagueSeason *s, int id)
{
	if (!s || !s->lineup.locked) { return true; }
	if (id>=0) { return !Season_Reserved(s,id); }
	for (unsigned i=0;i<s->lineup.count;i++)
	{
		if (s->lineup.seats[i].member==id) { return true; }
	}
	return false;
}

const SeasonRow *Season_Row(const LeagueSeason *s, int id)
{
	if (!s || id < -RACER_MAX_PROFILES || id >= LEAGUE_MAX_AI ||
	    Season_Index(id) >= s->info.rows) { return NULL; }
	const SeasonRow *r = &s->rows[Season_Index(id)];
	return r->seed ? r : NULL;
}

int Season_Rating(const LeagueSeason *s, int id)
{
	return Season_Row(s,id) ? s->ladder[Season_Index(id)].rating : RACER_UNRANKED;
}

bool Season_AtAwards(const LeagueSeason *s)
{
	return s && s->info.completed && !(s->info.completed%SEASON_LEGS);
}

int Season_CupSeed(const LeagueSeason *s,int id)
{
	const SeasonRow *row=Season_Row(s,id);
	if (!row || !Season_AtAwards(s) || !Season_Entered(s,id)) { return 0; }
	// The Finals never reseed. Their locked seeds remain valid even
	// after a restart. Older qualifying seeds cannot be inferred.
	if (s->info.completed==SEASON_ROUNDS) { return row->seed; }
	return s->awardRound==s->info.completed ? s->openingSeed[Season_Index(id)] : 0;
}

int Season_Division(const SeasonRow *r)
{
	return r ? Season_DivisionOfSeed(r->seed) : -1;
}

int Season_DivisionOfSeed(int seed)
{
	if (seed<1) { return -1; }
	const int limits[] = {16,32,64,96,128};
	for (int i=0; i<SEASON_DIVISIONS-1; ++i)
	{
		if (seed <= limits[i]) { return i; }
	}
	return SEASON_DIVISIONS-1;
}

const char *Season_DivisionName(int division)
{
	static const char *const names[] = {"ELITE","DIAMOND","PLATINUM","GOLD","SILVER","BRONZE"};
	return (unsigned)division < SEASON_DIVISIONS ? names[division] : "GLOBAL";
}

const char *Season_CupName(int index)
{
	static const char *const names[] = {"OPENING STAGE","RIVAL STAGE","MIDSEASON","FINAL PUSH","FINALS CUP"};
	return (unsigned)index < SEASON_CUPS ? names[index] : "SEASON";
}

int Season_Points(int place)
{
	static const int awards[] = {0,25,20,16,13,11,10,9,8,7,6,5,4,3,2,1,0};
	return place >= 1 && place <= SEASON_FINALISTS ? awards[place] : 0;
}

bool Season_Finalist(const LeagueSeason *s, int id)
{
	const SeasonRow *r = Season_Row(s,id);
	return r && Season_Entered(s,id) && s->info.completed >= SEASON_CUT && r->seed <= SEASON_FINALISTS;
}

int Season_Group(const LeagueSeason *s, int id)
{
	const SeasonRow *r = Season_Row(s,id);
	return r ? (r->seed-1)/SEASON_FINALISTS : SEASON_CAP;
}

static uint32_t Season_Draw(uint32_t *seed)
{
	*seed ^= *seed << 13;
	*seed ^= *seed >> 17;
	*seed ^= *seed << 5;
	return *seed;
}

LeagueSeason *Season_Create(const RacerBook *book, LeagueCircuit *pool, int count, const int *members, int total)
{
	const LeagueState *state = book->league;
	const LeagueSeason *prev = state ? state->season : NULL;
	if (!state || !pool || count < 1 || !members || total < 2 || total > SEASON_CAP ||
	    (prev && (prev->info.completed != SEASON_ROUNDS || prev->info.number == UINT32_MAX))) { return NULL; }
	LeagueSeason *s = calloc(1,sizeof(*s));
	if (!s) { return NULL; }
	s->info.number = prev ? prev->info.number+1 : 1;
	s->info.seed = state->data.seed ^ (s->info.number * 0x9e3779b9u);
	if (!s->info.seed) { s->info.seed = 1; }
	s->info.rows = state->data.count + RACER_MAX_PROFILES;
	s->info.champion = LEAGUE_GUEST;
	s->info.previousChampion = prev ? prev->info.champion : LEAGUE_GUEST;
	// The Last Race and Other Races screens still refer to the previous
	// classification until the first start of the new season.
	s->info.otherFinal = prev ? prev->info.otherFinal : 0;
	if (prev)
	{
		for (unsigned i=0; i<prev->info.rows; ++i) { s->rows[i].titles = prev->rows[i].titles; }
	}
	for (int i=0; i<total; ++i)
	{
		int id = members[i];
		if (id < -(int)book->count || id >= (int)state->data.count || Season_Row(s,id)) { free(s); return NULL; }
		unsigned index=Season_Index(id);
		s->rows[index].seed = i+1;
		int prior=Season_Rating(prev,id);
		s->ladder[index].rating=prior<0 ? SEASON_BASE : (prior+SEASON_BASE+1)/2;
	}
	if (prev) { Season_Seed(book,s); }
	// Draw without replacement. A small installation exhausts every track
	// before reusing one, including across the boundary between two bags.
	uint32_t rng = s->info.seed;
	for (int i=0; i<SEASON_ROUNDS; ++i)
	{
		int start = i % count;
		int pick = start + Season_Draw(&rng) % (count-start);
		if (!start && i && count > 1 && !strcmp(pool[pick].key,s->info.schedule[i-1].key)) { pick = (pick+1)%count; }
		LeagueCircuit swap = pool[start];
		pool[start] = pool[pick];
		pool[pick] = swap;
		s->info.schedule[i] = pool[start];
		s->info.winners[i] = LEAGUE_GUEST;
	}
	return s;
}

typedef struct
{
	int index, rating, career, seed;
} SeasonOpening;

static int Season_CompareOpening(const void *lhs, const void *rhs)
{
	const SeasonOpening *a=lhs,*b=rhs;
	if (a->rating!=b->rating) { return b->rating-a->rating; }
	if (a->career!=b->career) { return b->career-a->career; }
	return a->seed-b->seed;
}

// Only the opening draw uses career strength to separate tied ratings.
// Later reviews break ties with wins and the previous draw order.
void Season_Seed(const RacerBook *book, LeagueSeason *s)
{
	if (!s || s->info.completed) { return; }
	SeasonOpening grid[SEASON_CAP];
	int count=0;
	for (unsigned i=0;i<s->info.rows;i++)
	{
		int id=(int)i-RACER_MAX_PROFILES;
		if (!s->rows[i].seed || !Season_Entered(s,id)) { continue; }
		int career=League_CareerRating(book,id);
		grid[count++]=(SeasonOpening){i,s->ladder[i].rating,career<0?LEAGUE_INITIAL_RATING:career,s->rows[i].seed};
	}
	qsort(grid,count,sizeof(*grid),Season_CompareOpening);
	for (int i=0;i<count;i++) { s->rows[grid[i].index].seed=i+1; }
}

static int Season_Compare(const void *lhs, const void *rhs)
{
	const SeasonStanding *a=lhs, *b=rhs;
	// Finalists occupy positions 1 to 16 even before earning a Finals point.
	if (a->tie != b->tie) { return b->tie-a->tie; }
	if (a->score != b->score) { return b->score-a->score; }
	if (a->wins != b->wins) { return b->wins-a->wins; }
	return a->seed-b->seed;
}

static int Season_Table(const LeagueSeason *s, bool locked, SeasonStanding *rows)
{
	if (!s) { return 0; }
	int count = 0;
	for (unsigned j=0; j<s->info.rows; j++)
	{
		const SeasonRow *r = &s->rows[j];
		if (!r->seed) { continue; }
		int id = (int)j - RACER_MAX_PROFILES;
		if (!Season_Entered(s,id)) { continue; }
		bool final = locked && Season_Finalist(s,id);
		int wins = r->wins;
		if (final)
		{
			wins = 0;
			for (int k=0;k<SEASON_LEGS;k++) { wins += r->places[SEASON_CUT+k]==1; }
		}
		rows[count++] = (SeasonStanding){id,final ? r->points : s->ladder[j].rating,wins,final,r->seed};
	}
	qsort(rows,count,sizeof(*rows),Season_Compare);
	return count;
}

int Season_Standings(const LeagueSeason *s, int stage, int division, SeasonStanding *rows)
{
	if (!s || stage>=SEASON_CUPS) { return 0; }
	// The final cut is permanent, including on older saves qualified by points.
	// At the cut itself, keep the qualifying rating visible in the review.
	int count=Season_Table(s,s->info.completed>=SEASON_CUT,rows);
	if (s->info.completed==SEASON_CUT && stage!=SEASON_CUPS-1)
	{
		for (int i=0;i<count && rows[i].tie;i++)
		{
			rows[i].score=Season_Rating(s,rows[i].id);
			rows[i].wins=Season_Row(s,rows[i].id)->wins;
			rows[i].tie=0;
		}
	}
	if (division<0) { return count; }
	int shown=0;
	for (int i=0;i<count;i++)
	{
		if (Season_DivisionOfSeed(i+1)==division) { rows[shown++]=rows[i]; }
	}
	return shown;
}

static void Season_Award(LeagueSeason *s, int id, int place)
{
	if (id == LEAGUE_GUEST) { return; }
	const unsigned index = Season_Index(id);
	if (index >= s->info.rows) { s->info.rows = index+1; }
	SeasonRow *r = &s->rows[index];
	if (!r->seed)
	{
		// An added package or newly participating local player joins at
		// the back. Neither a previous finish nor a Finals berth is invented.
		unsigned last = s->info.completed >= SEASON_CUT ? SEASON_FINALISTS : 0;
		for (unsigned i=0;i<s->info.rows;i++) { if (s->rows[i].seed > last) { last = s->rows[i].seed; } }
		r->seed = last+1;
	}
	unsigned round = s->info.completed;
	r->places[round] = place;
	if (round>=SEASON_CUT && Season_Finalist(s,id))
	{
		r->points += Season_Points(place);
	}
	r->wins += place==1;
}

// Reserve before a race mutates any participant. Rollover only replaces
// LeagueSeason, so a failed new lineup cannot erase or duplicate a title.
bool Season_ReserveTitle(struct LeagueState *state)
{
	SeasonHall *hall=&state->hall;
	if (hall->count>=SIZE_MAX/sizeof(*hall->entries)) { return false; }
	SeasonHonour *more=realloc(hall->entries,(hall->count+1)*sizeof(*more));
	if (!more) { return false; }
	hall->entries=more;
	return true;
}

static void Season_MedalIdentity(const RacerBook *book,SeasonMedal *medal,int id,bool current)
{
	const LeagueState *state=book->league;
	medal->seat=(SeasonSeat){.member=id,.family=-1};
	if (id>=0)
	{
		medal->seat.family=id;
		memcpy(medal->seat.key,state->opponents[id].key,sizeof(medal->seat.key));
		return;
	}
	const char *name=book->profiles[-1-id].stats.name;
	memcpy(medal->name,name,sizeof(book->profiles[0].stats.name));
	if (!current) { return; }
	const SeasonLineup *lineup=&state->season->lineup;
	for (uint32_t i=0;i<lineup->count;i++)
	{
		if (lineup->seats[i].member==id) { medal->seat=lineup->seats[i]; break; }
	}
}

static void Season_RecordTitle(RacerBook *book,const SeasonStanding *order,int count)
{
	LeagueState *state=book->league;
	LeagueSeason *s=state->season;
	const SeasonRow *winner=Season_Row(s,s->info.champion);
	SeasonHonour *record=&state->hall.entries[state->hall.count++];
	memset(record,0,sizeof(*record));
	record->number=s->info.number;
	record->titles=winner->titles;
	memcpy(record->places,winner->places,sizeof(record->places));
	for (int i=0;i<SEASON_ROUNDS;i++)
	{
		memcpy(record->tracks[i],s->info.schedule[i].title,sizeof(record->tracks[i]));
	}
	for (int i=0;i<SEASON_MEDALS && i<count && order[i].tie;i++)
	{
		SeasonMedal *medal=&record->podium[record->count++];
		Season_MedalIdentity(book,medal,order[i].id,true);
		medal->points=(uint8_t)order[i].score;
		medal->wins=(uint8_t)order[i].wins;
		medal->seed=(uint16_t)order[i].seed;
	}
}

// Earlier profiles retain only the last champion ID after rollover. A
// completed calendar still contains its full Finals order and race results.
bool Season_ImportTitles(RacerBook *book)
{
	LeagueState *state=book->league;
	const LeagueSeason *s=state->season;
	if (!s || state->hall.count) { return true; }
	if (s->info.number>1 && s->info.previousChampion!=LEAGUE_GUEST)
	{
		if (!Season_ReserveTitle(state)) { return false; }
		SeasonHonour *prior=&state->hall.entries[state->hall.count++];
		memset(prior,0,sizeof(*prior));
		prior->number=s->info.number-1;
		Season_MedalIdentity(book,&prior->podium[0],s->info.previousChampion,false);
	}
	if (s->info.completed==SEASON_ROUNDS)
	{
		SeasonStanding order[SEASON_CAP];
		int count=Season_Standings(s,-1,-1,order);
		if (!count || order[0].id!=s->info.champion || !Season_ReserveTitle(state)) { return false; }
		Season_RecordTitle(book,order,count);
	}
	return true;
}

void Season_CompleteRound(RacerBook *book)
{
	LeagueState *state = book->league;
	LeagueSeason *s = state->season;
	SeasonHeader *h = &s->info;
	// Snapshot all members before this leg's entrants or the global
	// reseed can alter the division table. Include simulated heats.
	if ((h->completed+1)%SEASON_LEGS==0 && h->completed<SEASON_CUT)
	{
		s->awardRound=h->completed+1;
		for (unsigned i=0;i<h->rows;i++) { s->openingSeed[i]=s->rows[i].seed; }
	}
	h->winners[h->completed] = state->data.lastOrder[0];
	for (unsigned i=0;i<state->data.lastCount;i++) { Season_Award(s,state->data.lastOrder[i],i+1); }
	for (int i=0;i<League_HeatCount(state);i++)
	{
		LeagueHeat heat = League_HeatAt(state,i);
		for (int j=0;j<heat.count;j++) { Season_Award(s,state->otherOrder[heat.start+j],j+1); }
	}
	h->lastRound = state->data.rounds;
	h->completed++;
	if (h->completed % SEASON_LEGS) { return; }
	SeasonStanding table[SEASON_CAP];
	int total = Season_Table(s,h->completed>SEASON_CUT,table);
	if (h->completed <= SEASON_CUT)
	{
		// A global re-seed at the stage boundary. Keep the R16 seeds locked.
		for (int i=0;i<total;i++) { s->rows[Season_Index(table[i].id)].seed=i+1; }
		// Retain early results from a v5 season while keeping retired
		// entrants out of the standings and their seeds unique.
		for (unsigned i=0;i<h->rows;i++)
		{
			if (s->rows[i].seed && !Season_Entered(s,(int)i-RACER_MAX_PROFILES)) { s->rows[i].seed=++total; }
		}
		return;
	}
	if (total && Season_Finalist(s,table[0].id))
	{
		h->champion = table[0].id;
		s->rows[Season_Index(h->champion)].titles++;
		LeagueHistory_SeasonTitle(book,h->champion,h->number);
		Season_RecordTitle(book,table,total);
	}
}

static bool Season_ValidID(const RacerBook *book,int id)
{
	return id == LEAGUE_GUEST || (id >= -(int)book->count && id < (int)book->league->data.count);
}

static bool Season_ValidHall(const RacerBook *book)
{
	const SeasonHall *hall=&book->league->hall;
	const SeasonHeader *h=&book->league->season->info;
	if (!hall->count) { return true; }
	unsigned last=h->number-(h->completed<SEASON_ROUNDS);
	if (!hall->entries || hall->count>last) { return false; }
	for (uint32_t i=0;i<hall->count;i++)
	{
		const SeasonHonour *r=&hall->entries[i];
		if (r->number!=last-hall->count+1+i || r->count>SEASON_MEDALS || r->titles>r->number) { return false; }
		const int champion=r->podium[0].seat.member;
		if ((r->number==h->number && champion!=h->champion) ||
		    (r->number==h->number-1 && champion!=h->previousChampion)) { return false; }
		for (uint32_t j=0;j<r->count || j==0;j++)
		{
			const SeasonMedal *m=&r->podium[j];
			const SeasonSeat *seat=&m->seat;
			if (seat->member==LEAGUE_GUEST || !Season_ValidID(book,seat->member) ||
			    seat->family< -1 || seat->family>=(int)book->league->data.count ||
			    (seat->member>=0 && seat->member!=seat->family) ||
			    !memchr(seat->key,0,sizeof(seat->key)) || (seat->family>=0 && !seat->key[0]) ||
			    !memchr(m->name,0,sizeof(m->name)) || m->paint>0xffffff ||
			    (r->count && (!m->seed || m->seed>SEASON_FINALISTS)) ||
			    m->points>SEASON_LEGS*Season_Points(1) || m->wins>SEASON_LEGS) { return false; }
			for (uint32_t k=0;k<j;k++)
			{
				const SeasonMedal *p=&r->podium[k];
				if (p->seat.member==seat->member || p->seed==m->seed || p->points<m->points ||
				    (p->points==m->points && (p->wins<m->wins || (p->wins==m->wins && p->seed>m->seed)))) { return false; }
			}
		}
		if (!r->count)
		{
			if (i || r->number==h->number) { return false; }
			continue;
		}
		int score=0,wins=0;
		for (int j=0;j<SEASON_ROUNDS;j++)
		{
			if (!r->tracks[j][0] || !memchr(r->tracks[j],0,sizeof(r->tracks[j])) ||
			    r->places[j]>SEASON_FINALISTS) { return false; }
			if (j>=SEASON_CUT) { score+=Season_Points(r->places[j]); wins+=r->places[j]==1; }
		}
		if (!r->titles || score!=r->podium[0].points || wins!=r->podium[0].wins) { return false; }
	}
	return true;
}

// The old stream only has a single Elo history. Seed the running season
// from it, verifying all old point totals before discarding qualifying scores.
// Never redraw a completed cut, lineup, award snapshot or archived title.
bool Season_UpgradeRatings(RacerBook *book)
{
	LeagueSeason *s=book->league->season;
	if (s->info.rows>SEASON_CAP || s->info.completed>SEASON_ROUNDS ||
	    s->lineup.count>SEASON_LOCALS) { return false; }
	for (unsigned j=0;j<s->info.rows;j++)
	{
		SeasonRow *row=&s->rows[j];
		int id=(int)j-RACER_MAX_PROFILES;
		unsigned total=0;
		for (int k=0;k<SEASON_CUPS;k++)
		{
			unsigned points=0;
			for (int n=0;n<SEASON_LEGS;n++) { points+=Season_Points(row->places[k*SEASON_LEGS+n]); }
			if (points!=row->legacyCup[k]) { return false; }
			total+=points;
		}
		if (row->points!=total) { return false; }
		row->points=Season_Finalist(s,id) ? row->legacyCup[SEASON_CUPS-1] : 0;
		memset(row->legacyCup,0,sizeof(row->legacyCup));
		if (!row->seed) { continue; }
		for (unsigned n=0;n<s->info.completed;n++)
		{
			if (row->places[n]) { s->ladder[j].changes[n]=SEASON_UNKNOWN_CHANGE; }
		}
		int prior=League_CareerRating(book,id);
		s->ladder[j].rating=prior<0 || !s->info.completed ? SEASON_BASE : prior;
	}
	return true;
}

bool Season_Valid(const RacerBook *book)
{
	const LeagueState *state = book->league;
	const LeagueSeason *s = state->season;
	if (!s) { return !state->hall.count; }
	if (!Season_ValidHall(book)) { return false; }
	const SeasonLineup *lineup=&s->lineup;
	if (lineup->locked>1 || lineup->count>SEASON_LOCALS || (!lineup->locked && lineup->count)) { return false; }
	for (unsigned i=0;i<lineup->count;i++)
	{
		const SeasonSeat *a=&lineup->seats[i];
		if (a->member>=0 || !Season_ValidID(book,a->member) || (unsigned)a->family>=state->data.count ||
		    !a->key[0] || !memchr(a->key,0,sizeof(a->key))) { return false; }
		for (unsigned j=0;j<i;j++)
		{
			const SeasonSeat *b=&lineup->seats[j];
			if (a->family==b->family || (a->member!=LEAGUE_GUEST && a->member==b->member) ||
			    !strcmp(a->key,b->key)) { return false; }
		}
	}
	const SeasonHeader *h = &s->info;
	if (!h->number || !h->seed || h->completed>SEASON_ROUNDS || h->lastRound>state->data.rounds ||
	    h->completed>h->lastRound || h->rows>RACER_MAX_PROFILES+state->data.count ||
	    h->otherFinal>SEASON_FINALISTS || h->otherFinal>state->otherCount || h->otherFinal==1 ||
	    (h->otherFinal && h->completed && (h->lastRound!=state->data.rounds || h->completed<=SEASON_CUT)) ||
	    !Season_ValidID(book,h->previousChampion) || !Season_ValidID(book,h->champion) ||
	    ((h->champion!=LEAGUE_GUEST)!=(h->completed==SEASON_ROUNDS))) { return false; }
	for (int i=0; i<SEASON_ROUNDS; ++i)
	{
		const LeagueCircuit *t = &h->schedule[i];
		if (!t->key[0] || !t->title[0] || !memchr(t->key,0,sizeof(t->key)) || !memchr(t->title,0,sizeof(t->title)) ||
		    !Season_ValidID(book,h->winners[i])) { return false; }
	}
	bool seeds[SEASON_CAP+SEASON_FINALISTS+1]={0};
	if (s->awardRound)
	{
		const uint32_t expected=h->completed>=SEASON_CUT ? SEASON_CUT : h->completed/SEASON_LEGS*SEASON_LEGS;
		if (s->awardRound!=expected) { return false; }
		bool hasSeed=false;
		for (unsigned j=0;j<h->rows;j++)
		{
			const unsigned seed=s->openingSeed[j];
			if (!seed) { continue; }
			if (seed>h->rows || seeds[seed] || !s->rows[j].seed) { return false; }
			seeds[seed]=hasSeed=true;
		}
		if (!hasSeed) { return false; }
		memset(seeds,0,sizeof(seeds));
	}
	unsigned members=0, highest=0;
	for (unsigned j=0; j<h->rows; j++)
	{
		const SeasonRow *r = &s->rows[j];
		if (r->titles > h->number || r->seed > SEASON_CAP+SEASON_FINALISTS ||
		    (r->seed && (seeds[r->seed] || !Season_ValidID(book,(int)j-RACER_MAX_PROFILES)))) { return false; }
		if (r->seed) { seeds[r->seed]=true; ++members; if (r->seed>highest) { highest=r->seed; } }
		const SeasonRating *entry=&s->ladder[j];
		if (entry->rating<0 || entry->rating>100000) { return false; }
		bool finalist=Season_Finalist(s,(int)j-RACER_MAX_PROFILES);
		unsigned total=0,wins=0;
		for (int k=0;k<SEASON_CUPS;k++) { if (r->legacyCup[k]) { return false; } }
		for (unsigned round=0;round<SEASON_ROUNDS;round++)
		{
			int place=r->places[round];
			if (place>SEASON_FINALISTS || (place && (round>=h->completed || !r->seed))) { return false; }
			int change=entry->changes[round];
			if ((change < -56 && change!=SEASON_UNKNOWN_CHANGE) || change > 56 || (!place && change)) { return false; }
			if (finalist && round>=SEASON_CUT) { total+=Season_Points(place); }
			wins+=place==1;
		}
		if (total!=r->points || wins!=r->wins) { return false; }
	}
	// Late entrants can leave gaps only when a league smaller than the
	// Finals grid locks its qualifying seeds.
	unsigned slack = h->completed>=SEASON_CUT ? SEASON_FINALISTS : 0;
	return members>=2 && highest<=members+slack && (h->completed!=SEASON_ROUNDS || Season_Finalist(s,h->champion));
}
