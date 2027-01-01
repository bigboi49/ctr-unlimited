#include "League.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

// AI IDs are append-only. Reserve negative IDs for local profiles so
// installing a new character never moves anyone's history.
static unsigned History_Index(int member)
{
	return (unsigned)(RACER_MAX_PROFILES + member);
}

static bool History_Member(const RacerBook *book, int member)
{
	return member >= -(int)book->count && member < (int)book->league->data.count;
}

const LeagueCareer *League_Career(const LeagueState *state, int member)
{
	if (!state || member < -RACER_MAX_PROFILES || member >= LEAGUE_MAX_AI) { return NULL; }
	const unsigned index = History_Index(member);
	if (index >= state->archive.log.racers) { return NULL; }
	const LeagueCareer *career = &state->archive.careers[index];
	return career->samples ? career : NULL;
}

const LeagueTrackRecord *League_TrackRecord(const LeagueTrack *track, int member)
{
	if (!track || member < -RACER_MAX_PROFILES || member >= LEAGUE_MAX_AI) { return NULL; }
	const unsigned index = History_Index(member);
	if (index >= track->data.rows || !track->records[index].starts) { return NULL; }
	return &track->records[index];
}

const LeagueTrack *League_BestCourse(const LeagueState *state, int member)
{
	const LeagueTrack *best = NULL;
	const LeagueTrackRecord *high = NULL;
	for (uint32_t i = 0; i < state->archive.log.courses; ++i)
	{
		const LeagueTrack *track = &state->archive.tracks[i];
		const LeagueTrackRecord *r = League_TrackRecord(track,member);
		if (!r || r->starts < LEAGUE_TRACK_MIN) { continue; }
		if (!high || League_FinishScore(r) > League_FinishScore(high) ||
		    (League_FinishScore(r) == League_FinishScore(high) && r->starts > high->starts))
		{
			high = r;
			best = track;
		}
	}
	return best;
}

bool LeagueHistory_Valid(const RacerBook *book)
{
	const LeagueState *state = book->league;
	const LeagueArchive *a = &state->archive;
	const LeagueJournal *log = &a->log;
	if (log->racers > RACER_MAX_PROFILES + state->data.count || log->courses > RACER_HISTORY_LIMIT ||
	    log->stories > LEAGUE_NEWS || (log->racers && !a->careers) || (log->courses && !a->tracks)) { return false; }
	for (unsigned i = 0; i < log->racers; i++)
	{
		const LeagueCareer *c = &a->careers[i];
		if (!c->samples)
		{
			const LeagueCareer empty = {0};
			if (memcmp(c,&empty,sizeof(empty))) { return false; }
			continue;
		}
		const int id = (int)i - RACER_MAX_PROFILES;
		const LeagueStats *stats = League_Stats(book,id);
		if (!stats || c->samples > LEAGUE_TREND || c->samples > stats->starts ||
		    c->peak > 100000 || c->morale < -3 || c->morale > 3 ||
		    c->titles > stats->starts || c->podiums > stats->starts || c->streak > c->bestStreak || c->bestStreak > stats->wins ||
		    !memchr(c->lastCup,0,sizeof(c->lastCup)) || c->upset > 100000 ||
		    (c->upset && (!History_Member(book,c->upsetAgainst) || c->upsetAgainst == id))) { return false; }
		for (unsigned j = 0; j < LEAGUE_RIVALS; ++j)
		{
			const LeagueRival *r = &c->rivals[j];
			if (r->heat > 100 || (r->heat && (r->member == id || !History_Member(book,r->member)))) { return false; }
		}
		for (unsigned j = 0; j < c->samples; ++j)
		{
			const LeaguePoint *p = &c->trend[j];
			if (!p->round || p->round > state->data.rounds || p->course > log->courses || p->rating > 100000 ||
			    p->field < 2 || p->field > RACE_FIELD_CONFIG_MAX_RACERS || !p->place || p->place > p->field ||
			    (j && p->round >= c->trend[j-1].round)) { return false; }
		}
	}
	for (unsigned i = 0; i < log->courses; ++i)
	{
		const LeagueTrack *t = &a->tracks[i];
		if (!t->data.rows || t->data.rows > log->racers || !t->records || !t->data.laps || t->data.laps > 255 ||
		    !t->data.key[0] || !memchr(t->data.key,0,sizeof(t->data.key)) ||
		    !t->data.title[0] || !memchr(t->data.title,0,sizeof(t->data.title))) { return false; }
		for (unsigned j = 0; j < t->data.rows; ++j)
		{
			const LeagueTrackRecord *r = &t->records[j];
			if (r->starts > state->data.rounds || r->wins > r->starts || r->scoreSum > (uint64_t)r->starts * 10000 || r->bestTime > INT32_MAX ||
			    (r->starts && !a->careers[j].samples)) { return false; }
		}
	}
	for (unsigned i = 0; i < log->stories; ++i)
	{
		const LeagueStory *s = &log->news[i];
		if (s->value == INT32_MIN || !s->round || s->round > state->data.rounds || s->course > log->courses || !s->kind || s->kind >= NEWS_COUNT ||
		    !History_Member(book,s->member) || (s->other != LEAGUE_GUEST && !History_Member(book,s->other)) ||
		    !memchr(s->cup,0,sizeof(s->cup)) || s->simulated > 1) { return false; }
	}
	return true;
}

