#include <shared/ctr_test.h>
#include <SDL3/SDL.h>
#include <platform/native_str.c>

static int uploads;
static int uploadedWidth;

FILE *NativeAssets_OpenHostBigfile(const char *mode) { (void)mode; return NULL; }
FILE *NativeAssets_OpenHost(const char *path, const char *mode) { (void)path; (void)mode; return NULL; }
int NativeDiscImage_FindFile(const char *path, struct NativeDiscImageFile *file)
{
	(void)path;
	*file = (struct NativeDiscImageFile){0};
	return 1;
}

int NativeDiscImage_ReadDataSectors(const struct NativeDiscImageFile *file, u32 sector, u32 count, void *dst)
{
	(void)file;
	(void)count;
	// One zero-filled macroblock. Distinct widths identify the selected stream.
	u8 *bytes = dst;
	memset(bytes, 0, NATIVE_STR_EXTRACTED_SECTOR_SIZE);
	const u32 header[] = {NATIVE_STR_ID, 1u << 16, 0, 32, (16u << 16) | sector};
	memcpy(bytes, header, sizeof(header));
	const u16 frame[] = {0, NATIVE_STR_BS_ID, 1, 2};
	memcpy(bytes + NATIVE_STR_SECTOR_HEADER, frame, sizeof(frame));
	return 1;
}

int NativeDiscImage_ReadRawSectors(const struct NativeDiscImageFile *file, u32 sector, u32 count, void *dst)
{
	(void)file; (void)sector; (void)count; (void)dst;
	return 0;
}

int LoadImage(RECT16 *rect, void *pixels)
{
	(void)pixels;
	uploadedWidth = rect->w;
	uploads++;
	return 0;
}
void NativeRenderer_UpdateVRAM(void) {}

int main(void)
{
	CTR_TEST_SECTION("track previews decode ahead and discard obsolete work");
	NativeSTR_Init();
	CTR_TEST_CHECK(NativeSTR_StartTrackPreviewFromBigfileSector(8, 1), "first preview opens");
	CTR_TEST_CHECK(!NativeSTR_UploadNextFrame(0, 0) && s_previewPending, "the first tick queues a decode without uploading");
	CTR_TEST_CHECK(NativeSTR_StartTrackPreviewFromBigfileSector(16, 1), "switching while a decode is pending opens the next track");
	const Uint64 deadline = SDL_GetTicks() + 2000;
	while (uploads < 2 && SDL_GetTicks() < deadline)
	{
		NativeSTR_UploadNextFrame(0, 0);
		SDL_Delay(1);
	}
	CTR_TEST_CHECK_EQ(uploads, 2, "a single-frame preview loops");
	CTR_TEST_CHECK_EQ(uploadedWidth, 16, "only the newly selected preview reaches VRAM");
	NativeSTR_Stop();
	CTR_TEST_CHECK(!s_previewPending && !NativeSTR_UploadNextFrame(0, 0), "leaving the menu drains queued work");
	NativeSTR_Shutdown();
	CTR_TEST_CHECK(!s_previewDecoder, "shutdown releases the decoder");

	CTR_TEST_SECTION("synchronous fallback without a worker");
	CTR_TEST_CHECK(NativeSTR_StartTrackPreviewFromBigfileSector(8, 1), "the preview opens without a worker");
	CTR_TEST_CHECK(NativeSTR_UploadNextFrame(0, 0) && uploadedWidth == 8, "the calling thread decodes the selected frame");
	NativeSTR_Stop();
	return CtrTest_Summary();
}
