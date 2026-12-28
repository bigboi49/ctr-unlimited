#include <limits.h>
#include <platform/music/music_gain.h>
#include <platform/native_adpcm.h>
#include <platform/music/music_sequence.h>
#include <platform/music/music_stream.h>
#include <platform/music/sca/native_sca.h>
#include <platform/music/hwl/native_howl_file.h>
#include <platform/native_assets.h>
#include <platform/native_spu_memory.h>

struct MusicPack
{
	struct NativeAssetsByteBuffer image;
	unsigned char *file;
	const unsigned char *song;
	size_t size;
	struct NativeSca sca;
	struct PatchHowl howl;
	struct PatchBank bank, common;
	const struct MusicWave *resident;
	size_t slots;
};

static void ReleasePack(struct MusicPack *p)
{
	SDL_free(p->file);
	NativeAssets_FreeBytes(&p->image);
}

static bool OpenHowl(struct MusicPack *p)
{
	if (!p->howl.bytes.data)
	{
		// Standalone SCA import reviews can still reference the retail common bank.
		if (!NativeAssets_ReadBytes("SOUNDS/KART.HWL", NATIVE_ASSET_READ_DATA_FILE, &p->image)) { return false; }
		p->howl.bytes = (struct PatchMusicBytes){p->image.data, (size_t)p->image.size};
	}
	return PatchMusic_Howl(&p->howl) && PatchMusic_Bank(&p->howl, 0, &p->common);
}

static bool ReadPack(struct MusicPack *p, const struct MusicSource *source)
{
	if (!source || !source->path) { return false; }
	if (!source->howl)
	{
		SDL_PathInfo info;
		if (!SDL_GetPathInfo(source->path, &info) || info.size <= 0 || info.size > CUSTOM_SCA_LIMIT) { return false; }
		size_t size;
		p->file = SDL_LoadFile(source->path, &size);
		if (!p->file || !NativeSca_Parse(p->file, size, &p->sca)) { return false; }
		p->song = p->sca.song;
		p->size = p->sca.songSize;
		return true;
	}
	if (!OpenHowl(p) || !PatchMusic_Bank(&p->howl, source->bank, &p->bank)) { return false; }
	p->song = PatchMusic_Song(&p->howl, source->song, &p->size);
	return p->song && 8u + p->song[4] * 12u + p->song[5] * 8u <= p->size;
}

static struct MusicWave Wave(struct MusicPack *p, unsigned id)
{
	struct MusicWave wave = {0};
	if (p->resident) { return id < p->slots ? p->resident[id] : wave; }
	if (p->file)
	{
		size_t at = CUSTOM_SCA_SECTOR;
		for (unsigned i = 0; i < p->sca.count; i++)
		{
			size_t bytes = NativeBytes_ReadLE16(p->sca.sizes + 2 * i) * 8u;
			if (NativeBytes_ReadLE16(p->sca.bank + 2 + 2 * i) == id)
			{
				return (struct MusicWave){p->sca.bank + at, bytes};
			}
			at += bytes;
		}
		/* Some track SCAs reference unchanged samples from the base common bank. */
		if (!p->common.count && !OpenHowl(p)) { return wave; }
	}
	else { wave.data = PatchMusic_Sample(&p->howl, &p->bank, id, &wave.size); }
	if (!wave.data) { wave.data = PatchMusic_Sample(&p->howl, &p->common, id, &wave.size); }
	return wave;
}

static size_t ToneOffset(const unsigned char *song, struct MusicTone t)
{
	return 8 + (t.drum ? song[4] * 12u + t.index * 8u : t.index * 12u);
}

static unsigned Pitch(const unsigned char *tone, bool drum)
{
	return NativeBytes_ReadLE16(tone + (drum ? 2 : 4));
}

static bool ValidTone(const unsigned char *song, struct MusicTone t)
{
	return t.index < song[t.drum ? 5 : 4];
}

/* ID numbers are local to each pack. Rank same-role candidates by tuning,
 * attack, sustain and gain. A kit stored as long tones is a fallback. */
