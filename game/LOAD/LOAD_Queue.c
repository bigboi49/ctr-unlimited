#include <common.h>
#include <platform/custom-tracks/native_track_file.h>
#include <platform/custom-tracks/native_track_library.h>
#include <platform/custom-tracks/native_track_validate.h>
#include <platform/native_model_textures.h>
#include <stdio.h>
#include <platform/native_log.h>

CTR_STATIC_ASSERT(NATIVE_TRACK_LEV_HEADER_MIN_BYTES == offsetof(struct Level, visMem) + sizeof(((struct Level *)0)->visMem));

static int LOAD_NativeTrackFile(struct LoadQueueSlot *slot)
{
	const int vram = slot->type_UNUSED == LT_NATIVE_TRACK_VRM;
	const enum NativeTrackFileRole role = vram ? NATIVE_TRACK_FILE_VRM : NATIVE_TRACK_FILE_LEV;
	struct NativeTrackFile *file = NativeTrackFile_Open(NativeTrackLibrary_Current(), slot->subfileIndex, role);
	if (!file)
	{
		Platform_LogWarn("[Tracks] Cannot open level %u role %d\n", (unsigned)slot->subfileIndex, role);
		return 0;
	}
	size_t bytes = NativeTrackFile_SectorBytes(file);
	size_t size = NativeTrackFile_Size(file);
	const int freeBytes = MEMPACK_GetFreeBytes();
	if (bytes == 0 || bytes > NATIVE_TRACK_FILE_MAX_BYTES || freeBytes <= 0 ||
	    (vram && bytes > (size_t)freeBytes) || MEMPACK_PushState() >= MEMPACK_BOOKMARK_COUNT)
	{
		Platform_LogWarn("[Tracks] No space or bookmark for %zu bytes, free %d\n", bytes, freeBytes);
		NativeTrackFile_Close(file);
		return 0;
	}

	// Read directly into the already reserved pack whenever the full file fits.
	// Otherwise stage on the host so the texture trailer never counts towards the arena limit.
	const bool inPack = bytes <= (size_t)freeBytes;
	void *source = inPack ? MEMPACK_AllocMem((int)bytes, NULL) : malloc(bytes);
	const char *failure = NULL;
	if (!source) { failure = "host staging allocation"; }
	else if (!NativeTrackFile_Read(file, source, bytes)) { failure = "file read or validation"; }
	else if (!vram && !NativeModelTextures_PrepareTrack(source, size, &size)) { failure = "texture upload"; }
	NativeTrackFile_Close(file);
	if (!failure && !vram)
	{
		bytes = MEMPACK_ALIGN_SIZE(size);
		if (bytes > NATIVE_TRACK_LEVEL_MAX_BYTES || bytes > (size_t)freeBytes) { failure = "level arena"; }
	}
	if (failure)
	{
		Platform_LogWarn("[Tracks] %s failed for %zu bytes, free %d\n", failure, bytes, freeBytes);
		if (!inPack) { free(source); }
		MEMPACK_PopState();
		return 0;
	}

	void *buffer = source;
	if (!vram)
	{
		// Pop restores the cursor without erasing the bytes. Reclaim only the
		// validated arena payload. The VRM callback owns its temporary bookmark.
		MEMPACK_PopState();
		buffer = MEMPACK_AllocMem((int)bytes, NULL);
		if (!inPack)
		{
			memcpy(buffer, source, size);
			free(source);
		}
	}
	slot->flags |= LT_MEMPACK;
	slot->ptrDestination = buffer;
	slot->size_UNUSED = (u32)size;
	if (vram) { LOAD_VramFileCallback(slot); }
	else { LOAD_DramFileCallback(slot); }
	return 1;
}

