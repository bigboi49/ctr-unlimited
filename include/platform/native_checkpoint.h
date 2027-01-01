#ifndef PLATFORM_NATIVE_CHECKPOINT_H
#define PLATFORM_NATIVE_CHECKPOINT_H

#include <macros.h>

int NativeCheckpoint_GetSize(void);
int NativeCheckpoint_Capture(void *dst, int dstSize);
int NativeCheckpoint_Restore(const void *src, int srcSize);
#if defined(CTR_INTERNAL)
// Transient, same-process, same-arena capture for no-present practice only.
struct NativePracticeSnapshot;
struct NativePracticeSnapshot *NativeCheckpoint_CapturePractice(void);
int NativeCheckpoint_PracticeBytes(const struct NativePracticeSnapshot *snapshot);
int NativeCheckpoint_RestorePractice(const struct NativePracticeSnapshot *snapshot);
void NativeCheckpoint_ReleasePractice(struct NativePracticeSnapshot *snapshot);
void NativeCheckpoint_OnMempackArenaReset(void);
void NativeCheckpoint_RegisterPointerSlot(void *slot);
#endif

#endif
