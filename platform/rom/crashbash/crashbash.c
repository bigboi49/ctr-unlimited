#include "crashbash.h"
#include "../../music/seq/sony_seq.h"
#include <platform/native_bytes.h>

const struct RomMusic g_crashBash = {
	.id = NATIVE_DISC_IMAGE_CRASHBASH_US, .name = "Crash Bash",
	.folder = "crashbash-scus94570", .metadata = "crashbash.toml"
};

// SCUS-94570 stores DAT sector/byte-count pairs in the executable.
enum
{
	SECTOR = NATIVE_DISC_IMAGE_FORM1_DATA_SIZE, INDEX = 0x3f1c8, ENTRY = 8,
	EXTRA = (0x3f730 - INDEX) / ENTRY,
	MAX_PACK = SONY_VAB_LIMIT + 3 * SONY_SEQ_LIMIT + 20
};

_Static_assert(INDEX % SECTOR + (EXTRA + 3) * ENTRY <= SECTOR, "DAT music index fits one sector");

static bool VisitPack(unsigned id, const unsigned char *pack, unsigned size, unsigned char *bank,
                      RomMusicVisitor visitor, void *context)
{
	// Offsets to VB, VH and two or three standalone SEQs.
	unsigned vb = NativeBytes_ReadLE32(pack);
	if (vb != 16 && vb != 20) { return false; }
	unsigned vh = NativeBytes_ReadLE32(pack + 4), first = NativeBytes_ReadLE32(pack + 8);
	if (vb >= vh || vh >= first || first >= size || first - vb > SONY_VAB_LIMIT) { return false; }
	memcpy(bank, pack + vh, first - vh);
	memcpy(bank + first - vh, pack + vb, vh - vb);

	// Each pack repeats the same opening sequence. Keep it once.
	unsigned start = first;
	for (unsigned i = 12; i <= vb; i += 4)
	{
		unsigned end = i == vb ? size : NativeBytes_ReadLE32(pack + i);
		// The game appends a duplicate end-of-track event.
		if (end > size || end <= start + 19 || memcmp(pack + start, "pQES", 4) ||
		    memcmp(pack + end - 4, "\0\xff\x2f\0", 4)) { return false; }
		if ((start != first || id == 0) &&
		    !visitor(context, id, start, 0, pack + start, end - start - 4, bank, first - vb)) { return false; }
		start = end;
	}
	return true;
}

bool CrashBash_Visit(const char *path, RomMusicVisitor visitor, void *context, SDL_AtomicInt *cancel)
{
	struct NativeDiscImage *disc = NativeDiscImage_OpenReader(path);
	if (!disc) { return false; }
	struct NativeDiscImageFile exe, dat;
	unsigned char index[SECTOR];
	unsigned char *pack = SDL_malloc(MAX_PACK + SECTOR);
	unsigned char *bank = SDL_malloc(SONY_VAB_LIMIT);
	bool ok = pack && bank && NativeDiscImage_FindFileFrom(disc, "SCUS_945.70", &exe) &&
	          NativeDiscImage_FindFileFrom(disc, "CRASHBSH/CRASHBSH.DAT", &dat) &&
	          NativeDiscImage_ReadDataSectorsFrom(disc, &exe, INDEX / SECTOR, 1, index);
	// Relative to DAT entry 279. Entry 301 has an empty bank.
	static const unsigned char packs[] = {
		0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 23, 24,
		EXTRA, EXTRA + 1, EXTRA + 2
	};
	for (size_t n = 0; ok && n < SDL_arraysize(packs); n++)
	{
		unsigned i = packs[n];
		const unsigned char *entry = index + INDEX % SECTOR + i * ENTRY;
		unsigned sector = NativeBytes_ReadLE32(entry), size = NativeBytes_ReadLE32(entry + 4);
		ok = !(cancel && SDL_GetAtomicInt(cancel)) && size >= 20 && size <= MAX_PACK &&
		     NativeDiscImage_ReadDataSectorsFrom(disc, &dat, sector, (size + SECTOR - 1) / SECTOR, pack) &&
		     VisitPack(i, pack, size, bank, visitor, context);
	}
	SDL_free(bank);
	SDL_free(pack);
	NativeDiscImage_CloseReader(disc);
	return ok;
}
