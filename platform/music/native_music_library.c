#include <platform/music/native_music_catalog.h>
#include <platform/native_assets.h>
#include <platform/native_disc_image.h>

bool NativeMusicLibrary_Load(struct MusicCatalog *catalog, const struct NativeTrackRegistry *tracks)
{
	char directory[NATIVE_DISC_IMAGE_PATH_MAX];
	if (!NativeAssets_BuildPath("music", directory, sizeof(directory))) { return false; }
	struct NativeAssetsByteBuffer base = {0}, europe = {0};
	struct MusicHowl images[NATIVE_DISC_IMAGE_COUNT];
	size_t count = 0;
	const char *file = "SOUNDS/KART.HWL";
	bool ok = true;
	if (NativeAssets_ReadBytes(file, NATIVE_ASSET_READ_DATA_FILE, &base))
	{
		images[count++] = (struct MusicHowl){base.data, (size_t)base.size, false};
	}
	else if (NativeDiscImage_Get(NATIVE_DISC_IMAGE_BASE)) { ok = false; }
	if (NativeDiscImage_Get(NATIVE_DISC_IMAGE_EUROPE))
	{
		if (NativeDiscImage_ReadFileBytesOn(NATIVE_DISC_IMAGE_EUROPE, file, 0, &europe.data, &europe.size))
		{
			images[count++] = (struct MusicHowl){europe.data, (size_t)europe.size, true};
		}
		else { ok = false; }
	}
	ok = ok && MusicCatalog_Refresh(catalog, directory, tracks, images, count);
	NativeAssets_FreeBytes(&base);
	NativeAssets_FreeBytes(&europe);
	return ok;
}
