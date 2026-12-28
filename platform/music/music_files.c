#include "catalog_internal.h"
#include <platform/native_external_file.h>
#include <platform/music/xa/native_track_xa.h>
#include "sca/sca_catalog.h"
#include "wav/wav_header.h"
#include "ogg/ogg_header.h"
#include "mp3/mp3_header.h"

enum { STREAM_BUFFER = 32 * 1024 };

struct MusicReader
{
	const char *extension;
	enum MusicFormat format;
	Sint64 limit;
};

static const struct MusicReader *Reader(const char *extension)
{
	static const struct MusicReader readers[] = {
		{".sca", MUSIC_CSEQ, CUSTOM_SCA_LIMIT}, {".xa", MUSIC_XA, TRACK_XA_LIMIT},
		{".wav", MUSIC_WAV, INT64_MAX},
		{".mp3", MUSIC_MP3, INT64_MAX}, {".ogg", MUSIC_OGG, INT64_MAX}
	};
	for (size_t i = 0; i < SDL_arraysize(readers); i++)
	{
		if (!SDL_strcasecmp(readers[i].extension, extension)) { return &readers[i]; }
	}
	return NULL;
}

bool MusicFile_Accepts(const char *extension, Sint64 size)
{
	const struct MusicReader *reader = Reader(extension);
	return reader && size > 0 && size <= reader->limit;
}

/* Header probes only. The streaming decoder owns full codec validation. */
static bool StreamHeader(SDL_IOStream *file, enum MusicFormat format, const unsigned char *p, size_t n, Sint64 size)
{
	switch (format)
	{
		case MUSIC_WAV: return WavHeader(p, n, size);
		case MUSIC_OGG: return OggHeader(p, n);
		case MUSIC_MP3: return Mp3Header(file, p, n, size);
		case MUSIC_CSEQ:
		case MUSIC_XA: return false;
	}
	return false;
}

static bool HashStream(SDL_IOStream *file, enum MusicFormat format, uint64_t *hash, SDL_AtomicInt *cancel)
{
	unsigned char buffer[STREAM_BUFFER];
	Sint64 size = SDL_GetIOSize(file);
	if (size <= 0 || (format == MUSIC_XA && (size > TRACK_XA_LIMIT || size % TRACK_XA_SECTOR))) { return false; }
	for (Sint64 left = size; left > 0;)
	{
		if (cancel && SDL_GetAtomicInt(cancel)) { return false; }
		size_t n = (size_t)SDL_min(left, format == MUSIC_XA ? TRACK_XA_SECTOR : STREAM_BUFFER);
		if (SDL_ReadIO(file, buffer, n) != n) { return false; }
		if (format == MUSIC_XA)
		{
			if (!TrackXa_StereoSector(buffer)) { return false; }
		}
		else if (left == size)
		{
			if (!StreamHeader(file, format, buffer, n, size)) { return false; }
		}
		*hash = MusicHash(*hash, buffer, n);
		left -= (Sint64)n;
	}
	return true;
}

// Persist recording identities and MP3 duration. Metadata and source ownership are rebuilt on every scan.
static int SDLCALL CompareStamp(const void *a, const void *b)
{
	uint64_t x = ((const struct MusicHashRecord *)a)->stamp;
	uint64_t y = ((const struct MusicHashRecord *)b)->stamp;
	return (x > y) - (x < y);
}

static bool WriteHashes(FILE *file, const void *context)
{
	const struct MusicHashCache *cache = context;
	return !cache->count || fwrite(cache->records, sizeof(*cache->records), cache->count, file) == cache->count;
}

void MusicHashCache_Open(struct MusicHashCache *cache, const char *directory)
{
	if (SDL_asprintf(&cache->path, "%s/.expanded-music-cache", directory) < 0) { return; }
	size_t bytes = 0;
	cache->old = SDL_LoadFile(cache->path, &bytes);
	if (cache->old) { cache->previous = bytes / sizeof(*cache->old); }
}