static struct MusicTone Suggest(const unsigned char *src, struct MusicTone from, const unsigned char *bank)
{
	bool drum = bank[from.drum ? 5 : 4] ? from.drum : !from.drum;
	const unsigned char *tone = bank + 8 + (drum ? bank[4] * 12u : 0);
	int best = INT_MAX;
	struct MusicTone result = {.drum = drum};
	for (int i = 0; i < bank[drum ? 5 : 4]; i++, tone += drum ? 8 : 12)
	{
		int score = SDL_abs((int)Pitch(src, from.drum) - (int)Pitch(tone, drum)) / 32 +
		            SDL_abs(src[1] - tone[1]) + SDL_abs(from.index - i);
		if (!drum && !from.drum)
		{
			score += SDL_abs(src[9] - tone[9]) + SDL_abs(src[11] - tone[11]);
		}
		if (score < best) { best = score; result.index = (uint8_t)i; }
	}
	return result;
}

struct MusicLevels
{
	uint64_t weights[MUSIC_TONES];
	unsigned notes, ticks;
};

static double WavePower(struct MusicWave wave)
{
	enum { PROBE_BLOCKS = 128 };
	uint64_t energy = 0;
	unsigned samples = 0;
	int old = 0, older = 0;
	size_t blocks = SDL_min(wave.size / NATIVE_AUDIO_ADPCM_BLOCK_BYTES, (size_t)PROBE_BLOCKS);
	for (size_t i = 0; i < blocks; i++)
	{
		const unsigned char *block = wave.data + i * NATIVE_AUDIO_ADPCM_BLOCK_BYTES;
		for (int j = 0; j < NATIVE_AUDIO_ADPCM_SAMPLES_PER_BLOCK; j++)
		{
			int nibble = (block[2 + j / 2] >> (4 * (j & 1))) & 15;
			int sample = NativeAudio_DecodeAdpcmNibble(block[0], nibble, &old, &older);
			energy += sample * sample;
		}
		samples += NATIVE_AUDIO_ADPCM_SAMPLES_PER_BLOCK;
		if (block[1] & ADPCM_LOOP_END) { break; }
	}
	return samples ? (double)energy / samples : 0;
}

/* Approximate the median CTR note RMS after instrument, channel and velocity
 * gains. One fixed trim preserves dynamics and the balance between instruments. */
static void NormalizeSequence(struct MusicSequence *seq, const struct MusicLevels *levels, const struct MusicWave *waves)
{
	enum { TARGET_NOTE_RMS = 2500 };
	if (!levels->notes || !levels->ticks) { return; }
	double energy = 0;
	for (size_t i = 0; i < seq->count; i++)
	{
		if (!levels->weights[i]) { continue; }
		unsigned volume = seq->song[ToneOffset(seq->song, seq->mapping[i].pair.from) + 1];
		double gain = volume / (255.0 * 255 * 255);
		energy += WavePower(waves[i]) * levels->weights[i] * gain * gain;
	}
	/* Estimate mix density relative to CTR race packs. A channel can carry
	 * overlapping notes, so channel count alone overcorrects sparse packs. */
	enum { RACE_CHANNELS = 11, RACE_NOTES_PER_SECOND = 22 };
	const unsigned char *header = seq->song + seq->header;
	double ticksPerSecond = NativeBytes_ReadLE16(header + 2) * (double)NativeBytes_ReadLE16(header + 4) / 60;
	double rate = levels->notes * ticksPerSecond / levels->ticks;
	double density = (header[1] / (double)RACE_CHANNELS + rate / RACE_NOTES_PER_SECOND) / 2;
	double rms = SDL_sqrt(energy / levels->notes * SDL_clamp(density, 0.5, 2.0));
	seq->trim = MusicGain_Trim(rms, TARGET_NOTE_RMS);
}

