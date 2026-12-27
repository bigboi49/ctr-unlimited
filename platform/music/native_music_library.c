#include <platform/music/music_job.h>
#include <platform/native_assets.h>
#include <platform/native_disc_image.h>
#include <platform/custom-tracks/native_track_library.h>
#include "catalog_internal.h"

static const char s_howlFile[] = "SOUNDS/KART.HWL";

struct MusicInputs
{
	char directory[NATIVE_DISC_IMAGE_PATH_MAX], host[NATIVE_DISC_IMAGE_PATH_MAX];
	char base[NATIVE_DISC_IMAGE_PATH_MAX];
};

static bool CaptureInputs(struct MusicInputs *inputs)
{
	if (!NativeAssets_BuildPath("music", inputs->directory, sizeof(inputs->directory))) { return false; }
	const char *base = NativeDiscImage_Path(NATIVE_DISC_IMAGE_BASE);
	if (base) { SDL_strlcpy(inputs->base, base, sizeof(inputs->base)); }
	if (!NativeAssets_ResolvePath(s_howlFile, inputs->host, sizeof(inputs->host))) { inputs->host[0] = 0; }
	return true;
}

static bool AppendDisc(struct MusicCatalog *next, const char *path)
{
	if (!*path) { return true; }
	struct NativeDiscImage *reader = NativeDiscImage_OpenReader(path);
	if (!reader) { return false; }
	struct NativeAssetsByteBuffer bytes = {0};
	bool ok = NativeDiscImage_ReadFileBytesFrom(reader, s_howlFile, 0, &bytes.data, &bytes.size);
	NativeDiscImage_CloseReader(reader);
	struct MusicHowl image = {bytes.data, (size_t)bytes.size};
	ok = ok && MusicCatalog_AppendHowl(next, &image);
	NativeAssets_FreeBytes(&bytes);
	return ok;
}

static bool LoadInputs(struct MusicCatalog *catalog, const struct NativeTrackRegistry *tracks,
                       const struct MusicInputs *inputs)
{
	struct MusicCatalog next = {0};
	size_t size = 0;
	void *host = *inputs->host ? SDL_LoadFile(inputs->host, &size) : NULL;
	struct MusicHowl image = {host, size};
	bool ok = host ? MusicCatalog_AppendHowl(&next, &image) : AppendDisc(&next, inputs->base);
	SDL_free(host);
	if (!ok)
	{
		MusicCatalog_Clear(&next);
		return false;
	}
	return MusicCatalog_Finish(catalog, &next, inputs->directory, tracks);
}

static struct
{
	struct MusicInputs inputs;
	struct NativeTrackRegistry *tracks;
	struct MusicCatalog catalog, *menu;
	unsigned library;
	SDL_Thread *thread;
	SDL_AtomicInt done;
	bool cached, dirty;
} s_scan;

void MusicLibrary_Changed(const struct MusicCatalog *updated)
{
	// A merge already updated its destination. Never clear a pending rescan.
	if (!updated || updated != (s_scan.menu ? s_scan.menu : &s_scan.catalog))
	{
		s_scan.dirty = true;
	}
}

static int SDLCALL ScanMusicLibrary(void *unused)
{
	(void)unused;
	bool ok = LoadInputs(&s_scan.catalog, s_scan.tracks, &s_scan.inputs);
	NativeTrackRegistry_Destroy(s_scan.tracks);
	SDL_SetAtomicInt(&s_scan.done, 1);
	return ok;
}

void MusicLibrary_Shutdown(void)
{
	if (s_scan.thread) { SDL_WaitThread(s_scan.thread, NULL); }
	MusicCatalog_Clear(&s_scan.catalog);
	SDL_zero(s_scan);
}

static bool BeginScan(const struct NativeTrackRegistry *tracks)
{
	if (!CaptureInputs(&s_scan.inputs)) { return false; }
	s_scan.tracks = NativeTrackRegistry_Create();
	if (!s_scan.tracks) { return false; }
	for (size_t i = 0; i < NativeTrackRegistry_Count(tracks); i++)
	{
		const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(tracks, NATIVE_TRACK_CUSTOM_ID_BASE + (int)i);
		if (track->musicPath && !NativeTrackRegistry_Add(s_scan.tracks, track, NULL))
		{
			NativeTrackRegistry_Destroy(s_scan.tracks);
			return false;
		}
	}
	s_scan.thread = SDL_CreateThread(ScanMusicLibrary, "music-library", NULL);
	if (!s_scan.thread) { NativeTrackRegistry_Destroy(s_scan.tracks); }
	return s_scan.thread != NULL;
}

static enum MusicScanResult PrepareLibrary(const struct NativeTrackRegistry *tracks, bool background)
{
	if (s_scan.thread)
	{
		if (background && !SDL_GetAtomicInt(&s_scan.done)) { return MUSIC_SCANNING; }
		int ok = 0;
		SDL_WaitThread(s_scan.thread, &ok);
		s_scan.thread = NULL;
		if (!ok) { MusicLibrary_Shutdown(); return MUSIC_SCAN_FAILED; }
		s_scan.cached = true;
	}
	unsigned library = NativeTrackLibrary_Generation();
	if (!s_scan.cached || library != s_scan.library || s_scan.dirty)
	{
		MusicLibrary_Shutdown();
		s_scan.library = library;
		if (background) { return BeginScan(tracks) ? MUSIC_SCANNING : MUSIC_SCAN_FAILED; }
		s_scan.cached = CaptureInputs(&s_scan.inputs) && LoadInputs(&s_scan.catalog, tracks, &s_scan.inputs);
		if (!s_scan.cached) { return MUSIC_SCAN_FAILED; }
	}
	return MUSIC_READY;
}

struct MusicCatalog *MusicLibrary_Get(const struct NativeTrackRegistry *tracks)
{
	// A menu can be editing the same catalog while the menu theme resumes.
	if (s_scan.menu) { return s_scan.menu; }
	return PrepareLibrary(tracks, false) == MUSIC_READY ? &s_scan.catalog : NULL;
}

enum MusicScanResult MusicLibrary_Take(struct MusicCatalog *out, const struct NativeTrackRegistry *tracks)
{
	if (s_scan.menu) { return MUSIC_SCAN_FAILED; }
	enum MusicScanResult state = PrepareLibrary(tracks, true);
	if (state != MUSIC_READY) { return state; }
	s_scan.menu = out;
	*out = s_scan.catalog;
	s_scan.catalog = (struct MusicCatalog){0};
	s_scan.cached = false;
	return MUSIC_READY;
}

void MusicLibrary_Return(struct MusicCatalog *catalog)
{
	if (s_scan.menu != catalog) { return; }
	s_scan.menu = NULL;
	s_scan.catalog = *catalog;
	*catalog = (struct MusicCatalog){0};
	s_scan.cached = true;
}
