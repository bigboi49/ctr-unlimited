#ifndef CTR_NATIVE_TRACK_GEOMETRY_H
#define CTR_NATIVE_TRACK_GEOMETRY_H

/* QIX1: mesh.unk1 opts into native 32-bit quad indices. Quad records retain
   their retail stride; their first word becomes a relocated u32[9] pointer,
   followed by this signature. Bits 28-30 of draw_order_low are unused by the
   retail face selectors. These literals are also read by the local exporter. */
#define NATIVE_TRACK_INDEX32_MAGIC 827869521
#define NATIVE_TRACK_INDEX32_FLAG 1073741824

enum
{
	NATIVE_TRACK_QUAD_BYTES = 92,
	NATIVE_TRACK_VERTEX_BYTES = 16,
	NATIVE_TRACK_QUAD_CORNERS = 9,
	NATIVE_TRACK_MESH_BYTES = 32,
};

#endif
