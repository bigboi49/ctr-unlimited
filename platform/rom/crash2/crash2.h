#ifndef CTR_MUSIC_CRASH2_H
#define CTR_MUSIC_CRASH2_H
#include <SDL3/SDL.h>
#include <platform/music/native_music_catalog.h>

#define CRASH2_FOLDER "crash2-scus94154"
typedef bool (*Crash2Visitor)(void *context, unsigned archive, unsigned eid, unsigned section,
                              const unsigned char *seq, size_t length, const unsigned char *bank, size_t size);
bool Crash2_Visit(const char *path, Crash2Visitor visitor, void *context, SDL_AtomicInt *cancel);
bool Crash2_Export(const char *path, const char *directory, SDL_AtomicInt *cancel);
bool Crash2_Scan(struct MusicCatalog *catalog, const char *directory, const char *installed, SDL_AtomicInt *cancel);
#endif
