#include <common.h>
#include "MusicBinding.h"
#include "MusicCheckpoint.h"
#include <game/custom-characters/character_policy.h>
#include <platform/native_audio.h>
#include <platform/native_log.h>
#include <platform/music/xa/native_music_xa.h>

static bool CustomMusic_ResolveXa(const char *identity, unsigned char *streams[2], size_t sizes[2]);

int howl_InitGlobals(char *filename)
{
	if (sdata->boolAudioEnabled != 0)
	{
		return 0;
	}

	NativeAudio_SetXaOverrideResolver(CustomCharacter_ResolveXAVoice);
	NativeMusicXa_SetResolver(CustomMusic_ResolveXa);

	sdata->vol_FX = CONFIG_AUDIO_DEFAULT_FX_VOLUME;
	sdata->vol_Music = CONFIG_AUDIO_DEFAULT_MUSIC_VOLUME;
	sdata->vol_Voice = CONFIG_AUDIO_DEFAULT_VOICE_VOLUME;

	sdata->OptionSlider_BoolPlay = 0;
	sdata->OptionSlider_Index = 0;
	sdata->OptionSlider_soundID = 0;

	sdata->boolStereoEnabled = 1;
	sdata->boolAudioEnabled = 1;
	sdata->boolStoringVolume = 0;
	sdata->songLoadStage = 3;

	SpuInit();
	SpuSetTransferMode(0);
	SpuSetCommonMasterVolume(0x3fff, 0x3fff);

	SetReverbMode(5);

	SpuSetCommonCDReverb(0);
	SpuSetCommonCDMix(1);
	SpuSetCommonCDVolume(0, 0);

	Voiceline_PoolInit();
	Voiceline_SetDefaults();

	return howl_LoadHeader(filename) != 0;
}

void howl_ParseHeader(struct HowlHeader *hh)
{
	u32 numSpuAddrs = hh->numSpuAddrs;
	u32 numOtherFX = hh->numOtherFX;
	u32 addr = (u32)hh + sizeof(struct HowlHeader);
	u32 numEngineFX;
	u32 numBanks;
	u32 numSequences;

	sdata->howl_spuAddrs = (struct SpuAddrEntry *)addr;
	addr += sizeof(struct SpuAddrEntry) * numSpuAddrs;

	sdata->howl_metaOtherFX = (struct OtherFX *)addr;
	addr += sizeof(struct OtherFX) * numOtherFX;

	numEngineFX = hh->numEngineFX;
	numBanks = hh->numBanks;
	// NOTE(aalhendi): Keep the header/count lifetimes in retail's load/store order.
	CTR_PSX_DEPEND_VALUE(hh, addr);
	sdata->ptrHowlHeader = hh;
	sdata->howl_metaEngineFX = (struct EngineFX *)addr;
	addr += sizeof(struct EngineFX) * numEngineFX;

	numSequences = hh->numSequences;
	CTR_PSX_KEEP_VALUE(hh);
	sdata->howl_bankOffsets = (u16 *)addr;
	addr += sizeof(s16) * numBanks;

	sdata->howl_songOffsets = (u16 *)addr;
	addr += sizeof(s16) * numSequences;

	// NOTE(aalhendi): Retail stores this before the return, not in its delay slot.
	*(volatile u32 *)&sdata->howl_endOfHowl = addr;
}

static void MusicRetail_Release(void)
{
	if (!s_retailMusic) { return; }
	NativeAudio_SetMusicSamples(CTR_MUSIC_RETAIL_BASE, NULL, 0);
	MusicPlayback_Free(s_retailMusic);
	s_retailMusic = NULL;
}

static void MusicRetail_Shutdown(void)
{
	MusicRetail_Release();
	Bank_ReleaseBuffers();
}