void MusicHashCache_Close(struct MusicHashCache *cache, bool publish)
{
	if (publish && cache->path)
	{
		if (cache->count) { SDL_qsort(cache->records, cache->count, sizeof(*cache->records), CompareStamp); }
		if (cache->count != cache->previous ||
		    (cache->count && memcmp(cache->records, cache->old, cache->count * sizeof(*cache->old))))
		{
			NativeExternalFile_SaveAtomic(cache->path, WriteHashes, cache);
		}
	}
	SDL_free(cache->old);
	SDL_free(cache->records);
	SDL_free(cache->path);
}

static uint64_t Stamp(uint64_t hash, const char *path)
{
	SDL_PathInfo info;
	if (!hash || !SDL_GetPathInfo(path, &info) || !info.modify_time) { return 0; }
	const uint64_t fields[] = {info.size, info.modify_time, info.create_time};
	hash = MusicHash(hash, (const unsigned char *)path, strlen(path));
	return MusicHash(hash, (const unsigned char *)fields, sizeof(fields));
}

static uint32_t HashChecksum(const struct MusicHashRecord *record)
{
	return SDL_crc32(0, record, offsetof(struct MusicHashRecord, crc));
}

static void Remember(struct MusicHashCache *cache, struct MusicHashRecord record)
{
	if (cache->count == cache->capacity)
	{
		size_t capacity = cache->capacity ? 2 * cache->capacity : 64;
		void *records = SDL_realloc(cache->records, capacity * sizeof(record));
		if (!records) { return; }
		cache->records = records;
		cache->capacity = capacity;
	}
	record.crc = HashChecksum(&record);
	cache->records[cache->count++] = record;
}

bool MusicCatalog_File(struct MusicCatalog *catalog, const char *path, const struct MusicSource *source,
                       const char *extension, SDL_AtomicInt *cancel, struct MusicHashCache *cache)
{
	const struct MusicReader *reader = Reader(extension);
	if (!reader) { return false; }
	enum MusicFormat format = reader->format;
	struct MusicHashRecord record = {.version = 2};
	if (cache && format != MUSIC_CSEQ)
	{
		record.stamp = Stamp(MUSIC_HASH_START, path);
		if (source->companion) { record.stamp = Stamp(record.stamp, source->companion); }
		if (record.stamp && cache->previous)
		{
			const struct MusicHashRecord *hit = SDL_bsearch(&record, cache->old, cache->previous, sizeof(record), CompareStamp);
			if (hit && hit->version == record.version && hit->crc == HashChecksum(hit))
			{
				Remember(cache, *hit);
				struct MusicSource cached = *source;
				cached.mp3Frames = hit->mp3Frames;
				return MusicCatalog_Add(catalog, format, MUSIC_CUSTOM, hit->id, 0, &cached);
			}
		}
	}
	SDL_IOStream *file = SDL_IOFromFile(path, "rb");
	if (!file) { return false; }
	bool ok = false;
	if (format == MUSIC_CSEQ)
	{
		Sint64 length = SDL_GetIOSize(file);
		if (length > 0 && length <= reader->limit)
		{
			size_t size = (size_t)length;
			unsigned char *bytes = SDL_malloc(size);
			if (bytes && SDL_ReadIO(file, bytes, size) == size)
			{
				ok = ScaFile(catalog, source, bytes, size);
			}
			SDL_free(bytes);
		}
	}
	else
	{
		uint64_t hash = MUSIC_HASH_START;
		ok = HashStream(file, format, &hash, cancel);
		if (ok && source->companion)
		{
			SDL_IOStream *final = SDL_IOFromFile(source->companion, "rb");
			ok = final && HashStream(final, format, &hash, cancel);
			if (final) { SDL_CloseIO(final); }
		}
		if (ok) { ok = MusicCatalog_Add(catalog, format, MUSIC_CUSTOM, hash, 0, source); }
		if (ok && record.stamp)
		{
			record.id = hash;
			if (format == MUSIC_MP3) { record.mp3Frames = MusicCatalog_Song(catalog, hash)->sources->mp3Frames; }
			Remember(cache, record);
		}
	}
	SDL_CloseIO(file);
	return ok;
}
