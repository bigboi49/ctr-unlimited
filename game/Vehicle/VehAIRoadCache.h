#ifndef VEH_AI_ROAD_CACHE_H
#define VEH_AI_ROAD_CACHE_H

#include "VehAIRoadData.h"
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// V1 uses the game's little-endian, 32-bit C17 layout for pointer-free records.
// Each block is length-prefixed and word-aligned. Pointers are never serialized.
// Only the offline writer and the game after a pinned digest check call this.
// Change the format version when changing the meaning or layout of a record.
enum { ROAD_CACHE_BYTES = 32 * 1024 * 1024, ROAD_CACHE_SPLITS = 64 };

typedef struct
{
	VehAIRoadNetwork net;
	VehAIRoadSplit splits[ROAD_CACHE_SPLITS];
	VehAIArc arcs[UINT8_MAX];
} VehAIRoadCache;

typedef struct
{
	unsigned char *bytes;
	size_t size, used;
	bool writing;
} RoadStream;

static bool RoadCache_Block(RoadStream *s, const void *source, size_t count, size_t stride,
                            bool optional, void **result)
{
	if (!stride || count > ROAD_CACHE_BYTES / stride || s->used > s->size || s->size - s->used < 4)
	{
		return false;
	}
	uint32_t size = (uint32_t)(count * stride);
	unsigned char *block = s->bytes + s->used;
	if (s->writing)
	{
		if (!source && optional) { size = 0; }
		if (size && !source) { return false; }
		memcpy(block, &size, 4);
	}
	else
	{
		uint32_t stored;
		memcpy(&stored, block, 4);
		if (stored != size && !(optional && stored == 0)) { return false; }
		size = stored;
	}
	size_t padded = (size + 3u) & ~3u;
	if (padded > s->size - s->used - 4) { return false; }
	if (s->writing && size)
	{
		memcpy(block + 4, source, size);
		memset(block + 4 + size, 0, padded - size);
	}
	s->used += 4 + padded;
	*result = size ? block + 4 : NULL;
	return true;
}

static bool RoadCache_Value(RoadStream *s, void *value, size_t bytes)
{
	void *data;
	if (!RoadCache_Block(s, value, 1, bytes, false, &data) || !data) { return false; }
	if (!s->writing) { memcpy(value, data, bytes); }
	return true;
}

