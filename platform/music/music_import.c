#include <platform/music/music_job.h>
#include "catalog_internal.h"
#include "../rom/rom_music.h"
#include <platform/native_rom_catalog.h>
#include <platform/native_external_file.h>

static unsigned s_musicGeneration;
void MusicImport_Changed(void) { s_musicGeneration++; }
unsigned MusicImport_Generation(void) { return s_musicGeneration; }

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

static struct MusicImport *PrepareDisc(const char *directory, const char *path, SDL_AtomicInt *cancel)
{
	struct NativeRomFile rom;
	if (NativeRom_Identify(path, &rom, cancel) != NATIVE_ROM_VERIFIED) { return NULL; }
	const struct RomMusic *game = RomMusic_Game(rom.id);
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
	if (NativeRom_IsImageName(name)) { return PrepareDisc(directory, path, cancel); }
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
	if (!job->temporary || !MusicCatalog_File(&job->review, job->temporary, &source, ext, cancel) ||
	    (cancel && SDL_GetAtomicInt(cancel)))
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
		size_t j = 0;
		while (j < catalog->count && catalog->songs[j].id != review->songs[i].id) { j++; }
		if (j == catalog->count) { return false; }
		const struct MusicSource *source = catalog->songs[j].sources;
		while (source && (source->origin == MUSIC_TRACK || NativeExternalFile_Inspect(source->path) != NATIVE_PATH_REGULAR))
		{
			source = source->next;
		}
		if (!source) { return false; }
	}
	return true;
}

bool MusicFile_Import(struct MusicImport *job, struct MusicCatalog *catalog, const char *name, const char *author)
{
	if (!job || job->folder || !name || !author) { MusicImport_Discard(job); return false; }
	struct MusicSource *source = job->review.songs[0].sources;
	SDL_free(source->name);
	source->name = SDL_strdup(name);
	source->author = SDL_strdup(author);
	if (!source->name || !source->author) { MusicImport_Discard(job); return false; }
	return MusicImport_Commit(job, catalog);
}

bool MusicImport_Commit(struct MusicImport *job, struct MusicCatalog *catalog)
{
	if (!job) { return false; }
	bool ok = MusicImport_Duplicate(catalog, &job->review);
	if (!ok && MusicCatalog_Reserve(catalog, job->review.count))
	{
		if (job->folder)
		{
			ok = NativeExternalFile_MoveNew(job->temporary, job->destination);
			if (ok) { SDL_free(job->temporary); job->temporary = NULL; }
		}
		else
		{
			ok = NativeExternalFile_PublishNew(job->temporary, job->destination);
			job->temporary = NULL;
			const struct MusicSource *s = job->review.songs[0].sources;
			if (ok && s->author && !MusicFile_Write(job->destination, s->name, s->author, false))
			{
				SDL_RemovePath(job->destination);
				ok = false;
			}
		}
		if (ok)
		{
			if (!job->folder)
			{
				struct MusicSource *source = job->review.songs[0].sources;
				SDL_free(source->path);
				source->path = job->destination;
				job->destination = NULL;
			}
			MusicCatalog_Merge(catalog, &job->review);
			MusicImport_Changed();
		}
	}
	MusicImport_Discard(job);
	return ok;
}