bool LeagueHistory_Prepare(LeagueState *state, const LeagueRound *round)
{
	LeagueArchive *a = &state->archive;
	const uint32_t size = state->data.count + RACER_MAX_PROFILES;
	const unsigned old = a->log.racers;
	state->course = 0;
	state->featured = (LeagueStory){0};
	if (old < size)
	{
		LeagueCareer *records = realloc(a->careers, size * sizeof(*records));
		if (!records) { return false; }
		memset(records + old, 0, (size - old) * sizeof(*records));
		a->careers = records;
		a->log.racers = size;
	}
	if (!round || !round->trackKey || !round->trackKey[0]) { return true; }
	unsigned index = 0;
	while (index < a->log.courses)
	{
		const LeagueTrackID *id = &a->tracks[index].data;
		if (id->laps == (unsigned)round->laps && !strcmp(id->key, round->trackKey)) { break; }
		index++;
	}
	if (index == a->log.courses)
	{
		if (index >= RACER_HISTORY_LIMIT) { return true; }
		if (strlen(round->trackKey) >= sizeof(a->tracks->data.key)) { return false; }
		LeagueTrack *tracks = realloc(a->tracks,(index+1)*sizeof(*tracks));
		if (!tracks) { return false; }
		a->tracks = tracks;
		tracks[index] = (LeagueTrack){0};
		memcpy(tracks[index].data.key, round->trackKey, strlen(round->trackKey)+1);
		tracks[index].data.laps = round->laps;
	}
	LeagueTrack *track = &a->tracks[index];
	if (track->data.rows < size)
	{
		LeagueTrackRecord *rows = realloc(track->records,size*sizeof(*rows));
		if (!rows) { return false; }
		memset(rows + track->data.rows, 0, (size-track->data.rows)*sizeof(*rows));
		track->records = rows;
		track->data.rows = size;
	}
	snprintf(track->data.title,sizeof(track->data.title),"%s",round->trackTitle && round->trackTitle[0] ? round->trackTitle : round->trackKey);
	if (index == a->log.courses) { a->log.courses++; }
	state->course = index + 1;
	return true;
}

static void History_Push(LeagueJournal *log, LeagueStory story)
{
	if (log->stories < LEAGUE_NEWS) { log->stories++; }
	memmove(log->news+1,log->news,(log->stories-1)*sizeof(LeagueStory));
	log->news[0] = story;
}

static void History_Feature(LeagueState *state, LeagueStory story)
{
	// One developing story per round across all heats. Reserve the other
	// headline for the player's race so a large roster cannot drown it out.
	// Rotate which type gets first pick. Only actual events qualify.
	const unsigned kinds = NEWS_RECORD - NEWS_STREAK + 1;
	const unsigned first = state->data.rounds % kinds;
	const unsigned rank = (story.kind - NEWS_STREAK + kinds - first) % kinds;
	const unsigned old = (state->featured.kind - NEWS_STREAK + kinds - first) % kinds;
	if (!state->featured.kind || rank < old ||
	    (rank == old && abs(story.value) > abs(state->featured.value)))
	{
		state->featured = story;
	}
}

void LeagueHistory_Publish(LeagueState *state)
{
	if (state->featured.kind) { History_Push(&state->archive.log,state->featured); }
	state->featured = (LeagueStory){0};
}

