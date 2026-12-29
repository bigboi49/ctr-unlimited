#include "sony_seq.h"
#include <platform/music/cseq_song.h>
#include <SDL3/SDL.h>
#include <platform/native_bytes.h>

enum
{
	PROGRAMS = 128, PROGRAM_BYTES = 16, TONES = 16, TONE_BYTES = 32,
	TONE_TABLE = 32 + PROGRAMS * PROGRAM_BYTES, WAVE_TABLE = 512,
	CHANNELS = 16, OUTPUT_PPQN = 240, OUTPUT_BPM = 120, MAX_TONES = 255,
	NOTE_OFF = 1, END_TRACK = 3, NOTE_ON = 5, SET_VOLUME = 6, SET_PAN = 7, SET_PROGRAM = 9, SET_BEND = 10
};

struct ToneMap
{
	unsigned char index[PROGRAMS][128], pan[MAX_TONES], bend[MAX_TONES][2];
	unsigned count;
	bool standalone;
};

static bool MapTones(const unsigned char *v, size_t size, struct ToneMap *map, struct ConvertedSong *song)
{
	unsigned char *out = song->bytes + 8;
	if (size < TONE_TABLE || size > SONY_VAB_LIMIT || memcmp(v, "pBAV", 4) ||
	    NativeBytes_ReadLE32(v + 12) != size) { return false; }
	unsigned programs = NativeBytes_ReadLE16(v + 18), waves = NativeBytes_ReadLE16(v + 22);
	if (!programs || programs > PROGRAMS || !waves || waves >= WAVE_TABLE / 2) { return false; }
	size_t header = TONE_TABLE + programs * TONES * TONE_BYTES + WAVE_TABLE;
	if (header > size) { return false; }
	size_t expected = header;
	for (unsigned i = 1; i <= waves; i++)
	{
		unsigned units = NativeBytes_ReadLE16(v + header - WAVE_TABLE + i * 2);
		if (!units || units % 2) { return false; }
		expected += units * 8;
	}
	if (expected != size) { return false; }
	song->waves = waves;
	song->sizes = v + header - WAVE_TABLE + 2;
	song->samples = v + header;
	song->sampleBytes = size - header;
	memset(map->index, MAX_TONES, sizeof(map->index));
	unsigned group = 0;
	for (unsigned p = 0; p < PROGRAMS; p++)
	{
		unsigned count = v[32 + p * PROGRAM_BYTES];
		if (!count) { continue; }
		if (group >= programs || count > TONES || map->count + count > MAX_TONES) { return false; }
		for (unsigned i = 0; i < count; i++)
		{
			const unsigned char *tone = v + TONE_TABLE + (group * TONES + i) * TONE_BYTES;
			unsigned wave = NativeBytes_ReadLE16(tone + 22);
			if (!wave || wave > waves || tone[6] > tone[7]) { return false; }
			unsigned slot = map->count++;
			for (unsigned key = tone[6]; key <= tone[7] && key < 128; key++)
			{
				map->index[p][key] = (unsigned char)slot;
			}
			map->pan[slot] = (unsigned char)SDL_min(255, tone[3] * 2);
			if (map->standalone)
			{
				if (tone[12] >= CSEQ_BEND_TAG || tone[13] >= CSEQ_BEND_TAG) { return false; }
				out[2] = CSEQ_BEND_TAG | tone[12];
				out[3] = CSEQ_BEND_TAG | tone[13];
			}
			else { memcpy(map->bend[slot], tone + 12, 2); }
			double pitch = 4096 * SDL_pow(2.0, (60 - tone[4] + tone[5] / 128.0) / 12);
			if (pitch < 1 || pitch > 65535) { return false; }
			out[0] = 1;
			out[1] = (unsigned char)SDL_min(255, tone[2] * 2);
			NativeBytes_WriteLE16(out + 4, (unsigned)SDL_round(pitch));
			NativeBytes_WriteLE16(out + 6, wave - 1);
			memcpy(out + 8, tone + 16, 4);
			out += 12;
		}
		group++;
	}
	return group == programs && map->count == NativeBytes_ReadLE16(v + 20);
}