// The writer starts with a shallow copy of an existing network. The reader
// starts with a zeroed cache, so even optional arrays cannot retain old data.
static bool RoadCache_Transfer(RoadStream *s, VehAIRoadCache *cache)
{
	const uint16_t endian = 1;
	if (*(const uint8_t *)&endian != 1 || !s->bytes || s->size > ROAD_CACHE_BYTES) { return false; }
	VehAIRoadNetwork *n = &cache->net;
	uint32_t magic = 0x31494152; // RAI1
	void *block;
#define ROAD_VALUE(field) do { if (!RoadCache_Value(s, &(field), sizeof(field))) return false; } while (0)
#define ROAD_ARRAY(field, rows, optional) do { \
	if (!RoadCache_Block(s, field, (size_t)(rows), sizeof(*(field)), optional, &block)) return false; \
	if (!s->writing) (field) = block; \
} while (0)
	ROAD_VALUE(magic);
	if (magic != 0x31494152) { return false; }
	ROAD_VALUE(n->level);
	ROAD_VALUE(n->numAreas);
	ROAD_VALUE(n->numEdges);
	ROAD_VALUE(n->quadCount);
	ROAD_VALUE(n->vertexCount);
	ROAD_VALUE(n->checkpointCount);
	ROAD_VALUE(n->flowPlanes);
	if (n->level < -1 || n->level > TURBO_TRACK || n->numAreas < 1 || n->numAreas >= 65535 ||
	    n->numEdges < 1 || n->numEdges >= 65535 || n->quadCount < 1 || n->vertexCount < 1 ||
	    n->checkpointCount < 2 || n->checkpointCount > 256 ||
	    (n->flowPlanes != 0 && n->flowPlanes != 1 && n->flowPlanes != 2 && n->flowPlanes != 4))
	{
		return false;
	}
	size_t areas = (size_t)n->numAreas, gates = (size_t)n->checkpointCount;
	size_t planes = n->flowPlanes ? n->flowPlanes : 4;
	ROAD_ARRAY(n->areas, areas, false);
	ROAD_ARRAY(n->edges, n->numEdges, false);
	ROAD_ARRAY(n->flow, planes * gates * areas, false);
	ROAD_ARRAY(n->jumpApproach, areas, false);
	ROAD_ARRAY(n->rampApproach, areas, false);
	ROAD_ARRAY(n->goals, gates, false);
	ROAD_ARRAY(n->distance, gates * gates, false);
	ROAD_VALUE(n->jumpFirst);
	ROAD_VALUE(n->jumpLast);
	ROAD_VALUE(n->rampFirst);
	ROAD_VALUE(n->rampLast);
	ROAD_VALUE(n->gate);
	ROAD_VALUE(n->extraJumpCount);
	ROAD_ARRAY(n->extraJumps, n->extraJumpCount, false);
	ROAD_VALUE(n->terrainAware);
	ROAD_VALUE(n->manoeuvres);
	ROAD_VALUE(n->gateAnchor);
	ROAD_VALUE(n->guideCount);
	ROAD_ARRAY(n->guide, n->guideCount, false);
	ROAD_ARRAY(n->guideAnchors, n->guideCount ? areas : 0, false);
	ROAD_VALUE(n->cornerCount);
	ROAD_ARRAY(n->cornerGuide, n->cornerCount, false);
	ROAD_ARRAY(n->cornerAnchors, n->cornerCount ? areas : 0, false);
	ROAD_VALUE(n->sideExitCount);
	ROAD_VALUE(n->returnCount);
	ROAD_ARRAY(n->returns, n->returnCount, false);
	ROAD_VALUE(n->hairpinCount);
	ROAD_ARRAY(n->hairpins, n->hairpinCount, false);
	ROAD_VALUE(n->staggered);
	ROAD_VALUE(n->technique);
	ROAD_VALUE(n->earlyCrest);
	ROAD_VALUE(n->carryRamps);
	ROAD_VALUE(n->sight);
	ROAD_ARRAY(n->sequences, gates, true);
	for (int i = 0; i < LINE_COUNT; ++i)
	{
		VehAIRoadCurve *line = &n->lines[i];
		ROAD_VALUE(line->count);
		ROAD_VALUE(line->rejoin);
		ROAD_ARRAY(line->points, line->count, false);
		ROAD_ARRAY(line->anchors, line->count ? areas : 0, false);
	}
	ROAD_VALUE(n->lineByEngine);
	ROAD_VALUE(n->fireByEngine);
	ROAD_VALUE(n->landingByEngine);
	ROAD_VALUE(n->reserveMode);
	ROAD_VALUE(n->boostTiming);
	ROAD_VALUE(n->airCarry);
	ROAD_VALUE(n->dropHop);
	ROAD_VALUE(n->entryMode);
	ROAD_VALUE(n->exitMode);
	ROAD_VALUE(n->forkMode);
	ROAD_VALUE(n->stepMode);
	ROAD_VALUE(n->descentMode);
	ROAD_ARRAY(n->descent, areas, true);
	ROAD_ARRAY(n->momentum, gates, true);
	ROAD_VALUE(n->trafficRange);
	ROAD_ARRAY(n->reserveTicks, gates, true);
	for (int i = 0; i < NUM_CLASSES; ++i) { ROAD_ARRAY(n->engineReserveTicks[i], gates, true); }
	ROAD_ARRAY(n->topUpMask, gates, true);
	ROAD_ARRAY(n->sections, gates, true);
	ROAD_VALUE(n->splitCount);
	if (n->splitCount < 0 || n->splitCount > ROAD_CACHE_SPLITS) { return false; }
	for (int i = 0; i < n->splitCount; ++i)
	{
		VehAIRoadSplit *split = &cache->splits[i];
		if (s->writing) { *split = n->splits[i]; }
		ROAD_VALUE(split->entryCount);
		ROAD_ARRAY(split->entries, split->entryCount, false);
		ROAD_VALUE(split->joins);
		ROAD_VALUE(split->gates);
		ROAD_VALUE(split->costs);
		ROAD_VALUE(split->preferred);
	}
	if (!s->writing && n->splitCount) { n->splits = cache->splits; }
	ROAD_VALUE(n->arcCount);
	for (int i = 0; i < n->arcCount; ++i)
	{
		VehAIArc *arc = &cache->arcs[i];
		if (s->writing) { *arc = n->arcs[i]; }
		// Everything from first to exitClearance is a value, not an address.
		if (!RoadCache_Value(s, &arc->first, sizeof(*arc) - offsetof(VehAIArc, first))) { return false; }
		ROAD_ARRAY(arc->points, arc->count, false);
		ROAD_ARRAY(arc->gate, 1, true);
	}
	if (!s->writing && n->arcCount) { n->arcs = cache->arcs; }
	ROAD_VALUE(n->jumpCueCount);
	ROAD_ARRAY(n->jumpCues, n->jumpCueCount, false);
	ROAD_VALUE(n->sectorCount);
	ROAD_ARRAY(n->sectors, n->sectorCount, false);
#undef ROAD_VALUE
#undef ROAD_ARRAY
	return s->writing || s->used == s->size;
}

#endif
