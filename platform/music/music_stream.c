#include <platform/music/music_gain.h>
#include <platform/music/music_stream.h>
#include "dr_mp3.h"
#include "dr_wav.h"
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

enum { BLOCK_FRAMES = 1024, BLOCKS = 8, STEREO = 2 };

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
	int offset, channels, current;
	bool started;
};

static int Decode(struct MusicStream *s, Sint16 *pcm)
{
	switch (s->format)
	{
	case MUSIC_MP3: return (int)drmp3_read_pcm_frames_s16(&s->codec.mp3, BLOCK_FRAMES, pcm);
	case MUSIC_WAV: return (int)drwav_read_pcm_frames_s16(&s->codec.wav, BLOCK_FRAMES, pcm);
	case MUSIC_OGG: return stb_vorbis_get_samples_short_interleaved(s->codec.ogg, s->channels, pcm, BLOCK_FRAMES * s->channels);
	case MUSIC_XA:
	case MUSIC_CSEQ: break;
	}
	return 0;
}

static bool SeekStart(struct MusicStream *s)
{
	switch (s->format)
	{
	case MUSIC_MP3: return drmp3_seek_to_pcm_frame(&s->codec.mp3, 0) != 0;
	case MUSIC_WAV: return drwav_seek_to_pcm_frame(&s->codec.wav, 0) != 0;
	case MUSIC_OGG: return stb_vorbis_seek_start(s->codec.ogg) != 0;
	case MUSIC_XA:
	case MUSIC_CSEQ: break;
	}
	return false;
}

/* Probe the native channels before starting the decoder thread. */
static bool MeasureStream(struct MusicStream *s, int rate, int *trim)
{
	enum { PROBE_SECONDS = 2 };
	struct MusicPower power = {0};
	Sint16 pcm[BLOCK_FRAMES * STEREO];
	for (int left = rate * PROBE_SECONDS; left > 0;)
	{
		int frames = Decode(s, pcm);
		if (frames <= 0) { break; }
		MusicPower_Add(&power, pcm, frames * s->channels);
		left -= frames;
	}
	*trim = MusicPower_Trim(&power);
	return power.count && SeekStart(s);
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
		int frames = Decode(s, pcm);
		if (!frames && SeekStart(s)) { frames = Decode(s, pcm); }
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
			if (!SDL_ClearAudioStream(s->converter) || !SeekStart(s)) { break; }
			generation = requested;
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
	SDL_free(s);
}

static bool OpenCodec(struct MusicStream *s, const char *path, SDL_AudioSpec *spec)
{
	switch (s->format)
	{
	case MUSIC_WAV:
		if (!drwav_init_file(&s->codec.wav, path, NULL)) { return false; }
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

static struct MusicStream *OpenDecoder(enum MusicFormat format, const char *path, SDL_AudioSpec *from)
{
	if (!path) { return NULL; }
	struct MusicStream *s = SDL_calloc(1, sizeof(*s));
	if (!s) { return NULL; }
	s->format = format;
	*from = (SDL_AudioSpec){.format = SDL_AUDIO_S16};
	if (!OpenCodec(s, path, from)) { SDL_free(s); return NULL; }
	if (from->channels < 1 || from->channels > STEREO || from->freq <= 0 || from->freq > 384000)
	{
		MusicStream_Close(s);
		return NULL;
	}
	s->channels = from->channels;
	return s;
}

bool MusicStream_Probe(enum MusicFormat format, const char *path)
{
	SDL_AudioSpec from;
	struct MusicStream *s = OpenDecoder(format, path, &from);
	int trim;
	bool ok = s && MeasureStream(s, from.freq, &trim);
	MusicStream_Close(s);
	return ok;
}

struct MusicStream *MusicStream_Open(enum MusicFormat format, const char *path, int rate, int *trim)
{
	SDL_AudioSpec from;
	struct MusicStream *s = OpenDecoder(format, path, &from);
	if (!s) { return NULL; }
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
	s->offset = 0;
	int write = SDL_GetAtomicInt(&s->write);
	s->current = write;
	SDL_AddAtomicInt(&s->generation, 1);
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
		s->offset = 0;
		ConsumeBlock(s);
	}
	return true;
}
