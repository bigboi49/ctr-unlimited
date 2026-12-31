#include "platform/native_checkpoint_file.h"

#include <macros.h>

#if defined(CTR_INTERNAL)
#include <SDL3/SDL_iostream.h>
#include <platform/native_win32.h>
#if defined(__APPLE__)
#include <limits.h>
#include <mach-o/dyld.h>
#endif
#include <stdio.h>
#include <string.h>

#define NATIVE_CHECKPOINT_FILE_FOURCC(a, b, c, d) ((u32)(a) | ((u32)(b) << 8) | ((u32)(c) << 16) | ((u32)(d) << 24))

// NOTE(aalhendi): `CTST` means CTR native State checkpoint container. The file
// can grow to rolling checkpoint records without changing the `.ctrstates`
// extension introduced by this single-record persistence slice.
#define NATIVE_CHECKPOINT_FILE_MAGIC              NATIVE_CHECKPOINT_FILE_FOURCC('C', 'T', 'S', 'T')
#define NATIVE_CHECKPOINT_FILE_VERSION            2u
#define NATIVE_CHECKPOINT_FILE_CHUNK_SIZE         4096u
#define NATIVE_CHECKPOINT_FILE_FNV_OFFSET         2166136261u
#define NATIVE_CHECKPOINT_FILE_FNV_PRIME          16777619u

struct NativeCheckpointFileHeader
{
	u32 magic;
	u32 version;
	u32 headerSize;
	u32 recordHeaderSize;
	u32 recordCount;
	u32 executableLow, executableHigh, reserved;
};

struct NativeCheckpointFileRecordHeader
{
	u32 checkpointIndex;
	u32 replayFrame;
	u32 payloadOffsetLow;
	u32 payloadSize;
	u32 checksum;
	u32 payloadOffsetHigh;
	u32 zeroOffset;
	u32 zeroSize;
};

internal u32 NativeCheckpointFile_Checksum(u32 hash, const void *src, u32 size)
{
	const u8 *bytes = (const u8 *)src;
	for (u32 i = 0; i < size; i++)
	{
		hash ^= bytes[i];
		hash *= NATIVE_CHECKPOINT_FILE_FNV_PRIME;
	}

	return hash;
}

// A revision string cannot distinguish different link layouts of the same
// sources. Check the actual executable before accepting any saved pointers.
static FILE *NativeCheckpointFile_OpenExecutable(void)
{
#if defined(_WIN32)
	static wchar_t path[32768];
	DWORD length = GetModuleFileNameW(NULL, path, len(path));
	return length && length < len(path) ? _wfopen(path, L"rb") : NULL;
#elif defined(__APPLE__)
	char path[PATH_MAX];
	uint32_t size = sizeof(path);
	return _NSGetExecutablePath(path, &size) == 0 ? fopen(path, "rb") : NULL;
#else
	return fopen("/proc/self/exe", "rb");
#endif
}

static u64 NativeCheckpointFile_ExecutableId(void)
{
	static u64 cached;
	if (cached) { return cached; }
	FILE *file = NativeCheckpointFile_OpenExecutable();
	if (!file) { return 0; }

	u8 block[16384];
	u64 hash = 14695981039346656037ull;
	size_t count;
	while ((count = fread(block, 1, sizeof(block), file)) != 0)
	{
		for (size_t i = 0; i < count; i++)
		{
			hash = (hash ^ block[i]) * 1099511628211ull;
		}
	}
	const bool ok = feof(file) && !ferror(file);
	fclose(file);
	if (ok) { cached = hash; }
	return cached;
}

internal void NativeCheckpointFile_InitHeader(struct NativeCheckpointFileHeader *header)
{
	memset(header, 0, sizeof(*header));
	header->magic = NATIVE_CHECKPOINT_FILE_MAGIC;
	header->version = NATIVE_CHECKPOINT_FILE_VERSION;
	const u64 id = NativeCheckpointFile_ExecutableId();
	header->executableLow = (u32)id;
	header->executableHigh = (u32)(id >> 32);
	header->headerSize = (u32)sizeof(*header);
	header->recordHeaderSize = (u32)sizeof(struct NativeCheckpointFileRecordHeader);
}

internal int NativeCheckpointFile_WriteExact(SDL_IOStream *file, const void *src, size_t size)
{
	return SDL_WriteIO(file, src, size) == size;
}

internal int NativeCheckpointFile_ReadExact(SDL_IOStream *file, void *dst, size_t size)
{
	return SDL_ReadIO(file, dst, size) == size;
}

internal int NativeCheckpointFile_ValidateHeader(const struct NativeCheckpointFileHeader *header)
{
	const u64 id = NativeCheckpointFile_ExecutableId();
	return id && header->executableLow == (u32)id && header->executableHigh == (u32)(id >> 32) &&
	       (header->magic == NATIVE_CHECKPOINT_FILE_MAGIC) && (header->version == NATIVE_CHECKPOINT_FILE_VERSION) && (header->headerSize == sizeof(*header)) &&
	       (header->recordHeaderSize == sizeof(struct NativeCheckpointFileRecordHeader));
}

