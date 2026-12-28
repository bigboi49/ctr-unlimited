#include <platform/music/music_gain.h>
#include <platform/music/music_stream.h>
#include "dr_mp3.h"
#include "dr_wav.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

enum { BLOCK_FRAMES = 1024, BLOCKS = 8, STEREO = 2 };

struct MusicMp3Table
{
	drmp3_uint32 count;
	drmp3_seek_point points[256];
};

// The catalog and any active decoders share one immutable seek table.
struct MusicMp3Index
{
	SDL_AtomicInt refs;
	void *table;
};

void MusicStream_ReleaseIndex(struct MusicMp3Index *index)
{
	if (index && SDL_AtomicDecRef(&index->refs))
	{
		SDL_free(index->table);
		SDL_free(index);
	}
}

static void BindIndex(drmp3 *decoder, struct MusicMp3Index *index)
{
	struct MusicMp3Table *table = SDL_GetAtomicPointer(&index->table);
	if (!table)
	{
		table = SDL_calloc(1, sizeof(*table));
		if (!table) { return; }
		table->count = SDL_arraysize(table->points);
		if (!drmp3_calculate_seek_points(decoder, &table->count, table->points))
		{
			SDL_free(table);
			return;
		}
		if (!SDL_CompareAndSwapAtomicPointer(&index->table, NULL, table))
		{
			SDL_free(table);
			table = SDL_GetAtomicPointer(&index->table);
		}
	}
	drmp3_bind_seek_table(decoder, table->count, table->points);
}

static struct MusicMp3Index *NewIndex(void)
{
	struct MusicMp3Index *index = SDL_calloc(1, sizeof(*index));
	if (index) { SDL_AtomicIncRef(&index->refs); }
	return index;
}

// The catalog worker preloads the table only for songs starting mid-file.
bool MusicStream_IndexMp3(struct MusicSource *source)
{
	source->mp3Index = NewIndex();
	if (!source->mp3Index) { return false; }
	if (source->mp3Frames && !source->loop.start) { return true; }
	drmp3 decoder;
	if (!drmp3_init_file(&decoder, source->path, NULL)) { return false; }
	if (!source->mp3Frames) { source->mp3Frames = drmp3_get_pcm_frame_count(&decoder); }
	if (source->loop.start) { BindIndex(&decoder, source->mp3Index); }
	drmp3_uninit(&decoder);
	return source->mp3Frames != 0;
}

struct MusicBlock
{
	Sint16 pcm[BLOCK_FRAMES * STEREO];
	int generation;
};

struct MusicStream
{
	enum MusicFormat format;
	union { drmp3 mp3; drwav wav; stb_vorbis *ogg; } codec;
	SDL_AudioStream *converter;
	SDL_Thread *worker;
	SDL_Semaphore *space;
	SDL_AtomicInt stop, generation, read, write;
	struct MusicBlock blocks[BLOCKS];
	int offset, channels, current, rate, outputRate;
	uint64_t length, played, decoded;
	struct MusicLoopPoints loop, decodingLoop;
	SDL_SpinLock requestLock;
	uint64_t seek;
	struct MusicMp3Index *index;
	bool started;
};

static int Decode(struct MusicStream *s, Sint16 *pcm, int frames)
{
	switch (s->format)
	{
	case MUSIC_MP3: return (int)drmp3_read_pcm_frames_s16(&s->codec.mp3, frames, pcm);
	case MUSIC_WAV: return (int)drwav_read_pcm_frames_s16(&s->codec.wav, frames, pcm);
	case MUSIC_OGG: return stb_vorbis_get_samples_short_interleaved(s->codec.ogg, s->channels, pcm, frames * s->channels);
	case MUSIC_XA:
	case MUSIC_CSEQ: break;
	}
	return 0;
}

static bool Seek(struct MusicStream *s, uint64_t frame)
{
	s->decoded = frame;
	switch (s->format)
	{
	case MUSIC_MP3:
		if (frame && s->index && !s->codec.mp3.pSeekPoints) { BindIndex(&s->codec.mp3, s->index); }
		return drmp3_seek_to_pcm_frame(&s->codec.mp3, frame) != 0;
	case MUSIC_WAV: return drwav_seek_to_pcm_frame(&s->codec.wav, frame) != 0;
	case MUSIC_OGG: return frame ? stb_vorbis_seek(s->codec.ogg, (unsigned)frame) != 0 : stb_vorbis_seek_start(s->codec.ogg) != 0;
	case MUSIC_XA:
	case MUSIC_CSEQ: return false;
	}
	return false;
}

