#ifndef CTR_NATIVE_MUSIC_CATALOG_H
#define CTR_NATIVE_MUSIC_CATALOG_H

#include <SDL3/SDL.h>
#include <stdint.h>
#include <platform/music/music_loop.h>
#include <stdbool.h>

struct NativeTrackRegistry;
enum MusicFormat { MUSIC_CSEQ, MUSIC_XA, MUSIC_WAV, MUSIC_MP3, MUSIC_OGG };
enum MusicOrigin { MUSIC_FILE, MUSIC_TRACK, MUSIC_DISC };
enum MusicCategory { MUSIC_LEVEL, MUSIC_HUB, MUSIC_BOSS, MUSIC_MENU, MUSIC_SCENE, MUSIC_CUSTOM, MUSIC_BONUS, MUSIC_DEATH_ROUTE, MUSIC_INVINCIBILITY };

enum { MUSIC_GAIN_DB_LIMIT = 12 };

static inline bool MusicLoop_ParseFrame(const char *text, uint64_t *frame)
{
	if (!text || !SDL_isdigit(*text)) { return false; }
	char *end;
	uint64_t n = SDL_strtoull(text, &end, 10);
	if (*end || n == UINT64_MAX) { return false; }
	*frame = n;
	return true;
}

struct MusicFileMetadata
{
	const char *name, *author;
	int gainDb;
	struct MusicLoopPoints loop;
};

static inline bool MusicFormat_IsStream(enum MusicFormat format)
{
	return format == MUSIC_WAV || format == MUSIC_MP3 || format == MUSIC_OGG;
}

struct MusicSource
{
	char *name, *path, *companion, *author;
	unsigned song, bank; /* Retail pack and FX bank, XA track index, or archive entry and bank. */
	unsigned section;
	unsigned loopStart, loopEnd;
	enum MusicOrigin origin;
	int gainDb;
	struct MusicLoopPoints loop;
	bool howl;
	uint8_t hubMask; /* One retail hub mix, zero for ordinary songs. */
	const char *game; /* Static game label for disc sources, NULL for custom files. */
	struct MusicSource *next;
	uint64_t mp3Frames;
	struct MusicMp3Index *mp3Index;
};

struct MusicEntry
{
	uint64_t id, bankId; /* Zero bank for recorded audio. */
	enum MusicFormat format;
	enum MusicCategory category;
	struct MusicSource *sources;
	size_t bankIndex; /* Valid when bankId is nonzero. */
};

struct MusicBank
{
	uint64_t id;
	size_t songIndex; /* A representative source in this snapshot. */
	char *name; /* Optional title owned by the catalog. */
	enum MusicCategory category;
};

struct MusicCatalog
{
	struct MusicEntry *songs;
	size_t count, capacity, rejected;
	struct MusicBank *banks;
	size_t bankCount;
	/* One retail image shared by songs and banks for the lifetime of this snapshot. */
	unsigned char *howl;
	size_t howlSize;
};

struct MusicSelection;
struct MusicPlayback *MusicPlayback_PreviewFile(uint64_t id, enum MusicFormat format, struct MusicSource source);
struct MusicEntry *MusicCatalog_Song(const struct MusicCatalog *catalog, uint64_t id);
struct MusicBank *MusicCatalog_Bank(const struct MusicCatalog *catalog, uint64_t id);
const struct MusicEntry *MusicCatalog_Resolve(const struct MusicCatalog *catalog, const struct MusicSelection *item);

/* Zero-initialize before first refresh. All returned strings belong to the snapshot. */
void MusicCatalog_Clear(struct MusicCatalog *catalog);
/* Main thread, borrowed until the next refresh. Joins a pending menu scan. */
struct MusicCatalog *MusicLibrary_Get(const struct NativeTrackRegistry *tracks);
struct MusicImport;
/* Preparation can run on a worker. Finish on the catalog owner thread.
 * Both commit and discard consume the job, including on failure. */
struct MusicImport *MusicImport_Prepare(const char *directory, const char *source, SDL_AtomicInt *cancel);
const struct MusicCatalog *MusicImport_Review(const struct MusicImport *job);
bool MusicImport_Commit(struct MusicImport *job, struct MusicCatalog *catalog);
void MusicImport_Discard(struct MusicImport *job);
#endif