internal int NativeCheckpointFile_WriteHeader(SDL_IOStream *file, const struct NativeCheckpointFileHeader *header)
{
	if ((file == NULL) || (header == NULL))
	{
		return 0;
	}

	Sint64 oldPos = SDL_TellIO(file);
	if (oldPos < 0)
	{
		return 0;
	}

	if (SDL_SeekIO(file, 0, SDL_IO_SEEK_SET) < 0)
	{
		return 0;
	}
	if (!NativeCheckpointFile_WriteExact(file, header, sizeof(*header)))
	{
		return 0;
	}
	if (SDL_SeekIO(file, oldPos, SDL_IO_SEEK_SET) < 0)
	{
		return 0;
	}

	return 1;
}

// The first reserved word extends offsets without changing existing records.
static u64 NativeCheckpointFile_Offset(const struct NativeCheckpointFileRecordHeader *record)
{
	return ((u64)record->payloadOffsetHigh << 32) | record->payloadOffsetLow;
}

internal void NativeCheckpointFile_FillInfo(struct NativeCheckpointFileRecordInfo *info, const struct NativeCheckpointFileRecordHeader *record)
{
	if (info == NULL)
	{
		return;
	}

	info->checkpointIndex = record->checkpointIndex;
	info->replayFrame = record->replayFrame;
	info->payloadOffset = NativeCheckpointFile_Offset(record);
	info->payloadSize = record->payloadSize;
	info->checksum = record->checksum;
}

// Keep the longest page-aligned run of zeroes implicit. The unused part
// of MEMPACK is usually the largest gap. Never discard stale nonzero data.
static void NativeCheckpointFile_FindGap(struct NativeCheckpointFileRecordHeader *record, const u8 *bytes)
{
	static const u8 zeros[NATIVE_CHECKPOINT_FILE_CHUNK_SIZE];
	u32 run = 0;
	for (u32 end = sizeof(zeros); end <= record->payloadSize; end += sizeof(zeros))
	{
		run = memcmp(bytes + end - sizeof(zeros), zeros, sizeof(zeros)) ? 0 : run + sizeof(zeros);
		if (run > record->zeroSize)
		{
			record->zeroOffset = end - run;
			record->zeroSize = run;
		}
	}
}

// Include the gap description in the checksum. Old records have no gap.
static u32 NativeCheckpointFile_Seed(const struct NativeCheckpointFileRecordHeader *record)
{
	u32 hash = NATIVE_CHECKPOINT_FILE_FNV_OFFSET;
	if (record->zeroSize)
	{
		hash = (hash ^ record->zeroOffset) * NATIVE_CHECKPOINT_FILE_FNV_PRIME;
		hash = (hash ^ record->zeroSize) * NATIVE_CHECKPOINT_FILE_FNV_PRIME;
	}
	return hash;
}

static bool NativeCheckpointFile_ValidRecord(const struct NativeCheckpointFileRecordHeader *record, Sint64 offset)
{
	return offset >= 0 && NativeCheckpointFile_Offset(record) == (u64)offset && record->payloadSize &&
	       record->zeroSize <= record->payloadSize && record->zeroOffset <= record->payloadSize - record->zeroSize;
}

// Validation streams through a scratch buffer. Loading fills the caller's
// buffer in place and restores the omitted bytes at their original offsets.
static bool NativeCheckpointFile_ReadPayload(SDL_IOStream *file, const struct NativeCheckpointFileRecordHeader *record,
                                             u8 *dst, u32 capacity)
{
	if (dst && record->payloadSize > capacity) { return false; }
	u8 buffer[NATIVE_CHECKPOINT_FILE_CHUNK_SIZE];
	u32 hash = NativeCheckpointFile_Seed(record);
	const u32 tail = record->zeroOffset + record->zeroSize;
	for (u32 pos = 0; pos < record->payloadSize;)
	{
		if (pos == record->zeroOffset && record->zeroSize)
		{
			if (dst) { memset(dst + pos, 0, record->zeroSize); }
			pos = tail;
			continue;
		}
		const u32 end = pos < record->zeroOffset ? record->zeroOffset : record->payloadSize;
		u32 count = end - pos;
		if (!dst && count > sizeof(buffer)) { count = sizeof(buffer); }
		u8 *out = dst ? dst + pos : buffer;
		if (!NativeCheckpointFile_ReadExact(file, out, count)) { return false; }
		hash = NativeCheckpointFile_Checksum(hash, out, count);
		pos += count;
	}
	return hash == record->checksum;
}