// Keep a short memory of actual contests. A one-off neighbour can
// establish a rival, but cannot immediately displace a heated rivalry.
static void History_Duels(LeagueCareer *c, const LeagueFinish *order, int count, int me, bool simulated)
{
	const LeagueFinish *self = &order[me];
	int weakest = 0, candidate = -1, best = 0, bestHits = 0;
	bool tight = false;
	for (int k = 0; k < LEAGUE_RIVALS; ++k)
	{
		LeagueRival *r = &c->rivals[k];
		if (r->heat) { r->heat--; }
	}
	for (int j = 0; j < count; j++)
	{
		const LeagueFinish *op = &order[j];
		if (j == me || op->member == LEAGUE_GUEST) { continue; }
		const int distance = abs(j-me);
		const bool close = distance == 1 && (simulated ? abs(self->pace - op->pace) <= 4 :
		    self->clock > 0 && op->clock > 0 && abs(self->clock - op->clock) <= 960);
		const int hits = self->received[op->slot] + op->received[self->slot];
		const int heat = (close ? 14 : distance == 1 ? 5 : distance == 2 ? 2 : 0) + (hits > 3 ? 24 : hits*8);
		bool known = false;
		for (int k = 0; k < LEAGUE_RIVALS; k++)
		{
			LeagueRival *r = &c->rivals[k];
			if (!r->heat || r->member != op->member) { continue; }
			r->ahead += me < j;
			r->behind += me > j;
			r->close += close;
			r->hits += hits;
			r->heat += heat;
			if (r->heat > 100) { r->heat = 100; }
			known = true;
			break;
		}
		if (!known && heat > best)
		{
			best = heat;
			candidate = j;
			tight = close;
			bestHits = hits;
		}
	}
	for (int k = 1; k < LEAGUE_RIVALS; ++k)
	{
		if (c->rivals[k].heat < c->rivals[weakest].heat) { weakest = k; }
	}
	if (candidate >= 0 && best + 2 > (int)c->rivals[weakest].heat)
	{
		c->rivals[weakest] = (LeagueRival){order[candidate].member, best + 2, me < candidate, me > candidate, tight, bestHits};
	}
	for (int k = 1; k < LEAGUE_RIVALS; ++k)
	{
		if (c->rivals[k].heat > c->rivals[0].heat)
		{
			LeagueRival tmp = c->rivals[0];
			c->rivals[0] = c->rivals[k];
			c->rivals[k] = tmp;
		}
	}
}

static int History_Confidence(int previous, int position, int count)
{
	// Return toward neutral in the middle. An isolated win or bad race
	// wears off quickly, while repeated strong form can build to three.
	int value = previous + (previous < 0) - (previous > 0);
	if (position == 0) { value += 2; }
	else if (position == count-1) { value -= 2; }
	else if (position * 4 < count) { ++value; }
	else if (position * 4 >= count * 3) { --value; }
	return value < -3 ? -3 : value > 3 ? 3 : value;
}

