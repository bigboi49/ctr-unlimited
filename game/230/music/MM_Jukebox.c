#include <common.h>
#include <platform/custom-content/native_content_import.h>
#include <platform/music/music_assignments.h>
#include <platform/music/music_job.h>
#include <platform/music/music_sequence.h>
#include <platform/native_folder_dialog.h>
#include <platform/custom-tracks/native_track_library.h>
#include <text/content_text.h>
#include "../custom-content/MM_MusicFiles.c"

enum JukePage { JB_CLOSED, JB_TARGETS, JB_EDIT, JB_SONGS, JB_BANKS, JB_DETAIL, JB_MAP, JB_PAGES };
enum JukeSource { JB_RETAIL, JB_TRACKS, JB_LIBRARY, JB_EXTRA, JB_SOURCES };
enum JukeFilter { JB_ORIGIN, JB_ROM, JB_CATEGORY, JB_FONT, JB_FIELDS };
enum { JB_SONG, JB_SOURCE, JB_BANK, JB_MAPPING, JB_USE };
enum { JB_PREVIEW_MS = 300 };

struct JukePosition
{
	int index, category;
};

struct JukeBrowser
{
	enum JukeSource source;
	struct JukePosition positions[JB_SOURCES];
	enum JukeFilter fields[JB_FIELDS];
	int headers, rom, categoryCount, categories[MUSIC_VARIANT + 2];
	bool restore;
};

enum { JB_NAME = 128, JB_LEVELS = CITADEL_CITY + 1, JB_BOSSES = len(data.lng_challenge) };

struct JukeList
{
	s16 row;
	struct FullScreenMenu_Scroll scroll;
};

struct JukeDraft
{
	enum MusicMode mode;
	struct MusicSelection *items;
	size_t count;
};

struct JukePending
{
	char *identity;
	struct JukeDraft draft;
	bool included;
	struct JukePending *next;
};

static struct JukePending *s_pendingRules;
static char s_jukeTrackName[JB_NAME];
static struct
{
	enum JukePage page;
	struct JukeList lists[JB_PAGES];
	struct JukeBrowser browsers[2];
	const char **roms;
	int romCount, message;
	uint64_t preferredBank, pending, previewAt;
	size_t capacity;
	char origin[JB_NAME], credit[JB_NAME];
	enum MusicScanResult scan;
	bool editing, custom, review, preview, prepared;
	struct MusicCatalog catalog;
	struct JukeVisible
	{
		size_t song;
		const struct MusicSource *source;
	} *visible;
	size_t count;
	char (*itemNames)[JB_NAME];
	char songName[JB_NAME], bankName[JB_NAME];
	const char *format;
	struct MusicTarget target;
	struct JukeDraft draft;
	size_t item;
	struct MusicSelection selection;
	struct MusicCorrection corrections[MUSIC_TONES];
	struct MusicMapping mappings[MUSIC_TONES];
	size_t toneCount;
	unsigned instruments, drums;
	char targetName[JB_NAME];
} s_juke;

static void Juke_ClearDraft(struct JukeDraft *draft)
{
	for (size_t i = 0; i < draft->count; i++) { SDL_free((void *)draft->items[i].corrections); }
	SDL_free(draft->items);
	*draft = (struct JukeDraft){0};
}

static bool Juke_SetItem(struct JukeDraft *draft, size_t index, struct MusicSelection item)
{
	if (index > draft->count || item.count > MUSIC_TONES) { return false; }
	struct MusicCorrection *copy = NULL;
	if (item.count)
	{
		copy = SDL_malloc(item.count * sizeof(*copy));
		if (!copy) { return false; }
		memcpy(copy, item.corrections, item.count * sizeof(*copy));
	}
	if (index == draft->count)
	{
		struct MusicSelection *items = SDL_realloc(draft->items, (index + 1) * sizeof(*items));
		if (!items) { SDL_free(copy); return false; }
		draft->items = items;
		draft->count++;
	}
	else { SDL_free((void *)draft->items[index].corrections); }
	item.corrections = copy;
	draft->items[index] = item;
	return true;
}

static struct JukePending *Juke_Pending(const char *id)
{
	for (struct JukePending *p = s_pendingRules; p; p = p->next)
	{
		if (!strcmp(id, p->identity)) { return p; }
	}
	return NULL;
}

