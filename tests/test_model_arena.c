// The host arena behind custom driver models, and the checkpoint container that
// stores only its live part.

#include <platform/native_win32.h>
#if defined(_WIN32)
#include <winioctl.h>
#endif
#include <shared/ctr_test.h>
#include <shared/ctr_test_scratch.h>

#include <common.h>

#ifndef CTR_INTERNAL
#define CTR_INTERNAL
#endif
#include <platform/native_memory.c>
#include <platform/native_checkpoint_file.c>

struct sData sdata_static;

static const void *s_forgottenStart;
static u32 s_forgottenSize;

void NativeCheckpoint_OnMempackArenaReset(void) {}

void NativeCheckpoint_ForgetPointerSlots(const void *start, u32 size)
{
	s_forgottenStart = start;
	s_forgottenSize = size;
}

static void TestArena(void)
{
	CTR_TEST_SECTION("allocation, exhaustion and reset");
	Platform_ResetModelArena();
	const int empty = Platform_GetModelArenaUsedSize();
	CTR_TEST_CHECK(empty < Platform_GetModelArenaBackingSize(), "an empty arena captures only its allocator state");

	u8 *first = Platform_ModelArenaAlloc(1);
	u8 *second = Platform_ModelArenaAlloc(17);
	CTR_TEST_CHECK(first != NULL && second == first + 16, "allocations are aligned and do not overlap");
	CTR_TEST_CHECK_EQ(Platform_GetModelArenaUsedSize(), empty + 48, "the live size covers every aligned allocation");
	CTR_TEST_CHECK(Platform_ModelArenaAlloc(0) == NULL && Platform_ModelArenaAlloc(-1) == NULL, "empty requests are rejected");
	CTR_TEST_CHECK(Platform_ModelArenaAlloc((int)CTR_NATIVE_MODEL_ARENA_SIZE) == NULL &&
	                   Platform_GetModelArenaUsedSize() == empty + 48,
	               "an oversized request leaves the arena intact");
	CTR_TEST_CHECK(Platform_ModelArenaAlloc((int)CTR_NATIVE_MODEL_ARENA_SIZE - 48) != NULL &&
	                   Platform_ModelArenaAlloc(1) == NULL,
	               "the last byte can be used and nothing beyond it");

	Platform_ResetModelArena();
	CTR_TEST_CHECK(s_forgottenStart == first && s_forgottenSize == CTR_NATIVE_MODEL_ARENA_SIZE,
	               "a reset forgets the pointer slots of everything it releases");
	CTR_TEST_CHECK(Platform_ModelArenaAlloc(1) == first, "a reset releases the whole arena");
}

static void TestShorterRecords(const char *path)
{
	CTR_TEST_SECTION("a capture shorter than the buffer round-trips");
	const u8 payload[5] = {1, 2, 3, 4, 5};
	u8 buffer[64] = {0};
	struct NativeCheckpointFileRecordInfo info = {0};
	CTR_TEST_CHECK(NativeCheckpointFile_WriteSingle(path, payload, sizeof(payload), 0, 0), "the record is written");
	CTR_TEST_CHECK(NativeCheckpointFile_ReadSingle(path, buffer, sizeof(buffer), &info) && info.payloadSize == sizeof(payload) &&
	                   memcmp(buffer, payload, sizeof(payload)) == 0,
	               "a single read reports the record's own size");
	memset(buffer, 0, sizeof(buffer));
	CTR_TEST_CHECK(NativeCheckpointFile_ReadRecord(path, 0, buffer, sizeof(buffer), &info) && info.payloadSize == sizeof(payload) &&
	                   memcmp(buffer, payload, sizeof(payload)) == 0,
	               "an indexed read reports it too");
	CTR_TEST_CHECK(!NativeCheckpointFile_ReadSingle(path, buffer, sizeof(payload) - 1, &info) &&
	                   !NativeCheckpointFile_ReadRecord(path, 0, buffer, sizeof(payload) - 1, &info),
	               "a record larger than the buffer is rejected");
}

