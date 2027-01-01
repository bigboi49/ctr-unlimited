#include <platform/custom-tracks/native_track_validate.h>
#include <platform/native_dram_validate.h>
#include <platform/custom-tracks/native_track_capacity.h>
#include <platform/custom-tracks/native_track_geometry.h>
#include <platform/custom-tracks/native_track_hazards.h>

#include <platform/custom-tracks/native_track_environment.h>
#include <platform/custom-tracks/native_track_stages.h>
#include <string.h>
#include <stdint.h>
#include <stdlib.h>

enum
{
	NATIVE_TRACK_WORD_BYTES = 4,
	NATIVE_TRACK_VRAM_HEADER_BYTES = 20,
	NATIVE_TRACK_VRAM_MULTI = 0x20,
	NATIVE_TRACK_VRAM_WIDTH = 1024,
	NATIVE_TRACK_VRAM_HEIGHT = 512,
};

static uint32_t NativeTrackValidate_Read32(const unsigned char *bytes)
{
	return (uint32_t)bytes[0] | (uint32_t)bytes[1] << 8 | (uint32_t)bytes[2] << 16 | (uint32_t)bytes[3] << 24;
}

static uint16_t NativeTrackValidate_Read16(const unsigned char *bytes)
{
	return (uint16_t)((uint16_t)bytes[0] | (uint16_t)bytes[1] << 8);
}

static int NativeTrackValidate_Range(size_t offset, size_t count, size_t stride, size_t payload)
{
	return offset <= payload && count <= (payload - offset) / stride;
}

static int NativeTrackValidate_Geometry(const unsigned char *data)
{
	size_t payload = NativeTrackValidate_Read32(data);
	const unsigned char *bytes = data + NATIVE_TRACK_WORD_BYTES;
	uint32_t mesh = NativeTrackValidate_Read32(bytes);
	if (mesh == 0)
	{
		return 1;
	}
	if (!NativeTrackValidate_Range(mesh, 1, NATIVE_TRACK_MESH_BYTES, payload))
	{
		return 0;
	}
	uint32_t quads = NativeTrackValidate_Read32(bytes + mesh);
	uint32_t vertices = NativeTrackValidate_Read32(bytes + mesh + 4);
	int wide = NativeTrackValidate_Read32(bytes + mesh + 8) == NATIVE_TRACK_INDEX32_MAGIC;
	uint32_t quadBase = NativeTrackValidate_Read32(bytes + mesh + 12);
	uint32_t vertexBase = NativeTrackValidate_Read32(bytes + mesh + 16);
	if (!NativeTrackValidate_Range(quadBase, quads, NATIVE_TRACK_QUAD_BYTES, payload))
	{
		return 0;
	}
	if (!wide)
	{
		for (uint32_t i = 0; i < quads; i++)
		{
			const unsigned char *quad = bytes + quadBase + i * NATIVE_TRACK_QUAD_BYTES;
			if ((NativeTrackValidate_Read32(quad + 20) & NATIVE_TRACK_INDEX32_FLAG) != 0 &&
			    NativeTrackValidate_Read32(quad + 4) == NATIVE_TRACK_INDEX32_MAGIC)
			{
				return 0; // A QIX1 record cannot bypass its mesh-level validation.
			}
		}
		return 1;
	}
	if (quads == 0 || quads > NATIVE_TRACK_MAX_COLLISION_QUADS || vertices == 0 || vertices > NATIVE_TRACK_MAX_COLLISION_VERTICES ||
	    (quadBase & 3) != 0 || (vertexBase & 3) != 0 ||
	    !NativeTrackValidate_Range(vertexBase, vertices, NATIVE_TRACK_VERTEX_BYTES, payload))
	{
		return 0;
	}
	unsigned char *relocated = calloc(quads, 1);
	if (relocated == NULL)
	{
		return 0;
	}
	int ok = 1;
	uint32_t mapBytes = NativeTrackValidate_Read32(bytes + payload);
	for (uint32_t i = 0; i < mapBytes && ok; i += NATIVE_TRACK_WORD_BYTES)
	{
		uint32_t slot = NativeTrackValidate_Read32(bytes + payload + NATIVE_TRACK_WORD_BYTES + i);
		uint32_t relative = (slot & ~UINT32_C(3)) - quadBase;
		if (relative % NATIVE_TRACK_QUAD_BYTES == 0 && relative / NATIVE_TRACK_QUAD_BYTES < quads)
		{
			uint32_t index = relative / NATIVE_TRACK_QUAD_BYTES;
			ok = (slot & 3) == 0 && relocated[index] == 0;
			relocated[index] = 1;
		}
	}
	for (uint32_t i = 0; i < quads && ok; i++)
	{
		const unsigned char *quad = bytes + quadBase + i * NATIVE_TRACK_QUAD_BYTES;
		uint32_t indices = NativeTrackValidate_Read32(quad);
		ok = relocated[i] && (indices & 3) == 0 &&
		     (NativeTrackValidate_Read32(quad + 20) & NATIVE_TRACK_INDEX32_FLAG) != 0 &&
		     NativeTrackValidate_Read32(quad + 4) == NATIVE_TRACK_INDEX32_MAGIC &&
		     NativeTrackValidate_Range(indices, NATIVE_TRACK_QUAD_CORNERS, NATIVE_TRACK_WORD_BYTES, payload);
		for (int corner = 0; corner < NATIVE_TRACK_QUAD_CORNERS && ok; corner++)
		{
			ok = NativeTrackValidate_Read32(bytes + indices + corner * NATIVE_TRACK_WORD_BYTES) < vertices;
		}
	}
	free(relocated);
	return ok;
}