static bool MapTones(struct MusicSequence *seq, struct MusicPack *bank, const struct MusicSelection *choice,
                     bool original, const struct MusicLevels *levels)
{
	const unsigned char *src = seq->song, *dst = bank->song;
	if (!dst[4] && !dst[5]) { return false; }
	seq->tones[0] = dst[4];
	seq->tones[1] = dst[5];
	seq->count = src[4] + src[5];
	for (size_t i = 0; i < seq->count; i++)
	{
		struct MusicTone from = {i >= src[4], (uint8_t)(i >= src[4] ? i - src[4] : i)};
		struct MusicTone to = original ? from : Suggest(src + ToneOffset(src, from), from, dst);
		seq->mapping[i] = (struct MusicMapping){.pair = {from, to}, .uncertain = !original};
	}
	for (size_t i = 0; i < choice->count; i++)
	{
		struct MusicCorrection c = choice->corrections[i];
		if (!ValidTone(src, c.from) || !ValidTone(dst, c.to)) { return false; }
		struct MusicMapping *row = &seq->mapping[c.from.index + (c.from.drum ? src[4] : 0)];
		if (row->manual) { return false; }
		*row = (struct MusicMapping){.pair = c, .manual = true};
	}
	struct MusicWave waves[MUSIC_TONES];
	size_t *offsets = seq->sampleOffsets;
	for (size_t i = 0; i < seq->count; i++)
	{
		struct MusicCorrection c = seq->mapping[i].pair;
		unsigned char *out = seq->song + ToneOffset(src, c.from);
		const unsigned char *tone = dst + ToneOffset(dst, c.to);
		unsigned id = NativeBytes_ReadLE16(tone + (c.to.drum ? 4 : 6));
		waves[i] = Wave(bank, id);
		if (!waves[i].data) { return false; }
		size_t j = 0;
		while (j < i && waves[j].data != waves[i].data) { j++; }
		if (j == i)
		{
			if (waves[i].size > CTR_MUSIC_RETAIL_BASE - CTR_SPU_BYTES - seq->sampleBytes) { return false; }
			offsets[i] = seq->sampleBytes;
			seq->sampleBytes += waves[i].size;
		}
		else { offsets[i] = offsets[j]; }
		if (!c.from.drum && !c.to.drum)
		{
			// Bend ranges belong to the sequence, even with a replacement bank.
			memcpy(out, tone, 2);
			memcpy(out + 4, tone + 4, 8);
		}
		else if (c.from.drum && c.to.drum) { memcpy(out, tone, 8); }
		else
		{
			out[1] = tone[1];
			NativeBytes_WriteLE16(out + (c.from.drum ? 2 : 4), Pitch(tone, c.to.drum));
		}
		NativeBytes_WriteLE16(out + (c.from.drum ? 4 : 6), (uint16_t)i);
	}
	if (levels) { NormalizeSequence(seq, levels, waves); }
	seq->samples = SDL_malloc(seq->sampleBytes);
	if (!seq->samples || !seq->sampleBytes) { return false; }
	size_t copied = 0;
	for (size_t i = 0; i < seq->count; i++)
	{
		if (offsets[i] != copied) { continue; }
		memcpy(seq->samples + copied, waves[i].data, waves[i].size);
		copied += waves[i].size;
	}
	return true;
}

// HOWL already owns the event cursors, including mask songs and hub layers.
struct MusicPlayback *MusicPlayback_Retail(const unsigned char *song, size_t size,
                                          const struct MusicWave *waves, size_t count)
{
	if (!waves || !song || size < 8 || 8u + song[4] * 12u + song[5] * 8u > size) { return NULL; }
	struct MusicPack pack = {.song = song, .resident = waves, .slots = count};
	struct MusicPlayback *p = SDL_calloc(1, sizeof(*p));
	if (!p) { return NULL; }
	struct MusicSequence *seq = p->sequence = SDL_calloc(1, sizeof(*seq));
	if (seq)
	{
		seq->trim = MUSIC_GAIN_UNITY;
		seq->songBytes = 8u + song[4] * 12u + song[5] * 8u;
		seq->song = SDL_malloc(seq->songBytes);
		if (seq->song)
		{
			memcpy(seq->song, song, seq->songBytes);
			if (MapTones(seq, &pack, &(struct MusicSelection){0}, true, NULL)) { return p; }
		}
	}
	MusicPlayback_Free(p);
	return NULL;
}

/* Validate the event stream before HOWL traverses it without bounds checks.
 * Loop positions use ticks, so the first delay after a jump may be partial. */
