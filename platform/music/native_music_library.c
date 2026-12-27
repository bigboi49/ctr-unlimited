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

bool NativeMusicLibrary_Load(struct MusicCatalog *catalog, const struct NativeTrackRegistry *tracks)
{
	struct MusicInputs inputs = {0};
	return CaptureInputs(&inputs) && LoadInputs(catalog, tracks, &inputs);
}

static struct
{
	struct MusicInputs inputs;
	struct NativeTrackRegistry *tracks;
	struct MusicCatalog catalog;
	unsigned library, imports;
	SDL_Thread *thread;
	SDL_AtomicInt done;
	bool cached;
} s_scan;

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

enum MusicScanResult MusicLibrary_Take(struct MusicCatalog *out, const struct NativeTrackRegistry *tracks)
{
	if (s_scan.thread)
	{
		if (!SDL_GetAtomicInt(&s_scan.done)) { return MUSIC_SCANNING; }
		int ok = 0;
		SDL_WaitThread(s_scan.thread, &ok);
		s_scan.thread = NULL;
		if (!ok) { MusicLibrary_Shutdown(); return MUSIC_SCAN_FAILED; }
		s_scan.cached = true;
	}
	unsigned library = NativeTrackLibrary_Generation();
	unsigned imports = MusicImport_Generation();
	if (!s_scan.cached || library != s_scan.library || imports != s_scan.imports)
	{
		MusicLibrary_Shutdown();
		s_scan.library = library;
		s_scan.imports = imports;
		return BeginScan(tracks) ? MUSIC_SCANNING : MUSIC_SCAN_FAILED;
	}
	*out = s_scan.catalog;
	s_scan.catalog = (struct MusicCatalog){0};
	s_scan.cached = false;
	return MUSIC_READY;
}

void MusicLibrary_Return(struct MusicCatalog *catalog)
{
	s_scan.catalog = *catalog;
	*catalog = (struct MusicCatalog){0};
	s_scan.cached = true;
}