struct ChannelWriter
{
	unsigned program, last, tick;
	unsigned char *out;
	size_t used, capacity;
};

static bool Emit(struct ChannelWriter *w, unsigned tick, unsigned op, unsigned a, unsigned b)
{
	unsigned delta = tick - w->tick;
	unsigned char reverse[4];
	size_t n = 0;
	do
	{
		if (n == sizeof(reverse)) { return false; }
		reverse[n] = (unsigned char)((delta & 127) | (n ? 128 : 0));
		n++;
		delta >>= 7;
	} while (delta);
	if (w->capacity - w->used < n + 3) { return false; }
	while (n) { w->out[w->used++] = reverse[--n]; }
	w->out[w->used++] = (unsigned char)op;
	if (op != END_TRACK) { w->out[w->used++] = (unsigned char)a; }
	if (op == NOTE_ON) { w->out[w->used++] = (unsigned char)b; }
	w->tick = tick;
	return true;
}

static bool Event(struct ChannelWriter *w, const struct ToneMap *map, struct ConvertedSong *song,
                  unsigned tick, unsigned type, unsigned a, unsigned b)
{
	switch (type)
	{
	case 8:
	case 9:
	{
		if (type == 8 || !b) { return Emit(w, tick, NOTE_OFF, a, 0); }
		unsigned slot = map->index[w->program][a];
		if (slot == MAX_TONES) { return true; } /* Unassigned key in a split kit. */
		if (w->last != slot)
		{
			if (!Emit(w, tick, SET_PROGRAM, slot, 0) || !Emit(w, tick, SET_PAN, map->pan[slot], 0)) { return false; }
			w->last = slot;
		}
		return Emit(w, tick, NOTE_ON, a, b * 2);
	}
	case 11:
		if (a == 7) { return Emit(w, tick, SET_VOLUME, b * 2, 0); }
		// Some packs emit an unmatched start after the complete loop.
		if (a == 99 && b == 20 && !song->loopEnd) { song->loopStart = tick; }
		if (a == 99 && b == 30) { song->loopEnd = tick; }
		return true;
	case 12:
		w->program = a;
		return true;
	case 14:
	{
		int bend = (int)(a + b * 128) - 8192;
		// Standalone SEQs keep the full wheel position for each active voice.
		int range = 2;
		if (!map->standalone && w->last != MAX_TONES && map->bend[w->last][bend > 0])
		{
			range = map->bend[w->last][bend > 0];
		}
		int value = 128 + bend * range / 128;
		return Emit(w, tick, SET_BEND, SDL_clamp(value, 0, 255), 0);
	}
	default: return false;
	}
}

/* Sony SEQ pack section, starting at its two-byte section ID. Fold tempo
 * changes into absolute output ticks before rounding, to avoid drift. */
