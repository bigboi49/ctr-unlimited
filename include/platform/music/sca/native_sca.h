#ifndef CTR_NATIVE_MUSIC_SCA_H
#define CTR_NATIVE_MUSIC_SCA_H
#include <platform/native_bytes.h>
#include <stddef.h>
#include <string.h>

/* Saphi SCA layout, adapted from ctr-native-ap HOWL_CustomMusic.c. */
enum { CUSTOM_SCA_SECTOR = 2048, CUSTOM_SCA_LIMIT = 32 * 1024 * 1024,
       CUSTOM_SCA_MAX_SAMPLES = 1023, CUSTOM_SCA_MAX_SONG = 65536 };

struct NativeSca
{
	const unsigned char *bank, *song, *sizes;
	size_t bankSize, songSize;
	unsigned count, units;
};

static inline int NativeSca_Parse(const unsigned char *bytes, size_t size, unsigned slots, struct NativeSca *out)
{
	const unsigned char *bank = NULL, *song = NULL, *sizes = NULL;
	size_t bankSize = 0, songSize = 0, sizesSize = 0, pos = 4;
	if (size > CUSTOM_SCA_LIMIT || size < 4 || memcmp(bytes, "SCA\1", 4) != 0)
	{
		return 0;
	}
	while (pos < size)
	{
		if (size - pos < 8)
		{
			return 0;
		}
		const unsigned char *tag = bytes + pos;
		size_t chunk = NativeBytes_ReadLE32(tag + 4);
		if (chunk > size - pos - 8)
		{
			return 0;
		}
		const unsigned char **target = NULL;
		size_t *targetSize = NULL;
		if (memcmp(tag, "BANK", 4) == 0) { target = &bank; targetSize = &bankSize; }
		else if (memcmp(tag, "CSEQ", 4) == 0) { target = &song; targetSize = &songSize; }
		else if (memcmp(tag, "SIZE", 4) == 0) { target = &sizes; targetSize = &sizesSize; }
		if (target != NULL)
		{
			if (*target != NULL) { return 0; }
			*target = tag + 8;
			*targetSize = chunk;
		}
		pos += 8 + chunk;
		if (pos < size)
		{
			pos = (pos + 3) & ~(size_t)3;
			if (pos > size) { return 0; }
		}
	}
	if (bank == NULL || song == NULL || sizes == NULL || bankSize <= CUSTOM_SCA_SECTOR || songSize < 8)
	{
		return 0;
	}
	unsigned int count = NativeBytes_ReadLE16(bank), units = 0;
	if (count == 0 || count > CUSTOM_SCA_MAX_SAMPLES || sizesSize != count * 2u)
	{
		return 0;
	}
	for (unsigned int i = 0; i < count; i++)
	{
		unsigned int id = NativeBytes_ReadLE16(bank + 2 + i * 2), n = NativeBytes_ReadLE16(sizes + i * 2);
		if (id >= slots || n == 0 || (n & 1) != 0) { return 0; }
		for (unsigned int j = 0; j < i; j++)
		{
			if (NativeBytes_ReadLE16(bank + 2 + j * 2) == id) { return 0; }
		}
		units += n;
	}
	if ((size_t)units * 8 > bankSize - CUSTOM_SCA_SECTOR) { return 0; }
	size_t realSongSize = NativeBytes_ReadLE32(song);
	size_t tables = 8 + 12u * song[4] + 8u * song[5] + 2u * NativeBytes_ReadLE16(song + 6);
	if (realSongSize < 8 || realSongSize > songSize || realSongSize > CUSTOM_SCA_MAX_SONG ||
	    NativeBytes_ReadLE16(song + 6) == 0 || tables >= realSongSize) { return 0; }
	out->bank = bank;
	out->song = song;
	out->sizes = sizes;
	out->bankSize = bankSize;
	out->songSize = realSongSize;
	out->count = count;
	out->units = units;
	return 1;
}
#endif
