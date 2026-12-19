#pragma once

#include <stdint.h>

/*
 * The width math of the borders (the rings of a frame), with no config and no
 * scene: borders.c and canvas_border_width() call it, and
 * tools/ring-width-test.c checks it alone.
 *
 * nominal[i] is the configured width of ring i, numbered as border_geom()
 * numbers them. total is the frame width at zoom 1: the rings plus the gaps.
 */
struct border_rings {
	const int32_t *nominal;
	int n;
	int32_t gap;
	int32_t total;
};

// width of the whole frame at camera zoom z; z >= 1 is the nominal total
int32_t border_rings_frame(const struct border_rings *r, double z);
// the rings of a frame bw wide: how many fit, each one's width in widths[]
// (n entries room) and the gap between them in *gap. The widths and gaps add
// up to bw exactly
int border_rings_split(const struct border_rings *r, int32_t bw,
					   int32_t *widths, int32_t *gap);
