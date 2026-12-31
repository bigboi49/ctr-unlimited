#pragma once
#include <platform/music/music_sequence.h>

struct MusicCheckpoint
{
	uint64_t song, bank, previousSong, previousBank;
	uint32_t songBase, songBytes, corrections;
	bool temporary;
	uint8_t event;
	struct MusicCorrection mapping[MUSIC_TONES];
	uint16_t finalLapItem;
	bool loadingSongBank, pendingSongSamples, retailBound;
};

void MusicCheckpoint_Capture(struct MusicCheckpoint *state);
void MusicCheckpoint_Restore(const struct MusicCheckpoint *state);
