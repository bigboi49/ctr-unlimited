#ifndef CTR_MUSIC_SONY_SEQ_H
#define CTR_MUSIC_SONY_SEQ_H
#include <stdbool.h>
#include <stddef.h>
#include <platform/music/sca/native_sca.h>

enum { SONY_VAB_LIMIT = 512 * 1024, SONY_SEQ_LIMIT = 65536 };
/* Relocatable CSEQ, with zero-based VAB sample indices. Loop points are in output ticks. */
struct ConvertedSong
{
	unsigned char bytes[CUSTOM_SCA_MAX_SONG];
	size_t size;
	unsigned loopStart, loopEnd;
	/* Borrowed from the validated VAB until the caller finishes writing SCA. */
	const unsigned char *sizes, *samples;
	size_t sampleBytes;
	unsigned waves;
};

/* Input starts at a standalone SEQ header or the section ID in a Sony SEQ pack. */
bool SonySeq_Convert(const unsigned char *seq, size_t length, const unsigned char *vab, size_t size,
                     struct ConvertedSong *song);
bool SonySeq_SaveSca(const char *path, const struct ConvertedSong *song);
#endif
