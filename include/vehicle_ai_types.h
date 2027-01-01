#ifndef VEHICLE_AI_TYPES_H
#define VEHICLE_AI_TYPES_H
#include <stdbool.h>
#include <stdint.h>
#include <race_field_limits.h>

// Decision/execution abilities, 0..100. These never modify vehicle physics.
typedef struct
{
	unsigned char turning, powerslide, boostTiming, shortcuts;
	unsigned char jumps, traffic, items, consistency;
} VehAIAbilities;

// A per-race snapshot for Arcade, Cup and League opponents. Other drivers
// leave enabled clear. No rating or vehicle constants are stored here.
typedef struct
{
	unsigned char line, awareness, defence, recovery, composure;
	unsigned char aggression, risk, revenge, patience, adaptability, flair, rivalry;
	// How often a driver misses an opening or settles for a shorter chain.
	unsigned char slideGap;
	unsigned char rivalSlot; // driver ID + 1, zero if absent
	bool enabled;
	unsigned char shortcutIntent; // chance to consider a cut, zero uses the difficulty preset
} VehAIStyle;

// Event-owned skills, rolled in Arcade or projected from a League career.
// These are ratings, before the controller maps
// them to its steering, clearance and timing thresholds.
typedef struct
{
	VehAIAbilities talent;
	unsigned char line, awareness, defence, recovery, composure;
} VehAIRaceSkills;

typedef struct
{
	uint64_t custom;
	uint32_t seed, raceSeed;
	short character;
	unsigned char overall;
	VehAIRaceSkills skills;
	unsigned char aggression, risk, patience, adaptability;
	unsigned char entryChance, doubleChance, tripleChance, precision, chainRecovery;
} VehAIRaceProfile;

typedef struct
{
	uint32_t seed; // Draw stream for new entrants only, retained across Cup rounds.
	VehAIRaceProfile slots[RACE_FIELD_CONFIG_MAX_RACERS];
} VehAIEventField;

enum { VEH_AI_MANOEUVRE_POINTS = 10 };

// Snapshot-owned intent, never physical state. No borrowed level pointers.
typedef struct
{
	short points[VEH_AI_MANOEUVRE_POINTS][3];
	unsigned short speeds[VEH_AI_MANOEUVRE_POINTS];
	unsigned char count, ticks, selected, yieldAction, preparing;
	short turnStat, accelStat, engineSpeed;
	unsigned short planned, rejected;
} VehAIManoeuvreState;

typedef struct
{
	short lap;
	unsigned char index, option;
	bool active, passedGate;
} VehAIRoadChoiceState;

typedef struct
{
	unsigned char index, ticks, furthest;
	bool passed : 1;
	bool airBrake : 1;
	bool flight : 1;
	bool landed : 1;
} VehAIArcState;

#endif