static bool Decode(const unsigned char *s, size_t length, struct ChannelWriter *channels,
                   const struct ToneMap *map, struct ConvertedSong *song, bool setup)
{
	bool initialized[CHANNELS] = {0};
	bool standalone = map->standalone;
	const unsigned char *timing = s + (standalone ? 8 : 2);
	unsigned ppqn = timing[0] * 256u + timing[1], tempo = timing[2] * 65536u + timing[3] * 256u + timing[4];
	if (!ppqn || !tempo) { return false; }
	size_t i = standalone ? 15 : 13;
	unsigned status = 0;
	double time = 0;
	while (i < length)
	{
		unsigned delta = 0, bytes = 0;
		do
		{
			if (i >= length || ++bytes > 4) { return false; }
			delta = delta * 128 + (s[i++] & 127);
		} while (s[i - 1] & 128);
		if (setup && delta) { return true; }
		time += (double)delta * tempo * OUTPUT_PPQN * OUTPUT_BPM / (60000000.0 * ppqn);
		if (time >= 0x0fffffff || i >= length) { return false; }
		unsigned tick = (unsigned)SDL_round(time);
		if (s[i] & 128) { status = s[i++]; }
		if (i >= length) { return false; }
		unsigned a = s[i++];
		if (status == 255)
		{
			if (a == 47 && tick && length - i == 1 && !s[i])
			{
				for (int c = 0; c < CHANNELS; c++)
				{
					if (channels[c].used && !Emit(&channels[c], tick, END_TRACK, 0, 0)) { return false; }
				}
				if (!song->loopEnd) { song->loopEnd = tick; }
				return song->loopStart < song->loopEnd;
			}
			if (a != 81 || length - i < 3) { return false; }
			tempo = s[i] * 65536u + s[i + 1] * 256u + s[i + 2];
			i += 3;
			if (!tempo) { return false; }
			continue;
		}
		unsigned type = status >> 4;
		if (type != 12 && i >= length) { return false; }
		unsigned b = type == 12 ? 0 : s[i++];
		unsigned channel = status & 15;
		if (a >= 128 || b >= 128) { return false; }
		if (setup)
		{
			// A channel's first program can follow its attacks at the same initial tick.
			if (type == 12 && !initialized[channel])
			{
				channels[channel].program = a;
				initialized[channel] = true;
			}
		}
		else if (!Event(&channels[channel], map, song, tick, type, a, b)) { return false; }
	}
	return false;
}

bool SonySeq_Convert(const unsigned char *seq, size_t length, const unsigned char *vab, size_t size,
                     struct ConvertedSong *song)
{
	memset(song, 0, sizeof(*song));
	if (length < 13 || length > SONY_SEQ_LIMIT) { return false; }
	struct ToneMap map = {.standalone = !memcmp(seq, "pQES", 4)};
	if (map.standalone)
	{
		if (length < 15 || memcmp(seq + 4, "\0\0\0\1", 4)) { return false; }
	}
	else if (seq[9] || seq[10] || seq[11] * 256u + seq[12] != length - 13) { return false; }
	if (!MapTones(vab, size, &map, song)) { return false; }
	struct ChannelWriter channels[CHANNELS] = {0};
	unsigned char *scratch = SDL_malloc(CHANNELS * sizeof(song->bytes));
	if (!scratch) { return false; }
	for (unsigned i = 0; i < CHANNELS; i++)
	{
		channels[i].out = scratch + i * sizeof(song->bytes);
		channels[i].capacity = sizeof(song->bytes);
		channels[i].last = MAX_TONES;
	}
	bool ok = Decode(seq, length, channels, &map, song, true) &&
	          Decode(seq, length, channels, &map, song, false);
	unsigned count = 0;
	for (int i = 0; i < CHANNELS; i++) { count += channels[i].used != 0; }
	song->bytes[4] = (unsigned char)map.count;
	song->bytes[6] = 1;
	unsigned char *header = song->bytes + 12 + map.count * 12;
	header[1] = (unsigned char)count;
	NativeBytes_WriteLE16(header + 2, OUTPUT_BPM);
	NativeBytes_WriteLE16(header + 4, OUTPUT_PPQN);
	size_t start = (size_t)(header - song->bytes) + ((6 + count * 2 + 3) & ~3u);
	size_t pos = start;
	for (unsigned i = 0, j = 0; ok && i < CHANNELS; i++)
	{
		size_t n = channels[i].used;
		if (!n) { continue; }
		if (pos + 2 + n > sizeof(song->bytes)) { ok = false; break; }
		NativeBytes_WriteLE16(header + 6 + 2 * j++, (unsigned)(pos - start));
		memcpy(song->bytes + pos + 2, channels[i].out, n);
		pos = (pos + 2 + n + 3) & ~(size_t)3;
	}
	SDL_free(scratch);
	if (!ok || !count) { return false; }
	song->size = pos;
	NativeBytes_WriteLE32(song->bytes, (unsigned)pos);
	return true;
}
