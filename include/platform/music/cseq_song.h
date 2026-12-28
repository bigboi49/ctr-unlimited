#pragma once

// Standalone SEQ instruments store down/up semitone ranges in the two
// reserved bytes. The tag distinguishes a fixed pitch from a legacy CSEQ.
enum { CSEQ_BEND_TAG = 0x80 };

// Local song indices within a loaded CSEQ song pack. These are relative to
// whatever song pack is currently resident.
enum CseqSong
{
	CSEQ_SONG_LEVEL = 0,
	CSEQ_SONG_AKU = 1,
	CSEQ_SONG_UKA = 2,
};
