#ifndef NATIVE_CHARACTER_FAVORITES_H
#define NATIVE_CHARACTER_FAVORITES_H

#include <stdbool.h>

// Prepare once per roster. Queries never read the file or expose a partial load.
bool NativeCharacterFavorites_Prepare(void);

// NULL identity denotes a retail family.
bool NativeCharacterFavorites_Has(int entry, const char *identity);
bool NativeCharacterFavorites_Set(int entry, const char *identity, bool favorite);

#endif
