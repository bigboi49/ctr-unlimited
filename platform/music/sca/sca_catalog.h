#pragma once
#include "../catalog_internal.h"
#include <platform/music/sca/native_sca.h>

static bool ScaFile(struct MusicCatalog *catalog, const struct MusicSource *source,
                    const unsigned char *bytes, size_t size)
{
	struct NativeSca sca;
	if (!NativeSca_Parse(bytes, size, UINT16_MAX + 1u, &sca)) { return false; }
	size_t instruments = 12u * sca.song[4] + 8u * sca.song[5];
	size_t offset = 8 + instruments;
	size_t base = (offset + 2 * NativeBytes_ReadLE16(sca.song + 6) + 3) & ~(size_t)3;
	size_t header = base + NativeBytes_ReadLE16(sca.song + offset);
	if (header + 6 > sca.songSize) { return false; }
	unsigned channels = sca.song[header + 1];
	size_t notes = (header + 6 + channels * 2 + 3) & ~(size_t)3;
	if (!channels || channels > 24 || notes >= sca.songSize) { return false; }
	for (unsigned i = 0; i < channels; i++)
	{
		if (notes + NativeBytes_ReadLE16(sca.song + header + 6 + i * 2) + 4 > sca.songSize) { return false; }
	}
	uint64_t bank = MusicHash(MUSIC_HASH_START, sca.song + 4, 2);
	bank = MusicHash(bank, sca.song + 8, instruments);
	bank = MusicHash(bank, sca.bank, 2 + sca.count * 2);
	bank = MusicHash(bank, sca.sizes, sca.count * 2);
	bank = MusicHash(bank, sca.bank + CUSTOM_SCA_SECTOR, sca.units * 8);
	uint64_t id = MusicHash(bank, sca.song, sca.songSize);
	for (const struct MusicSource *item = source; item; item = item->next)
	{
		enum MusicCategory category = MUSIC_CUSTOM;
		if (item->origin == MUSIC_DISC) { category = item->section ? MUSIC_INVINCIBILITY : MUSIC_LEVEL; }
		if (!MusicCatalog_Add(catalog, MUSIC_CSEQ, category, id, bank, item)) { return false; }
	}
	return true;
}