static void TestSparseRecords(const char *path)
{
	static u8 dataBytes[5 * NATIVE_CHECKPOINT_FILE_CHUNK_SIZE + 1], restored[sizeof(dataBytes)];
	dataBytes[0] = 17;
	dataBytes[sizeof(dataBytes) - 1] = 21;
	struct NativeCheckpointFileWriter writer;
	struct NativeCheckpointFileRecordInfo records[2];
	int count = 0;
	CTR_TEST_CHECK(NativeCheckpointFile_BeginWrite(&writer, path), "open sparse checkpoint stream");
	CTR_TEST_CHECK(NativeCheckpointFile_AppendRecord(&writer, dataBytes, sizeof(dataBytes), 0, 0, NULL), "write gap");
	CTR_TEST_CHECK(NativeCheckpointFile_AppendRecord(&writer, dataBytes, sizeof(dataBytes), 1, 300, NULL), "append after gap");
	CTR_TEST_CHECK(NativeCheckpointFile_EndWrite(&writer), "close stream");
	CTR_TEST_CHECK(NativeCheckpointFile_Validate(path, records, 2, &count) && count == 2 &&
	               records[1].payloadOffset < sizeof(dataBytes), "omitted pages reduce physical offsets");
	memset(restored, 1, sizeof(restored));
	CTR_TEST_CHECK(NativeCheckpointFile_ReadRecord(path, 1, restored, sizeof(restored), NULL) &&
	               !memcmp(dataBytes, restored, sizeof(restored)), "skip compressed records and restore both edges");
	memset(dataBytes, 0, sizeof(dataBytes));
	CTR_TEST_CHECK(NativeCheckpointFile_WriteSingle(path, dataBytes, sizeof(dataBytes) - 1, 0, 0) &&
	               NativeCheckpointFile_ReadSingle(path, restored, sizeof(restored), NULL) &&
	               !memcmp(dataBytes, restored, sizeof(restored) - 1), "an entirely zero payload needs no data pages");
}

static void TestLargeOffset(const char *path)
{
	struct NativeCheckpointFileWriter writer = {0};
	if (!NativeCheckpointFile_BeginWrite(&writer, path))
	{
		CtrTest_Bail("open large checkpoint stream");
	}
	SDL_IOStream *file = writer.file;
#if defined(_WIN32)
	HANDLE handle = SDL_GetPointerProperty(SDL_GetIOProperties(file), SDL_PROP_IOSTREAM_WINDOWS_HANDLE_POINTER, NULL);
	DWORD returned;
	if (!handle || !DeviceIoControl(handle, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &returned, NULL))
	{
		NativeCheckpointFile_EndWrite(&writer);
		CtrTest_Bail("test requires a sparse file for the four GiB seek");
	}
#endif
	// Skip four one-GiB zero records without allocating or writing their payloads.
	for (int i = 0; i < 4; i++)
	{
		const u64 offset = SDL_TellIO(file) + sizeof(struct NativeCheckpointFileRecordHeader);
		struct NativeCheckpointFileRecordHeader record = {
		    .checkpointIndex = i, .payloadOffsetLow = (u32)offset, .payloadSize = 1u << 30,
		    .checksum = NATIVE_CHECKPOINT_FILE_FNV_OFFSET,
		};
		CTR_TEST_CHECK(NativeCheckpointFile_WriteExact(file, &record, sizeof(record)) &&
		               SDL_SeekIO(file, record.payloadSize, SDL_IO_SEEK_CUR) == (Sint64)(offset + record.payloadSize),
		               "seek forward across a sparse record");
		writer.recordCount++;
	}
	const u8 value = 42;
	u8 copy = 0;
	struct NativeCheckpointFileRecordInfo info = {0};
	CTR_TEST_CHECK(NativeCheckpointFile_AppendRecord(&writer, &value, 1, 4, 1200, &info) &&
	               info.payloadOffset > UINT32_MAX, "append past the four GiB boundary");
	CTR_TEST_CHECK(NativeCheckpointFile_EndWrite(&writer), "flush and close the sparse stream");
	CTR_TEST_CHECK(NativeCheckpointFile_ReadRecord(path, 4, &copy, 1, &info) && copy == value &&
	               info.payloadOffset > UINT32_MAX, "read the actual byte beyond four GiB");
}

int main(void)
{
	char directory[1024], path[1200];
	CtrTestScratch_Open(directory, sizeof(directory), "test-model-arena", "record.ctrstates");
	snprintf(path, sizeof(path), "%srecord.ctrstates", directory);
	TestArena();
	TestShorterRecords(path);
	struct NativeCheckpointFileHeader foreign;
	NativeCheckpointFile_InitHeader(&foreign);
	foreign.recordCount = 1;
	foreign.executableHigh ^= 1;
	SDL_IOStream *file = SDL_IOFromFile(path, "r+b");
	CTR_TEST_CHECK(file && NativeCheckpointFile_WriteHeader(file, &foreign) && SDL_CloseIO(file), "simulate a different executable");
	u8 sentinel[8] = {77};
	CTR_TEST_CHECK(!NativeCheckpointFile_Validate(path, NULL, 0, NULL) &&
	               !NativeCheckpointFile_ReadRecord(path, 0, sentinel, sizeof(sentinel), NULL) &&
	               !NativeCheckpointFile_ReadSingle(path, sentinel, sizeof(sentinel), NULL) && sentinel[0] == 77,
	               "reject foreign builds before reading the payload");
	TestSparseRecords(path);
	TestLargeOffset(path);
	CtrTestScratch_Remove("test-model-arena", "record.ctrstates");
	return CtrTest_Summary();
}