static void MusicRetail_Bind(void)
{
	const struct CseqHeader *song = sdata->ptrCseqHeader;
	int count = sdata->ptrHowlHeader->numSpuAddrs;
	struct MusicWave *waves = calloc(count, sizeof(*waves));
	if (waves)
	{
		Bank_MapSamples(s_songSamples, waves);
		Bank_MapSamples(s_commonSamples, waves);
		s_retailMusic = MusicPlayback_Retail((const u8 *)song, song->songSize, waves, count);
		free(waves);
	}
	Bank_FreeSamples(&s_songSamples);
	if (s_retailMusic)
	{
		struct MusicSequence *seq = s_retailMusic->sequence;
		NativeAudio_SetMusicSamples(CTR_MUSIC_RETAIL_BASE, seq->samples, seq->sampleBytes);
	}
	else
	{
		Platform_LogWarn("Music: cannot prepare retail soundfont at HOWL sector %u", (unsigned)sdata->songSectorOffset);
	}
}

static void MusicRetail_Capture(struct MusicCheckpoint *state)
{
	state->loadingSongBank = s_loadingSongBank;
	state->pendingSongSamples = s_songSamples != NULL;
	// The previous CSEQ may still be bound while the next bank waits for howl_SetSong.
	state->retailBound = s_retailMusic && !state->pendingSongSamples && !state->loadingSongBank;
}

static void MusicRetail_Restore(const struct MusicCheckpoint *state)
{
	if (!sdata->ptrHowlHeader || !sdata->numAudioBanks) { return; }
	Bank_RestoreTransfer(state->loadingSongBank);
	int first = 0;
	if (sdata->bank[0].bankID == 0)
	{
		Bank_RestoreSamples(&s_commonSamples, 0);
		first++;
	}
	if (first >= sdata->numAudioBanks || (!state->pendingSongSamples && !state->retailBound)) { return; }
	Bank_RestoreSamples(&s_songSamples, sdata->bank[first].bankID);
	if (state->retailBound && sdata->ptrCseqHeader) { MusicRetail_Bind(); }
}

void howl_ParseCseqHeader(struct CseqHeader *ch)
{
	u32 addr = (u32)ch;
	u32 numSongs;
	u32 alignedAddr;

	sdata->ptrCseqHeader = (struct CseqHeader *)addr;
	addr += sizeof(struct CseqHeader);

	addr += sizeof(struct SampleInstrument) * ch->numLongSamples;

	numSongs = ch->numSongs;
	addr += sizeof(struct SampleDrums) * ch->numShortSamples;

	sdata->ptrCseqSongStartOffset = (s16 *)addr;
	addr += sizeof(s16) * numSongs;

	// NOTE(aalhendi): Retail stores the unaligned pointer before either correction branch.
	*(char *volatile *)&sdata->ptrCseqSongData = (char *)addr;
	if (addr & 1)
	{
		sdata->ptrCseqSongData = (char *)(addr + 1);
	}
	alignedAddr = (u32)sdata->ptrCseqSongData;
	if (alignedAddr & 2)
	{
		sdata->ptrCseqSongData = (char *)(alignedAddr + 2);
	}
}

int howl_LoadHeader(char *filename)
{
	struct HowlHeader *alloc;
	struct HowlHeader *header;
	int howlHeaderSize;
	int numSector;
	int ret;
	u32 magicPage;
	u32 headerMagic;
	u32 expectedMagic;

	if (LOAD_FindFile(filename, &GAME_HOWL_CD_FILE) == 0)
	{
		return 0;
	}

	MEMPACK_PushState();

	// allocate room for one sector
	alloc = MEMPACK_AllocMem(0x800, filename);

	if (alloc != 0)
	{
		// read sector #1 of HOWL, just for header
		ret = LOAD_HowlHeaderSectors(&GAME_HOWL_CD_FILE, alloc, 0, 1);
		header = alloc;

		if (ret != 0)
		{
			// NOTE(aalhendi): Retail forms the magic address before reading the header word.
			CTR_PSX_LOAD_SYMBOL_PAGE(magicPage, RETAIL_HOWL_MAGIC_ASM_NAME);
			headerMagic = header->magic;
			CTR_PSX_LOAD_WORD_FROM_PAGE(expectedMagic, magicPage, RETAIL_HOWL_MAGIC_ASM_NAME, CTR_ReadU32LE(sdata->s_HOWL));
			if (headerMagic == expectedMagic && header->version == 0x80)
			{
				// Allocate the header and pointer table, rounded up to sectors.
				howlHeaderSize = sizeof(struct HowlHeader) + header->headerSize;
				numSector = CTR_MipsSra(CTR_MipsAddLo(howlHeaderSize, 0x7ff), 11);
				MEMPACK_ReallocMem(numSector << 0xb);

				if (numSector < 2 || LOAD_HowlHeaderSectors(&GAME_HOWL_CD_FILE, (void *)((int)header + 0x800), 1, numSector - 1) != 0)
				{
					howl_ParseHeader(header);
					// Drop sector padding, retaining the allocation and push state.
					MEMPACK_ReallocMem(howlHeaderSize);
					return 1;
				}
			}
		}
	}

	MEMPACK_PopState();
	return 0;
}

