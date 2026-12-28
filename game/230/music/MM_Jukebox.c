#include <common.h>
#include <platform/custom-content/native_content_import.h>
#include <platform/music/music_assignments.h>
#include <platform/music/music_job.h>
#include <platform/music/music_sequence.h>
#include <platform/native_folder_dialog.h>
#include <platform/custom-tracks/native_track_library.h>
#include <text/content_text.h>
#include "../custom-content/MM_MusicFiles.c"

enum JukePage { JB_CLOSED, JB_TARGETS, JB_EDIT, JB_SONGS, JB_BANKS, JB_DETAIL, JB_FINAL, JB_MAP, JB_PAGES };
enum JukeSource { JB_RETAIL, JB_TRACKS, JB_LIBRARY, JB_EXTRA, JB_SOURCES };
enum JukeFilter { JB_ORIGIN, JB_ROM, JB_CATEGORY, JB_FONT, JB_FIELDS };
enum { JB_SONG, JB_SOURCE, JB_BANK, JB_MAPPING, JB_CHANGE, JB_LAP, JB_USE };
enum { JB_AUTO, JB_UNCHANGED, JB_CUSTOM, JB_LAP_CHOICES };
enum { JB_PREVIEW_MS = 200 };
enum { JB_BANK_ORIGINAL, JB_BANK_RANDOM, JB_BANK_CHOICES };

struct JukePosition
{
	int index, category;
};

struct JukeBrowser
{
	enum JukeSource source;
	struct JukePosition positions[JB_SOURCES];
	enum JukeFilter fields[JB_FIELDS];
	int headers, rom, categoryCount, categories[MUSIC_INVINCIBILITY + 2];
	bool restore;
};

enum { JB_NAME = 128 };

struct JukeList
{
	s16 row;
	struct FullScreenMenu_Scroll scroll;
};

struct JukeDraft
{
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
	uint64_t preferredBank, previewBank, pending, previewAt;
	size_t capacity;
	char origin[JB_NAME], credit[JB_NAME];
	enum MusicScanResult scan;
	bool editing, custom, review, preview, prepared;
	struct MusicCatalog catalog;
	struct JukeVisible
	{
		size_t song;
		int category;
		const struct MusicSource *source;
		const char *name;
	} *visible;
	size_t count;
	int group;
	bool fromList;
	struct JukeSummary
	{
		int row;
		char name[JB_NAME], value[JB_NAME], origin[JB_NAME];
	} summaries[FULLSCREEN_MENU_MAX_VISIBLE_ROWS];
	char songName[JB_NAME], bankName[JB_NAME];
	const char *format;
	struct MusicTarget target;
	struct JukeDraft draft;
	size_t item;
	struct MusicSelection selection, mainSong, finalSong;
	struct MusicCorrection corrections[MUSIC_TONES], mainMap[MUSIC_TONES], finalMap[MUSIC_TONES];
	bool mainFromList;
	char finalName[JB_NAME];
	struct MusicMapping mappings[MUSIC_TONES];
	size_t toneCount;
	unsigned instruments, drums;
	char targetName[JB_NAME];
} s_juke;

static void Juke_FreeItem(struct MusicSelection *item)
{
	SDL_free((void *)item->corrections);
	SDL_free((void *)item->finalLap);
}

static void Juke_ClearDraft(struct JukeDraft *draft)
{
	for (size_t i = 0; i < draft->count; i++) { Juke_FreeItem(&draft->items[i]); }
	SDL_free(draft->items);
	*draft = (struct JukeDraft){0};
}

static struct MusicSelection Juke_CopyMap(struct MusicSelection item, struct MusicCorrection *map)
{
	if (item.count) { memcpy(map, item.corrections, item.count * sizeof(*map)); }
	item.corrections = map;
	return item;
}

