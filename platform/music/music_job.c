#include <platform/music/music_job.h>
#include <platform/native_assets.h>
#include <platform/native_external_file.h>
#include "catalog_internal.h"
#include <platform/native_rom_catalog.h>
#include "../rom/rom_music.h"

static struct
{
	SDL_Thread *thread;
	SDL_AtomicInt cancel, done;
	char *path;
	enum NativeDiscImageId disc;
	char directory[NATIVE_DISC_IMAGE_PATH_MAX];
	struct MusicImport *job;
} s_job;

static int SDLCALL PrepareMusic(void *unused)
{
	(void)unused;
	s_job.job = s_job.disc != NATIVE_DISC_IMAGE_COUNT ?
		MusicImport_PrepareDisc(s_job.directory, s_job.path, s_job.disc, &s_job.cancel) :
		MusicImport_Prepare(s_job.directory, s_job.path, &s_job.cancel);
	SDL_SetAtomicInt(&s_job.done, 1);
	return 0;
}

static bool StartImport(const char *path, enum NativeDiscImageId disc)
{
	if (s_job.thread || s_job.job || !path || !NativeAssets_BuildPath("music", s_job.directory, sizeof(s_job.directory))) { return false; }
	s_job.disc = disc;
	s_job.path = SDL_strdup(path);
	if (!s_job.path) { return false; }
	s_job.thread = SDL_CreateThread(PrepareMusic, "music-import", NULL);
	if (!s_job.thread) { SDL_free(s_job.path); s_job.path = NULL; }
	return s_job.thread != NULL;
}

bool MusicJob_Start(const char *path)
{
	return StartImport(path, NATIVE_DISC_IMAGE_COUNT);
}

enum MusicJobResult MusicJob_ImportDisc(const struct NativeRomFile *rom, enum MusicDiscImport mode)
{
	const struct RomMusic *game = RomMusic_Game(rom->id);
	if (!game || rom->status != NATIVE_ROM_VERIFIED) { return MUSIC_CANCELLED; }
	char directory[NATIVE_DISC_IMAGE_PATH_MAX], index[NATIVE_DISC_IMAGE_PATH_MAX];
	if (!NativeAssets_BuildPath("music", directory, sizeof(directory)) ||
	    SDL_snprintf(index, sizeof(index), "%s/%s/sources.ini", directory, game->folder) >= (int)sizeof(index))
	{
		return MUSIC_FAILED;
	}
	if (mode != MUSIC_REIMPORT && NativeExternalFile_Inspect(index) == NATIVE_PATH_REGULAR) { return MUSIC_DUPLICATE; }
	if (mode != MUSIC_ON_STARTUP) { return StartImport(rom->path, rom->id) ? MUSIC_WORKING : MUSIC_FAILED; }
	struct MusicImport *job = MusicImport_PrepareDisc(directory, rom->path, rom->id, NULL);
	return MusicImport_Commit(job, NULL) ? MUSIC_IMPORTED : MUSIC_FAILED;
}

static struct MusicImport *FinishMusic(void)
{
	SDL_WaitThread(s_job.thread, NULL);
	struct MusicImport *job = s_job.job;
	SDL_free(s_job.path);
	SDL_zero(s_job);
	return job;
}

static enum MusicJobResult PollPreparation(bool cancel)
{
	if (!s_job.thread) { return MUSIC_FAILED; }
	if (cancel) { SDL_SetAtomicInt(&s_job.cancel, 1); }
	if (!SDL_GetAtomicInt(&s_job.done)) { return MUSIC_WORKING; }
	cancel = SDL_GetAtomicInt(&s_job.cancel);
	struct MusicImport *job = FinishMusic();
	if (cancel) { MusicImport_Discard(job); return MUSIC_CANCELLED; }
	if (!job) { return MUSIC_FAILED; }
	s_job.job = job;
	return MUSIC_REVIEW;
}

enum MusicJobResult MusicJob_PollReview(bool cancel, const struct MusicCatalog *catalog, const struct MusicCatalog **review)
{
	enum MusicJobResult result = PollPreparation(cancel);
	if (result != MUSIC_REVIEW) { return result; }
	*review = MusicImport_Review(s_job.job);
	if (!*review || (*review)->count != 1 || !(*review)->songs[0].sources || (*review)->songs[0].sources->origin != MUSIC_FILE)
	{
		*review = NULL;
		MusicJob_Shutdown();
		return MUSIC_FAILED;
	}
	return MusicImport_Duplicate(catalog, *review) ? MUSIC_DUPLICATE : MUSIC_REVIEW;
}

struct MusicImport *MusicJob_TakeReview(void)
{
	if (s_job.thread) { return NULL; }
	struct MusicImport *job = s_job.job;
	s_job.job = NULL;
	return job;
}

enum MusicJobResult MusicJob_Poll(bool cancel, struct MusicCatalog *catalog)
{
	enum MusicJobResult result = PollPreparation(cancel);
	if (result != MUSIC_REVIEW) { return result; }
	return MusicImport_Commit(MusicJob_TakeReview(), catalog) ? MUSIC_IMPORTED : MUSIC_FAILED;
}

void MusicJob_Shutdown(void)
{
	if (s_job.thread)
	{
		SDL_SetAtomicInt(&s_job.cancel, 1);
		s_job.job = FinishMusic();
	}
	MusicImport_Discard(s_job.job);
	s_job.job = NULL;
}

static bool ManagedFile(const struct MusicSource *source, char directory[NATIVE_DISC_IMAGE_PATH_MAX])
{
	return source && source->origin == MUSIC_FILE && source->path &&
	       NativeAssets_BuildPath("music", directory, NATIVE_DISC_IMAGE_PATH_MAX) &&
	       NativeExternalFile_IsImmediateChild(directory, source->path) &&
	       NativeExternalFile_Inspect(source->path) == NATIVE_PATH_REGULAR;
}

bool MusicFile_Save(struct MusicSource *source, struct MusicFileMetadata fields)
{
	char directory[NATIVE_DISC_IMAGE_PATH_MAX];
	const char *name = fields.name, *author = fields.author;
	if (!ManagedFile(source, directory) || !name || !author) { return false; }
	char *title = SDL_strdup(name);
	char *credit = SDL_strdup(author);
	if (!title || !credit || !MusicFile_Write(source->path, fields, true))
	{
		SDL_free(title);
		SDL_free(credit);
		return false;
	}
	SDL_free(source->name);
	SDL_free(source->author);
	source->name = title;
	source->author = credit;
	source->gainDb = fields.gainDb;
	source->loop = fields.loop;
	return true;
}

bool MusicFile_Delete(const struct MusicSource *source)
{
	char directory[NATIVE_DISC_IMAGE_PATH_MAX];
	if (!ManagedFile(source, directory) || !SDL_RemovePath(source->path)) { return false; }
	char *metadata = MusicFile_MetadataPath(source->path);
	if (metadata && NativeExternalFile_Inspect(metadata) == NATIVE_PATH_REGULAR) { SDL_RemovePath(metadata); }
	SDL_free(metadata);
	MusicLibrary_Changed(NULL);
	return true;
}
