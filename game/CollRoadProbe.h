#ifndef CTR_NATIVE_ROAD_PROBE_H
#define CTR_NATIVE_ROAD_PROBE_H

// A read-only, zero-radius query. All karts evaluated in one controller
// pass share the same geometry. Advance the generation before the next pass.
void COLL_SearchBSP_RoadProbe(const SVec3 *top, const SVec3 *bottom, struct ScratchpadStruct *probe, u32 generation);

#endif