static struct MusicRule Juke_Rule(const struct JukeDraft *draft)
{
	size_t count = draft->mode == MUSIC_ORIGINAL ? 0 : draft->mode == MUSIC_FIXED && draft->count ? 1 : draft->count;
	return (struct MusicRule){draft->mode, draft->items, count};
}

static bool Juke_Save(void)
{
	struct MusicRule rule = Juke_Rule(&s_juke.draft);
	if (rule.mode == MUSIC_FIXED && !rule.count) { return false; }
	if (!s_juke.review) { return MusicAssignments_Save(s_juke.target, &rule); }
	struct JukePending *p = Juke_Pending(s_juke.target.track);
	if (!p)
	{
		p = SDL_calloc(1, sizeof(*p));
		if (!p) { return false; }
		p->identity = SDL_strdup(s_juke.target.track);
		if (!p->identity) { SDL_free(p); return false; }
		p->next = s_pendingRules;
		s_pendingRules = p;
	}
	Juke_ClearDraft(&p->draft);
	p->draft = s_juke.draft;
	s_juke.draft = (struct JukeDraft){0};
	return true;
}

static void Juke_DropReview(void)
{
	while (s_pendingRules)
	{
		struct JukePending *p = s_pendingRules;
		s_pendingRules = p->next;
		Juke_ClearDraft(&p->draft);
		SDL_free(p->identity);
		SDL_free(p);
	}
}

static void Juke_Name(char *out, const char *name)
{
	ContentText_Fit(out, JB_NAME, name, FULLSCREEN_MENU_CONTENT_W - 4 * FULLSCREEN_MENU_ROW_PADDING, FONT_SMALL);
}

static struct MusicEntry *Juke_Song(uint64_t id)
{
	for (size_t i = 0; i < s_juke.catalog.count; i++)
	{
		if (s_juke.catalog.songs[i].id == id) { return &s_juke.catalog.songs[i]; }
	}
	return NULL;
}

static const int s_jukeModes[] = {LNG_EXPANDED_JB_ORIGINAL, LNG_EXPANDED_JB_FIXED, LNG_EXPANDED_JB_POOL};
static const struct FullScreenMenu_Row s_jukeMode = {
	.kind = FULLSCREEN_ROW_CHOICE, .choiceLabels = s_jukeModes, .numChoices = len(s_jukeModes),
};

static bool Juke_ChangeChoice(const struct FullScreenMenu_Row *row, int *value, u32 buttons, bool confirm)
{
	if (confirm) { return FullScreenMenu_RowChange(row, value, FullScreenMenu_ChoiceDirection(buttons)); }
	return FullScreenMenu_RowAdjust(row, value, buttons, 0);
}

#include "MM_JukeboxLibrary.c"

static bool Juke_Play(void)
{
	s_juke.prepared = false;
	struct MusicPlayback *p = MusicPlayback_Prepare(&s_juke.catalog, &s_juke.selection);
	if (!p) { return false; }
	size_t count = 0;
	const struct MusicMapping *map = MusicPlayback_Mapping(p, &count);
	s_juke.toneCount = count;
	if (count) { memcpy(s_juke.mappings, map, count * sizeof(*map)); }
	s_juke.instruments = MusicPlayback_Tones(p, false);
	s_juke.drums = MusicPlayback_Tones(p, true);
	if (!MusicPreview_Play(p)) { MusicPlayback_Free(p); return false; }
	s_juke.prepared = true;
	s_juke.preview = true;
	return true;
}

static bool Juke_ItemNames(void)
{
	struct JukeDraft *d = &s_juke.draft;
	if (!d->count) { return true; }
	void *names = SDL_realloc(s_juke.itemNames, d->count * sizeof(*s_juke.itemNames));
	if (!names) { return false; }
	s_juke.itemNames = names;
	for (size_t i = 0; i < d->count; i++)
	{
		struct MusicEntry *song = Juke_Song(d->items[i].song);
		Juke_Name(s_juke.itemNames[i], song && MusicAssignments_Available(&s_juke.catalog, &d->items[i]) ?
		          song->sources->name : LANG_GetString(LNG_EXPANDED_ROM_MISSING));
	}
	return true;
}

static void Juke_BankName(uint64_t id)
{
	Juke_Name(s_juke.bankName, LANG_GetString(id ? LNG_EXPANDED_ROM_MISSING : LNG_EXPANDED_JB_ORIGINAL));
	if (!id) { return; }
	for (size_t i = 0; i < s_juke.catalog.bankCount; i++)
	{
		struct MusicBank bank = s_juke.catalog.banks[i];
		if (bank.id == id)
		{
			Juke_Name(s_juke.bankName, s_juke.catalog.songs[bank.songIndex].sources->name);
			return;
		}
	}
}

