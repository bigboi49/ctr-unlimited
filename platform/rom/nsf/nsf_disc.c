#include "nsf.h"
#include "../../music/seq/sony_seq.h"
#include <platform/native_bytes.h>
#include <platform/native_disc_image.h>
#include <stdlib.h>

enum { NSF_MUSIC = 13, NSF_WAVE = 14, NSF_MAX_BYTES = 16 * 1024 * 1024, FRAGMENTS = 7,
       NSF_CHUNK = 65536, MAX_PACKS = 3 };
struct Slice { const unsigned char *bytes; size_t length; };
struct MusicRecord { unsigned id; struct Slice header, vh, seq; };
struct Archive
{
	struct MusicRecord music[MAX_PACKS];
	unsigned count, fragments;
	unsigned ids[FRAGMENTS];
	struct Slice samples[FRAGMENTS];
};

static bool Part(struct Slice input, unsigned count, unsigned index, struct Slice *out)
{
	if (input.length < 20 || count > (input.length - 20) / 4 || index >= count) { return false; }
	const unsigned char *p = input.bytes + 16 + index * 4;
	unsigned start = NativeBytes_ReadLE32(p), end = NativeBytes_ReadLE32(p + 4);
	if (start < 20 + count * 4 || end < start || end > input.length) { return false; }
	*out = (struct Slice){input.bytes + start, end - start};
	return true;
}

static bool ReadEntry(struct Archive *a, struct Slice entry)
{
	if (entry.length < 16) { return false; }
	unsigned type = NativeBytes_ReadLE32(entry.bytes + 8), id = NativeBytes_ReadLE32(entry.bytes + 4);
	unsigned parts = NativeBytes_ReadLE32(entry.bytes + 12);
	if (type == NSF_MUSIC)
	{
		if (a->count >= SDL_arraysize(a->music) || parts != 3) { return false; }
		for (unsigned i = 0; i < a->count; i++)
		{
			if (a->music[i].id == id) { return false; }
		}
		struct MusicRecord *m = &a->music[a->count++];
		m->id = id;
		return Part(entry, parts, 0, &m->header) && m->header.length == 36 &&
		       Part(entry, parts, 1, &m->vh) && Part(entry, parts, 2, &m->seq);
	}
	if (type == NSF_WAVE)
	{
		if (a->fragments >= FRAGMENTS || parts != 2) { return false; }
		a->ids[a->fragments] = id;
		return Part(entry, parts, 1, &a->samples[a->fragments++]);
	}
	return true;
}

static bool ReadArchive(struct Archive *a, const unsigned char *bytes, size_t length)
{
	for (size_t pos = 0; pos < length; pos += NSF_CHUNK)
	{
		struct Slice chunk = {bytes + pos, NSF_CHUNK};
		unsigned type = NativeBytes_ReadLE32(chunk.bytes);
		if (type != 0x1234 && type != 0x41234) { continue; }
		unsigned count = NativeBytes_ReadLE32(chunk.bytes + 8);
		for (unsigned i = 0; i < count; i++)
		{
			struct Slice entry;
			if (!Part(chunk, count, i, &entry) || !ReadEntry(a, entry)) { return false; }
		}
	}
	return true;
}

static size_t AssembleBank(const struct Archive *a, const struct MusicRecord *m, unsigned char *bank)
{
	if (m->vh.length < 16) { return 0; }
	size_t size = NativeBytes_ReadLE32(m->vh.bytes + 12);
	if (size > SONY_VAB_LIMIT || size < m->vh.length) { return 0; }
	memcpy(bank, m->vh.bytes, m->vh.length);
	size_t pos = m->vh.length;
	bool used[FRAGMENTS] = {false};
	for (unsigned i = 0; i < a->fragments; i++)
	{
		unsigned id = NativeBytes_ReadLE32(m->header.bytes + 8 + i * 4);
		unsigned j = 0;
		while (j < a->fragments && a->ids[j] != id) { j++; }
		if (j == a->fragments || used[j] || a->samples[j].length > size - pos) { return 0; }
		used[j] = true;
		memcpy(bank + pos, a->samples[j].bytes, a->samples[j].length);
		pos += a->samples[j].length;
	}
	return pos == size ? size : 0;
}