static int NativeTrackValidate_Stages(const unsigned char *bytes, uint32_t payload)
{
	uint32_t offset = NativeTrackValidate_Read32(bytes + 0x1c);
	if (!offset) { return 1; }
	if ((offset & 3) || !NativeTrackValidate_Range(offset, 1, sizeof(struct TrackStages), payload)) { return 0; }
	const struct TrackStages *course = (const void *)(bytes + offset);
	if (memcmp(course->magic, "STG1", 4) || !course->count || course->count > TRACK_STAGE_MAX ||
	    (course->format != TRACK_STAGES && (course->format != TRACK_PORTAL_LAP || course->count != 1)) ||
	    !NativeTrackValidate_Range(offset + sizeof(*course), course->count, sizeof(struct TrackGate), payload)) { return 0; }
	const int offsetSplits = course->options & TRACK_SPLIT_OFFSETS;
	const uint32_t stageBytes = sizeof(*course) + course->count * (sizeof(struct TrackGate) + (offsetSplits ? sizeof(int16_t) : 0));
	if (!NativeTrackValidate_Range(offset, 1, stageBytes, payload)) { return 0; }
	uint32_t table = NativeTrackValidate_Read32(bytes + 0x188);
	if (!table || !NativeTrackValidate_Range(table, 3, 4, payload)) { return 0; }
	// Each staged race exposes three synchronized paths. A circuit with
	// no forks reuses the first path in all three table entries.
	for (int lane = 0; lane < 3; ++lane)
	{
		const uint32_t nav = NativeTrackValidate_Read32(bytes + table + lane * 4);
		if (!nav || !NativeTrackValidate_Range(nav, 1, 0x4c, payload) || course->frames > 4096 ||
		    NativeTrackValidate_Read16(bytes + nav + 2) != course->frames ||
		    !NativeTrackValidate_Range(nav + 0x4c, course->frames + 1, 20, payload)) { return 0; }
	}
	uint32_t mapBytes = NativeTrackValidate_Read32(bytes + payload);
	int stageLink = 0, tableLink = 0, navLinks[3] = {0};
	for (uint32_t i = 0; i < mapBytes; i += 4)
	{
		const uint32_t slot = NativeTrackValidate_Read32(bytes + payload + 4 + i);
		stageLink += slot == 0x1c;
		tableLink += slot == 0x188;
		for (int lane = 0; lane < 3; ++lane)
		{
			navLinks[lane] += slot == table + 4 * lane;
		}
		if (slot >= offset && slot < offset + stageBytes) { return 0; }
	}
	if (stageLink != 1 || tableLink != 1 || navLinks[0] != 1 || navLinks[1] != 1 || navLinks[2] != 1) { return 0; }
	int first = 0;
	for (int i = 0; i < course->count; ++i)
	{
		const struct TrackGate *gate = &course->gates[i];
		// Staged roads can include off-road verges beyond the painted line.
		// Keep the original portal aperture bound for actual transports.
		enum { MAX_PORTAL_HALF_WIDTH = 1250, MAX_TIMING_HALF_WIDTH = 2000 };
		const int shift = TrackStages_SplitOffset(course, i);
		unsigned maxHalfWidth = gate->kind == TRACK_GATE_PORTAL ? MAX_PORTAL_HALF_WIDTH : MAX_TIMING_HALF_WIDTH;
		if (shift)
		{
			// The original road must remain inside an extended split.
			// Transport and finish gates are always centred.
			const int extent = shift < 0 ? -shift : shift;
			if (gate->kind != TRACK_GATE_SPLIT || gate->halfWidth - extent < 90 ||
			    gate->halfWidth + extent > 4000) { return 0; }
			maxHalfWidth = 4000;
		}
		if (gate->first != first || gate->last < first + 12 || gate->last >= course->frames ||
		    gate->halfWidth < 90 || gate->halfWidth > maxHalfWidth || gate->kind > TRACK_GATE_PORTAL) { return 0; }
		if (i == course->count - 1)
		{
			return gate->last + 1 == course->frames &&
			       gate->kind == (course->format == TRACK_PORTAL_LAP ? TRACK_GATE_PORTAL : TRACK_GATE_FINISH);
		}
		if (gate->kind == TRACK_GATE_FINISH) { return 0; }
		first = gate->last + (gate->kind == TRACK_GATE_PORTAL);
	}
	return 0;
}

