#ifndef NATIVE_TRACK_STAGES_H
#define NATIVE_TRACK_STAGES_H
#include <stdint.h>

// Optional native LEV extension at 0x1c. Indices refer to the main nav table.
enum { TRACK_PORTAL_LAP = 1, TRACK_STAGES = 2, TRACK_STAGE_MAX = 7 };
enum { TRACK_GATE_FINISH, TRACK_GATE_SPLIT, TRACK_GATE_PORTAL };
enum { TRACK_OPEN_DECK_CORNERS = 1, TRACK_SPLIT_OFFSETS = 2 };
struct TrackGate
{
	uint16_t first, last, halfWidth, kind;
};
struct TrackStages
{
	char magic[4];
	uint16_t format, count, frames, options;
	struct TrackGate gates[];
};
// Optional signed lateral centres, in native units, immediately after all
// gates. Positive points left along the split plane. The NAV stays put.
static inline int TrackStages_SplitOffset(const struct TrackStages *course, int stage)
{
	if (!(course->options & TRACK_SPLIT_OFFSETS)) { return 0; }
	const int16_t *offsets = (const int16_t *)(course->gates + course->count);
	return offsets[stage];
}
#endif
