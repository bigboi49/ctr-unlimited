#ifndef CTR_RENDER_BUCKET_QUEUE_H
#define CTR_RENDER_BUCKET_QUEUE_H

struct Instance;

struct RenderBucketEntry
{
	struct Instance *inst;
	struct Instance *instPlayerBase;
};

#endif
