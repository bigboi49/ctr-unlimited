#include <shared/ctr_test.h>
#include <quadblock_vertices.h>
#include <platform/custom-tracks/native_track_validate.c>
#include <platform/custom-tracks/native_track_environment.c>
#include <platform/custom-tracks/native_track_hazards.c>

static void WriteGeometry32(unsigned char *p, uint32_t value)
{
	memcpy(p, &value, sizeof(value));
}

int main(void)
{
	CTR_TEST_SECTION("retail indices");
	struct QuadBlock retail = {0};
	retail.index[0] = UINT16_MAX;
	retail.index[2] = 123;
	retail.index[3] = 123;
	CTR_TEST_CHECK(QuadBlock_VertexIndex(&retail, 0) == UINT16_MAX, "retail high unsigned indices are preserved");
	CTR_TEST_CHECK(!QuadBlock_HasSecondTriangle(&retail), "retail triangle records retain their degenerate second triangle");
	retail.index[3] = 124;
	CTR_TEST_CHECK(QuadBlock_HasSecondTriangle(&retail), "retail quad records retain both triangles");

	CTR_TEST_SECTION("QIX1 package validation");
	enum { MESH = 0x200, QUAD = MESH + 32, ROW = QUAD + 92, VERTICES = ROW + 36, COUNT = 70000, PAYLOAD = VERTICES + COUNT * 16 };
	const size_t total = 4 + PAYLOAD + 4 + 16;
	unsigned char *raw = calloc(total, 1);
	if (raw == NULL)
	{
		CtrTest_Bail("cannot allocate wide geometry fixture");
	}
	unsigned char *bytes = raw + 4;
	WriteGeometry32(raw, PAYLOAD);
	WriteGeometry32(bytes, MESH);
	WriteGeometry32(bytes + MESH, 1);
	WriteGeometry32(bytes + MESH + 4, COUNT);
	WriteGeometry32(bytes + MESH + 8, NATIVE_TRACK_INDEX32_MAGIC);
	WriteGeometry32(bytes + MESH + 12, QUAD);
	WriteGeometry32(bytes + MESH + 16, VERTICES);
	WriteGeometry32(bytes + QUAD, ROW);
	WriteGeometry32(bytes + QUAD + 4, NATIVE_TRACK_INDEX32_MAGIC);
	WriteGeometry32(bytes + QUAD + 20, QUADBLOCK_DRAW_ORDER_LOW_DOUBLE_SIDED | NATIVE_TRACK_INDEX32_FLAG);
	const uint32_t indices[9] = {65536, 69999, 1, 65537, 65538, 65539, 65540, 65541, 65542};
	memcpy(bytes + ROW, indices, sizeof(indices));
	WriteGeometry32(bytes + PAYLOAD, 16);
	const uint32_t slots[4] = {0, MESH + 12, MESH + 16, QUAD};
	memcpy(bytes + PAYLOAD + 4, slots, sizeof(slots));
	CTR_TEST_CHECK(NativeTrackValidate_Lev(raw, total), "a relocated wide-index package above 65535 vertices is admitted");
	WriteGeometry32(bytes + ROW, COUNT);
	CTR_TEST_CHECK(!NativeTrackValidate_Lev(raw, total), "an index equal to vertex count is rejected before loading");
	WriteGeometry32(bytes + ROW, indices[0]);
	WriteGeometry32(bytes + PAYLOAD + 16, 0);
	CTR_TEST_CHECK(!NativeTrackValidate_Lev(raw, total), "an unrelocated wide pointer is rejected");
	WriteGeometry32(bytes + PAYLOAD + 16, QUAD);
	WriteGeometry32(bytes + PAYLOAD + 12, QUAD);
	CTR_TEST_CHECK(!NativeTrackValidate_Lev(raw, total), "a wide pointer cannot be relocated twice");
	WriteGeometry32(bytes + PAYLOAD + 12, MESH + 16);
	WriteGeometry32(bytes + QUAD, PAYLOAD - 4);
	CTR_TEST_CHECK(!NativeTrackValidate_Lev(raw, total), "a truncated wide index row is rejected");
	WriteGeometry32(bytes + QUAD, ROW);
	WriteGeometry32(bytes + QUAD + 4, 0);
	CTR_TEST_CHECK(!NativeTrackValidate_Lev(raw, total), "a corrupt quad format signature is rejected");
	WriteGeometry32(bytes + QUAD + 4, NATIVE_TRACK_INDEX32_MAGIC);
	WriteGeometry32(bytes + MESH + 8, 0);
	CTR_TEST_CHECK(!NativeTrackValidate_Lev(raw, total), "wide records cannot bypass validation by removing the mesh signature");
	WriteGeometry32(bytes + MESH + 8, NATIVE_TRACK_INDEX32_MAGIC);
	WriteGeometry32(bytes + MESH + 4, NATIVE_TRACK_MAX_COLLISION_VERTICES + 1);
	CTR_TEST_CHECK(!NativeTrackValidate_Lev(raw, total), "the native vertex memory policy is enforced");
	WriteGeometry32(bytes + MESH + 4, COUNT);

	CTR_TEST_SECTION("relocated runtime vertices");
	// Apply the same payload-base addition as the DRAM pointer repair.
	for (int i = 0; i < 4; i++)
	{
		uint32_t offset = NativeTrackValidate_Read32(bytes + slots[i]);
		WriteGeometry32(bytes + slots[i], (uint32_t)(uintptr_t)(bytes + offset));
	}
	struct QuadBlock *quad = (struct QuadBlock *)(bytes + QUAD);
	struct LevVertex *vertices = (struct LevVertex *)(bytes + VERTICES);
	vertices[65536].pos.x = 123;
	vertices[65536].pos.y = 456;
	vertices[65536].pos.z = 789;
	for (int i = 0; i < 9; i++)
	{
		CTR_TEST_CHECK(QuadBlock_VertexIndex(quad, i) == indices[i], "all nine native corner references survive relocation without wrapping");
	}
	CTR_TEST_CHECK(vertices[QuadBlock_VertexIndex(quad, 0)].pos.y == 456, "collision and respawn readers reach the vertex above 65535");
	CTR_TEST_CHECK(QuadBlock_HasSecondTriangle(quad), "indices differing by 65536 still form distinct second-triangle corners");
	WriteGeometry32(bytes + ROW + 3 * 4, indices[2]);
	CTR_TEST_CHECK(!QuadBlock_HasSecondTriangle(quad), "wide degenerate triangles retain their triangle-only shape");
	free(raw);
	return CtrTest_Summary();
}
