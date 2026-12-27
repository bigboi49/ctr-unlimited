#include "../nsf/nsf.h"
#include <platform/native_bytes.h>

// SCUS-94900 archives with music. The NSD indexes a complete, uncompressed
// copy after the compressed pages, so no decompression is needed.
static const unsigned char archives[] = {
	0x03,0x05,0x06,0x07,0x08,0x09,0x0a,0x0c,0x0e,0x0f,0x11,0x12,0x13,0x14,
	0x15,0x16,0x17,0x18,0x19,0x1a,0x1b,0x1c,0x1d,0x1e,0x1f,0x20,0x21,0x22,
	0x23,0x24,0x25,0x28,0x29,0x2a,0x2c,0x2e,0x33,0x34,0x37,0x38,0x39
};

static bool FirstSector(struct NativeDiscImage *disc, unsigned number, unsigned *sector)
{
	enum { UNCOMPRESSED_SECTOR = 0x418 };
	unsigned char header[NATIVE_DISC_IMAGE_FORM1_DATA_SIZE];
	struct NativeDiscImageFile file;
	char name[32];
	SDL_snprintf(name, sizeof(name), "S%X/S%07X.NSD", number / 16, number);
	if (!NativeDiscImage_FindFileFrom(disc, name, &file) || file.size < sizeof(header) ||
	    !NativeDiscImage_ReadDataSectorsFrom(disc, &file, 0, 1, header)) { return false; }
	*sector = NativeBytes_ReadLE32(header + UNCOMPRESSED_SECTOR);
	return true;
}

const struct RomMusic g_crash1 = {
	.id = NATIVE_DISC_IMAGE_CRASH1_US, .name = "Crash 1", .folder = "crash1-scus94900", .metadata = "crash1.toml",
	.nsf = &(const struct NsfLayout){.archives = archives, .count = SDL_arraysize(archives), .firstSector = FirstSector}
};
