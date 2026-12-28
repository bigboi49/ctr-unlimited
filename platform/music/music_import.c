#include <platform/music/music_stream.h>
#include <platform/music/music_job.h>
#include "catalog_internal.h"
#include "../rom/rom_music.h"
#include <platform/native_rom_catalog.h>
#include <platform/native_external_file.h>

struct MusicImport
{
	struct MusicCatalog review;
	char *temporary, *destination;
	bool folder;
};

struct ImportInput
{
	const char *path;
	SDL_AtomicInt *cancel;
};

static bool WriteMusic(FILE *file, const void *userdata)
{
	const struct ImportInput *input = userdata;
	SDL_IOStream *source = SDL_IOFromFile(input->path, "rb");
	if (!source) { return false; }
	unsigned char bytes[32768];
	Sint64 left = SDL_GetIOSize(source);
	while (left > 0 && !(input->cancel && SDL_GetAtomicInt(input->cancel)))
	{
		size_t n = (size_t)SDL_min(left, (Sint64)sizeof(bytes));
		if (SDL_ReadIO(source, bytes, n) != n || fwrite(bytes, 1, n, file) != n) { break; }
		left -= (Sint64)n;
	}
	SDL_CloseIO(source);
	return left == 0;
}

void MusicImport_Discard(struct MusicImport *job)
{
	if (!job) { return; }
	if (job->folder)
	{
		if (job->temporary) { NativeExternalFile_RemoveTree(job->temporary); }
		SDL_free(job->temporary);
	}
	else { NativeExternalFile_Discard(job->temporary); }
	MusicCatalog_Clear(&job->review);
	SDL_free(job->destination);
	SDL_free(job);
}

bool MusicJob_SupportsDisc(enum NativeDiscImageId id)
{
	return RomMusic_Game(id) != NULL;
}

struct MusicImport *MusicImport_PrepareDisc(const char *directory, const char *path, enum NativeDiscImageId id, SDL_AtomicInt *cancel)
{
	const struct RomMusic *game = RomMusic_Game(id);
	if (!game) { return NULL; }
	struct MusicImport *job = SDL_calloc(1, sizeof(*job));
	if (!job) { return NULL; }
	job->folder = true;
	char *work = NULL;
	SDL_PathInfo info;
	if (SDL_asprintf(&job->destination, "%s/%s", directory, game->folder) < 0 ||
	    SDL_asprintf(&work, "%s/.music-%llu", directory, (unsigned long long)SDL_GetTicksNS()) < 0 ||
	    SDL_GetPathInfo(work, &info) || !SDL_CreateDirectory(work))
	{
		SDL_free(work);
		MusicImport_Discard(job);
		return NULL;
	}
	job->temporary = work;
	if (!RomMusic_Export(game, path, work, cancel) || !RomMusic_Scan(game, &job->review, work, job->destination, cancel) ||
	    !job->review.count || job->review.rejected || (cancel && SDL_GetAtomicInt(cancel)))
	{
		MusicImport_Discard(job);
		return NULL;
	}
	return job;
}

struct MusicImport *MusicImport_Prepare(const char *directory, const char *path, SDL_AtomicInt *cancel)
{
	if (!directory || !path || (cancel && SDL_GetAtomicInt(cancel))) { return NULL; }
	const char *name = path;
	for (const char *p = path; *p; p++)
	{
		if (*p == '/' || *p == '\\') { name = p + 1; }
	}
	const char *ext = SDL_strrchr(name, '.');
	if (!ext || name[0] == '.' || NativeExternalFile_Inspect(path) != NATIVE_PATH_REGULAR) { return NULL; }
	struct ImportInput input = {path, cancel};
	SDL_PathInfo info;
	if (!SDL_GetPathInfo(path, &info) || !MusicFile_Accepts(ext, info.size)) { return NULL; }
	if (!SDL_CreateDirectory(directory)) { return NULL; }
	struct MusicImport *job = SDL_calloc(1, sizeof(*job));
	if (!job) { return NULL; }
	if (SDL_asprintf(&job->destination, "%s/%s", directory, name) >= 0)
	{
		job->temporary = NativeExternalFile_Stage(job->destination, WriteMusic, &input);
	}
	struct MusicSource source = {.path = job->temporary, .name = (char *)name};
	if (!job->temporary || !MusicCatalog_File(&job->review, job->temporary, &source, ext, cancel, NULL) ||
	    (cancel && SDL_GetAtomicInt(cancel)))
	{
		MusicImport_Discard(job);
		return NULL;
	}
	enum MusicFormat format = job->review.songs[0].format;
	if (MusicFormat_IsStream(format) && !MusicStream_Probe(format, job->temporary, &job->review.songs[0].sources->loop))
	{
		MusicImport_Discard(job);
		return NULL;
	}
	return job;
}

