// Developer utility. Only include trusted headers from the local route compiler.
#include <stdio.h>
#include <stdlib.h>
#include <game/Vehicle/VehAIRoadCache.h>

#ifdef CTR_EXPORT_ORIGINAL_ROADS
#include <catalog.inc>
#endif
#include <custom.inc>

static bool WritePlan(const char *folder, const char *identity, const VehAIRoadNetwork *net)
{
	char path[1024];
	int length = snprintf(path, sizeof(path), "%s/%s.rai", folder, identity);
	if (length < 0 || length >= (int)sizeof(path)) { return false; }
	for (char *p = path + strlen(folder) + 1; *p; ++p)
	{
		if (*p == ':') { *p = '_'; }
		if (*p == '/' || *p == '\\') { return false; }
	}

	static unsigned char original[ROAD_CACHE_BYTES], copy[ROAD_CACHE_BYTES];
	VehAIRoadCache source = {.net = *net}, decoded = {0};
	RoadStream output = {original, sizeof(original), 0, true};
	if (!RoadCache_Transfer(&output, &source)) { return false; }
	RoadStream input = {original, output.used, 0, false};
	RoadStream verification = {copy, sizeof(copy), 0, true};
	if (!RoadCache_Transfer(&input, &decoded) || !RoadCache_Transfer(&verification, &decoded) ||
	    verification.used != output.used || memcmp(original, copy, output.used) != 0)
	{
		return false;
	}
	FILE *file = fopen(path, "wb");
	if (!file) { return false; }
	bool ok = fwrite(original, 1, output.used, file) == output.used;
	return fclose(file) == 0 && ok;
}

int main(int argc, char **argv)
{
#ifdef CTR_EXPORT_ORIGINAL_ROADS
	if (argc == 3 && strcmp(argv[1], "--original") == 0)
	{
		for (size_t i = 0; i < sizeof(s_roadNetworks) / sizeof(s_roadNetworks[0]); ++i)
		{
			const VehAIRoadNetwork *net = s_roadNetworks[i];
			char id[16];
			snprintf(id, sizeof(id), "%02d", net->level);
			if (!WritePlan(argv[2], id, net)) { fprintf(stderr, "Cannot write route %s\n", id); return 1; }
		}
		return 0;
	}
#endif
	if (argc != 2) { fprintf(stderr, "Usage: ctr_pack_roads [--original] OUTPUT_DIRECTORY\n"); return 2; }
	int written = 0;
	for (size_t i = 0; i < sizeof(s_customRoadNetworks) / sizeof(s_customRoadNetworks[0]); ++i)
	{
		const char *id = s_customRoadNetworks[i].identity;
		const VehAIRoadNetwork *net = s_customRoadNetworks[i].network;
		if (!id || !net) { continue; }
		if (!WritePlan(argv[1], id, net)) { fprintf(stderr, "Cannot write route for %s\n", id); return 1; }
		printf("%s  %d areas, %d edges, %d arcs\n", id, net->numAreas, net->numEdges, net->arcCount);
		written++;
	}
	if (!written) { fprintf(stderr, "No supported courses were compiled.\n"); return 1; }
	return 0;
}
