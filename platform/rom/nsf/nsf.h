#ifndef CTR_MUSIC_NSF_H
#define CTR_MUSIC_NSF_H
#include <SDL3/SDL.h>
#include <platform/music/native_music_catalog.h>

#include <platform/native_disc_image.h>

struct NsfGame
{
	enum NativeDiscImageId id;
	const char *name, *folder, *metadata;
	const unsigned char *archives;
	size_t count;
	unsigned emptyArchive;
	unsigned (*directory)(unsigned number);
	bool (*firstSector)(struct NativeDiscImage *disc, unsigned number, unsigned *sector);
};

extern const struct NsfGame g_crash1, g_crash2, g_crash3;
const struct NsfGame *Nsf_Game(enum NativeDiscImageId id);
const struct NsfGame *Nsf_Folder(const char *folder);

typedef bool (*NsfVisitor)(void *context, unsigned archive, unsigned eid, unsigned section,
                              const unsigned char *seq, size_t length, const unsigned char *bank, size_t size);
bool Nsf_Visit(const struct NsfGame *game, const char *path, NsfVisitor visitor, void *context, SDL_AtomicInt *cancel);
bool Nsf_Export(const struct NsfGame *game, const char *path, const char *directory, SDL_AtomicInt *cancel);
bool Nsf_Scan(const struct NsfGame *game, struct MusicCatalog *catalog, const char *directory, const char *installed, SDL_AtomicInt *cancel);
#endif