const struct MusicCatalog *MusicImport_Review(const struct MusicImport *job)
{
	return job ? &job->review : NULL;
}

bool MusicImport_Duplicate(const struct MusicCatalog *catalog, const struct MusicCatalog *review)
{
	for (size_t i = 0; i < review->count; i++)
	{
		const struct MusicEntry *song = MusicCatalog_Song(catalog, review->songs[i].id);
		if (!song) { return false; }
		const struct MusicSource *source = song->sources;
		while (source && (source->origin == MUSIC_TRACK || NativeExternalFile_Inspect(source->path) != NATIVE_PATH_REGULAR))
		{
			source = source->next;
		}
		if (!source) { return false; }
	}
	return true;
}

bool MusicFile_Import(struct MusicImport *job, struct MusicCatalog *catalog, struct MusicFileMetadata fields)
{
	const char *name = fields.name, *author = fields.author;
	if (!job || job->folder || !name || !author) { MusicImport_Discard(job); return false; }
	struct MusicSource *source = job->review.songs[0].sources;
	SDL_free(source->name);
	source->name = SDL_strdup(name);
	source->author = SDL_strdup(author);
	source->gainDb = fields.gainDb;
	source->loop = fields.loop;
	if (!source->name || !source->author) { MusicImport_Discard(job); return false; }
	return MusicImport_Commit(job, catalog);
}

static SDL_EnumerationResult SDLCALL GeneratedFile(void *context, const char *directory, const char *name)
{
	(void)context;
	if (strcmp(name, "sources.ini"))
	{
		unsigned archive, eid, section;
		char expected[48];
		if ((strncmp(name, "NSF-", 4) && strncmp(name, "DAT-", 4)) ||
		    sscanf(name + 4, "%2x-%8x-%u", &archive, &eid, &section) != 3) { return SDL_ENUM_FAILURE; }
		SDL_snprintf(expected, sizeof(expected), "%.3s-%02X-%08X-%u.sca", name, archive, eid, section);
		if (strcmp(name, expected)) { return SDL_ENUM_FAILURE; }
	}
	char path[NATIVE_DISC_IMAGE_PATH_MAX];
	if (SDL_snprintf(path, sizeof(path), "%s%s", directory, name) >= (int)sizeof(path) ||
	    NativeExternalFile_Inspect(path) != NATIVE_PATH_REGULAR) { return SDL_ENUM_FAILURE; }
	return SDL_ENUM_CONTINUE;
}

static bool PublishDisc(struct MusicImport *job)
{
	if (NativeExternalFile_MoveNew(job->temporary, job->destination)) { return true; }
	// Never replace an unrelated folder or remove user-added files.
	if (NativeExternalFile_Inspect(job->destination) != NATIVE_PATH_OTHER ||
	    !SDL_EnumerateDirectory(job->destination, GeneratedFile, NULL)) { return false; }
	char *backup = NULL;
	if (SDL_asprintf(&backup, "%s-old", job->temporary) < 0) { return false; }
	bool ok = false;
	if (NativeExternalFile_MoveNew(job->destination, backup))
	{
		ok = NativeExternalFile_MoveNew(job->temporary, job->destination);
		if (ok) { NativeExternalFile_RemoveTree(backup); }
		else if (!NativeExternalFile_MoveNew(backup, job->destination))
		{
			SDL_Log("Music backup retained at %s", backup);
		}
	}
	SDL_free(backup);
	return ok;
}

bool MusicImport_Commit(struct MusicImport *job, struct MusicCatalog *catalog)
{
	if (!job) { return false; }
	bool ok = false;
	if (job->folder)
	{
		ok = PublishDisc(job);
		if (ok) { MusicLibrary_Changed(NULL); }
	}
	else if (catalog && MusicImport_Duplicate(catalog, &job->review)) { ok = true; }
	else if (catalog && MusicCatalog_Reserve(catalog, job->review.count))
	{
		ok = NativeExternalFile_PublishNew(job->temporary, job->destination);
		job->temporary = NULL;
		struct MusicSource *source = job->review.songs[0].sources;
		if (ok && source->author && !MusicFile_Write(job->destination,
		    (struct MusicFileMetadata){source->name, source->author, source->gainDb, source->loop}, false))
		{
			SDL_RemovePath(job->destination);
			ok = false;
		}
		if (ok)
		{
			SDL_free(source->path);
			source->path = job->destination;
			job->destination = NULL;
			MusicCatalog_Merge(catalog, &job->review);
			MusicLibrary_Changed(catalog);
		}
	}
	MusicImport_Discard(job);
	return ok;
}