static bool Channel(struct MusicLoop *loop, unsigned char *song, size_t size, size_t pos,
                    struct MusicLoopPoints range, bool custom, struct MusicLevels *levels)
{
	static const uint8_t widths[] = {1,2,2,1,2,3,2,2,2,2,2};
	if (pos + 2 >= size) { return false; }
	bool drum = (song[pos] & 1) != 0;
	pos += 2;
	loop->volume = 255;
	loop->pan = loop->bend = 128;
	unsigned tick = 0, program = 0, volume = 255;
	while (pos < size)
	{
		unsigned delay = 0, bytes = 0;
		do
		{
			if (pos >= size || ++bytes > 4) { return false; }
			delay = delay * 128 + (song[pos] & 127);
		} while (song[pos++] & 128);
		if (pos >= size || tick > INT_MAX - delay) { return false; }
		unsigned previous = tick;
		tick += delay;
		if (levels) { levels->ticks = SDL_max(levels->ticks, tick); }
		unsigned op = song[pos];
		if (op >= SDL_arraysize(widths) || pos + widths[op] > size) { return false; }
		unsigned char arg = widths[op] > 1 ? song[pos + 1] : 0;
		if (op == 5 && (drum ? arg >= song[5] : !song[4] || arg >= 128)) { return false; }
		if (op == 9 && !drum && arg >= song[4]) { return false; }
		if (op == 9) { program = arg; }
		if (op == 6) { volume = arg; }
		if (levels && op == 5)
		{
			unsigned instrument = drum ? song[4] + arg : program;
			unsigned gain = volume * song[pos + 2];
			levels->weights[instrument] += (uint64_t)gain * gain;
			levels->notes++;
		}
		if (range.end)
		{
			if (tick < range.start && op != 3)
			{
				if (op == 6) { loop->volume = arg; }
				if (op == 7) { loop->pan = arg; }
				if (op == 8) { loop->reverb = arg; }
				if (op == 9) { loop->program = arg; }
				if (op == 10) { loop->bend = arg; }
			}
			else if (!loop->resume)
			{
				loop->resume = song + pos;
				loop->delay = (int)(tick > range.start ? tick - range.start : 0);
			}
			if (tick > range.end || (custom && tick == range.end) || op == 3)
			{
				if (!loop->resume || (!custom && tick < range.end) || range.start >= range.end) { return false; }
				loop->end = song + pos;
				loop->lastDelay = (int)(range.end - previous);
				if (loop->resume == loop->end) { loop->delay = (int)(range.end - range.start); }
				return true;
			}
		}
		if (op == 3) { return tick > 0; }
		pos += widths[op];
	}
	return false;
}

bool MusicSequence_Cursors(const struct MusicSequence *seq, struct MusicLoopPoints range, struct MusicLoop *loops)
{
	const unsigned char *header = seq->song + seq->header;
	unsigned channels = header[1];
	size_t notes = (seq->header + 6 + channels * 2 + 3) & ~(size_t)3;
	for (unsigned i = 0; i < channels; i++)
	{
		size_t pos = notes + NativeBytes_ReadLE16(header + 6 + 2 * i);
		loops[i] = (struct MusicLoop){0};
		if (!Channel(&loops[i], seq->song, seq->songBytes, pos, range, true, NULL)) { return false; }
	}
	return true;
}

static bool PrepareSequence(struct MusicSequence *seq, const struct MusicEntry *entry, const struct MusicSource *source,
                            struct MusicPack *song, struct MusicPack *bank, const struct MusicSelection *selection,
                            struct MusicLoopPoints range)
{
	unsigned char *p = seq->song = SDL_malloc(song->size);
	if (!p) { return false; }
	seq->songBytes = song->size;
	memcpy(p, song->song, song->size);
	size_t offsets = 8 + 12u * p[4] + 8u * p[5];
	unsigned count = NativeBytes_ReadLE16(p + 6);
	unsigned section = source->howl ? source->section : 0;
	if (section >= count || offsets + 2u * count > song->size) { return false; }
	size_t header = ((offsets + 2u * count + 3) & ~(size_t)3) + NativeBytes_ReadLE16(p + offsets + 2u * section);
	if (header + 6 > song->size || !NativeBytes_ReadLE16(p + header + 2) || !NativeBytes_ReadLE16(p + header + 4)) { return false; }
	seq->header = header;
	unsigned channels = p[header + 1];
	size_t notes = (header + 6 + channels * 2 + 3) & ~(size_t)3;
	if (!channels || channels > MUSIC_CHANNELS || notes >= song->size) { return false; }
	struct MusicLevels levels = {0};
	bool reference = source->howl && song == bank && !selection->count && entry->category == MUSIC_LEVEL;
	seq->trim = MUSIC_GAIN_UNITY;
	struct MusicLevels *probe = reference ? NULL : &levels;
	struct MusicLoopPoints embedded = {source->loopStart, source->loopEnd};
	for (unsigned i = 0; i < channels; i++)
	{
		size_t pos = notes + NativeBytes_ReadLE16(p + header + 6 + 2 * i);
		if (!Channel(&seq->loops[i], p, song->size, pos, embedded, false, probe)) { return false; }
	}
	seq->ticks = levels.ticks;
	seq->range = MusicLoop_Validate(range, seq->ticks);
	if (seq->range.end && !MusicSequence_Cursors(seq, seq->range, seq->loops)) { return false; }
	return MapTones(seq, bank, selection, bank == song, probe);
}