static bool Juke_SetItem(struct JukeDraft *draft, size_t index, struct MusicSelection item)
{
	if (index > draft->count || item.count > MUSIC_TONES) { return false; }
	if (item.finalLap && (item.finalLap->count > MUSIC_TONES || item.finalLap->finalLap)) { return false; }
	struct MusicCorrection *copy = item.count ? SDL_malloc(item.count * sizeof(*copy)) : NULL;
	if (item.count && !copy) { return false; }
	item = Juke_CopyMap(item, copy);
	if (item.finalLap)
	{
		struct MusicSelection *final = SDL_malloc(sizeof(*final) + item.finalLap->count * sizeof(*copy));
		if (!final) { SDL_free(copy); return false; }
		*final = Juke_CopyMap(*item.finalLap, (struct MusicCorrection *)(final + 1));
		item.finalLap = final;
	}
	if (index == draft->count)
	{
		struct MusicSelection *items = SDL_realloc(draft->items, (index + 1) * sizeof(*items));
		if (!items) { Juke_FreeItem(&item); return false; }
		draft->items = items;
		draft->count++;
	}
	else { Juke_FreeItem(&draft->items[index]); }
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
	return (struct MusicRule){draft->items, draft->count};
}

static bool Juke_Save(void)
{
	struct MusicRule rule = Juke_Rule(&s_juke.draft);
	if (!s_juke.review)
	{
		if (!MusicAssignments_Save(s_juke.target, &rule)) { return false; }
		Music_OnAssignmentSaved(s_juke.target);
		return true;
	}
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

static bool Juke_ChangeChoice(const struct FullScreenMenu_Row *row, int *value, u32 buttons, bool confirm)
{
	if (confirm) { return FullScreenMenu_RowChange(row, value, FullScreenMenu_ChoiceDirection(buttons)); }
	return FullScreenMenu_RowAdjust(row, value, buttons, 0);
}

#include "MM_JukeboxLibrary.c"

static bool Juke_Play(struct MusicSelection selection)
{
	s_juke.previewBank = selection.bank;
	s_juke.prepared = false;
	struct MusicPlayback *p = MusicPlayback_Prepare(&s_juke.catalog, &selection);
	if (!p) { return false; }
	size_t count = 0;
	const struct MusicMapping *map = MusicPlayback_Mapping(p, &count);
	s_juke.toneCount = selection.bank == MUSIC_BANK_RANDOM ? 0 : count;
	if (count) { memcpy(s_juke.mappings, map, count * sizeof(*map)); }
	s_juke.instruments = MusicPlayback_Tones(p, false);
	s_juke.drums = MusicPlayback_Tones(p, true);
	if (!MusicPreview_Play(p)) { MusicPlayback_Free(p); return false; }
	s_juke.prepared = true;
	s_juke.preview = true;
	return true;
}

static struct MusicSelection Juke_BankSelection(uint64_t bank)
{
	struct MusicSelection selection = s_juke.selection;
	if (selection.bank != bank)
	{
		selection.bank = bank;
		selection.count = 0;
	}
	return selection;
}

static const char *const s_jukeFormats[] = {"CSEQ", "XA", "WAV", "MP3", "OGG"};

static void Juke_PreviewFailed(void)
{
	if (s_juke.preview) { MusicPreview_Restore(); }
	s_juke.preview = false;
	s_juke.prepared = false;
	s_juke.message = LNG_EXPANDED_JB_FAILED;
}

static void Juke_Select(struct MusicSelection selection, const struct MusicSource *source)
{
	if (s_juke.page == JB_SONGS && s_juke.editing && !s_juke.mainSong.song) { selection.finalLap = s_juke.selection.finalLap; }
	struct MusicEntry *song = MusicCatalog_Song(&s_juke.catalog, selection.song);
	if (!song || selection.count > MUSIC_TONES) { Juke_PreviewFailed(); return; }
	s_juke.format = s_jukeFormats[song->format];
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
	if (song->bankId) { Juke_Name(s_juke.bankName, Juke_BankLabel(selection.bank)); }
	else { s_juke.bankName[0] = 0; }
	s_juke.selection = Juke_CopyMap(selection, s_juke.corrections);
	if (selection.finalLap && selection.finalLap->song)
	{
		const struct MusicEntry *final = MusicCatalog_Song(&s_juke.catalog, selection.finalLap->song);
		Juke_Name(s_juke.finalName, final ? final->sources->name : LANG_GetString(LNG_EXPANDED_ROM_MISSING));
	}

	s_juke.lists[JB_MAP] = (struct JukeList){0};
	s_juke.toneCount = 0;
	if (!Juke_Play(selection)) { Juke_PreviewFailed(); }
}

static bool Juke_HasFinalLap(void)
{
	struct MusicTarget target = s_juke.target;
	return !s_juke.mainSong.song && !target.event &&
	       (target.track || target.boss >= 0 || (target.level >= DINGO_CANYON && target.level <= TURBO_TRACK));
}

static int Juke_DetailRow(int row)
{
	return row == JB_LAP && !Juke_HasFinalLap() ? JB_USE : row;
}

static int Juke_LapChoice(void)
{
	const struct MusicSelection *final = s_juke.selection.finalLap;
	return !final ? JB_AUTO : final->song ? JB_CUSTOM : JB_UNCHANGED;
}

static void Juke_ShowDetails(void)
{
	s_juke.fromList = s_juke.page == JB_SONGS;
	s_juke.lists[JB_DETAIL] = (struct JukeList){.row = *s_juke.bankName ? JB_BANK : JB_USE};
	s_juke.page = JB_DETAIL;
}

static void Juke_Detail(struct MusicSelection selection)
{
	Juke_Select(selection, NULL);
	Juke_ShowDetails();
}

static void Juke_ReturnToMain(bool accept)
{
	if (accept)
	{
		s_juke.finalSong = Juke_CopyMap(s_juke.selection, s_juke.finalMap);
		s_juke.mainSong.finalLap = &s_juke.finalSong;
	}
	Juke_Select(s_juke.mainSong, NULL);
	s_juke.mainSong = (struct MusicSelection){0};
	s_juke.fromList = s_juke.mainFromList;
	s_juke.page = accept ? JB_DETAIL : JB_FINAL;
	s_juke.lists[JB_DETAIL].row = JB_LAP;
}

static void Juke_SetFinalLap(int row)
{
	if (row != JB_CUSTOM)
	{
		s_juke.finalSong = (struct MusicSelection){0};
		s_juke.selection.finalLap = row == JB_AUTO ? NULL : &s_juke.finalSong;
		s_juke.page = JB_DETAIL;
		return;
	}
	s_juke.mainSong = Juke_CopyMap(s_juke.selection, s_juke.mainMap);
	s_juke.mainFromList = s_juke.fromList;
	const struct MusicSelection *final = s_juke.mainSong.finalLap;
	if (final && final->song && MusicCatalog_Song(&s_juke.catalog, final->song)) { Juke_Detail(*final); }
	else
	{
		s_juke.selection = (struct MusicSelection){0};
		s_juke.prepared = false;
		Juke_Filter(JB_SONGS);
	}
}

static void Juke_Edit(struct MusicTarget target, const char *name)
{
	Juke_ClearDraft(&s_juke.draft);
	s_juke.target = target;
	Juke_Name(s_juke.targetName, name);
	struct JukePending *p = s_juke.review ? Juke_Pending(target.track) : NULL;
	struct MusicRule rule = p ? Juke_Rule(&p->draft) : MusicAssignments_Get(target);
	for (size_t i = 0; i < rule.count; i++)
	{
		if (!Juke_SetItem(&s_juke.draft, i, rule.items[i])) { s_juke.message = LNG_EXPANDED_JB_FAILED; return; }
	}
	s_juke.lists[JB_EDIT] = (struct JukeList){0};
	s_juke.page = JB_EDIT;
}

#include "MM_JukeboxTracks.c"

static bool Juke_PreviewDue(uint64_t key)
{
	uint64_t now = SDL_GetTicks();
	if (s_juke.pending != key)
	{
		s_juke.pending = key;
		s_juke.previewAt = now + JB_PREVIEW_MS;
	}
	if (now < s_juke.previewAt || s_juke.scan == MUSIC_SCANNING) { return false; }
	s_juke.pending = 0;
	return true;
}

#include "MM_JukeboxAssignments.c"

static void Juke_Scan(void)
{
	s_juke.scan = MusicLibrary_Take(&s_juke.catalog, NativeTrackLibrary_Current());
	if (s_juke.scan == MUSIC_READY) { Juke_Roms(); }
	if (s_juke.scan == MUSIC_SCAN_FAILED) { s_juke.message = LNG_EXPANDED_JB_FAILED; }
}

static void Juke_Close(void)
{
	MusicFiles_Reset();
	if (s_juke.preview && !s_juke.custom) { MusicPreview_Restore(); }
	Juke_ClearDraft(&s_juke.draft);
	if (s_juke.scan == MUSIC_READY) { MusicLibrary_Return(&s_juke.catalog); }
	SDL_free(s_juke.roms);
	SDL_free(s_juke.visible);
	SDL_zero(s_juke);
}

static int Juke_Rows(void)
{
	switch (s_juke.page)
	{
	case JB_TARGETS: return 1 + Juke_TargetCount();
	case JB_EDIT: return 3 + (int)s_juke.draft.count;
	case JB_SONGS: case JB_BANKS: return Juke_FirstSong() + (int)s_juke.count;
	case JB_DETAIL: return JB_USE + Juke_HasFinalLap();
	case JB_FINAL: return JB_LAP_CHOICES;
	case JB_MAP: return 1 + (int)s_juke.toneCount;
	case JB_CLOSED: case JB_PAGES: break;
	}
	return 0;
}

static int Juke_PinnedRows(void)
{
	if (s_juke.page == JB_SONGS || s_juke.page == JB_BANKS) { return Juke_Browser()->headers; }
	return s_juke.page == JB_TARGETS || s_juke.page == JB_EDIT;
}

static void Juke_PreparePage(void)
{
	struct JukeList *list = &s_juke.lists[s_juke.page];
	int rows = Juke_Rows();
	int pinned = Juke_PinnedRows();
	if (s_juke.page == JB_EDIT)
	{
		list->scroll.visibleRows = pinned + (FULLSCREEN_MENU_MAX_VISIBLE_ROWS - pinned) / 2;
	}
	FullScreenMenu_FollowScroll(&list->scroll, &list->row, rows);
	list->scroll.offset = SDL_min(list->scroll.offset, SDL_max(0, list->row - pinned));
	if (s_juke.page == JB_EDIT && list->scroll.offset + list->scroll.visibleRows >= rows - 1)
	{
		// Reset and Save together take one song's space.
		list->scroll.visibleRows++;
		list->scroll.offset = SDL_max(0, rows - list->scroll.visibleRows);
	}
	if (s_juke.page == JB_TARGETS || s_juke.page == JB_EDIT) { Juke_PrepareSummaries(list, rows); }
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
	Juke_PreparePage();
}

#include "MM_JukeboxDraw.c"

static void Juke_Back(void)
{
	switch (s_juke.page)
	{
	case JB_MAP: s_juke.page = s_juke.editing ? JB_DETAIL : JB_SONGS; break;
	case JB_FINAL: s_juke.page = JB_DETAIL; break;
	case JB_DETAIL:
		if (s_juke.mainSong.song && !s_juke.fromList) { Juke_ReturnToMain(false); }
		else if (s_juke.fromList) { Juke_Filter(JB_SONGS); }
		else { s_juke.page = JB_EDIT; }
		break;
	case JB_BANKS:
		s_juke.pending = 0;
		if (s_juke.preview && (!s_juke.prepared || s_juke.previewBank != s_juke.selection.bank) && !Juke_Play(s_juke.selection))
		{
			Juke_PreviewFailed();
		}
		if (s_juke.editing) { s_juke.page = JB_DETAIL; }
		else { Juke_Filter(JB_SONGS); }
		break;
	case JB_SONGS:
		s_juke.pending = 0;
		if (s_juke.mainSong.song) { Juke_ReturnToMain(false); }
		else if (s_juke.editing) { s_juke.page = JB_EDIT; }
		else { Juke_Close(); }
		break;
	case JB_EDIT:
		if (!s_juke.custom) { s_juke.page = JB_TARGETS; break; }
		Juke_Close();
		break;
	case JB_CLOSED: case JB_PAGES: case JB_TARGETS: Juke_Close(); break;
	}
}

static void Juke_UseBank(uint64_t bank, const char *label)
{
	if (!s_juke.editing) { s_juke.preferredBank = bank; }
	if (s_juke.selection.song && !*s_juke.bankName) { return; }
	Juke_Name(s_juke.bankName, label ? label : Juke_BankLabel(bank));
	if (s_juke.selection.song && bank != s_juke.selection.bank)
	{
		s_juke.selection = Juke_BankSelection(bank);
		s_juke.lists[JB_MAP] = (struct JukeList){0};
		if ((!s_juke.preview || !s_juke.prepared || s_juke.previewBank != bank) && !Juke_Play(s_juke.selection)) { Juke_PreviewFailed(); }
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
	int randomIndex = (int)c->bankCount + 1;
	int index = current == MUSIC_BANK_RANDOM ? randomIndex : 0;
	for (size_t i = 0; i < c->bankCount; i++)
	{
		if (c->banks[i].id == current) { index = (int)i + 1; break; }
	}
	index = FullScreenMenu_CycleChoice(index, randomIndex + 1, dir);
	Juke_UseBank(index == randomIndex ? MUSIC_BANK_RANDOM : index ? c->banks[index - 1].id : 0, NULL);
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
	if (row < b->headers || (!banks && row < first)) { s_juke.pending = 0; }
	if (!banks && !s_juke.editing && (buttons & BTN_SQUARE) && s_juke.toneCount && s_juke.prepared)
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
		uint64_t bank = row < first ? Juke_BankChoice(row) : s_juke.catalog.songs[s_juke.visible[row - first].song].bankId;
		if (confirm)
		{
			Juke_UseBank(bank, row < first ? NULL : s_juke.visible[row - first].name);
			Juke_Back();
			return;
		}
		if (!s_juke.preview || bank == s_juke.previewBank)
		{
			s_juke.pending = 0;
			return;
		}
		if (!Juke_PreviewDue((uint64_t)row + 1)) { return; }
		if (!Juke_Play(Juke_BankSelection(bank))) { s_juke.message = LNG_EXPANDED_JB_FAILED; }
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
	if (!confirm && !Juke_PreviewDue(song->id)) { return; }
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
		else if (!Juke_Play(s_juke.selection)) { s_juke.message = LNG_EXPANDED_JB_FAILED; }
	}
}

static void Juke_Editor(int row, bool confirm, u32 buttons)
{
	struct JukeDraft *d = &s_juke.draft;
	if (row == Juke_Rows() - 1)
	{
		if (confirm && Juke_Save()) { Juke_Back(); }
		else if (confirm) { s_juke.message = LNG_EXPANDED_JB_FAILED; }
		return;
	}
	if (row == Juke_Rows() - 2)
	{
		if (confirm)
		{
			Juke_ClearDraft(d);
			s_juke.lists[JB_EDIT].row = 1;
		}
		return;
	}
	size_t index = row ? (size_t)row - 1 : d->count;
	if ((buttons & BTN_SQUARE) && row)
	{
		s_juke.prepared = false;
		Juke_FreeItem(&d->items[index]);
		d->count--;
		memmove(d->items + index, d->items + index + 1, (d->count - index) * sizeof(*d->items));
		SDL_zeroa(s_juke.summaries);
	}
	else if (confirm)
	{
		if (row && s_juke.prepared && s_juke.item == index) { Juke_ShowDetails(); return; }
		s_juke.item = index;
		s_juke.selection = (struct MusicSelection){0};
		s_juke.prepared = false;
		s_juke.bankName[0] = 0;
		s_juke.songName[0] = 0;
		if (row && MusicCatalog_Song(&s_juke.catalog, d->items[index].song)) { Juke_Detail(d->items[index]); }
		else { Juke_Filter(JB_SONGS); }
	}
}

static void Juke_Map(int row, int dir, u32 buttons, bool confirm)
{
	bool reset = (buttons & BTN_SQUARE) != 0;
	if (!reset && !(row ? dir : confirm)) { return; }
	Uint64 seed = !row && !reset ? SDL_GetPerformanceCounter() : 0;
	s_juke.selection.count = 0;
	for (size_t i = 0; i < s_juke.toneCount; i++)
	{
		struct MusicMapping m = s_juke.mappings[i];
		if (!row || row == (int)i + 1)
		{
			if (reset) { continue; }
			if (!row)
			{
				bool drum = !s_juke.instruments || (m.pair.from.drum && s_juke.drums);
				unsigned count = drum ? s_juke.drums : s_juke.instruments;
				m.pair.to = (struct MusicTone){drum, (uint8_t)SDL_rand_r(&seed, (Sint32)count)};
			}
			else
			{
				unsigned n = s_juke.instruments;
				int to = m.pair.to.index + (m.pair.to.drum ? n : 0);
				to = FullScreenMenu_CycleChoice(to, n + s_juke.drums, dir);
				m.pair.to = (struct MusicTone){(unsigned)to >= n, (uint8_t)((unsigned)to >= n ? to - n : (unsigned)to)};
			}
			m.manual = true;
		}
		if (m.manual) { s_juke.corrections[s_juke.selection.count++] = m.pair; }
	}
	if (!Juke_Play(s_juke.selection)) { s_juke.message = LNG_EXPANDED_JB_FAILED; }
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
	if (s_juke.page == JB_TARGETS || s_juke.page == JB_EDIT)
	{
		if (confirm || !row || (buttons & BTN_SQUARE)) { s_juke.pending = 0; }
		else if (before != row || s_juke.pending) { Juke_PreviewAssignment(row); }
	}
	switch (s_juke.page)
	{
	case JB_TARGETS: Juke_TargetInput(row, confirm, buttons); break;
	case JB_EDIT: Juke_Editor(row, confirm, buttons); break;
	case JB_SONGS: case JB_BANKS: Juke_Library(row, confirm, buttons); break;
	case JB_MAP: Juke_Map(row, FullScreenMenu_ChoiceDirection(buttons), buttons, confirm); break;
	case JB_FINAL:
		if (confirm) { Juke_SetFinalLap(row); }
		break;
	case JB_DETAIL:
		row = Juke_DetailRow(row);
		if (row == JB_BANK) { Juke_BankInput(confirm, FullScreenMenu_ChoiceDirection(buttons)); }
		else if (confirm)
		{
			if (row == JB_MAPPING && s_juke.toneCount) { s_juke.page = JB_MAP; }
			else if (row == JB_CHANGE) { Juke_Filter(JB_SONGS); }
			else if (row == JB_LAP)
			{
				s_juke.lists[JB_FINAL].row = Juke_LapChoice();
				s_juke.page = JB_FINAL;
			}
			else if (row == JB_USE && s_juke.prepared)
			{
				if (s_juke.mainSong.song) { Juke_ReturnToMain(true); }
				else if (Juke_SetItem(&s_juke.draft, s_juke.item, s_juke.selection)) { s_juke.page = JB_EDIT; }
				else { s_juke.message = LNG_EXPANDED_JB_FAILED; }
			}
		}
		break;
	case JB_CLOSED: case JB_PAGES: break;
	}
}

static bool Juke_Update(u32 buttons)
{
	if (s_juke.page == JB_CLOSED) { return false; }
	enum JukePage previous = s_juke.page;
	if (s_juke.scan == MUSIC_SCANNING)
	{
		Juke_Scan();
		if (s_juke.scan != MUSIC_SCANNING) { SDL_zeroa(s_juke.summaries); }
		if (s_juke.scan == MUSIC_READY && (s_juke.page == JB_SONGS || s_juke.page == JB_BANKS)) { Juke_Filter(s_juke.page); }
	}
	if (MusicFiles_Active())
	{
		uint64_t selected = 0;
		if (MusicFiles_Update(buttons, &selected)) { return true; }
		Juke_Filter(JB_SONGS);
		if (selected) { Juke_Detail((struct MusicSelection){.song = selected}); }
		else if (s_juke.preview && !Juke_Play(s_juke.selection)) { s_juke.message = LNG_EXPANDED_JB_FAILED; }
	}
	else { Juke_Input(buttons); }
	if (s_juke.page == JB_CLOSED) { return false; }
	if (previous != s_juke.page)
	{
		if (s_juke.page == JB_EDIT)
		{
			s_juke.selection.finalLap = NULL;
			s_juke.prepared = false;
		}
		s_juke.pending = 0;
		SDL_zeroa(s_juke.summaries);
	}
	Juke_PreparePage();
	Juke_Draw();
	return true;
}

static bool Juke_InEditor(void) { return s_juke.page != JB_CLOSED; }
