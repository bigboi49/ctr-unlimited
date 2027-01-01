#ifndef CTR_QUADBLOCK_VERTICES_H
#define CTR_QUADBLOCK_VERTICES_H

#include <common.h>
#include <platform/custom-tracks/native_track_geometry.h>
#include <string.h>

/* The pointer lives in the level allocation and participates in its normal
   relocation/snapshot lifecycle. No registry or borrowed side-table is needed. */
static inline u32 QuadBlock_VertexIndex(const struct QuadBlock *quad, int corner)
{
	if ((quad->draw_order_low & NATIVE_TRACK_INDEX32_FLAG) != 0)
	{
		u32 signature;
		memcpy(&signature, &quad->index[2], sizeof(signature));
		if (signature == NATIVE_TRACK_INDEX32_MAGIC)
		{
			const u32 *indices;
			memcpy(&indices, quad->index, sizeof(indices));
			return indices[corner];
		}
	}
	return quad->index[corner];
}

static inline int QuadBlock_HasSecondTriangle(const struct QuadBlock *quad)
{
	return QuadBlock_VertexIndex(quad, 2) != QuadBlock_VertexIndex(quad, 3);
}

CTR_STATIC_ASSERT(sizeof(struct QuadBlock) == NATIVE_TRACK_QUAD_BYTES);
CTR_STATIC_ASSERT(sizeof(struct LevVertex) == NATIVE_TRACK_VERTEX_BYTES);
CTR_STATIC_ASSERT(sizeof(void *) == sizeof(u32));

#endif