void MusicPlayback_Free(struct MusicPlayback *p)
{
	if (!p) { return; }
	if (p->sequence)
	{
		SDL_free(p->sequence->song);
		SDL_free(p->sequence->samples);
		SDL_free(p->sequence);
	}
	MusicRecording_Close(p->recording);
	SDL_free(p);
}

unsigned MusicPlayback_Tones(const struct MusicPlayback *p, bool drum)
{
	return p && p->sequence ? p->sequence->tones[drum] : 0;
}

const struct MusicMapping *MusicPlayback_Mapping(const struct MusicPlayback *p, size_t *count)
{
	*count = p && p->sequence ? p->sequence->count : 0;
	return *count ? p->sequence->mapping : NULL;
}

static const struct MusicSource *OpenEntry(struct MusicPack *pack, const struct MusicCatalog *catalog, const struct MusicEntry *entry)
{
	for (const struct MusicSource *s = entry->sources; s; s = s->next)
	{
		pack->howl.bytes = (struct PatchMusicBytes){catalog->howl, catalog->howlSize};
		if (ReadPack(pack, s)) { return s; }
		ReleasePack(pack);
		*pack = (struct MusicPack){0};
	}
	return NULL;
}

static uint64_t OpenBank(struct MusicPack *other, const struct MusicCatalog *catalog,
                         uint64_t original, uint64_t bank)
{
	if (!bank || bank == original) { return original; }
	if (bank == MUSIC_BANK_RANDOM)
	{
		// Choose among unique banks. Skip unavailable sources without reloading the song.
		Uint64 seed = SDL_GetPerformanceCounter();
		size_t start = (size_t)SDL_rand_r(&seed, (Sint32)catalog->bankCount);
		for (size_t i = 0; i < catalog->bankCount; i++)
		{
			struct MusicBank candidate = catalog->banks[(start + i) % catalog->bankCount];
			if (candidate.id == original || OpenEntry(other, catalog, &catalog->songs[candidate.songIndex])) { return candidate.id; }
		}
		return 0;
	}
	for (size_t i = 0; i < catalog->count; i++)
	{
		const struct MusicEntry *candidate = &catalog->songs[i];
		if (candidate->bankId == bank && OpenEntry(other, catalog, candidate)) { return bank; }
	}
	return 0;
}

static struct MusicPlayback *PrepareEntry(const struct MusicCatalog *catalog, const struct MusicEntry *song,
                                          const struct MusicSelection *selection)
{
	struct MusicPlayback *p = SDL_calloc(1, sizeof(*p));
	if (!p) { return NULL; }
	p->songId = song->id;
	struct MusicLoopPoints range = {0};
	for (const struct MusicSource *s = song->sources; s; s = s->next)
	{
		if (s->origin == MUSIC_FILE) { p->gainDb = s->gainDb; range = s->loop; break; }
	}
	if (song->format != MUSIC_CSEQ)
	{
		for (const struct MusicSource *s = song->sources; s && !p->recording; s = s->next)
		{
			struct MusicSource source = *s;
			source.loop = range;
			p->recording = MusicRecording_Open(song->format, &source);
		}
		if (p->recording) { return p; }
	}
	else
	{
		struct MusicPack original = {0}, other = {0};
		const struct MusicSource *source = OpenEntry(&original, catalog, song);
		uint64_t bank = source ? OpenBank(&other, catalog, song->bankId, selection->bank) : 0;
		bool own = bank == song->bankId;
		p->sequence = SDL_calloc(1, sizeof(*p->sequence));
		bool ok = p->sequence && source && (bank || !selection->bank) &&
		          PrepareSequence(p->sequence, song, source, &original, own ? &original : &other, selection, range);
		if (ok)
		{
			p->sequence->bankId = bank;
			p->sequence->hubMask = source->hubMask;
		}
		ReleasePack(&other);
		ReleasePack(&original);
		if (ok) { return p; }
	}
	MusicPlayback_Free(p);
	return NULL;
}

struct MusicPlayback *MusicPlayback_Prepare(const struct MusicCatalog *catalog, const struct MusicSelection *selection)
{
	const struct MusicEntry *song = MusicCatalog_Resolve(catalog, selection);
	return song ? PrepareEntry(catalog, song, selection) : NULL;
}

struct MusicPlayback *MusicPlayback_PreviewSca(const char *path)
{
	struct MusicSource source = {.path = (char *)path, .origin = MUSIC_TRACK};
	struct MusicEntry song = {.sources = &source, .format = MUSIC_CSEQ};
	return PrepareEntry(&(struct MusicCatalog){0}, &song, &(struct MusicSelection){0});
}
