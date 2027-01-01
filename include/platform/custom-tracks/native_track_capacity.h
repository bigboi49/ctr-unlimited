#ifndef CTR_NATIVE_TRACK_CAPACITY_H
#define CTR_NATIVE_TRACK_CAPACITY_H

/* Also read by the local track exporter. Keep these policy values literal. */
#define NATIVE_TRACK_FILE_MAX_MIB 512
#define NATIVE_TRACK_LEVEL_MAX_MIB 192
#define NATIVE_TRACK_MAX_INSTANCES 8192
#define NATIVE_TRACK_MAX_COLLISION_VERTICES 262144
#define NATIVE_TRACK_MAX_COLLISION_QUADS 65535

/* Leave the rest of MEMPACK for draw buffers, racers and runtime pools. */
#define NATIVE_TRACK_LEVEL_MAX_BYTES (NATIVE_TRACK_LEVEL_MAX_MIB * 1024 * 1024)

#endif
