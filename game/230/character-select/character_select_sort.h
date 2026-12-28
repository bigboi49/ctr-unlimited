#ifndef CTR_CHARACTER_SELECT_SORT_H
#define CTR_CHARACTER_SELECT_SORT_H

#include <stdint.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <platform/config/native_config.h>

enum CharacterSource { CHARACTER_SOURCE_ALL, CHARACTER_SOURCE_RETAIL, CHARACTER_SOURCE_CUSTOM, CHARACTER_SOURCE_COUNT };

struct CharacterFilter
{
	int order;
	int source;
	int engine; // Zero means all, otherwise class + 1.
	int author;
	bool favorites;
};

enum CharacterPickerPage
{
	CHAR_PICK_CLOSED, CHAR_PICK_ORDER, CHAR_PICK_FILTERS,
	CHAR_PICK_SOURCE, CHAR_PICK_ENGINE, CHAR_PICK_AUTHOR, CHAR_PICK_FAVORITE, CHAR_PICK_RESET
};

struct CharacterPicker
{
	enum CharacterPickerPage page;
	int selected;
	bool empty;
};

static inline int CharacterPicker_Count(enum CharacterPickerPage page, int engines, int authors)
{
	switch (page)
	{
	case CHAR_PICK_ORDER: return CHARACTER_SORT_COUNT;
	case CHAR_PICK_FILTERS: return CHAR_PICK_RESET - CHAR_PICK_SOURCE + 1;
	case CHAR_PICK_SOURCE: return CHARACTER_SOURCE_COUNT;
	case CHAR_PICK_ENGINE: return engines + 1;
	case CHAR_PICK_AUTHOR: return authors + 1;
	case CHAR_PICK_FAVORITE: return 2;
	case CHAR_PICK_CLOSED:
	case CHAR_PICK_RESET: break;
	}
	return 0;
}

static inline int CharacterPicker_Current(enum CharacterPickerPage page, const struct CharacterFilter *filter)
{
	switch (page)
	{
	case CHAR_PICK_ORDER: return filter->order;
	case CHAR_PICK_SOURCE: return filter->source;
	case CHAR_PICK_ENGINE: return filter->engine;
	case CHAR_PICK_AUTHOR: return filter->author;
	case CHAR_PICK_FAVORITE: return filter->favorites;
	case CHAR_PICK_CLOSED:
	case CHAR_PICK_FILTERS:
	case CHAR_PICK_RESET: break;
	}
	return 0;
}

static inline void CharacterPicker_Open(struct CharacterPicker *picker, enum CharacterPickerPage page,
                                        const struct CharacterFilter *filter)
{
	*picker = (struct CharacterPicker){.page = page, .selected = CharacterPicker_Current(page, filter)};
}

static inline void CharacterPicker_Back(struct CharacterPicker *picker)
{
	if (picker->page >= CHAR_PICK_SOURCE)
	{
		*picker = (struct CharacterPicker){.page = CHAR_PICK_FILTERS, .selected = picker->page - CHAR_PICK_SOURCE};
	}
	else { *picker = (struct CharacterPicker){0}; }
}

// Return true when a choice is ready to apply, false when entering a submenu.
static inline bool CharacterPicker_Choose(struct CharacterPicker *picker, struct CharacterFilter *filter)
{
	switch (picker->page)
	{
	case CHAR_PICK_FILTERS:
		if (picker->selected == CHAR_PICK_RESET - CHAR_PICK_SOURCE)
		{
			*filter = (struct CharacterFilter){.order = filter->order};
			break;
		}
		CharacterPicker_Open(picker, CHAR_PICK_SOURCE + picker->selected, filter);
		return false;
	case CHAR_PICK_ORDER: filter->order = picker->selected; break;
	case CHAR_PICK_SOURCE: filter->source = picker->selected; break;
	case CHAR_PICK_ENGINE: filter->engine = picker->selected; break;
	case CHAR_PICK_AUTHOR: filter->author = picker->selected; break;
	case CHAR_PICK_FAVORITE: filter->favorites = picker->selected != 0; break;
	case CHAR_PICK_CLOSED:
	case CHAR_PICK_RESET: return false;
	}
	return true;
}

struct CharacterSortItem
{
	int entry;
	const char *name;
	const char *identity;
	const char *authorName;
	int engine;
	int author;
	int64_t createdAt;
	bool favorite;
};

struct CharacterSortKey
{
	const struct CharacterSortItem *item;
	int64_t priority;
	bool alphabetical;
};

