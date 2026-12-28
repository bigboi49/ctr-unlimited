#include <common.h>
#include <platform/native_spu_memory.h>
#include <platform/native_cd.h>
#include <platform/music/music_sequence.h>
#include <stdlib.h>

// Bank zero survives level changes. The level bank is consumed when its CSEQ arrives.
struct HowlSamples
{
	u16 *block;
	int id;
};

static struct HowlSamples s_commonSamples, s_songSamples;

static void Bank_FreeSamples(struct HowlSamples *samples)
{
	free(samples->block);
	*samples = (struct HowlSamples){0};
}

static size_t Bank_SampleBytes(u16 slot)
{
	return (size_t)sdata->howl_spuAddrs[slot].spuSize << CTR_SPU_SAMPLE_SIZE_SHIFT;
}

static size_t Bank_BlockBytes(const u16 *block)
{
	if (block[0] >= LOAD_CD_DATA_SECTOR_SIZE / sizeof(*block)) { return 0; }
	size_t bytes = 0;
	for (int i = 1; i <= block[0]; i++)
	{
		if (block[i] >= sdata->ptrHowlHeader->numSpuAddrs) { return 0; }
		bytes += Bank_SampleBytes(block[i]);
	}
	return bytes;
}

static bool Bank_IsEffect(u16 slot)
{
	const struct HowlHeader *h = sdata->ptrHowlHeader;
	for (int i = 0; i < h->numOtherFX; i++)
	{
		if (sdata->howl_metaOtherFX[i].spuIndex == slot) { return true; }
	}
	for (int i = 0; i < h->numEngineFX; i++)
	{
		if (sdata->howl_metaEngineFX[i].spuIndex == slot) { return true; }
	}
	return false;
}

// Keep the original table for the music player. Compact only the SPU upload.
static void Bank_SplitMusic(struct HowlSamples *samples, int id, u16 *block, size_t bytes)
{
	Bank_FreeSamples(samples);
	samples->block = malloc(LOAD_CD_DATA_SECTOR_SIZE + bytes);
	if (!samples->block) { return; }
	samples->id = id;
	memcpy(samples->block, block, LOAD_CD_DATA_SECTOR_SIZE + bytes);
	u8 *src = (u8 *)block + LOAD_CD_DATA_SECTOR_SIZE;
	u8 *dst = src;
	int kept = 0;
	for (int i = 1; i <= block[0]; i++)
	{
		u16 slot = block[i];
		size_t size = Bank_SampleBytes(slot);
		if (Bank_IsEffect(slot))
		{
			block[++kept] = slot;
			memmove(dst, src, size);
			dst += size;
		}
		src += size;
	}
	block[0] = kept;
}

static void Bank_MapSamples(const struct HowlSamples *samples, struct MusicWave *waves)
{
	const u16 *block = samples->block;
	if (!block) { return; }
	const u8 *src = (const u8 *)block + LOAD_CD_DATA_SECTOR_SIZE;
	for (int i = 1; i <= block[0]; i++)
	{
		u16 slot = block[i];
		size_t size = Bank_SampleBytes(slot);
		waves[slot] = (struct MusicWave){src, size};
		src += size;
	}
}

static void Bank_RestoreSamples(struct HowlSamples *samples, int id)
{
	Bank_FreeSamples(samples);
	const struct HowlHeader *h = sdata->ptrHowlHeader;
	if (id < 0 || id >= h->numBanks) { return; }
	u16 header[LOAD_CD_DATA_SECTOR_SIZE / sizeof(u16)];
	unsigned sector = sdata->howl_bankOffsets[id];
	if (!NativeCD_ReadFileSectorsAt(&sdata->KartHWL_CdFile, sector, 1, header)) { return; }
	size_t bytes = Bank_BlockBytes(header);
	if (!bytes) { return; }
	size_t sectors = (bytes + sizeof(header) - 1) / sizeof(header);
	samples->block = malloc((1 + sectors) * sizeof(header));
	if (!samples->block) { return; }
	memcpy(samples->block, header, sizeof(header));
	if (!NativeCD_ReadFileSectorsAt(&sdata->KartHWL_CdFile, sector + 1, sectors, (u8 *)samples->block + sizeof(header)))
	{
		Bank_FreeSamples(samples);
		return;
	}
	samples->id = id;
}

