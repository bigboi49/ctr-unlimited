#ifndef CTR_NATIVE_ROAD_PACK_H
#define CTR_NATIVE_ROAD_PACK_H
#include <stddef.h>

// Returns a verified buffer for a supported track. The caller owns it.
unsigned char *NativeRoadPack_Load(const char *identity, const char *level, size_t *size);
unsigned char *NativeRoadPack_LoadOriginal(int level, size_t *size);

#endif
