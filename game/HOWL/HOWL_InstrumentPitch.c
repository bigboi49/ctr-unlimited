#include <common.h>

u32 howl_InstrumentPitch(int basePitch, int pitchIndex, u32 distort)
{
	u32 distortIndex;
	u32 freq;
	u32 distortScale;
	int noteOffset = CTR_MipsSra((s32)distort, 6) - 2;

	// Imported MIDI notes and bends can extend past the retail table.
	// Fold by octaves and compensate in the fixed-point shift.
	enum { OCTAVE = 12, PITCH_SHIFT = 12, MAX_PITCH = 0x4000 };
	int key = pitchIndex + noteOffset;
	int shift = PITCH_SHIFT;
	if (key < 0)
	{
		key += OCTAVE;
		shift++;
	}
	while (key >= (int)len(GAME_NOTE_FREQUENCY))
	{
		key -= OCTAVE;
		shift--;
	}
	freq = CTR_MipsSrl(CTR_MipsMulLo(GAME_NOTE_FREQUENCY[key], basePitch), shift);

	distortIndex = distort & 0x3f;
	if (shift != PITCH_SHIFT)
	{
		distortScale = 0x100000 + GAME_DISTORT_CONST_MUSIC[distortIndex];
		freq = (u32)(((u64)freq * distortScale) >> 20);
		return freq > MAX_PITCH ? MAX_PITCH : freq;
	}

	if (distortIndex != 0)
	{
		distortScale = CTR_MipsAddLo(GAME_DISTORT_CONST_MUSIC[distortIndex], 0x100000);
		freq = CTR_MipsSrl(CTR_MipsMulLo((u16)freq, distortScale), 20);
	}

	return freq & 0xffff;
}