int howl_SetSong(int songID)
{
	if (sdata->boolAudioEnabled == 0)
	{
		// Stage 3: Finished
		sdata->songLoadStage = 3;

		return 1;
	}

	// === Reset Song ===

	howl_ErasePtrCseqHeader();

	// Stage 0: Start Loading
	sdata->songLoadStage = 0;

	sdata->songSectorOffset = sdata->howl_songOffsets[songID & 0xffff];
	return 1;
}

// similar to h23_Bank_AssignSpuAddrs, and h34_howl_LoadHeader
int howl_LoadSong()
{
	int ret;
	int numSector;

	// Stage 3: Finished
	if (sdata->songLoadStage == 3)
	{
		return 1;
	}

	// Stage 0: Load 1/2
	if (sdata->songLoadStage == 0)
	{
		ret = LOAD_HowlSectorChainStart(&sdata->KartHWL_CdFile,  // CdLoc of HOWL
		                                sdata->sampleBlock1,     // destination in RAM for songs
		                                sdata->songSectorOffset, // song offset on disc, from CdLoc
		                                1                        // one sector
		);

		if (ret != 0)
		{
			// go to next stage
			sdata->songLoadStage++;
		}

		return 0;
	}

	// Stage 1: Load 2/2
	if (sdata->songLoadStage == 1)
	{
		if (LOAD_HowlSectorChainEnd() == 0)
		{
			return 0;
		}

		// CseqHeader->songSize, aligned up to sector size
		numSector = CTR_MipsSrl(CTR_MipsAddLo(*(s32 *)&sdata->sampleBlock1[0], 0x7ff), 11);

		ret = LOAD_HowlSectorChainStart(&sdata->KartHWL_CdFile,      // CdLoc of HOWL
		                                sdata->tenSampleBlocks,      // (sampleBlock1+0x800) RAM destination
		                                sdata->songSectorOffset + 1, // song offset on disc, from CdLoc
		                                numSector - 1);

		if (ret != 0)
		{
			// go to next stage
			sdata->songLoadStage++;
		}

		return 0;
	}

	// Stage 2: Parsing Song
	if (sdata->songLoadStage == 2)
	{
		if (LOAD_HowlSectorChainEnd() == 0)
		{
			return 0;
		}

		howl_ParseCseqHeader((struct CseqHeader *)sdata->sampleBlock1);
		MusicRetail_Bind();

		// go to next stage
		sdata->songLoadStage++;
		return 1;
	}

	return 0;
}

void howl_ErasePtrCseqHeader()
{
	// Drain any in-flight tick before the loader reuses the sequence buffer.
	NativeAudio_SyncMusic(NULL);
	MusicRetail_Release();
	sdata->ptrCseqHeader = NULL;
}

u8 *howl_GetNextNote(u8 *currNote, int *noteLen)
{
	u8 *cursor = currNote;
	u32 noteLength = cursor[0];
	u32 nextByte;

	cursor++;
	if ((noteLength & 0x80) != 0)
	{
		// NOTE(aalhendi): The top bit continues a variable-length Cseq note delay.
		noteLength &= 0x7f;
		do
		{
			nextByte = *cursor++;
			noteLength = CTR_MipsAddLo(CTR_MipsSll(noteLength, 7), nextByte & 0x7f);
		} while ((nextByte & 0x80) != 0);
	}

	*noteLen = noteLength;
	return cursor;
}

void cseq_opcode00_empty(struct SongSeq *seq)
{
	(void)seq;
	// left empty by ND
}
