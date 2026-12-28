#include <platform/music/xa/native_music_xa.h>
#include <platform/music/xa/native_track_xa.h>
/* Saphi SCA bank loading, adapted from ctr-native-ap HOWL_CustomMusic.c. */
#include <platform/custom-tracks/native_track_file.h>
#include <platform/native_log.h>
#include <platform/native_spu_memory.h>
#include <stdlib.h>
#include <string.h>

#include <platform/music/sca/native_sca.h>

enum { CUSTOM_SCA_SECTOR_BASE = 0x10000000, CUSTOM_SCA_MAX_PLAYERS = 4 };

static unsigned char *s_musicBytes;
static const unsigned char *s_scaBank, *s_scaSong, *s_scaSizes;
static size_t s_scaBankSize, s_scaSongSize;
static u16 s_scaIDs[CUSTOM_SCA_MAX_SAMPLES], s_scaOldSizes[CUSTOM_SCA_MAX_SAMPLES];
static unsigned int s_scaCount;
static int s_scaServing, s_scaLoaded;
static s16 s_scaLater[1 + CUSTOM_SCA_MAX_PLAYERS][CUSTOM_SCA_SECTOR / 2];
static union
{
	struct CseqHeader header;
	unsigned char bytes[CUSTOM_SCA_MAX_SONG];
} s_scaSongBuffer;

static void CustomSca_Reset(void)
{
	while (s_scaCount != 0)
	{
		s_scaCount--;
		sdata->howl_spuAddrs[s_scaIDs[s_scaCount]].spuSize = s_scaOldSizes[s_scaCount];
	}
	NativeMusicXa_Load(NULL, 0);
	free(s_musicBytes);
	s_musicBytes = NULL;
	s_scaBank = NULL;
	s_scaSong = NULL;
	s_scaSizes = NULL;
	s_scaServing = 0;
	s_scaLoaded = 0;
}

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

