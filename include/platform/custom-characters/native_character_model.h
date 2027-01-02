#ifndef CTR_NATIVE_CHARACTER_MODEL_H
#define CTR_NATIVE_CHARACTER_MODEL_H

#include <stdbool.h>
#include <stddef.h>

struct NativeExternalFile;

/* Read and validate a model into caller-owned, sector-rounded storage. */
int NativeCharacterModel_Read(struct NativeExternalFile *file, void *destination, size_t capacity);

/* Ordered independently of the menu enum. Legacy and unlayered packs use
   their existing textures. The optional installedQuality result is zero for these
   packs, or the maximum installed level for a layered download. */
enum
{
	NATIVE_CHARACTER_QUALITY_LOW = 1,
	NATIVE_CHARACTER_QUALITY_MEDIUM,
	NATIVE_CHARACTER_QUALITY_HIGH
};
void *NativeCharacterModel_LoadQuality(const char *path, size_t limit, size_t *size, int quality, unsigned char *installedQuality);

/* Load a validated model, resolving any character-local texture references.
   Both the file and restored byte count must fit limit. The caller owns the
   returned allocation and releases it with free. */
void *NativeCharacterModel_Load(const char *path, size_t limit, size_t *size);

/* Check that drawing and animating the model stays inside its file and the draw's
   scratch buffers: the relocation table, every pointer the renderer follows, command
   lists, color and texture indices, frames and vertex streams. It does not judge
   whether the model looks right or suits the retail base. */
int NativeCharacterModel_Validate(const void *data, size_t size);

/* Racer models carry no model ID; podium poses keep their dance model's. An
   unreadable file counts as a racer model and fails when it is loaded. */
bool NativeCharacterModel_IsPodiumPose(const char *path);

/* Animations of the model's first detail; 0 when it has none or cannot be read. */
int NativeCharacterModel_AnimationCount(const char *path);

#endif