int NativeTrackValidate_Lev(const void *data, size_t size)
{
	if (!NativeDramValidate_PointerMap(data, size, NATIVE_TRACK_LEV_HEADER_MIN_BYTES) || !NativeTrackValidate_Geometry(data)) { return 0; }
	const unsigned char *bytes = (const unsigned char *)data + NATIVE_TRACK_WORD_BYTES;
	uint32_t offset = NativeTrackValidate_Read32(bytes + 0x2c);
	uint32_t payload = NativeTrackValidate_Read32(data);
	if (!NativeTrackValidate_Stages(bytes, payload)) { return 0; }
	if (offset != 0 && (offset % NATIVE_TRACK_WORD_BYTES != 0 || offset > payload ||
	    !NativeTrackHazards_Validate(bytes + offset, payload - offset, NativeTrackValidate_Read32(bytes + 12)))) { return 0; }
	offset = NativeTrackValidate_Read32(bytes + 0x30);
	return offset == 0 || (offset % NATIVE_TRACK_WORD_BYTES == 0 && offset <= payload &&
	    NativeTrackEnvironment_Validate(bytes + offset, payload - offset));
}

static int NativeTrackValidate_VramImage(const unsigned char *bytes, size_t size)
{
	if (size < NATIVE_TRACK_VRAM_HEADER_BYTES)
	{
		return 0;
	}
	unsigned int x = NativeTrackValidate_Read16(bytes + 12);
	unsigned int y = NativeTrackValidate_Read16(bytes + 14);
	unsigned int width = NativeTrackValidate_Read16(bytes + 16);
	unsigned int height = NativeTrackValidate_Read16(bytes + 18);
	if (width == 0 || height == 0 || x >= NATIVE_TRACK_VRAM_WIDTH || y >= NATIVE_TRACK_VRAM_HEIGHT ||
	    width > NATIVE_TRACK_VRAM_WIDTH - x || height > NATIVE_TRACK_VRAM_HEIGHT - y)
	{
		return 0;
	}
	return (size_t)width * height * 2 <= size - NATIVE_TRACK_VRAM_HEADER_BYTES;
}

int NativeTrackValidate_Vrm(const void *data, size_t size)
{
	if (data == NULL || size < NATIVE_TRACK_WORD_BYTES)
	{
		return 0;
	}
	const unsigned char *bytes = data;
	if (NativeTrackValidate_Read32(bytes) != NATIVE_TRACK_VRAM_MULTI)
	{
		return NativeTrackValidate_VramImage(bytes, size);
	}
	size_t position = NATIVE_TRACK_WORD_BYTES;
	while (position <= size && size - position >= NATIVE_TRACK_WORD_BYTES)
	{
		uint32_t rawSize = NativeTrackValidate_Read32(bytes + position);
		position += NATIVE_TRACK_WORD_BYTES;
		if (rawSize == 0)
		{
			return 1;
		}
		size_t imageSize = rawSize & ~UINT32_C(3);
		if (imageSize > size - position || !NativeTrackValidate_VramImage(bytes + position, imageSize))
		{
			return 0;
		}
		position += imageSize;
	}
	return 0;
}