static int CustomSca_LoadBankFrom(struct Bank *bank, const struct NativeTrackRegistry *registry, int level)
{
	const struct NativeTrackMetadata *track = NativeTrackRegistry_Get(registry, level);
	if (!track || !track->musicPath) { return 0; }
	if (track->finalLapPath)
	{
		if (!NativeMusicXa_Load(track->identity, sdata->vol_Music))
		{
			CustomSca_Reset();
			return 0;
		}
		if (!Bank_Load(data.levBank_FX[CRASH_COVE], bank)) { CustomSca_Reset(); return 0; }
		Platform_Log("[CUSTOM MUSIC] Loaded stereo XA pair\n");
		return 1;
	}
	size_t size = 0;
	s_musicBytes = CustomMusic_Read(registry, level, NATIVE_TRACK_FILE_MUSIC, CUSTOM_SCA_LIMIT, &size);
	if (!s_musicBytes) { return 0; }
	struct NativeSca sca;
	if (!NativeSca_Parse(s_musicBytes, size, sdata->ptrHowlHeader->numSpuAddrs, &sca))
	{
		Platform_LogWarn("[CUSTOM MUSIC] Invalid SCA; using default audio\n");
		CustomSca_Reset();
		return 0;
	}
	s_scaBank = sca.bank;
	s_scaSong = sca.song;
	s_scaSizes = sca.sizes;
	s_scaBankSize = sca.bankSize;
	s_scaSongSize = sca.songSize;
	unsigned count = sca.count, units = sca.units;
	unsigned long long total = (unsigned int)sdata->audioAllocPtr * 2u + units;
	unsigned int laterCount = 0;
	int bankIDs[1 + CUSTOM_SCA_MAX_PLAYERS];
	/* Match the actual stage 1/2 bank choices. */
	int has54 = (sdata->gGT->gameMode1 & ARCADE_MODE) != 0;
	if (has54) { bankIDs[laterCount++] = 54; }
	for (int i = 0; i < sdata->gGT->numPlyrCurrGame && i < CUSTOM_SCA_MAX_PLAYERS; i++)
	{
		if (!has54 || data.characterIDs[i] >= PINSTRIPE) { bankIDs[laterCount++] = data.characterIDs[i] + 0x37; }
	}
	for (unsigned int i = 0; i < count; i++)
	{
		unsigned int id = NativeBytes_ReadLE16(s_scaBank + 2 + i * 2);
		if (sdata->howl_spuAddrs[id].spuAddr != 0 && sdata->howl_spuAddrs[id].spuSize != NativeBytes_ReadLE16(s_scaSizes + i * 2))
		{
			CustomSca_Reset(); return 0;
		}
	}
	for (unsigned int b = 0; b < laterCount; b++)
	{
		int id = bankIDs[b];
		if (id < 0 || id >= sdata->ptrHowlHeader->numBanks || !LOAD_HowlHeaderSectors(&sdata->KartHWL_CdFile, s_scaLater[b], sdata->howl_bankOffsets[id], 1))
		{
			CustomSca_Reset(); return 0;
		}
		int n = s_scaLater[b][0];
		if (n < 0 || n > CUSTOM_SCA_MAX_SAMPLES) { CustomSca_Reset(); return 0; }
		for (int j = 0; j < n; j++)
		{
			int slot = s_scaLater[b][j + 1];
			if (slot < 0 || slot >= sdata->ptrHowlHeader->numSpuAddrs) { CustomSca_Reset(); return 0; }
			for (unsigned int i = 0; i < count; i++)
			{
				if ((int)NativeBytes_ReadLE16(s_scaBank + 2 + i * 2) == slot && NativeBytes_ReadLE16(s_scaSizes + i * 2) != sdata->howl_spuAddrs[slot].spuSize)
				{
					CustomSca_Reset(); return 0;
				}
			}
			total += sdata->howl_spuAddrs[slot].spuSize;
		}
	}
	if (total * 8 >= CTR_SPU_CEILING) { CustomSca_Reset(); return 0; }
	for (unsigned int i = 0; i < count; i++)
	{
		unsigned int id = NativeBytes_ReadLE16(s_scaBank + 2 + i * 2);
		s_scaIDs[s_scaCount] = (u16)id;
		s_scaOldSizes[s_scaCount++] = sdata->howl_spuAddrs[id].spuSize;
		sdata->howl_spuAddrs[id].spuSize = (u16)NativeBytes_ReadLE16(s_scaSizes + i * 2);
	}
	if (Bank_Load(data.levBank_FX[CRASH_COVE], bank) == 0) { CustomSca_Reset(); return 0; }
	sdata->bankSectorOffset = CUSTOM_SCA_SECTOR_BASE;
	s_scaServing = 1;
	s_scaLoaded = 1;
	Platform_Log("[CUSTOM MUSIC] Loaded track audio (%u samples)\n", count);
	return 1;
}

int CustomSca_Serve(void *destination, int sector, int count)
{
	if (!s_scaServing || sector < CUSTOM_SCA_SECTOR_BASE || count <= 0) { return 0; }
	size_t start = (size_t)(sector - CUSTOM_SCA_SECTOR_BASE) * CUSTOM_SCA_SECTOR;
	size_t length = (size_t)count * CUSTOM_SCA_SECTOR;
	memset(destination, 0, length);
	if (start < s_scaBankSize)
	{
		size_t available = s_scaBankSize - start;
		memcpy(destination, s_scaBank + start, available < length ? available : length);
	}
	return 1;
}

static int CustomSca_SetSong(void)
{
	if (!s_scaLoaded) { return 0; }
	howl_ErasePtrCseqHeader();
	memcpy(s_scaSongBuffer.bytes, s_scaSong, s_scaSongSize);
	howl_ParseCseqHeader(&s_scaSongBuffer.header);
	sdata->songLoadStage = 3;
	return 1;
}