static void Juke_Select(struct MusicSelection selection, const struct MusicSource *source)
{
	struct MusicEntry *song = Juke_Song(selection.song);
	if (!song || selection.count > MUSIC_TONES) { s_juke.message = LNG_EXPANDED_JB_FAILED; return; }
	static const char *const formats[] = {"CSEQ", "XA", "WAV", "MP3", "OGG"};
	s_juke.format = formats[song->format];
	if (source || s_juke.selection.song != selection.song)
	{
		if (!source) { source = song->sources; }
		Juke_Name(s_juke.songName, source->name);
		Juke_Name(s_juke.origin, Juke_Origin(source));
		char info[JB_NAME * 2];
		snprintf(info, sizeof(info), "%s%s%s", s_juke.origin, source->author && *source->author ? " - " : "",
		         source->author ? source->author : "");
		Juke_Name(s_juke.credit, info);
	}
	s_juke.pending = 0;
	if (song->bankId) { Juke_BankName(selection.bank); }
	else { s_juke.bankName[0] = 0; }
	s_juke.selection = selection;
	if (selection.count) { memcpy(s_juke.corrections, selection.corrections, selection.count * sizeof(*selection.corrections)); }
	s_juke.selection.corrections = s_juke.corrections;

	s_juke.lists[JB_MAP] = (struct JukeList){0};
	s_juke.toneCount = 0;
	if (!Juke_Play())
	{
		if (s_juke.preview) { MusicPreview_Restore(); }
		s_juke.preview = false;
		s_juke.message = LNG_EXPANDED_JB_FAILED;
	}
}

static void Juke_ShowDetails(void)
{
	s_juke.lists[JB_DETAIL] = (struct JukeList){.row = *s_juke.bankName ? JB_BANK : JB_USE};
	s_juke.page = JB_DETAIL;
}

static void Juke_Detail(struct MusicSelection selection)
{
	Juke_Select(selection, NULL);
	Juke_ShowDetails();
}

static void Juke_Edit(struct MusicTarget target, const char *name)
{
	Juke_ClearDraft(&s_juke.draft);
	s_juke.target = target;
	Juke_Name(s_juke.targetName, name);
	struct JukePending *p = s_juke.review ? Juke_Pending(target.track) : NULL;
	struct MusicRule rule = p ? Juke_Rule(&p->draft) : MusicAssignments_Get(target);
	s_juke.draft.mode = rule.mode;
	for (size_t i = 0; i < rule.count; i++)
	{
		if (!Juke_SetItem(&s_juke.draft, i, rule.items[i])) { s_juke.message = LNG_EXPANDED_JB_FAILED; return; }
	}
	if (!Juke_ItemNames()) { s_juke.message = LNG_EXPANDED_JB_FAILED; return; }
	s_juke.lists[JB_EDIT] = (struct JukeList){0};
	s_juke.page = JB_EDIT;
}

static void Juke_Scan(void)
{
	s_juke.scan = MusicLibrary_Take(&s_juke.catalog, NativeTrackLibrary_Current());
	if (s_juke.scan == MUSIC_READY) { Juke_Roms(); }
	if (s_juke.scan == MUSIC_SCAN_FAILED) { s_juke.message = LNG_EXPANDED_JB_FAILED; }
}

static void Juke_Open(bool assignments, const struct NativeTrackMetadata *track, bool review)
{
	s_juke.custom = track != NULL;
	s_juke.editing = assignments;
	s_juke.review = review;
	s_juke.message = 0;
	Juke_Scan();
	if (track) { Juke_Edit((struct MusicTarget){.boss = -1, .track = track->identity}, track->title); }
	else if (assignments) { s_juke.page = JB_TARGETS; }
	else { Juke_Filter(JB_SONGS); }
}

static void Juke_Close(void)
{
	MusicFiles_Reset();
	if (s_juke.preview && !s_juke.custom) { MusicPreview_Restore(); }
	Juke_ClearDraft(&s_juke.draft);
	if (s_juke.scan == MUSIC_READY) { MusicLibrary_Return(&s_juke.catalog); }
	SDL_free(s_juke.roms);
	SDL_free(s_juke.itemNames);
	SDL_free(s_juke.visible);
	SDL_zero(s_juke);
}

