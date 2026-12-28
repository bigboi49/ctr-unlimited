#ifndef CTR_MUSIC_CATALOG_INTERNAL_H
#define CTR_MUSIC_CATALOG_INTERNAL_H
#include <platform/music/native_music_catalog.h>
#include <platform/native_disc_image.h>

#define MUSIC_HASH_START UINT64_C(14695981039346656037)
static inline uint64_t MusicHash(uint64_t hash, const unsigned char *bytes, size_t length)
{
	for (size_t i = 0; i < length; i++) { hash = (hash ^ bytes[i]) * UINT64_C(1099511628211); }
	return hash;
}

char *MusicFile_MetadataPath(const char *path);
bool MusicFile_Write(const char *path, const char *name, const char *author, int gainDb, bool replace);
struct MusicImport *MusicImport_PrepareDisc(const char *directory, const char *path, enum NativeDiscImageId id, SDL_AtomicInt *cancel);
bool MusicImport_Duplicate(const struct MusicCatalog *catalog, const struct MusicCatalog *review);
void MusicLibrary_Changed(const struct MusicCatalog *updated);
void MusicCatalog_ApplyNames(struct MusicCatalog *catalog, const char *game, const char *file);
bool MusicCatalog_AppendHowl(struct MusicCatalog *catalog, const unsigned char *bytes, size_t size);
void MusicCatalog_FreeSources(struct MusicSource *sources);
bool MusicCatalog_TrackSources(const struct NativeTrackRegistry *tracks, struct MusicSource **out);
/* Consumes next on success or failure. */
bool MusicCatalog_Finish(struct MusicCatalog *catalog, struct MusicCatalog *next, const char *directory,
                         const struct MusicSource *tracks);
bool MusicCatalog_Add(struct MusicCatalog *catalog, enum MusicFormat format, enum MusicCategory category,
                      uint64_t id, uint64_t bank, const struct MusicSource *source);
bool MusicCatalog_Reserve(struct MusicCatalog *catalog, size_t extra);
void MusicCatalog_Merge(struct MusicCatalog *catalog, struct MusicCatalog *prepared);
bool MusicFile_Accepts(const char *extension, Sint64 size);
struct MusicHashRecord { uint64_t stamp, id; uint32_t crc, version; };
struct MusicHashCache
{
	struct MusicHashRecord *old, *records;
	size_t count, capacity, previous;
	char *path;
};
void MusicHashCache_Open(struct MusicHashCache *cache, const char *directory);
void MusicHashCache_Close(struct MusicHashCache *cache, bool publish);
bool MusicCatalog_File(struct MusicCatalog *catalog, const char *path, const struct MusicSource *source,
                       const char *extension, SDL_AtomicInt *cancel, struct MusicHashCache *cache);
#endif