static struct MusicLoopPoints EmbeddedLoop(struct MusicStream *s)
{
	struct MusicLoopPoints loop = {0};
	if (s->format == MUSIC_WAV)
	{
		const drwav *wav = &s->codec.wav;
		for (drwav_uint32 i = 0; i < wav->metadataCount; i++)
		{
			const drwav_metadata *m = &wav->pMetadata[i];
			if (m->type != drwav_metadata_type_smpl) { continue; }
			for (drwav_uint32 j = 0; j < m->data.smpl.sampleLoopCount; j++)
			{
				const drwav_smpl_loop *l = &m->data.smpl.pLoops[j];
				if (l->type != drwav_smpl_loop_type_forward || l->lastSampleOffset >= wav->totalPCMFrameCount ||
				    l->firstSampleOffset > l->lastSampleOffset) { continue; }
				return (struct MusicLoopPoints){l->firstSampleOffset, (uint64_t)l->lastSampleOffset + 1};
			}
		}
	}
	if (s->format == MUSIC_OGG)
	{
		stb_vorbis_comment tags = stb_vorbis_get_comment(s->codec.ogg);
		uint64_t length = 0;
		for (int i = 0; i < tags.comment_list_length; i++)
		{
			const char *tag = tags.comment_list[i];
			if (!SDL_strncasecmp(tag, "LOOPSTART=", 10)) { MusicLoop_ParseFrame(tag + 10, &loop.start); }
			if (!SDL_strncasecmp(tag, "LOOPEND=", 8)) { MusicLoop_ParseFrame(tag + 8, &loop.end); }
			if (!SDL_strncasecmp(tag, "LOOPLENGTH=", 11)) { MusicLoop_ParseFrame(tag + 11, &length); }
		}
		if (!loop.end && length && length <= UINT64_MAX - loop.start) { loop.end = loop.start + length; }
		return MusicLoop_Validate(loop, stb_vorbis_stream_length_in_samples(s->codec.ogg));
	}
	return loop;
}

/* Probe the native channels before starting the decoder thread. */
static bool MeasureStream(struct MusicStream *s, int rate, int *trim)
{
	enum { PROBE_SECONDS = 2 };
	struct MusicPower power = {0};
	Sint16 pcm[BLOCK_FRAMES * STEREO];
	for (int left = rate * PROBE_SECONDS; left > 0;)
	{
		int frames = Decode(s, pcm, BLOCK_FRAMES);
		if (frames <= 0) { break; }
		MusicPower_Add(&power, pcm, frames * s->channels);
		left -= frames;
	}
	*trim = MusicPower_Trim(&power);
	return power.count && Seek(s, s->seek);
}

static bool Fill(struct MusicStream *s, struct MusicBlock *block)
{
	Sint16 pcm[BLOCK_FRAMES * STEREO];
	const int bytes = sizeof(block->pcm);
	for (;;)
	{
		int available = SDL_GetAudioStreamAvailable(s->converter);
		if (available >= bytes) { break; }
		if (available < 0 || SDL_GetAtomicInt(&s->stop)) { return false; }
		struct MusicLoopPoints loop = s->decodingLoop;
		if (loop.end && s->decoded >= loop.end && !Seek(s, loop.start)) { return false; }
		int room = loop.end ? (int)SDL_min(loop.end - s->decoded, BLOCK_FRAMES) : BLOCK_FRAMES;
		int frames = Decode(s, pcm, room);
		if (!frames && Seek(s, loop.start)) { frames = Decode(s, pcm, room); }
		s->decoded += frames;
		// Batch whole short cycles to avoid a decoder seek for every few samples.
		if (frames > 0 && loop.end && s->decoded == loop.end && (uint64_t)frames == loop.end - loop.start)
		{
			int cycle = frames;
			while (frames + cycle <= BLOCK_FRAMES)
			{
				memcpy(pcm + frames * s->channels, pcm, cycle * s->channels * sizeof(*pcm));
				frames += cycle;
			}
		}
		if (!frames || !SDL_PutAudioStreamData(s->converter, pcm, frames * s->channels * (int)sizeof(*pcm))) { return false; }
	}
	return SDL_GetAudioStreamData(s->converter, block->pcm, bytes) == bytes;
}