static struct MusicTarget Juke_Target(int row, char *name)
{
	struct MusicTarget target = {.boss = -1};
	const char *label = NULL;
	if (row == 0) { target.level = MAIN_MENU_LEVEL; label = LANG_GetString(LNG_EXPANDED_JB_MENU); }
	else if (row <= JB_LEVELS)
	{
		target.level = row - 1;
		label = sdata->lngStrings[data.metaDataLEV[target.level].name_LNG];
	}
	else if (row <= JB_LEVELS + JB_BOSSES)
	{
		target.boss = row - JB_LEVELS - 1;
		label = LANG_GetString(data.lng_challenge[target.boss]);
	}
	else
	{
		const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(NativeTrackLibrary_Current(),
		    NATIVE_TRACK_CUSTOM_ID_BASE + row - JB_LEVELS - JB_BOSSES - 1);
		if (track) { target.track = track->identity; label = track->title; }
	}
	Juke_Name(name, label);
	return target;
}

static int Juke_Rows(void)
{
	struct MusicRule rule = Juke_Rule(&s_juke.draft);
	switch (s_juke.page)
	{
	case JB_TARGETS: return 1 + JB_LEVELS + JB_BOSSES + (int)NativeTrackRegistry_Count(NativeTrackLibrary_Current());
	case JB_EDIT: return 2 + (int)rule.count + (rule.mode == MUSIC_POOL || (rule.mode == MUSIC_FIXED && !rule.count));
	case JB_SONGS: case JB_BANKS: return Juke_FirstSong() + (int)s_juke.count;
	case JB_DETAIL: return JB_USE + 1;
	case JB_MAP: return (int)s_juke.toneCount;
	case JB_CLOSED: case JB_PAGES: break;
	}
	return 0;
}

#include "MM_JukeboxDraw.c"

static void Juke_Back(void)
{
	switch (s_juke.page)
	{
	case JB_MAP: s_juke.page = s_juke.editing ? JB_DETAIL : JB_SONGS; break;
	case JB_DETAIL: Juke_Filter(JB_SONGS); break;
	case JB_BANKS:
		if (s_juke.editing) { s_juke.page = JB_DETAIL; }
		else { Juke_Filter(JB_SONGS); }
		break;
	case JB_SONGS:
		s_juke.pending = 0;
		if (s_juke.editing) { s_juke.page = JB_EDIT; }
		else { Juke_Close(); }
		break;
	case JB_EDIT:
		if (!s_juke.custom) { s_juke.page = JB_TARGETS; break; }
		Juke_Close();
		break;
	case JB_CLOSED: case JB_PAGES: case JB_TARGETS: Juke_Close(); break;
	}
}

static void Juke_UseBank(uint64_t bank)
{
	if (!s_juke.editing) { s_juke.preferredBank = bank; }
	if (!s_juke.selection.song) { Juke_BankName(bank); return; }
	if (*s_juke.bankName && bank != s_juke.selection.bank)
	{
		Juke_Select((struct MusicSelection){.song = s_juke.selection.song, .bank = bank}, NULL);
	}
}

static void Juke_BankInput(bool confirm, int dir)
{
	if (s_juke.selection.song && !*s_juke.bankName) { return; }
	if (confirm)
	{
		Juke_Filter(JB_BANKS);
		return;
	}
	if (!dir) { return; }
	const struct MusicCatalog *c = &s_juke.catalog;
	uint64_t current = s_juke.editing ? s_juke.selection.bank : s_juke.preferredBank;
	int index = 0;
	for (size_t i = 0; i < c->bankCount; i++)
	{
		if (c->banks[i].id == current) { index = (int)i + 1; break; }
	}
	index = FullScreenMenu_CycleChoice(index, (int)c->bankCount + 1, dir);
	Juke_UseBank(index ? c->banks[index - 1].id : 0);
}

static void Juke_FilterInput(enum JukeFilter field, bool confirm, u32 buttons)
{
	int dir = FullScreenMenu_ChoiceDirection(buttons);
	if (!dir) { return; }
	struct JukeBrowser *b = Juke_Browser();
	struct JukePosition *position = &b->positions[b->source];
	if (!confirm) { FullScreenMenu_PlayChoiceSound(buttons); }
	switch (field)
	{
	case JB_ORIGIN:
		b->source = FullScreenMenu_CycleChoice(b->source, JB_SOURCES, dir);
		b->restore = true;
		break;
	case JB_ROM:
		if (s_juke.romCount < 2) { return; }
		b->rom = FullScreenMenu_CycleChoice(b->rom, s_juke.romCount, dir);
		*position = (struct JukePosition){0};
		break;
	case JB_CATEGORY:
	{
		int i = 0;
		while (i < b->categoryCount && b->categories[i] != position->category) { i++; }
		position->category = b->categories[FullScreenMenu_CycleChoice(i, b->categoryCount, dir)];
		position->index = 0;
		break;
	}
	case JB_FONT: Juke_BankInput(confirm, dir); return;
	case JB_FIELDS: return;
	}
	Juke_Filter(s_juke.page);
}

