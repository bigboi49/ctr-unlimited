#pragma once
#include <platform/music/native_music_catalog.h>
#include <platform/native_disc_image.h>

/* One menu owns the snapshot between READY and Return. Pending scans may
 * finish after the menu closes and are collected by the next request. */
enum MusicScanResult { MUSIC_SCANNING, MUSIC_READY, MUSIC_SCAN_FAILED };
enum MusicScanResult MusicLibrary_Take(struct MusicCatalog *out, const struct NativeTrackRegistry *tracks);
void MusicLibrary_Return(struct MusicCatalog *catalog);
void MusicLibrary_Shutdown(void);

enum MusicJobResult { MUSIC_WORKING, MUSIC_IMPORTED, MUSIC_CANCELLED, MUSIC_FAILED, MUSIC_REVIEW, MUSIC_DUPLICATE };
bool MusicJob_SupportsDisc(enum NativeDiscImageId id);
struct NativeRomFile;
enum MusicDiscImport { MUSIC_ON_STARTUP, MUSIC_ON_INSTALL, MUSIC_REIMPORT };
enum MusicJobResult MusicJob_ImportDisc(const struct NativeRomFile *rom, enum MusicDiscImport mode);
bool MusicJob_Start(const char *path);
enum MusicJobResult MusicJob_Poll(bool cancel, struct MusicCatalog *catalog);
/* The staged file remains available until commit or shutdown. */
enum MusicJobResult MusicJob_PollReview(bool cancel, const struct MusicCatalog *catalog, const struct MusicCatalog **review);
struct MusicImport *MusicJob_TakeReview(void);
bool MusicFile_Import(struct MusicImport *job, struct MusicCatalog *catalog, const char *name, const char *author, int gainDb);
void MusicJob_Shutdown(void);

bool MusicFile_Save(struct MusicSource *source, const char *name, const char *author, int gainDb);
bool MusicFile_Delete(const struct MusicSource *source);
