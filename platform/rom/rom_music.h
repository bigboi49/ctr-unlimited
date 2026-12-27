#ifndef CTR_ROM_MUSIC_H
#define CTR_ROM_MUSIC_H
#include <SDL3/SDL.h>
#include <platform/music/native_music_catalog.h>

#include <platform/native_disc_image.h>

struct RomMusic
{
	enum NativeDiscImageId id;
	const char *name, *folder, *metadata;
	const struct NsfLayout *nsf;
};

extern const struct RomMusic g_crash1, g_crash2, g_crash3, g_crashBash;
const struct RomMusic *RomMusic_Game(enum NativeDiscImageId id);
const struct RomMusic *RomMusic_Folder(const char *folder);

typedef bool (*RomMusicVisitor)(void *context, unsigned archive, unsigned eid, unsigned section,
                              const unsigned char *seq, size_t length, const unsigned char *bank, size_t size);
bool RomMusic_Export(const struct RomMusic *game, const char *path, const char *directory, SDL_AtomicInt *cancel);
bool RomMusic_Scan(const struct RomMusic *game, struct MusicCatalog *catalog, const char *directory, const char *installed, SDL_AtomicInt *cancel);
#endif