static void Juke_Library(int row, bool confirm, u32 buttons)
{
	struct JukeBrowser *b = Juke_Browser();
	int first = Juke_FirstSong();
	bool banks = s_juke.page == JB_BANKS;
	if (row < first) { s_juke.pending = 0; }
	if (!banks && !s_juke.editing && (buttons & BTN_SQUARE) && s_juke.selection.bank && s_juke.toneCount && s_juke.prepared)
	{
		s_juke.pending = 0;
		s_juke.page = JB_MAP;
		return;
	}
	if (row < b->headers)
	{
		Juke_FilterInput(b->fields[row], confirm, buttons);
		return;
	}
	if (banks)
	{
		if (!confirm) { return; }
		uint64_t bank = row < first ? 0 : s_juke.catalog.songs[s_juke.visible[row - first].song].bankId;
		Juke_UseBank(bank);
		Juke_Back();
		return;
	}
	if (row < first)
	{
		if (confirm && s_juke.scan == MUSIC_READY) { MusicFiles_Open(false, &s_juke.catalog); }
		return;
	}

	struct JukeVisible visible = s_juke.visible[row - first];
	const struct MusicEntry *song = &s_juke.catalog.songs[visible.song];
	bool current = s_juke.selection.song == song->id && s_juke.prepared;
	if (!confirm && s_juke.selection.song == song->id) { s_juke.pending = 0; return; }
	if (!confirm)
	{
		uint64_t now = SDL_GetTicks();
		if (s_juke.pending != song->id)
		{
			s_juke.pending = song->id;
			s_juke.previewAt = now + JB_PREVIEW_MS;
		}
		if (now < s_juke.previewAt) { return; }
	}
	s_juke.pending = 0;
	if (!current)
	{
		uint64_t bank = song->bankId ? s_juke.preferredBank : 0;
		Juke_Select((struct MusicSelection){.song = song->id, .bank = bank}, visible.source);
	}
	if (confirm && s_juke.editing)
	{
		Juke_ShowDetails();
	}
	else if (confirm && current)
	{
		if (s_juke.preview) { MusicPreview_Restore(); s_juke.preview = false; }
		else if (!Juke_Play()) { s_juke.message = LNG_EXPANDED_JB_FAILED; }
	}
}

static void Juke_Editor(int row, bool confirm, u32 buttons)
{
	struct JukeDraft *d = &s_juke.draft;
	if (row == 0)
	{
		int mode = d->mode;
		if (Juke_ChangeChoice(&s_jukeMode, &mode, buttons, confirm)) { d->mode = mode; }
		return;
	}
	if (row == Juke_Rows() - 1)
	{
		if (confirm)
		{
			if (Juke_Save()) { Juke_Back(); }
			else { s_juke.message = LNG_EXPANDED_JB_FAILED; }
		}
		return;
	}
	size_t index = row - 1;
	if ((buttons & BTN_SQUARE) && index < d->count)
	{
		SDL_free((void *)d->items[index].corrections);
		d->count--;
		memmove(s_juke.itemNames + index, s_juke.itemNames + index + 1, (d->count - index) * sizeof(*s_juke.itemNames));
		memmove(d->items + index, d->items + index + 1, (d->count - index) * sizeof(*d->items));
	}
	else if (confirm)
	{
		s_juke.item = index;
		s_juke.selection = (struct MusicSelection){0};
		s_juke.prepared = false;
		s_juke.bankName[0] = 0;
		s_juke.songName[0] = 0;
		if (index < d->count && Juke_Song(d->items[index].song)) { Juke_Detail(d->items[index]); }
		else { Juke_Filter(JB_SONGS); }
	}
}

