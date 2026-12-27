#include "../nsf/nsf.h"

/* Verified SCUS-94154 extent inventory. Require the complete revision, including
 * the archive with no music, so a truncated image cannot publish a partial set. */
static const unsigned char archives[] = {
	2,3,6,7,8,9,10,12,13,14,15,16,17,18,19,21,22,23,24,25,26,27,28,29,30,31,
	32,33,34,35,36,37,38,39,40,41,59,60
};

const struct RomMusic g_crash2 = {
	.id = NATIVE_DISC_IMAGE_CRASH2_US, .name = "Crash 2", .folder = "crash2-scus94154", .metadata = "crash2.toml",
	.nsf = &(const struct NsfLayout){.archives = archives, .count = SDL_arraysize(archives), .emptyArchive = 0x3b}
};