void LOAD_AppendQueue(struct BigHeader *bigfile, int type, int fileIndex, void *destinationPtr, void (*callback)(struct LoadQueueSlot *))
{
	if (sdata->queueLength >= LOAD_QUEUE_SLOT_COUNT)
	{
		return;
	}

	struct LoadQueueSlot *lqs = &sdata->queueSlots[(s32)sdata->queueLength];
	lqs->ptrBigfileCdPos_UNUSED = bigfile;
	lqs->flags = 0;
	lqs->type_UNUSED = type;
	lqs->subfileIndex = fileIndex;
	lqs->ptrDestination = destinationPtr;
	lqs->size_UNUSED = 0;
	lqs->callbackFuncPtr = callback;

	sdata->queueLength++;
}

void LOAD_CDRequestCallback(struct LoadQueueSlot *lqs)
{
	if (lqs->callbackFuncPtr != NULL)
	{
		lqs->callbackFuncPtr(lqs);
	}

	sdata->queueReady = 1;
}

void LOAD_NextQueuedFile()
{
	struct LoadQueueSlot *curr = &data.currSlot;

	if ((sdata->queueReady != 0) && (sdata->XA_State == 0) && (sdata->queueLength != 0))
	{
		sdata->queueReady = 0;

		if (sdata->queueRetry != 0)
		{
			sdata->queueRetry = 0;
		}
		else
		{
			*curr = sdata->queueSlots[0];

			for (int i = LOAD_QUEUE_FIRST_PENDING_SLOT; i < sdata->queueLength; i++)
			{
				sdata->queueSlots[i - 1] = sdata->queueSlots[i];
			}
		}

		switch (curr->type_UNUSED)
		{
		case LT_RAW:
			curr->ptrDestination = LOAD_ReadFile_ex(curr->ptrBigfileCdPos_UNUSED, LT_SETADDR, curr->subfileIndex, curr->ptrDestination, &curr->size_UNUSED,
			                                        LOAD_CDRequestCallback);
			break;

		case LT_DRAM:
			curr->ptrDestination =
			    LOAD_DramFile(curr->ptrBigfileCdPos_UNUSED, curr->subfileIndex, curr->ptrDestination, &curr->size_UNUSED, (int)(s32)curr->callbackFuncPtr);
			break;

		case LT_VRAM:
			curr->ptrDestination =
			    LOAD_VramFile(curr->ptrBigfileCdPos_UNUSED, curr->subfileIndex, curr->ptrDestination, &curr->size_UNUSED, (int)(s32)curr->callbackFuncPtr);
			break;

		case LT_NATIVE_TRACK_LEV:
		case LT_NATIVE_TRACK_VRM:
			if (!LOAD_NativeTrackFile(curr))
			{
				Platform_LogWarn("Could not load custom track %d (%s)\n", curr->subfileIndex,
				        curr->type_UNUSED == LT_NATIVE_TRACK_VRM ? "VRM" : "LEV");
				// Discard pending level files and return through the normal menu load.
				sdata->queueLength = 1;
				sdata->queueReady = 1;
				sdata->load_inProgress = 0;
				sdata->mainMenuState = MAIN_MENU_TRACK_SELECT;
				sdata->Loading.OnBegin.AddBitsConfig0 |= MAIN_MENU;
				MainRaceTrack_RequestLoad(MAIN_MENU_LEVEL);
			}
			break;
		}

		sdata->queueLength--;
	}

	if (sdata->frameFinishedVRAM != 0)
	{
		if ((u32)(sdata->gGT->frameTimer_VsyncCallback - sdata->frameFinishedVRAM) >= LOAD_QUEUE_VRAM_CALLBACK_DELAY_FRAMES)
		{
			if (curr->callbackFuncPtr != NULL)
			{
				curr->callbackFuncPtr(curr);
			}

			sdata->frameFinishedVRAM = 0;

			// Mempack allocations are marked with a host-only flag
			// where the retail path uses LT_SETADDR for the same ownership.
			if ((curr->flags & (LT_SETADDR | LT_MEMPACK)) != 0)
			{
				MEMPACK_PopState();
			}

			sdata->queueReady = 1;
		}
	}
}