void Bank_ResetAllocator()
{
	Bank_FreeSamples(&s_commonSamples);
	Bank_FreeSamples(&s_songSamples);
	Bank_InvalidateLocalizedVoices();
	sdata->numAudioBanks = 0;
	sdata->audioAllocPtr = CTR_SPU_UNITS(0x1010);
	sdata->bankLoadStage = 4; // Stage 4: Finished
	CTR_PSX_OBSERVE_MEMORY(sdata->bankLoadStage);
}

int Bank_Alloc(int bankID, struct Bank *ptrBank)
{
	struct SampleBlockHeader *sampleBlock;
	int bankOffset;
	register int result CTR_PSX_REGISTER("$2");

	if (GAME_AUDIO_ENABLED == 0)
	{
		// Stage 4: Complete
		sdata->bankLoadStage = 4;
		return 1;
	}

	// is last bank needed for level?
	if (ptrBank->flags & 1)
	{
		sdata->bankFlags = 1;
		// NOTE(aalhendi): Keep this store ahead of the join's jump delay slot.
		CTR_PSX_OBSERVE_MEMORY(sdata->bankFlags);
	}
	else
	{
		sdata->bankFlags = 0;
	}

	bankOffset = GAME_HOWL_BANK_OFFSETS[bankID & 0xffff];
	sdata->ptrLastBank = ptrBank;
	sdata->bankSectorOffset = bankOffset;
	// NOTE(aalhendi): Retail publishes the sector offset before pushing the allocator state.
	CTR_PSX_OBSERVE_MEMORY(sdata->bankSectorOffset);

	// temporary for loading banks to RAM,
	// sending data to SPU, then erasing RAM
	MEMPACK_PushState();

	sampleBlock = MEMPACK_AllocMem(0x800, GAME_HOWL_SAMPLE_BLOCK_NAME);
	sdata->ptrSampleBlock2 = sampleBlock;
	// NOTE(aalhendi): Retail stores the allocation before testing it for failure.
	CTR_PSX_MEMORY_BARRIER();
	if (sampleBlock == 0)
	{
		MEMPACK_PopState();
		return 0;
	}

	// Stage 0: Start loading the bank into RAM, then transfer it to SPU.
	result = 1;
	// NOTE(aalhendi): Keep success in v0 for the allocation-failure branch slot.
	CTR_PSX_OBSERVE_VALUE(result);
	sdata->ptrSampleBlock1 = sampleBlock;
	sdata->bankLoadStage = 0;
	// NOTE(aalhendi): Finish the stage write before the return jump.
	CTR_PSX_MEMORY_BARRIER();
	return result;
}