static inline int CharacterSort_CompareAuthor(const void *a, const void *b)
{
	const struct CharacterSortKey *left = a, *right = b;
	int order = strcmp(left->item->authorName, right->item->authorName);
	return order ? order : (int)(left->priority - right->priority);
}

// Group equal names in the existing sort scratch space, then number authors
// in roster order. Index zero is reserved for the unfiltered choice.
static inline int CharacterSort_IndexAuthors(struct CharacterSortItem *items, int count,
                                             struct CharacterSortKey *keys, const char **authors)
{
	int used = 0;
	for (int i = 0; i < count; i++)
	{
		if (!items[i].authorName || !items[i].authorName[0]) { continue; }
		keys[used++] = (struct CharacterSortKey){.item = &items[i], .priority = i};
	}
	if (!used) { return 0; }
	qsort(keys, used, sizeof(*keys), CharacterSort_CompareAuthor);
	int first = 0;
	for (int i = 0; i < used; i++)
	{
		if (strcmp(keys[first].item->authorName, keys[i].item->authorName)) { first = i; }
		items[keys[i].priority].author = (int)keys[first].priority;
	}
	int total = 0;
	for (int i = 0; i < count; i++)
	{
		if (!items[i].authorName || !items[i].authorName[0]) { continue; }
		int representative = items[i].author;
		if (representative == i)
		{
			authors[++total] = items[i].authorName;
			items[i].author = total;
		}
		else { items[i].author = items[representative].author; }
	}
	return total;
}

static inline bool CharacterFilter_Matches(const struct CharacterFilter *filter, const struct CharacterSortItem *item)
{
	const int source = item->identity ? CHARACTER_SOURCE_CUSTOM : CHARACTER_SOURCE_RETAIL;
	return (!filter->source || filter->source == source) &&
	       (!filter->engine || filter->engine == item->engine + 1) &&
	       (!filter->author || filter->author == item->author) &&
	       (!filter->favorites || item->favorite);
}

static inline int CharacterSort_Compare(const void *a, const void *b)
{
	const struct CharacterSortKey *left = a, *right = b;
	if (left->priority != right->priority) { return left->priority > right->priority ? -1 : 1; }
	if (left->alphabetical)
	{
		const unsigned char *x = (const unsigned char *)left->item->name;
		const unsigned char *y = (const unsigned char *)right->item->name;
		while (*x && toupper(*x) == toupper(*y)) { x++; y++; }
		if (toupper(*x) != toupper(*y)) { return toupper(*x) - toupper(*y); }
		if (left->item->identity && right->item->identity)
		{
			return strcmp(left->item->identity, right->item->identity);
		}
	}
	return left->item->entry - right->item->entry;
}

// Default order follows entry IDs. Only sort when applying a changed view.
static inline int CharacterSort_Prepare(const struct CharacterSortItem *items, int count,
                                       const struct CharacterFilter *filter, struct CharacterSortKey *keys)
{
	int used = 0;
	for (int i = 0; i < count; i++)
	{
		const struct CharacterSortItem *item = &items[i];
		if (!CharacterFilter_Matches(filter, item)) { continue; }
		struct CharacterSortKey key = {.item = item};
		switch (filter->order)
		{
		case CHARACTER_SORT_NAME: key.alphabetical = true; break;
		case CHARACTER_SORT_CUSTOM: key.priority = item->identity != NULL; break;
		case CHARACTER_SORT_ENGINE: key.priority = -item->engine; break;
		case CHARACTER_SORT_FAVORITES: key.priority = item->favorite; break;
		case CHARACTER_SORT_RECENT: key.priority = item->createdAt; break;
		}
		keys[used++] = key;
	}
	if (used > 1 && filter->order != CHARACTER_SORT_DEFAULT)
	{
		qsort(keys, used, sizeof(*keys), CharacterSort_Compare);
	}
	return used;
}

// Restore the parent under the cursor across permutations. False means it
// was filtered out, so the caller should release the explicit engine choice.
static inline bool CharacterSort_UpdateEntries(int *entries, int *cursor, const struct CharacterSortKey *keys, int count)
{
	int previous = entries[*cursor];
	*cursor = 0;
	for (int i = 0; i < count; i++)
	{
		entries[i] = keys[i].item->entry;
		if (entries[i] == previous) { *cursor = i; }
	}
	return count > 0 && entries[*cursor] == previous;
}

#endif
