#ifndef LOAD_ROSTER_H
#define LOAD_ROSTER_H

#include <game/custom-characters/character_skins.h>
#include <platform/config/native_config.h>

// A family's parent in a prepared roster, or one of its members once drawn.
struct LOAD_RosterEntry
{
	s16 baseID;
	const struct NativeCharacterMetadata *custom;
	bool skinsOnly;
};

// Prepared with LOAD_RosterPrepareAvailable and freed with LOAD_RosterRelease.
struct LOAD_Roster
{
	struct LOAD_RosterEntry *entries;
	int count;
	int mode;
};

// The driver races a member of the entry's family.
static inline bool LOAD_RosterEntryMatchesDriver(const struct LOAD_RosterEntry *entry, int driverID)
{
	int family = CustomCharacter_Family(entry->baseID, entry->custom);
	return family != CUSTOM_CHARACTER_FAMILY_NONE && family == CustomCharacter_DriverFamily(driverID);
}

static inline void LOAD_RosterAddAvailable(struct LOAD_Roster *roster, struct LOAD_RosterEntry entry, int occupiedDrivers)
{
	for (int driver = 0; driver < occupiedDrivers; driver++)
	{
		if (LOAD_RosterEntryMatchesDriver(&entry, driver)) { return; }
	}
	roster->entries[roster->count++] = entry;
}

// One entry per family, for its parent. Retail unlock rules never apply to custom
// parents, and a locked retail family hides its skins too. Exclusion is by family,
// so a custom and its compatibility base remain independent candidates, while a
// skin excludes its parent. An allocation failure leaves the roster empty.
static inline void LOAD_RosterPrepareAvailable(struct LOAD_Roster *roster, int occupiedDrivers,
                                               int mode, b32 (*isUnlocked)(s16))
{
	int retailCount = mode == BOT_SELECTION_RANDOM_CUSTOM ? 0 : GAME_CHARACTER_COUNT;
	int customCount = mode == BOT_SELECTION_PREDETERMINED ? 0 : CustomCharacter_PrepareAvailableCount();
	roster->mode = mode;
	roster->count = 0;
	roster->entries = malloc((size_t)(retailCount + customCount) * sizeof(*roster->entries));
	if (roster->entries == NULL) { return; }
	for (int id = 0; id < retailCount; id++)
	{
		if (mode != BOT_SELECTION_RANDOM_UNLOCKED || isUnlocked(id))
		{
			LOAD_RosterAddAvailable(roster, (struct LOAD_RosterEntry){.baseID = id}, occupiedDrivers);
		}
	}
	bool retailSkinAdded[GAME_CHARACTER_COUNT] = {false};
	for (int index = 0; index < customCount; index++)
	{
		const struct NativeCharacterMetadata *custom = CustomCharacter_AvailableEntry(index);
		int retailID;
		const struct NativeCharacterMetadata *parent;
		if (NativeCharacterLibrary_SkinParent(custom, &retailID, &parent))
		{
			if (mode == BOT_SELECTION_RANDOM_CUSTOM && parent == NULL && !retailSkinAdded[retailID])
			{
				retailSkinAdded[retailID] = true;
				LOAD_RosterAddAvailable(roster, (struct LOAD_RosterEntry){.baseID = retailID, .skinsOnly = true}, occupiedDrivers);
			}
			continue;
		}
		LOAD_RosterAddAvailable(roster, (struct LOAD_RosterEntry){
			.baseID = CustomCharacter_GetBaseID(custom->base), .custom = custom,
		}, occupiedDrivers);
	}
}

static inline int LOAD_RosterMemberCount(const struct LOAD_RosterEntry *entry)
{
	int count = CustomCharacter_FamilyMemberCount(CustomCharacter_Family(entry->baseID, entry->custom));
	return entry->skinsOnly ? count - 1 : count;
}

// Skip the retail parent when only its custom skins qualify.
static inline struct LOAD_RosterEntry LOAD_RosterMember(const struct LOAD_RosterEntry *entry, int index)
{
	if (entry->skinsOnly) { index++; }
	const struct NativeCharacterMetadata *custom = CustomCharacter_FamilyMember(CustomCharacter_Family(entry->baseID, entry->custom), index);
	if (index == 0 || custom == NULL) { return *entry; }
	return (struct LOAD_RosterEntry){.baseID = (s16)CustomCharacter_GetBaseID(custom->base), .custom = custom};
}

static inline void LOAD_RosterRelease(struct LOAD_Roster *roster)
{
	free(roster->entries);
	roster->entries = NULL;
	roster->count = 0;
}

// Consume an existing cup opponent's family without reassigning its resource snapshot,
// so it keeps the member it drew.
static inline bool LOAD_RosterRetainDriver(struct LOAD_Roster *roster, int driverID)
{
	for (int index = 0; index < roster->count; index++)
	{
		if (roster->entries[index].skinsOnly && !CustomCharacter_IsSelected(driverID)) { continue; }
		if (LOAD_RosterEntryMatchesDriver(&roster->entries[index], driverID))
		{
			memmove(&roster->entries[index], &roster->entries[index + 1],
			        (roster->count - index - 1) * sizeof(roster->entries[0]));
			roster->count--;
			return true;
		}
	}
	return false;
}

static inline void LOAD_RosterSelectDriver(const struct LOAD_RosterEntry *entry, int driverID)
{
	CustomCharacter_Select(driverID, entry->custom);
	data.characterIDs[driverID] = entry->baseID;
}

// Publish only the admitted configured field. Managed/retail rosters pass zero
// and retain custom resources only for their humans (including hub partners).
static inline void LOAD_RosterFinalize(int humanCount, int admittedRacers)
{
	sdata->loadedRaceFieldSize = admittedRacers;
	CustomCharacter_ClearDriversFrom(admittedRacers > humanCount ? admittedRacers : humanCount);
}

#endif
