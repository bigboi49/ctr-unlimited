#pragma once
#include <platform/music/native_music_catalog.h>

struct MusicRecording;
struct MusicRecording *MusicRecording_Open(enum MusicFormat format, const struct MusicSource *source);
void MusicRecording_Close(struct MusicRecording *recording);

struct MusicStream;
struct MusicStreamInfo
{
	uint64_t frames, position;
	int rate;
	struct MusicLoopPoints loop;
	bool paused;
};

void MusicStream_ReleaseIndex(struct MusicMp3Index *index);
bool MusicStream_IndexMp3(struct MusicSource *source);
bool MusicStream_Probe(enum MusicFormat format, const char *path, struct MusicLoopPoints *loop);
void MusicStream_GetInfo(struct MusicStream *stream, struct MusicStreamInfo *info);
void MusicStream_Seek(struct MusicStream *stream, uint64_t position, struct MusicLoopPoints loop);
void MusicPreview_LoopPause(bool paused);
void NativeAudio_PauseMusicSamples(bool paused);
bool MusicPreview_StreamReady(void);
bool MusicPreview_LoopInfo(struct MusicStreamInfo *info);
void MusicPreview_LoopSeek(uint64_t position, struct MusicLoopPoints loop);
bool MusicPreview_StreamInfo(struct MusicStreamInfo *info);
void MusicPreview_StreamSeek(uint64_t position, struct MusicLoopPoints loop);
struct MusicStream *MusicStream_Open(enum MusicFormat format, const struct MusicSource *source, int rate, int *trim);
void MusicStream_Close(struct MusicStream *stream);
void MusicStream_Start(struct MusicStream *stream);
bool MusicStream_Frame(struct MusicStream *stream, Sint16 frame[2]);