int Bank_AssignSpuAddrs()
{
	int i;
	int ret;
	u32 audioAllocPtr;
	int spuAddrStart;
	struct SpuAddrEntry *sae;

	// if Stage 4: Complete
	if (sdata->bankLoadStage == 4)
	{
		return 1;
	}

	// Stage 0: Load to RAM (1/2)
	if (sdata->bankLoadStage == 0)
	{
		ret = LOAD_HowlSectorChainStart(&sdata->KartHWL_CdFile,         // CdLoc of HOWL
		                                (void *)sdata->ptrSampleBlock2, // destination in RAM for banks
		                                sdata->bankSectorOffset,        // bank offset on disc, from CdLoc
		                                1                               // one sector
		);

		if (ret != 0)
		{
			// go to next stage
			sdata->bankLoadStage++;
		}

		return 0;
	}

	// Stage 1: size the file transfer before separating music and effects.
	if (sdata->bankLoadStage == 1)
	{
		if (LOAD_HowlSectorChainEnd() == 0) { return 0; }
		sdata->audioAllocSize = Bank_BlockBytes((const u16 *)sdata->ptrSampleBlock1);
		if (!sdata->bankFlags)
		{
			sdata->ptrLastBank->min = sdata->audioAllocPtr;
			sdata->ptrLastBank->max = 0;
		}
		if (!sdata->audioAllocSize || (sdata->bankFlags && sdata->ptrLastBank->max < sdata->audioAllocSize))
		{
			MEMPACK_PopState();
			sdata->bankLoadStage = 4;
			return 1;
		}

		sdata->numAudioSectors = (sdata->audioAllocSize + 0x7ff) >> 0xb;

		MEMPACK_ReallocMem(((sdata->audioAllocSize + 0x7ff) & 0xfffff800) + 0x800);

		ret = LOAD_HowlSectorChainStart(&sdata->KartHWL_CdFile,                        // CdLoc of HOWL
		                                (void *)((int)sdata->ptrSampleBlock2 + 0x800), // destination
		                                sdata->bankSectorOffset + 1,                   // offset of howl
		                                sdata->numAudioSectors                         // number of sectors
		);

		if (ret == 0)
		{
			return 0;
		}

		sdata->bankLoadStage++;
		return 0;
	}

	// Stage 2: Spu Transfer Start
	if (sdata->bankLoadStage == 2)
	{
		if (LOAD_HowlSectorChainEnd() == 0) { return 0; }

		struct Bank *bank = sdata->ptrLastBank;
		if (!sdata->bankFlags && (bank->bankID == 0 || bank->bankID == s_songSamples.id))
		{
			Bank_SplitMusic(bank->bankID ? &s_songSamples : &s_commonSamples,
			                bank->bankID, (u16 *)sdata->ptrSampleBlock1, sdata->audioAllocSize);
		}

		audioAllocPtr = bank->min;
		Smart_EnterCriticalSection();
		for (i = 0; i < sdata->ptrSampleBlock1->numSamples; i++)
		{
			u16 *spuIndexArr = SBHEADER_GETARR(sdata->ptrSampleBlock1);
			sae = &sdata->howl_spuAddrs[spuIndexArr[i]];
			if (!sae->spuAddr) { sae->spuAddr = audioAllocPtr; }
			audioAllocPtr += CTR_SPU_SIZE_UNITS(sae->spuSize);
		}
		Smart_ExitCriticalSection();
		if (!sdata->bankFlags)
		{
			sdata->audioAllocSize = CTR_SPU_BYTES_AT(audioAllocPtr - bank->min);
			bank->max = audioAllocPtr - bank->min;
		}

		spuAddrStart = CTR_SPU_BYTES_AT((u32)sdata->ptrLastBank->min);

		if (sdata->audioAllocSize && spuAddrStart + sdata->audioAllocSize < CTR_SPU_CEILING)
		{
			// start transfer
			SpuSetTransferStartAddr(spuAddrStart);

			SpuWrite((u8 *)((int)sdata->ptrSampleBlock2 + 0x800), (u32)sdata->audioAllocSize);
		}

		sdata->bankLoadStage++;

		return 0;
	}

	// Stage 3: Spu Transfer End
	if (sdata->bankLoadStage == 3)
	{
		if (SpuIsTransferCompleted(SPU_TRANSFER_PEEK) == 0)
		{
			return 0;
		}

		if (sdata->bankFlags == 0)
		{
			sdata->audioAllocPtr += CTR_SPU_UNITS(sdata->audioAllocSize);
		}

		sdata->ptrLastBank->flags |= 2;

		// SPU Transfer done, remove bank from RAM
		MEMPACK_PopState();

		sdata->bankLoadStage++;
		return 1;
	}

	return 0;
}

void Bank_Destroy(struct Bank *ptrLastBank)
{
	int flags;

	if (GAME_AUDIO_ENABLED == 0)
	{
		return;
	}

	flags = ptrLastBank->flags & 1;
	if (ptrLastBank->bankID == 0) { Bank_FreeSamples(&s_commonSamples); }

	Bank_ClearInRange(ptrLastBank->min, ptrLastBank->max);

	if (flags == 0)
	{
		// NOTE(aalhendi): Only the last bank can release the allocation tail.
		sdata->audioAllocPtr = ptrLastBank->min;
	}

	ptrLastBank->flags &= ~2;
}

