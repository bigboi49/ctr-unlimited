#pragma once

#include <SDL3/SDL_atomic.h>

// Zero before launching the workers. Each claim assigns one disjoint range.
struct NativeTaskCursor
{
	SDL_AtomicInt next;
};

static inline int NativeTask_Claim(struct NativeTaskCursor *cursor, int count)
{
	return SDL_AddAtomicInt(&cursor->next, count);
}
