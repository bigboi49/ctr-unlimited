#include <shared/ctr_test.h>
#include <game/Vehicle/VehAIRoadCache.h>
#ifdef CTR_PACKED_ROADS
#include <platform/custom-tracks/native_road_pack.h>
const char *NativeAssets_GetBaseDir(void) { return NULL; }
#endif

int main(void)
{
	static unsigned char bytes[8192];
	const VehAIRoadArea areas[2] = {{.quad = 11}, {.quad = 12}};
	const VehAIRoadEdge edges[1] = {{.to = 1, .width = 420}};
	const u16 flow[] = {0, 65535, 65535, 0}, pair[] = {1, 0};
	const u8 distances[] = {0, 1, 1, 0}, target[] = {14, 22};
	const VehAIRoadSplit split = {.entries = pair, .entryCount = 2, .preferred = 1};
	const VehAIArcPoint points[2] = {{.sight = 350}, {.sight = 700}};
	const VehAIArcGate gate = {.speed = 11200};
	const VehAIArc arc = {.points = points, .gate = &gate, .count = 2, .engines = {false, true, false, true}};
	static VehAIRoadCache output, input;
	output.net = (VehAIRoadNetwork){
	    .level = -1, .numAreas = 2, .numEdges = 1, .quadCount = 13, .vertexCount = 90,
	    .checkpointCount = 2, .areas = areas, .edges = edges, .flow = flow, .flowPlanes = 1,
	    .jumpApproach = pair, .rampApproach = pair, .goals = pair, .distance = distances,
	    .reserveTicks = target, .engineReserveTicks = {NULL, target, NULL, NULL},
	    .splits = &split, .splitCount = 1, .arcs = &arc, .arcCount = 1};
	RoadStream writer = {bytes, sizeof(bytes), 0, true};
	CTR_TEST_CHECK(RoadCache_Transfer(&writer, &output), "writes a route with a fork and optional engine strategy");
	RoadStream reader = {bytes, writer.used, 0, false};
	if (!RoadCache_Transfer(&reader, &input)) { CtrTest_Bail("failed to open round-trip plan"); }
	CTR_TEST_CHECK(input.net.areas != areas && input.net.areas[1].quad == 12, "loaded areas belong to the new buffer");
	CTR_TEST_CHECK(input.net.edges[0].width == 420 && input.net.flow[2] == 65535, "preserves flow and widths");
	CTR_TEST_CHECK(input.net.splitCount == 1 && input.net.splits[0].entries[1] == 0 &&
	               input.net.splits[0].preferred == 1, "preserves branch choices");
	CTR_TEST_CHECK(input.net.arcs[0].points[1].sight == 700 && input.net.arcs[0].gate->speed == 11200 &&
	               input.net.arcs[0].engines[1] && !input.net.arcs[0].engines[0], "preserves engine-specific arcs");
	CTR_TEST_CHECK(!input.net.engineReserveTicks[0] && input.net.engineReserveTicks[1][1] == 22 &&
	               input.net.reserveTicks[0] == 14, "preserves optional and shared reserve targets");

	for (int delta = -1; delta <= 1; delta += 2)
	{
		reader = (RoadStream){bytes, (size_t)((int)writer.used + delta), 0, false};
		CTR_TEST_CHECK(!RoadCache_Transfer(&reader, &input), "rejects incomplete or trailing bytes");
	}
	bytes[4] ^= 1;
	reader = (RoadStream){bytes, writer.used, 0, false};
	CTR_TEST_CHECK(!RoadCache_Transfer(&reader, &input), "rejects unknown formats");
	bytes[4] ^= 1;
	memset(bytes, 0xff, 4);
	reader = (RoadStream){bytes, writer.used, 0, false};
	CTR_TEST_CHECK(!RoadCache_Transfer(&reader, &input), "rejects invalid block lengths");
#ifdef CTR_PACKED_ROADS
	size_t size = 44;
	CTR_TEST_CHECK(!NativeRoadPack_Load("test:unknown", "test/track.lev", &size) && !size,
	               "unknown tracks keep normal navigation");
	CTR_TEST_CHECK(!NativeRoadPack_LoadOriginal(-1, &size) && !NativeRoadPack_LoadOriginal(NITRO_COURT, &size)
	               && !NativeRoadPack_LoadOriginal(TURBO_TRACK, &size) && !size,
	               "custom tracks, arenas and absent local cache roots do not select an original plan");
#endif
	writer.used = 0;
	output.net.level = TURBO_TRACK;
	CTR_TEST_CHECK(RoadCache_Transfer(&writer, &output), "allows the last original race course");
	reader = (RoadStream){bytes, writer.used, 0, false};
	CTR_TEST_CHECK(RoadCache_Transfer(&reader, &input) && input.net.level == TURBO_TRACK,
	               "the local route keeps the original course index");
	writer.used = 0;
	output.net.level = NITRO_COURT;
	CTR_TEST_CHECK(!RoadCache_Transfer(&writer, &output), "rejects arena IDs in original race routes");
	return CtrTest_Summary();
}
