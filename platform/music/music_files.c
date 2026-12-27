#include "catalog_internal.h"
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

bool MusicCatalog_File(struct MusicCatalog *catalog, const char *path, const struct MusicSource *source,
                       const char *extension, SDL_AtomicInt *cancel)
{
	const struct MusicReader *reader = Reader(extension);
	if (!reader) { return false; }
	enum MusicFormat format = reader->format;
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
	}
	SDL_CloseIO(file);
	return ok;
}
