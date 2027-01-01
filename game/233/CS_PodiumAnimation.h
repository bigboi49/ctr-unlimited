#ifndef CTR_CS_PODIUM_ANIMATION_H
#define CTR_CS_PODIUM_ANIMATION_H

#include <common.h>
#include <string.h>

// Imported podium poses opt into one independent, uncompressed 30 Hz loop.
// Retail models continue using their character-specific cutscene scripts.
static const struct ModelAnim *CS_PodiumAnimation_Loop(const struct Model *model)
{
	if (model == NULL || model->numHeaders == 0 || model->headers == NULL) { return NULL; }
	const struct ModelHeader *header = model->headers;
	if (header->numAnimations != 1 || header->ptrAnimations == NULL) { return NULL; }
	const struct ModelAnim *animation = header->ptrAnimations[0];
	if (animation == NULL || animation->numFrames < 2 || (animation->numFrames & 0x8000) != 0 ||
	    strncmp(animation->name, "podium_loop", sizeof(animation->name)) != 0) { return NULL; }
	return animation;
}

static void CS_PodiumAnimation_Advance(struct Instance *instance, struct CutsceneObj *cutscene,
                                     const struct ModelAnim *animation, s32 elapsedTime)
{
	const s32 frameUnit = 32;
	const s32 duration = animation->numFrames * frameUnit;
	// Reduce before adding so even a delayed tick cannot overflow the accumulator.
	s32 frame = cutscene->animFrame32 % duration;
	if (frame < 0) { frame = 0; }
	if (elapsedTime > 0) { frame = (frame + elapsedTime % duration) % duration; }
	cutscene->animFrame32 = frame;
	instance->animIndex = 0;
	instance->animFrame = (s16)(frame / frameUnit);
}

#endif