/* The producer owns the decoder and converter. The mixer only reads published
 * blocks. A restart invalidates queued blocks without seeking on the mixer. */
static int SDLCALL Produce(void *context)
{
	struct MusicStream *s = context;
	int generation = 0;
	while (!SDL_GetAtomicInt(&s->stop))
	{
		int write = SDL_GetAtomicInt(&s->write);
		int next = (write + 1) % BLOCKS;
		if (next == SDL_GetAtomicInt(&s->read)) { SDL_WaitSemaphore(s->space); continue; }
		int requested = SDL_GetAtomicInt(&s->generation);
		if (generation != requested)
		{
			SDL_LockSpinlock(&s->requestLock);
			uint64_t position = s->seek;
			s->decodingLoop = s->loop;
			generation = SDL_GetAtomicInt(&s->generation);
			SDL_UnlockSpinlock(&s->requestLock);
			if (!SDL_ClearAudioStream(s->converter) || !Seek(s, position)) { break; }
		}
		if (!Fill(s, &s->blocks[write])) { break; }
		s->blocks[write].generation = generation;
		SDL_SetAtomicInt(&s->write, next);
	}
	return 0;
}

void MusicStream_Close(struct MusicStream *s)
{
	if (!s) { return; }
	SDL_SetAtomicInt(&s->stop, 1);
	if (s->worker)
	{
		SDL_SignalSemaphore(s->space);
		SDL_WaitThread(s->worker, NULL);
	}
	if (s->space) { SDL_DestroySemaphore(s->space); }
	if (s->converter) { SDL_DestroyAudioStream(s->converter); }
	if (s->format == MUSIC_WAV) { drwav_uninit(&s->codec.wav); }
	if (s->format == MUSIC_MP3) { drmp3_uninit(&s->codec.mp3); }
	if (s->format == MUSIC_OGG) { stb_vorbis_close(s->codec.ogg); }
	MusicStream_ReleaseIndex(s->index);
	SDL_free(s);
}

static bool OpenCodec(struct MusicStream *s, const char *path, SDL_AudioSpec *spec, bool metadata)
{
	switch (s->format)
	{
	case MUSIC_WAV:
		if (metadata ? !drwav_init_file_with_metadata(&s->codec.wav, path, 0, NULL) : !drwav_init_file(&s->codec.wav, path, NULL)) { return false; }
		spec->channels = (int)s->codec.wav.channels;
		spec->freq = (int)s->codec.wav.sampleRate;
		break;
	case MUSIC_MP3:
		if (!drmp3_init_file(&s->codec.mp3, path, NULL)) { return false; }
		spec->channels = (int)s->codec.mp3.channels;
		spec->freq = (int)s->codec.mp3.sampleRate;
		break;
	case MUSIC_OGG:
		s->codec.ogg = stb_vorbis_open_filename(path, NULL, NULL);
		if (!s->codec.ogg) { return false; }
		stb_vorbis_info info = stb_vorbis_get_info(s->codec.ogg);
		spec->channels = info.channels;
		spec->freq = (int)info.sample_rate;
		break;
	case MUSIC_XA:
	case MUSIC_CSEQ: return false;
	}
	return true;
}

static struct MusicStream *OpenDecoder(enum MusicFormat format, const char *path, SDL_AudioSpec *from, bool metadata)
{
	if (!path) { return NULL; }
	struct MusicStream *s = SDL_calloc(1, sizeof(*s));
	if (!s) { return NULL; }
	s->format = format;
	*from = (SDL_AudioSpec){.format = SDL_AUDIO_S16};
	if (!OpenCodec(s, path, from, metadata)) { SDL_free(s); return NULL; }
	if (from->channels < 1 || from->channels > STEREO || from->freq <= 0 || from->freq > 384000)
	{
		MusicStream_Close(s);
		return NULL;
	}
	s->channels = from->channels;
	s->rate = from->freq;
	return s;
}