static void Juke_Map(int row, int dir, u32 buttons)
{
	if (!dir && !(buttons & BTN_SQUARE)) { return; }
	struct MusicMapping m = s_juke.mappings[row];
	unsigned n = s_juke.instruments;
	int to = m.pair.to.index + (m.pair.to.drum ? n : 0);
	to = FullScreenMenu_CycleChoice(to, n + s_juke.drums, dir);
	m.pair.to = (struct MusicTone){(unsigned)to >= n, (uint8_t)((unsigned)to >= n ? to - n : (unsigned)to)};
	m.manual = !(buttons & BTN_SQUARE);
	s_juke.selection.count = 0;
	for (size_t i = 0; i < s_juke.toneCount; i++)
	{
		struct MusicMapping use = i == (size_t)row ? m : s_juke.mappings[i];
		if (use.manual) { s_juke.corrections[s_juke.selection.count++] = use.pair; }
	}
	if (!Juke_Play()) { s_juke.message = LNG_EXPANDED_JB_FAILED; }
}

static void Juke_Input(u32 buttons)
{
	if (buttons) { s_juke.message = 0; }
	if (FullScreenMenu_Back(buttons)) { Juke_Back(); return; }
	struct JukeList *list = &s_juke.lists[s_juke.page];
	int before = list->row;
	FullScreenMenu_NavTapped(buttons, &list->scroll, &list->row, Juke_Rows());
	if (s_juke.page == JB_SONGS || s_juke.page == JB_BANKS)
	{
		struct JukeBrowser *b = Juke_Browser();
		struct JukePosition *position = &b->positions[b->source];
		int first = Juke_FirstSong();
		if (list->row >= first)
		{
			if (b->restore && before < first && list->row == first) { list->row += position->index; }
			b->restore = false;
			position->index = list->row - first;
		}
	}
	int row = list->row;
	bool confirm = FullScreenMenu_Confirm(buttons);
	switch (s_juke.page)
	{
	case JB_TARGETS:
		if (confirm)
		{
			char name[JB_NAME];
			struct MusicTarget target = Juke_Target(row, name);
			Juke_Edit(target, name);
		}
		break;
	case JB_EDIT: Juke_Editor(row, confirm, buttons); break;
	case JB_SONGS: case JB_BANKS: Juke_Library(row, confirm, buttons); break;
	case JB_MAP: Juke_Map(row, FullScreenMenu_ChoiceDirection(buttons), buttons); break;
	case JB_DETAIL:
		if (row == JB_BANK) { Juke_BankInput(confirm, FullScreenMenu_ChoiceDirection(buttons)); }
		else if (confirm)
		{
			if (row == JB_MAPPING && s_juke.toneCount) { s_juke.page = JB_MAP; }
			else if (row == JB_USE && s_juke.prepared)
			{
				size_t count = s_juke.draft.count;
				if (Juke_SetItem(&s_juke.draft, s_juke.item, s_juke.selection) && Juke_ItemNames()) { s_juke.page = JB_EDIT; }
				else
				{
					if (s_juke.draft.count > count)
					{
						SDL_free((void *)s_juke.draft.items[count].corrections);
						s_juke.draft.count = count;
					}
					s_juke.message = LNG_EXPANDED_JB_FAILED;
				}
			}
		}
		break;
	case JB_CLOSED: case JB_PAGES: break;
	}
}

static bool Juke_Update(u32 buttons)
{
	if (s_juke.page == JB_CLOSED) { return false; }
	if (s_juke.scan == MUSIC_SCANNING)
	{
		Juke_Scan();
		if (s_juke.scan == MUSIC_READY)
		{
			if (s_juke.page == JB_SONGS || s_juke.page == JB_BANKS) { Juke_Filter(s_juke.page); }
			if (!Juke_ItemNames()) { s_juke.message = LNG_EXPANDED_JB_FAILED; }
		}
	}
	if (MusicFiles_Active())
	{
		uint64_t selected = 0;
		if (MusicFiles_Update(buttons, &selected)) { return true; }
		Juke_Filter(JB_SONGS);
		if (!Juke_ItemNames()) { s_juke.message = LNG_EXPANDED_JB_FAILED; }
		if (selected) { Juke_Detail((struct MusicSelection){.song = selected}); }
		else if (s_juke.preview && !Juke_Play()) { s_juke.message = LNG_EXPANDED_JB_FAILED; }
	}
	else { Juke_Input(buttons); }
	if (s_juke.page == JB_CLOSED) { return false; }
	Juke_Draw();
	return true;
}

static bool Juke_InEditor(void) { return s_juke.page != JB_CLOSED; }

#include "MM_JukeboxTracks.c"
