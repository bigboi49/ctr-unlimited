#include <platform/music/xa/native_music_xa.h>
#include <platform/music/xa/native_track_xa.h>
#include <platform/custom-tracks/native_track_file.h>
#include <stdlib.h>

static unsigned char *CustomMusic_Read(const struct NativeTrackRegistry *registry, int level,
    enum NativeTrackFileRole role, size_t limit, size_t *size)
{
	struct NativeTrackFile *file = NativeTrackFile_Open(registry, level, role);
	if (!file) { return NULL; }
	*size = NativeTrackFile_Size(file);
	size_t padded = NativeTrackFile_SectorBytes(file);
	unsigned char *bytes = *size && *size <= limit ? malloc(padded) : NULL;
	if (bytes && !NativeTrackFile_Read(file, bytes, padded))
	{
		free(bytes);
		bytes = NULL;
	}
	NativeTrackFile_Close(file);
	return bytes;
}
