#pragma once
#include "../rom_music.h"

struct NsfLayout
{
	const unsigned char *archives;
	size_t count;
	unsigned emptyArchive;
	unsigned (*directory)(unsigned number);
	bool (*firstSector)(struct NativeDiscImage *disc, unsigned number, unsigned *sector);
};

bool Nsf_Visit(const struct NsfLayout *game, const char *path, RomMusicVisitor visitor, void *context, SDL_AtomicInt *cancel);