int NativeCheckpointFile_BeginWrite(struct NativeCheckpointFileWriter *writer, const char *path)
{
	struct NativeCheckpointFileHeader header;

	if ((writer == NULL) || (path == NULL))
	{
		return 0;
	}

	memset(writer, 0, sizeof(*writer));
	NativeCheckpointFile_InitHeader(&header);

	if (!header.executableLow && !header.executableHigh) { return 0; }
	SDL_IOStream *file = SDL_IOFromFile(path, "wb+");
	if (file == NULL)
	{
		return 0;
	}

	if (!NativeCheckpointFile_WriteExact(file, &header, sizeof(header)))
	{
		SDL_CloseIO(file);
		remove(path);
		return 0;
	}

	writer->file = file;
	writer->recordCount = 0;
	return 1;
}

int NativeCheckpointFile_AppendRecord(struct NativeCheckpointFileWriter *writer, const void *payload, int payloadSize, u32 checkpointIndex, u32 replayFrame,
                                      struct NativeCheckpointFileRecordInfo *info)
{
	struct NativeCheckpointFileRecordHeader record;

	if ((writer == NULL) || (writer->file == NULL) || (payload == NULL) || (payloadSize <= 0))
	{
		return 0;
	}

	SDL_IOStream *file = writer->file;
	const Sint64 recordOffset = SDL_TellIO(file);
	if (recordOffset < 0)
	{
		return 0;
	}
	const u64 payloadOffset = (u64)recordOffset + sizeof(record);

	memset(&record, 0, sizeof(record));
	record.checkpointIndex = checkpointIndex;
	record.replayFrame = replayFrame;
	record.payloadOffsetLow = (u32)payloadOffset;
	record.payloadOffsetHigh = (u32)(payloadOffset >> 32);
	record.payloadSize = (u32)payloadSize;
	NativeCheckpointFile_FindGap(&record, payload);
	const u32 tail = record.zeroOffset + record.zeroSize;
	const u8 *bytes = payload;
	const u32 hash = NativeCheckpointFile_Checksum(NativeCheckpointFile_Seed(&record), bytes, record.zeroOffset);
	record.checksum = NativeCheckpointFile_Checksum(hash, bytes + tail, record.payloadSize - tail);

	if (!NativeCheckpointFile_WriteExact(file, &record, sizeof(record)))
	{
		return 0;
	}
	if (!NativeCheckpointFile_WriteExact(file, bytes, record.zeroOffset) ||
	    !NativeCheckpointFile_WriteExact(file, bytes + tail, record.payloadSize - tail))
	{
		return 0;
	}

	writer->recordCount++;
	{
		struct NativeCheckpointFileHeader header;

		NativeCheckpointFile_InitHeader(&header);
		header.recordCount = writer->recordCount;
		if (!NativeCheckpointFile_WriteHeader(file, &header))
		{
			return 0;
		}
	}
	NativeCheckpointFile_FillInfo(info, &record);
	return 1;
}

int NativeCheckpointFile_EndWrite(struct NativeCheckpointFileWriter *writer)
{
	struct NativeCheckpointFileHeader header;
	int ok = 1;

	if ((writer == NULL) || (writer->file == NULL))
	{
		return 1;
	}

	SDL_IOStream *file = writer->file;
	NativeCheckpointFile_InitHeader(&header);
	header.recordCount = writer->recordCount;

	if (!NativeCheckpointFile_WriteHeader(file, &header))
	{
		ok = 0;
	}

	// Keep each record discoverable, but only force durability on close.
	if (!SDL_FlushIO(file)) { ok = 0; }
	if (!SDL_CloseIO(file))
	{
		ok = 0;
	}

	writer->file = NULL;
	writer->recordCount = 0;
	return ok;
}

int NativeCheckpointFile_Validate(const char *path, struct NativeCheckpointFileRecordInfo *records, int maxRecords, int *recordCount)
{
	struct NativeCheckpointFileHeader header;
	int ok = 0;

	if ((path == NULL) || (maxRecords < 0))
	{
		return 0;
	}
	if ((maxRecords > 0) && (records == NULL))
	{
		return 0;
	}

	SDL_IOStream *file = SDL_IOFromFile(path, "rb");
	if (file == NULL)
	{
		return 0;
	}

	if (!NativeCheckpointFile_ReadExact(file, &header, sizeof(header)))
	{
		goto cleanup;
	}
	if (!NativeCheckpointFile_ValidateHeader(&header))
	{
		goto cleanup;
	}
	if ((records != NULL) && (header.recordCount > (u32)maxRecords))
	{
		goto cleanup;
	}

	for (u32 i = 0; i < header.recordCount; i++)
	{
		struct NativeCheckpointFileRecordHeader record;
		Sint64 expectedPayloadOffset;

		if (!NativeCheckpointFile_ReadExact(file, &record, sizeof(record)))
		{
			goto cleanup;
		}

		expectedPayloadOffset = SDL_TellIO(file);
		if (!NativeCheckpointFile_ValidRecord(&record, expectedPayloadOffset))
		{
			goto cleanup;
		}
		if (!NativeCheckpointFile_ReadPayload(file, &record, NULL, 0))
		{
			goto cleanup;
		}
		if ((records != NULL) && (i < (u32)maxRecords))
		{
			NativeCheckpointFile_FillInfo(&records[i], &record);
		}
	}

	if (SDL_TellIO(file) != SDL_GetIOSize(file))
	{
		goto cleanup;
	}

	if (recordCount != NULL)
	{
		*recordCount = (int)header.recordCount;
	}

	ok = 1;

cleanup:
	SDL_CloseIO(file);
	return ok;
}