static bool VisitPack(struct Slice seq, struct Slice bank, unsigned archive, unsigned id,
                      RomMusicVisitor visitor, void *context)
{
	if (seq.length < 19 || memcmp(seq.bytes, "pQES\0\0", 6)) { return false; }
	size_t pos = 6;
	unsigned section = 0;
	while (seq.length - pos >= 13)
	{
		const unsigned char *p = seq.bytes + pos;
		size_t length = 13 + p[11] * 256u + p[12];
		if (p[9] || p[10] || length > seq.length - pos || p[0] * 256u + p[1] != section ||
		    !visitor(context, archive, id, section, p, length, bank.bytes, bank.length)) { return false; }
		pos += length;
		section++;
	}
	return seq.length - pos <= 3;
}

static bool VisitArchive(unsigned number, const struct Archive *a, unsigned char *bank,
                         RomMusicVisitor visitor, void *context)
{
	if (!a->count) { return false; }
	const struct MusicRecord *owner = NULL;
	for (unsigned i = 0; i < a->count; i++)
	{
		if (a->music[i].vh.length)
		{
			if (owner)
			{
				// N. Sanity Beach repeats the shared VAB header in its second entry.
				if (owner->vh.length != a->music[i].vh.length ||
				    memcmp(owner->vh.bytes, a->music[i].vh.bytes, owner->vh.length)) { return false; }
				continue;
			}
			owner = &a->music[i];
		}
	}
	if (!owner) { return false; }
	size_t size = AssembleBank(a, owner, bank);
	if (!size) { return false; }
	for (unsigned i = 0; i < a->count; i++)
	{
		const struct MusicRecord *m = &a->music[i];
		if (m != owner && NativeBytes_ReadLE32(m->header.bytes + 4) != owner->id) { return false; }
		if (!VisitPack(m->seq, (struct Slice){bank, size}, number, m->id, visitor, context)) { return false; }
	}
	return true;
}

bool Nsf_Visit(const struct NsfLayout *game, const char *path, RomMusicVisitor visitor, void *context, SDL_AtomicInt *cancel)
{
	struct NativeDiscImage *disc = NativeDiscImage_OpenReader(path);
	if (!disc) { return false; }
	struct NativeDiscImageFile extent;
	unsigned char *bank = malloc(SONY_VAB_LIMIT);
	bool ok = bank != NULL;
	for (size_t i = 0; ok && i < game->count; i++)
	{
		unsigned number = game->archives[i];
		char name[32];
		unsigned directory = game->directory ? game->directory(number) : number / 16;
		SDL_snprintf(name, sizeof(name), "S%X/S%07X.NSF", directory, number);
		unsigned sector = 0;
		ok = !(cancel && SDL_GetAtomicInt(cancel)) && NativeDiscImage_FindFileFrom(disc, name, &extent) &&
		     extent.size && extent.size <= NSF_MAX_BYTES &&
		     (!game->firstSector || game->firstSector(disc, number, &sector)) && sector < extent.size / NATIVE_DISC_IMAGE_FORM1_DATA_SIZE;
		if (!ok) { break; }
		size_t length = extent.size - sector * NATIVE_DISC_IMAGE_FORM1_DATA_SIZE;
		unsigned char *bytes = malloc(length);
		struct Archive archive = {0};
		ok = bytes && !(length % NSF_CHUNK) &&
		     NativeDiscImage_ReadDataSectorsFrom(disc, &extent, sector, length / NATIVE_DISC_IMAGE_FORM1_DATA_SIZE, bytes) &&
		     ReadArchive(&archive, bytes, length);
		if (ok)
		{
			ok = number == game->emptyArchive ? !archive.count : VisitArchive(number, &archive, bank, visitor, context);
		}
		free(bytes);
	}
	free(bank);
	NativeDiscImage_CloseReader(disc);
	return ok;
}
