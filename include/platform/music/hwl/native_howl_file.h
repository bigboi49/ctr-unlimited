#ifndef CTR_NATIVE_HOWL_FILE_H
#define CTR_NATIVE_HOWL_FILE_H
#include <platform/native_bytes.h>
#include <stddef.h>
#include <string.h>

enum { PATCH_SCA_SECTOR = 2048, PATCH_SCA_SAMPLES = 1023 };

struct PatchMusicBytes
{
	unsigned char *data;
	size_t size;
};

struct PatchHowl
{
	struct PatchMusicBytes bytes;
	uint32_t samples, banks, songs;
	size_t offsets;
};

struct PatchBank
{
	size_t offset, size;
	unsigned int count;
};

static inline int PatchMusic_Range(size_t size, size_t offset, size_t length)
{
	return offset <= size && length <= size - offset;
}

static inline int PatchMusic_Howl(struct PatchHowl *h)
{
	const unsigned char *p = h->bytes.data;
	size_t n = h->bytes.size;
	if (n < 40 || memcmp(p, "HOWL", 4) != 0) { return 0; }
	h->samples = NativeBytes_ReadLE32(p + 16);
	uint32_t fx = NativeBytes_ReadLE32(p + 20), engines = NativeBytes_ReadLE32(p + 24);
	h->banks = NativeBytes_ReadLE32(p + 28);
	h->songs = NativeBytes_ReadLE32(p + 32);
	if (h->samples == 0 || h->samples > 4096 || fx > 4096 || engines > 4096 ||
	    h->banks == 0 || h->banks > 4096 || h->songs == 0 || h->songs > 4096) { return 0; }
	h->offsets = 40 + (size_t)h->samples * 4 + ((size_t)fx + engines) * 8;
	return PatchMusic_Range(n, h->offsets, ((size_t)h->banks + h->songs) * 2);
}

static inline int PatchMusic_Bank(const struct PatchHowl *h, unsigned int id, struct PatchBank *bank)
{
	if (id >= h->banks) { return 0; }
	const unsigned char *p = h->bytes.data;
	size_t offset = (size_t)NativeBytes_ReadLE16(p + h->offsets + id * 2) * PATCH_SCA_SECTOR;
	if (!PatchMusic_Range(h->bytes.size, offset, PATCH_SCA_SECTOR)) { return 0; }
	unsigned int count = NativeBytes_ReadLE16(p + offset);
	if (count == 0 || count > PATCH_SCA_SAMPLES) { return 0; }
	size_t size = PATCH_SCA_SECTOR;
	for (unsigned int i = 0; i < count; i++)
	{
		unsigned int sample = NativeBytes_ReadLE16(p + offset + 2 + i * 2);
		if (sample >= h->samples) { return 0; }
		unsigned int units = NativeBytes_ReadLE16(p + 40 + sample * 4 + 2);
		if (units == 0 || (units & 1) != 0) { return 0; }
		for (unsigned int j = 0; j < i; j++)
		{
			if (NativeBytes_ReadLE16(p + offset + 2 + j * 2) == sample) { return 0; }
		}
		size += (size_t)units * 8;
	}
	if (!PatchMusic_Range(h->bytes.size, offset, size)) { return 0; }
	bank->offset = offset;
	bank->size = size;
	bank->count = count;
	return 1;
}

static inline int PatchMusic_InBank(const struct PatchHowl *h, const struct PatchBank *b, unsigned int sample)
{
	for (unsigned int i = 0; i < b->count; i++)
	{
		if (NativeBytes_ReadLE16(h->bytes.data + b->offset + 2 + i * 2) == sample) { return 1; }
	}
	return 0;
}

static inline const unsigned char *PatchMusic_Sample(const struct PatchHowl *h, const struct PatchBank *b,
                                              unsigned int sample, size_t *size)
{
	*size = 0;
	size_t offset = b->offset + PATCH_SCA_SECTOR;
	for (unsigned int i = 0; i < b->count; i++)
	{
		unsigned int id = NativeBytes_ReadLE16(h->bytes.data + b->offset + 2 + i * 2);
		size_t length = (size_t)NativeBytes_ReadLE16(h->bytes.data + 42 + id * 4) * 8;
		if (id == sample) { *size = length; return h->bytes.data + offset; }
		offset += length;
	}
	return NULL;
}

static inline const unsigned char *PatchMusic_Song(const struct PatchHowl *h, unsigned int songID, size_t *size)
{
	if (songID >= h->songs) { return NULL; }
	size_t offset = (size_t)NativeBytes_ReadLE16(h->bytes.data + h->offsets + (h->banks + songID) * 2) * PATCH_SCA_SECTOR;
	if (!PatchMusic_Range(h->bytes.size, offset, 8)) { return NULL; }
	*size = NativeBytes_ReadLE32(h->bytes.data + offset);
	if (*size < 8 || *size > 65536 || !PatchMusic_Range(h->bytes.size, offset, *size)) { return NULL; }
	return h->bytes.data + offset;
}

#endif