void LeagueHistory_Field(RacerBook *book, const LeagueFinish *order, int count, const int *ratings, bool simulated)
{
	LeagueState *state = book->league;
	LeagueArchive *a = &state->archive;
	LeagueStory story = {.round=state->data.rounds+1, .course=state->course, .simulated=simulated, .other=LEAGUE_GUEST};
	for (int i = 0; i < count; ++i)
	{
		const int member = order[i].member;
		if (member == LEAGUE_GUEST) { continue; }
		const unsigned index = History_Index(member);
		LeagueCareer *c = &a->careers[index];
		const int rating = ratings[i] + League_Stats(book,member)->change;
		story.member = member;
		story.other = LEAGUE_GUEST;
		if ((int)c->peak < ratings[i]) { c->peak = ratings[i]; }
		if ((int)c->peak < rating) { c->peak = rating; }
		c->podiums += i < 3;
		c->streak = !i ? c->streak + 1 : 0;
		if (c->streak > c->bestStreak) { c->bestStreak = c->streak; }
		if (member >= 0)
		{
			c->morale = History_Confidence(c->morale,i,count);
			// Versions 2 and 3 knew one opponent's identity, without
			// head-to-head counts. Give it a short grace period.
			const int old = state->opponents[member].rival;
			if (!c->samples && old != LEAGUE_GUEST && old != member)
			{
				c->rivals[0] = (LeagueRival){.member=old,.heat=9};
			}
		}
		if (c->samples < LEAGUE_TREND) { c->samples++; }
		memmove(c->trend+1,c->trend,(c->samples-1)*sizeof(LeaguePoint));
		c->trend[0] = (LeaguePoint){story.round,rating,state->course,i+1,count};
		if (state->course)
		{
			// Course history is output only. Neither driver decisions nor
			// off-screen pace read a track key, record or preferred venue.
			LeagueTrackRecord *r = &a->tracks[state->course-1].records[index];
			r->scoreSum += ((count-i-1)*10000 + (count-1)/2)/(count-1);
			r->starts++;
			r->wins += i == 0;
			if (!simulated && order[i].clock > 0 && (!r->bestTime || (unsigned)order[i].clock < r->bestTime))
			{
				if (r->bestTime)
				{
					story.kind = NEWS_RECORD;
					story.value = r->bestTime - order[i].clock;
					History_Feature(state,story);
				}
				r->bestTime = order[i].clock;
			}
		}
		const unsigned priorHeat = c->rivals[0].heat;
		const int prior = priorHeat ? c->rivals[0].member : LEAGUE_GUEST;
		History_Duels(c,order,count,i,simulated);
		const LeagueRival *rival = &c->rivals[0];
		if (member >= 0)
		{
			state->opponents[member].rival = rival->heat ? rival->member : LEAGUE_GUEST;
		}
		if (rival->heat >= 20 && (prior != rival->member || priorHeat < 20 || (priorHeat < 70 && rival->heat >= 70)))
		{
			story.kind = NEWS_DUEL;
			story.other = rival->member;
			story.value = rival->heat;
			History_Feature(state,story);
			story.other = LEAGUE_GUEST;
		}
		int gap = 0, opponent = LEAGUE_GUEST;
		for (int j = i+1; j < count; j++)
		{
			if (order[j].member != LEAGUE_GUEST && ratings[j]-ratings[i] > gap)
			{
				gap = ratings[j]-ratings[i];
				opponent = order[j].member;
			}
		}
		if ((unsigned)gap > c->upset) { c->upset = gap; c->upsetAgainst = opponent; }
		if (c->samples >= 6)
		{
			const int change = rating - (int)c->trend[5].rating;
			if (abs(change) >= 55)
			{
				story.kind = change > 0 ? NEWS_CLIMB : NEWS_SLUMP;
				story.value = change;
				History_Feature(state,story);
			}
		}
		if (i == 0)
		{
			story.kind = NEWS_WIN;
			story.value = rating;
			if (gap >= 150) { story.kind = NEWS_UPSET; story.other = opponent; story.value = gap; }
			if (c->streak >= 3) { story.kind = NEWS_STREAK; story.other = LEAGUE_GUEST; story.value = c->streak; }
			if (!simulated && order[1].member != LEAGUE_GUEST && order[0].clock > 0 &&
			    order[1].clock >= order[0].clock && order[1].clock - order[0].clock <= 480)
			{
				story.kind = NEWS_PHOTO;
				story.value = order[1].clock - order[0].clock;
				story.other = order[1].member;
			}
			if (!simulated) { History_Push(&a->log,story); }
			else if (story.kind != NEWS_WIN) { History_Feature(state,story); }
		}
	}
}

bool League_Champion(RacerBook *book, int member, const char *title)
{
	LeagueState *state = book->league;
	const LeagueCareer *c = League_Career(state,member);
	if (!c || c->trend[0].round != state->data.rounds) { return false; }
	unsigned place = c->trend[0].place;
	if (!place || place > state->data.lastCount || state->data.lastOrder[place-1] != member) { return false; }
	LeagueJournal *log = &state->archive.log;
	if (log->stories && log->news[0].kind == NEWS_CHAMPION && log->news[0].round == state->data.rounds) { return false; }
	LeagueCareer *winner = &state->archive.careers[History_Index(member)];
	winner->titles++;
	snprintf(winner->lastCup,sizeof(winner->lastCup),"%s",title && title[0] ? title : "LEAGUE CUP");
	LeagueStory story = {.kind=NEWS_CHAMPION,.round=state->data.rounds,.member=member,.other=LEAGUE_GUEST};
	memcpy(story.cup,winner->lastCup,sizeof(story.cup));
	History_Push(log,story);
	return true;
}

void LeagueHistory_SeasonTitle(RacerBook *book,int member,unsigned number)
{
	LeagueState *s = book->league;
	if (!League_Career(s,member)) { return; }
	LeagueCareer *winner = &s->archive.careers[History_Index(member)];
	winner->titles++;
	snprintf(winner->lastCup,sizeof(winner->lastCup),"SEASON %u FINALS",number);
	LeagueStory story = {.kind=NEWS_CHAMPION,.round=s->data.rounds,.member=member,.other=LEAGUE_GUEST};
	memcpy(story.cup,winner->lastCup,sizeof(story.cup));
	History_Push(&s->archive.log,story);
}
