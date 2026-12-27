#pragma once
#include "../rom_music.h"

bool CrashBash_Visit(const char *path, RomMusicVisitor visitor, void *context, SDL_AtomicInt *cancel);
