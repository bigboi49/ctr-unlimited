#ifndef CTR_NATIVE_FRAME_CHECK_H
#define CTR_NATIVE_FRAME_CHECK_H

#include <stdlib.h>

// The diagnostic observes the normal present clock, including interpolated
// frames. Keep no per-racer logs and do no file I/O while collecting data.
enum { FRAME_CHECK_WINDOW = 120, FRAME_CHECK_CAP = 4096 };

struct NativeFrameCheck
{
	int enabled, running, count, ticks, gpuCount, over25, over50, overBudget;
	u64 last, launch, loaded, racing;
	double total, rolling, worst, peak, draws, triangles, peakTriangles, level, objects, submit, ai;
	double interval[FRAME_CHECK_CAP], work[FRAME_CHECK_CAP], gpu[FRAME_CHECK_CAP];
};

static inline void FrameCheck_Add(struct NativeFrameCheck *c, double ms)
{
	if (ms <= 0.0 || c->count >= FRAME_CHECK_CAP) { return; }
	c->interval[c->count++] = ms;
	c->over25 += ms > 25.0;
	c->over50 += ms > 50.0;
	if (ms > c->peak) { c->peak = ms; }
	c->total += ms;
	c->rolling += ms;
	if (c->count > FRAME_CHECK_WINDOW)
	{
		c->rolling -= c->interval[c->count - FRAME_CHECK_WINDOW - 1];
	}
	if (c->count >= FRAME_CHECK_WINDOW && c->rolling > c->worst) { c->worst = c->rolling; }
}

static int FrameCheck_Compare(const void *a, const void *b)
{
	const double left = *(const double *)a, right = *(const double *)b;
	return (left > right) - (left < right);
}

// Call only after the last sample. Sorting destroys the rolling window.
static inline double FrameCheck_Percentile(double *samples, int count, int percent)
{
	if (!count) { return 0; }
	qsort(samples, (size_t)count, sizeof(*samples), FrameCheck_Compare);
	return samples[(count * percent + 99) / 100 - 1];
}

#endif
