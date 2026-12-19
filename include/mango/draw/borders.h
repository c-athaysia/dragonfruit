#pragma once

#include "mango/common/types.h"
#include "mango/config/parse.h"
#include <stdint.h>

/*
 * Borders are borders, counted from the frame edge in. Every extra definition
 * of a border key in the config adds one border: border_px (and the preview
 * width) give each border its width, the color keys its color. A key with fewer
 * definitions than there are borders repeats its last one, so a frame keeps the
 * same width in every state. inner_border_gap separates the borders. Border 0
 * is the client's c->border rect, borders 1.. live in c->inner_borders.
 *
 * In the config the order is the other way round: the first definition is the
 * innermost border and each later one sits outside the one before.
 *
 * The double border keys (inner_border_px and the inner colors) are turned
 * into a second border after the config is read.
 */
struct inner_border {
	struct wlr_scene_rect *rect;
	float current[4], initial[4], target[4];
};

// one definition of a border key, read from the config or set at runtime
void border_color_add(Config *config, int key, float scalar[4], uint32_t hex);
void border_width_add(Config *config, int key, int32_t *scalar, int32_t px);
void border_old_inner_width(Config *config, int32_t px);
bool border_old_inner_color(Config *config, int key, const char *name,
							const char *value);
// adds the border the double border keys asked for
void border_apply_old_inner(Config *config);
void border_trace_lists(const Config *config);
void border_colors_free(Config *config);

int border_count(void);
// width of the whole frame border at zoom 1
uint32_t border_total_width(void);
// width of the whole frame at camera zoom z (border_widths.c)
uint32_t border_frame_width(double z);
// borders in a frame bw wide, 1 when it is too thin for all of them
int border_count_at(int32_t bw);
// border i of a frame bw wide: how far in it starts and how wide it is. overlap
// is 1 when it must reach 1px under the next border (no gap between them)
void border_geom(int32_t bw, int i, int32_t *inset, int32_t *width,
				 int32_t *overlap);

const float *border_nth_color(Client *c, int i);
// border i of an unfocused window, for the ghost of a closed one
const float *border_nth_color_unfocused(int i);
// the preview boxes' borders
int border_preview_count(void);
int32_t border_preview_width(int i, double zoom);
const float *border_preview_color(int i);

// makes c->inner_borders match the config, c->border must exist
void client_sync_inner_borders(Client *c);
void client_stack_inner_borders(Client *c);
void client_hide_inner_borders(Client *c);
void client_free_inner_borders(Client *c);

// the color animation of borders 1..
void client_inner_borders_retarget(Client *c);
void client_inner_borders_interpolate(Client *c, double progress);
void client_inner_borders_finish(Client *c);
void client_inner_borders_reset_colors(Client *c);
void client_inner_borders_apply(Client *c);