int NativeCheckpointFile_ReadRecord(const char *path, u32 checkpointIndex, void *payload, int payloadSize, struct NativeCheckpointFileRecordInfo *info)
{
	struct NativeCheckpointFileHeader header;
	int ok = 0;

	if ((path == NULL) || (payload == NULL) || (payloadSize <= 0))
	{
		return 0;
	}

	SDL_IOStream *file = SDL_IOFromFile(path, "rb");
	if (file == NULL)
	{
		return 0;
	}

	if (!NativeCheckpointFile_ReadExact(file, &header, sizeof(header)))
	{
		goto cleanup;
	}
	if (!NativeCheckpointFile_ValidateHeader(&header))
	{
		goto cleanup;
	}

	for (u32 i = 0; i < header.recordCount; i++)
	{
		struct NativeCheckpointFileRecordHeader record;
		Sint64 expectedPayloadOffset;

		if (!NativeCheckpointFile_ReadExact(file, &record, sizeof(record)))
		{
			goto cleanup;
		}

		expectedPayloadOffset = SDL_TellIO(file);
		if (!NativeCheckpointFile_ValidRecord(&record, expectedPayloadOffset))
		{
			goto cleanup;
		}

		if (record.checkpointIndex == checkpointIndex)
		{
			if (!NativeCheckpointFile_ReadPayload(file, &record, payload, payloadSize))
			{
				goto cleanup;
			}

			NativeCheckpointFile_FillInfo(info, &record);
			ok = 1;
			goto cleanup;
		}

		if (SDL_SeekIO(file, record.payloadSize - record.zeroSize, SDL_IO_SEEK_CUR) < 0)
		{
			goto cleanup;
		}
	}

cleanup:
	SDL_CloseIO(file);
	return ok;
}

int NativeCheckpointFile_WriteSingle(const char *path, const void *payload, int payloadSize, u32 checkpointIndex, u32 replayFrame)
{
	struct NativeCheckpointFileWriter writer;

	if ((path == NULL) || (payload == NULL) || (payloadSize <= 0))
	{
		return 0;
	}

	memset(&writer, 0, sizeof(writer));
	if (!NativeCheckpointFile_BeginWrite(&writer, path)) { return 0; }
	int ok = NativeCheckpointFile_AppendRecord(&writer, payload, payloadSize, checkpointIndex, replayFrame, NULL) && NativeCheckpointFile_EndWrite(&writer);

	if (!ok)
	{
		NativeCheckpointFile_EndWrite(&writer);
		remove(path);
	}

	return ok;
}

int NativeCheckpointFile_ReadSingle(const char *path, void *payload, int payloadSize, struct NativeCheckpointFileRecordInfo *info)
{
	struct NativeCheckpointFileHeader header;
	struct NativeCheckpointFileRecordHeader record;
	int ok = 0;

	if ((path == NULL) || (payload == NULL) || (payloadSize <= 0))
	{
		return 0;
	}

	SDL_IOStream *file = SDL_IOFromFile(path, "rb");
	if (file == NULL)
	{
		return 0;
	}

	if (!NativeCheckpointFile_ReadExact(file, &header, sizeof(header)))
	{
		goto cleanup;
	}
	if (!NativeCheckpointFile_ValidateHeader(&header))
	{
		goto cleanup;
	}
	if (header.recordCount != 1u)
	{
		goto cleanup;
	}
	if (!NativeCheckpointFile_ReadExact(file, &record, sizeof(record)))
	{
		goto cleanup;
	}
	if (!NativeCheckpointFile_ValidRecord(&record, SDL_TellIO(file)) ||
	    !NativeCheckpointFile_ReadPayload(file, &record, payload, payloadSize))
	{
		goto cleanup;
	}
	if (SDL_TellIO(file) != SDL_GetIOSize(file))
	{
		goto cleanup;
	}

	NativeCheckpointFile_FillInfo(info, &record);

	ok = 1;

cleanup:
	SDL_CloseIO(file);
	return ok;
}
#endif
