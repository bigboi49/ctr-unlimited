#include <common.h>

u32 howl_InstrumentPitch(int basePitch, int pitchIndex, u32 distort)
{
	int noteOffset = CTR_MipsSra((s32)distort, 6) - 2;

	// Imported MIDI notes and bends can extend past the retail table.
	// Fold by octaves and compensate in the fixed-point shift.
	enum { OCTAVE = 12, PITCH_SHIFT = 12, MAX_PITCH = 0x4000 };
	int key = pitchIndex + noteOffset;
	int shift = PITCH_SHIFT;
	while (key < 0)
	{
		key += OCTAVE;
		shift++;
	}
	while (key >= (int)len(GAME_NOTE_FREQUENCY) && shift > 0)
	{
		key -= OCTAVE;
		shift--;
	}
	if (key >= (int)len(GAME_NOTE_FREQUENCY)) { return MAX_PITCH; }
	u64 freq = ((u64)GAME_NOTE_FREQUENCY[key] * basePitch) >> shift;
	unsigned fraction = distort & 0x3f;
	if (fraction)
	{
		// The fixed-point multiplier already needs 33 bits at unity pitch.
		freq = (freq * (0x100000 + GAME_DISTORT_CONST_MUSIC[fraction])) >> 20;
	}
	return freq > MAX_PITCH ? MAX_PITCH : (u32)freq;
}
