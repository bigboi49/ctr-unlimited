#pragma once
#include <platform/music/native_music_catalog.h>

struct MusicRecording;
struct MusicRecording *MusicRecording_Open(enum MusicFormat format, const struct MusicSource *source);
void MusicRecording_Close(struct MusicRecording *recording);

struct MusicStream;
bool MusicStream_Probe(enum MusicFormat format, const char *path);
struct MusicStream *MusicStream_Open(enum MusicFormat format, const char *path, int rate, int *trim);
void MusicStream_Close(struct MusicStream *stream);
void MusicStream_Start(struct MusicStream *stream);
bool MusicStream_Frame(struct MusicStream *stream, Sint16 frame[2]);
