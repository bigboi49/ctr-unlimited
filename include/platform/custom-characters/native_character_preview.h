#ifndef CTR_NATIVE_CHARACTER_PREVIEW_H
#define CTR_NATIVE_CHARACTER_PREVIEW_H
#include <stdbool.h>
#include <stddef.h>

struct NativeCharacterPreviewJob;
struct NativeModelTextureLease;

// The worker owns a private copy of the file until the render thread takes
// the completed preview. A null job asks the caller to load synchronously.
struct NativeCharacterPreviewJob *NativeCharacterPreview_Begin(const char *path, size_t limit, int quality);
void NativeCharacterPreview_Discard(struct NativeCharacterPreviewJob *job);
bool NativeCharacterPreview_Poll(struct NativeCharacterPreviewJob **job, void **buffer, unsigned char *installedQuality,
                                 struct NativeModelTextureLease **lease);
#endif
