#include "../seq/sony_seq.h"
#include <platform/native_external_file.h>

/* In the NTSC-U KART.HWL, slots 270..527 are outside bank 0, FX,
 * engines and all driver banks. Relocate both tables together. */
enum { MUSIC_SLOT_FIRST = 270, MUSIC_SLOT_END = 528 };

static bool Chunk(FILE *file, const char tag[4], size_t size)
{
	unsigned char header[8];
	memcpy(header, tag, 4);
	NativeBytes_WriteLE32(header + 4, (unsigned)size);
	return fwrite(header, 1, sizeof(header), file) == sizeof(header);
}

static bool WriteSca(FILE *file, const void *context)
{
	const struct ConvertedSong *song = context;
	unsigned char bank[CUSTOM_SCA_SECTOR] = {0};
	NativeBytes_WriteLE16(bank, song->waves);
	for (unsigned i = 0; i < song->waves; i++)
	{
		NativeBytes_WriteLE16(bank + 2 + i * 2, MUSIC_SLOT_FIRST + i);
	}
	if (fwrite("SCA\1", 1, 4, file) != 4 || !Chunk(file, "BANK", sizeof(bank) + song->sampleBytes) ||
	    fwrite(bank, 1, sizeof(bank), file) != sizeof(bank) ||
	    fwrite(song->samples, 1, song->sampleBytes, file) != song->sampleBytes ||
	    !Chunk(file, "CSEQ", song->size) || fwrite(song->bytes, 1, 8, file) != 8) { return false; }
	size_t offset = 8;
	for (unsigned i = 0; i < song->bytes[4]; i++)
	{
		unsigned char tone[12];
		memcpy(tone, song->bytes + offset, sizeof(tone));
		unsigned wave = NativeBytes_ReadLE16(tone + 6);
		if (wave >= song->waves) { return false; }
		NativeBytes_WriteLE16(tone + 6, MUSIC_SLOT_FIRST + wave);
		if (fwrite(tone, 1, sizeof(tone), file) != sizeof(tone)) { return false; }
		offset += sizeof(tone);
	}
	size_t rest = song->size - offset;
	return fwrite(song->bytes + offset, 1, rest, file) == rest &&
	       Chunk(file, "SIZE", song->waves * 2) && fwrite(song->sizes, 2, song->waves, file) == song->waves;
}

bool SonySeq_SaveSca(const char *path, const struct ConvertedSong *song)
{
	if (!song->waves || song->waves > MUSIC_SLOT_END - MUSIC_SLOT_FIRST || !song->samples || !song->sizes ||
	    song->size > sizeof(song->bytes) || song->size % 4 || song->bytes[5] ||
	    song->size <= 8u + song->bytes[4] * 12u) { return false; }
	return NativeExternalFile_PublishNew(NativeExternalFile_Stage(path, WriteSca, song), path);
}
