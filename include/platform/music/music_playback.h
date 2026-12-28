#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

struct MusicCatalog;

struct MusicTone
{
	bool drum;
	uint8_t index;
};

struct MusicCorrection
{
	struct MusicTone from, to;
};

/* Reserved bank ID in music.ini. A random bank uses automatic mapping. */
#define MUSIC_BANK_RANDOM UINT64_MAX

struct MusicSelection
{
	uint64_t song, bank; /* Zero bank uses the song's own soundfont. */
	const struct MusicCorrection *corrections;
	size_t count;
	const struct MusicSelection *finalLap; /* NULL follows the song, zero song keeps normal tempo. */
};

struct MusicMapping
{
	struct MusicCorrection pair;
	bool manual, uncertain;
};

struct MusicPlayback;
struct MusicPlayback *MusicPlayback_PreviewSca(const char *path);
struct MusicPlayback *MusicPlayback_Prepare(const struct MusicCatalog *catalog, const struct MusicSelection *selection);
const struct MusicMapping *MusicPlayback_Mapping(const struct MusicPlayback *playback, size_t *count);
unsigned MusicPlayback_Tones(const struct MusicPlayback *playback, bool drum);
void MusicPlayback_Free(struct MusicPlayback *playback);
/* Success transfers the prepared selection to HOWL. */
bool MusicPreview_Play(struct MusicPlayback *playback);
void MusicPreview_SetGain(int gainDb);
void MusicPreview_Shutdown(void);
