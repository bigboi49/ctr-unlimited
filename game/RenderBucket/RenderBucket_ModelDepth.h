#ifndef CTR_RENDER_BUCKET_MODEL_DEPTH_H
#define CTR_RENDER_BUCKET_MODEL_DEPTH_H

#include <platform/native_model_textures.h>
#include <platform/custom-tracks/native_track_registry.h>

// Retail race props on imported levels must use the same depth buffer as
// their surrounding room meshes. Keep menu and retail-track ordering intact.
static inline int RenderBucket_UsesWorldDepth(const struct ModelHeader *header, int level, int modelID)
{
	return (header->flags & NATIVE_MODEL_WORLD_SCENERY) != 0 ||
	       (level >= NATIVE_TRACK_CUSTOM_ID_BASE &&
	        (modelID == PU_FRUIT_CRATE || modelID == PU_RANDOM_CRATE || modelID == STATIC_STARTBANNERWAVE));
}

enum RenderBucketModelDepthShift
{
	RB_MODEL_DEPTH_PREVIEW_SHIFT = 2,
	RB_MODEL_DEPTH_RETAIL_SHIFT = 5,
	RB_WORLD_DEPTH_SHIFT = 6,
	RB_WORLD_NEAR_PROJECTION_SHIFT = 2,
	RB_WORLD_LAST_OT_BUCKET = 1020,
};

// Static environment triangles share the level's ordering table. Model
// projection scales nearby geometry by four, so undo that scale first.
static inline unsigned int RenderBucket_WorldSceneryOTIndex(unsigned int a, unsigned int b,
                                                           unsigned int c, int projectionShift)
{
	unsigned int depth = a;
	if (b > depth) { depth = b; }
	if (c > depth) { depth = c; }
	unsigned int index = depth >> (RB_WORLD_DEPTH_SHIFT + projectionShift);
	return index > RB_WORLD_LAST_OT_BUCKET ? RB_WORLD_LAST_OT_BUCKET : index;
}

// Mesh bounds, polygons and attached tyre sprites share one ordering scale.
static inline int RenderBucket_ModelDepthShift(const struct ModelHeader *header, int gameMode)
{
	return header != NULL && (header->flags & NATIVE_MODEL_TEXTURE_INDEX16) != 0 &&
	       (gameMode & MAIN_MENU) != 0 ? RB_MODEL_DEPTH_PREVIEW_SHIFT : RB_MODEL_DEPTH_RETAIL_SHIFT;
}

#endif