bool MusicStream_Probe(enum MusicFormat format, const char *path, struct MusicLoopPoints *loop)
{
	SDL_AudioSpec from;
	struct MusicStream *s = OpenDecoder(format, path, &from, true);
	int trim;
	bool ok = s && MeasureStream(s, from.freq, &trim);
	if (ok) { *loop = EmbeddedLoop(s); }
	MusicStream_Close(s);
	return ok;
}

struct MusicStream *MusicStream_Open(enum MusicFormat format, const struct MusicSource *source, int rate, int *trim)
{
	SDL_AudioSpec from;
	struct MusicStream *s = OpenDecoder(format, source->path, &from, false);
	if (!s) { return NULL; }
	s->outputRate = rate;
	if (format == MUSIC_WAV) { s->length = s->codec.wav.totalPCMFrameCount; }
	else if (format == MUSIC_OGG) { s->length = stb_vorbis_stream_length_in_samples(s->codec.ogg); }
	else
	{
		s->length = source->mp3Frames ? source->mp3Frames : drmp3_get_pcm_frame_count(&s->codec.mp3);
		s->index = source->mp3Index;
		if (s->index) { SDL_AtomicIncRef(&s->index->refs); }
		else { s->index = NewIndex(); }
	}
	s->loop = s->decodingLoop = MusicLoop_Validate(source->loop, s->length);
	s->seek = s->loop.start;
	SDL_AudioSpec to = {.format = SDL_AUDIO_S16, .channels = STEREO, .freq = rate};
	s->converter = SDL_CreateAudioStream(&from, &to);
	s->space = SDL_CreateSemaphore(0);
	if (s->converter && s->space && MeasureStream(s, from.freq, trim) && Fill(s, &s->blocks[0]))
	{
		SDL_SetAtomicInt(&s->write, 1);
		s->worker = SDL_CreateThread(Produce, "music decoder", s);
	}
	if (!s->worker) { MusicStream_Close(s); return NULL; }
	return s;
}

void MusicStream_Start(struct MusicStream *s)
{
	if (!s->started) { s->started = true; return; }
	MusicStream_Seek(s, s->loop.start, s->loop);
}

void MusicStream_GetInfo(struct MusicStream *s, struct MusicStreamInfo *info)
{
	uint64_t position = s->seek + (s->played + s->offset / STEREO) * s->rate / s->outputRate;
	uint64_t end = s->loop.end ? s->loop.end : s->length;
	if (end && position >= end) { position = s->loop.start + (position - end) % (end - s->loop.start); }
	*info = (struct MusicStreamInfo){.frames = s->length, .position = position, .rate = s->rate, .loop = s->loop};
}

void MusicStream_Seek(struct MusicStream *s, uint64_t position, struct MusicLoopPoints loop)
{
	s->offset = 0;
	s->played = 0;
	int write = SDL_GetAtomicInt(&s->write);
	SDL_LockSpinlock(&s->requestLock);
	s->loop = MusicLoop_Validate(loop, s->length);
	s->seek = position >= s->loop.start && position < (s->loop.end ? s->loop.end : s->length) ? position : s->loop.start;
	s->current = write;
	SDL_AddAtomicInt(&s->generation, 1);
	SDL_UnlockSpinlock(&s->requestLock);
	SDL_SetAtomicInt(&s->read, write);
	SDL_SignalSemaphore(s->space);
}

static void ConsumeBlock(struct MusicStream *s)
{
	s->current = (s->current + 1) % BLOCKS;
	SDL_SetAtomicInt(&s->read, s->current);
	SDL_SignalSemaphore(s->space);
}

bool MusicStream_Frame(struct MusicStream *s, Sint16 frame[2])
{
	int read = s->current;
	if (!s->offset && read == SDL_GetAtomicInt(&s->write)) { return false; }
	struct MusicBlock *block = &s->blocks[read];
	if (!s->offset && block->generation != SDL_GetAtomicInt(&s->generation))
	{
		ConsumeBlock(s);
		return false;
	}
	frame[0] = block->pcm[s->offset++];
	frame[1] = block->pcm[s->offset++];
	if (s->offset == BLOCK_FRAMES * STEREO)
	{
		s->played += BLOCK_FRAMES;
		s->offset = 0;
		ConsumeBlock(s);
	}
	return true;
}
