#include "mango/draw/border_widths.h"
#include <math.h>
#include <stdbool.h>

// Each ring is scaled and rounded on its own, lround(nominal * z), and the
// frame is the sum of the rings and the gaps. The frame used to be rounded
// as one number and the innermost ring took what was left, so equal rings
// came out unequal: 3+3 at zoom 0.89 was a 5 px frame of 3 and 2.

static int32_t ring_at(const struct border_rings *r, int i, double z) {
	return (int32_t)lround(r->nominal[i] * z);
}

// false when a ring rounds to nothing: then the frame is one ring
static bool rings_fit(const struct border_rings *r, double z) {
	for (int i = 0; i < r->n; i++)
		if (ring_at(r, i, z) < 1)
			return false;
	return true;
}

int32_t border_rings_frame(const struct border_rings *r, double z) {
	if (z >= 1.0 || z <= 0.0 || r->total == 0)
		return r->total;
	if (r->n < 2 || !rings_fit(r, z)) {
		long b = lround((double)r->total * z);
		return b < 1 ? 1 : (int32_t)b;
	}
	int32_t bw = (r->n - 1) * (int32_t)lround(r->gap * z);
	for (int i = 0; i < r->n; i++)
		bw += ring_at(r, i, z);
	return bw;
}

// one ring of the whole frame
static int single(int32_t bw, int32_t *widths, int32_t *gap) {
	widths[0] = bw;
	*gap = 0;
	return 1;
}

// the split before per-ring rounding: rings 1.. scaled by bw / total and
// ring 0 the rest. Only for a bw no zoom gives, so the frame still adds up
static int proportional(const struct border_rings *r, int32_t bw,
						int32_t *widths, int32_t *gap) {
	double f = (double)bw / (double)r->total;
	int32_t g = (int32_t)lround(r->gap * f);
	int32_t left = bw;
	for (int i = 1; i < r->n; i++) {
		int32_t w = (int32_t)lround(r->nominal[i] * f);
		if (w < 1)
			return single(bw, widths, gap);
		widths[i] = w;
		left -= w + g;
	}
	if (left < 1)
		return single(bw, widths, gap);
	widths[0] = left;
	*gap = g;
	return r->n;
}

int border_rings_split(const struct border_rings *r, int32_t bw,
					   int32_t *widths, int32_t *gap) {
	if (r->n < 2 || bw <= 0 || r->total == 0)
		return single(bw, widths, gap);
	if (bw == r->total) {
		// zoom 1 and up, and a floating window: the configured widths
		for (int i = 0; i < r->n; i++)
			widths[i] = r->nominal[i];
		*gap = r->gap;
		return r->n;
	}
	// the lowest zoom whose frame is bw wide. Every ring only grows with the
	// zoom, so any zoom with this frame has the same rings: the split matches
	// the zoom that made bw (canvas_border_width) without being told it
	double lo = 0.0, hi = 1.0;
	for (int k = 0; k < 60; k++) {
		double mid = (lo + hi) / 2.0;
		if (border_rings_frame(r, mid) >= bw)
			hi = mid;
		else
			lo = mid;
	}
	if (border_rings_frame(r, hi) != bw || !rings_fit(r, hi))
		return proportional(r, bw, widths, gap);
	for (int i = 0; i < r->n; i++)
		widths[i] = ring_at(r, i, hi);
	*gap = (int32_t)lround(r->gap * hi);
	return r->n;
}