void Bank_ClearInRange(u16 min, u16 max)
{
	Bank_ClearLocalizedVoices(min, max);
	u32 i;
	u32 count;
	struct HowlHeader *header;
	struct HowlHeader *loopHeader;
	struct SpuAddrEntry *sae;
	u32 lower;
	register u32 upper CTR_PSX_REGISTER("$4");
	register u32 sum CTR_PSX_REGISTER("$5");

	header = GAME_HOWL_HEADER;
	// NOTE(aalhendi): Retail loads the header before adding these bounds in order.
	CTR_PSX_ADD_U32(sum, min, max);
	CTR_PSX_DEPEND_VALUE(sum, header);
	if (header->numSpuAddrs == 0)
	{
		return;
	}
	i = 0;
	lower = (u16)min;
	upper = (u16)sum;
	loopHeader = header;
	sae = GAME_HOWL_SPU_ADDRS;
	Smart_EnterCriticalSection();
	do
	{
		if (sae->spuAddr >= lower && sae->spuAddr < upper)
		{
			sae->spuAddr = 0;
		}
		count = (u32)loopHeader->numSpuAddrs;
		// NOTE(aalhendi): Reload the count before advancing the loop index.
		CTR_PSX_OBSERVE_VALUE(count);
		i++;
		sae++;
	} while (i < count);
	Smart_ExitCriticalSection();
}

int Bank_Load(int bankID, struct Bank *ptrBank)
{
	// NOTE(aalhendi): These register lifetimes preserve retail's argument copy and bank-array base.
	register int bankForAlloc CTR_PSX_REGISTER("$6");
	register struct Bank *bankBase CTR_PSX_REGISTER("$3");
	u32 countCheck;
	u32 numBanks;

	// NOTE(aalhendi): The pointer dependency leaves the first count load's
	// delay slot available for the a0-to-a2 copy.
	GAME_AUDIO_BANK_COUNT_LOAD_AFTER(countCheck, ptrBank);
	CTR_PSX_COPY_VALUE(bankForAlloc, bankID);

	if (countCheck >= 8)
	{
		return 0;
	}
	// NOTE(aalhendi): Retail rereads the count after checking capacity.
	CTR_PSX_RELOAD(sdata->numAudioBanks);
	numBanks = GAME_AUDIO_BANK_COUNT;
	bankBase = GAME_AUDIO_BANKS;
	bankBase[numBanks].bankID = bankID & 0xffff;
	if ((bankBase[numBanks].flags & 3) != 0)
	{
		return 0;
	}
	if (Bank_Alloc((u16)bankForAlloc, &bankBase[numBanks]) == 0)
	{
		return 0;
	}
	// NOTE(aalhendi): Retail returns the bank index in the first byte only.
	*(u8 *)ptrBank = GAME_AUDIO_BANK_COUNT++;
	return 1;
}

int Bank_DestroyLast()
{
	u8 count = GAME_AUDIO_BANK_COUNT;

	if (count != 0)
	{
		count--;
		GAME_AUDIO_BANK_COUNT = count;
		Bank_Destroy(&GAME_AUDIO_BANKS[count]);
		return 1;
	}
	return 0;
}

void Bank_DestroyUntilIndex(int index)
{
	struct Bank *ptrLastBank;
	u16 bankID = index;
	u32 slot;

	while (GAME_AUDIO_BANK_COUNT != 0)
	{
		slot = GAME_AUDIO_BANK_COUNT;
		slot--;
		// NOTE(aalhendi): Keep the decrement before the shift instead of folding it into the array base.
		CTR_PSX_OBSERVE_VALUE(slot);
		ptrLastBank = &GAME_AUDIO_BANKS[slot];

		if ((u16)ptrLastBank->bankID == bankID)
		{
			return;
		}

		Bank_DestroyLast();
	}
}

void Bank_DestroyAll()
{
	u8 count = GAME_AUDIO_BANK_COUNT;

	if (count == 0)
	{
		return;
	}
	do
	{
		Bank_DestroyLast();
		count = GAME_AUDIO_BANK_COUNT;
	} while (count != 0);
}
