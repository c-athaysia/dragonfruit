#pragma once

/*
 * One include for the scene graph, with or without scenefx (meson -Dscenefx).
 *
 * With scenefx this is only its headers. Without it, the scene is plain
 * wlroots and the scenefx calls dragonfruit makes become no-ops: no blur, no
 * shadows, no rounded corners. The config keys for them still parse, so a
 * Mango config loads unchanged on either build.
 *
 * Blur and shadow nodes become empty scene trees. A tree draws nothing and
 * takes no input, and code that moves, raises or enables c->shadow->node or
 * c->blur->node keeps working without an #ifdef at every call.
 */

#ifdef MANGO_SCENEFX

#include <scenefx/render/fx_renderer/fx_renderer.h>
#include <scenefx/types/fx/blur_data.h>
#include <scenefx/types/fx/clipped_region.h>
#include <scenefx/types/wlr_scene.h>

#else

#include <GLES2/gl2.h>
#include <stdbool.h>
#include <stdint.h>
#include <wlr/render/gles2.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/box.h>

struct fx_corner_radii {
	uint16_t top_left;
	uint16_t top_right;
	uint16_t bottom_right;
	uint16_t bottom_left;
};

static inline uint16_t corner_radius_clamp(int radius) {
	return radius <= 0 ? 0 : radius > UINT16_MAX ? UINT16_MAX : radius;
}

static inline struct fx_corner_radii corner_radii_new(int tl, int tr, int br,
													  int bl) {
	return (struct fx_corner_radii){
		corner_radius_clamp(tl), corner_radius_clamp(tr),
		corner_radius_clamp(br), corner_radius_clamp(bl)};
}

static inline struct fx_corner_radii corner_radii_all(int radius) {
	return corner_radii_new(radius, radius, radius, radius);
}

static inline struct fx_corner_radii corner_radii_none(void) {
	return corner_radii_all(0);
}

struct clipped_region {
	struct wlr_box area;
	struct fx_corner_radii corners;
};

static inline struct clipped_region clipped_region_get_default(void) {
	return (struct clipped_region){0};
}

/* Same fields as scenefx so the blur_* config keys keep their storage. */
struct blur_data {
	int num_passes;
	float radius;
	float noise;
	float brightness;
	float contrast;
	float saturation;
};

#define wlr_scene_shadow wlr_scene_tree
#define wlr_scene_blur wlr_scene_tree
#define wlr_scene_optimized_blur wlr_scene_tree

static inline struct wlr_scene_tree *
wlr_scene_shadow_create(struct wlr_scene_tree *parent, int width, int height,
						int corner_radius, float blur_sigma,
						const float color[static 4]) {
	return wlr_scene_tree_create(parent);
}
static inline void wlr_scene_shadow_set_size(struct wlr_scene_tree *s, int w,
											 int h) {}
static inline void wlr_scene_shadow_set_color(struct wlr_scene_tree *s,
											  const float color[static 4]) {}
static inline void wlr_scene_shadow_set_blur_sigma(struct wlr_scene_tree *s,
												   float sigma) {}
static inline void wlr_scene_shadow_set_corner_radius(struct wlr_scene_tree *s,
													  int radius) {}
static inline void
wlr_scene_shadow_set_clipped_region(struct wlr_scene_tree *s,
									struct clipped_region region) {}

static inline struct wlr_scene_tree *
wlr_scene_blur_create(struct wlr_scene_tree *parent, int width, int height) {
	return wlr_scene_tree_create(parent);
}
static inline void wlr_scene_blur_set_size(struct wlr_scene_tree *b, int w,
										   int h) {}
static inline void wlr_scene_blur_set_alpha(struct wlr_scene_tree *b,
											float alpha) {}
static inline void wlr_scene_blur_set_strength(struct wlr_scene_tree *b,
											   float strength) {}
static inline void
wlr_scene_blur_set_corner_radii(struct wlr_scene_tree *b,
								struct fx_corner_radii corners) {}
static inline void
wlr_scene_blur_set_should_only_blur_bottom_layer(struct wlr_scene_tree *b,
												 bool only_bottom) {}
static inline void
wlr_scene_blur_set_transparency_mask_source(struct wlr_scene_tree *b,
											struct wlr_scene_buffer *source) {}

static inline struct wlr_scene_tree *
wlr_scene_optimized_blur_create(struct wlr_scene_tree *parent, int width,
								int height) {
	return wlr_scene_tree_create(parent);
}
static inline void wlr_scene_optimized_blur_set_size(struct wlr_scene_tree *b,
													 int w, int h) {}
static inline void
wlr_scene_optimized_blur_mark_dirty(struct wlr_scene_tree *b) {}

static inline void wlr_scene_set_blur_data(struct wlr_scene *scene,
										   int num_passes, int radius,
										   float noise, float brightness,
										   float contrast, float saturation) {}

static inline void wlr_scene_rect_set_corner_radius(struct wlr_scene_rect *r,
													int radius) {}
static inline void
wlr_scene_rect_set_corner_radii(struct wlr_scene_rect *r,
								struct fx_corner_radii corners) {}

/*
 * Borders and preview boxes are one rect with a clipped hole. Plain wlroots
 * has no hole, so src/common/scenefx_compat.c draws the border with four strip
 * rects below the rect and makes the rect itself transparent. The wrappers
 * below keep the strips in step with the rect (color, size, position,
 * enabled, stacking, parent), so the call sites need no change. Corners stay
 * square.
 */
void wlr_scene_rect_set_clipped_region(struct wlr_scene_rect *r,
									   struct clipped_region region);
bool scenefx_compat_rect_hole_contains(struct wlr_scene_rect *r, double x,
									   double y);

void scenefx_compat_rect_set_color(struct wlr_scene_rect *r,
								   const float color[static 4]);
void scenefx_compat_rect_set_size(struct wlr_scene_rect *r, int w, int h);
void scenefx_compat_node_set_enabled(struct wlr_scene_node *n, bool enabled);
void scenefx_compat_node_set_position(struct wlr_scene_node *n, int x, int y);
void scenefx_compat_node_raise_to_top(struct wlr_scene_node *n);
void scenefx_compat_node_lower_to_bottom(struct wlr_scene_node *n);
void scenefx_compat_node_place_above(struct wlr_scene_node *n,
									 struct wlr_scene_node *sibling);
void scenefx_compat_node_place_below(struct wlr_scene_node *n,
									 struct wlr_scene_node *sibling);
void scenefx_compat_node_reparent(struct wlr_scene_node *n,
								  struct wlr_scene_tree *parent);

#ifndef SCENEFX_COMPAT_IMPL
#define wlr_scene_rect_set_color scenefx_compat_rect_set_color
#define wlr_scene_rect_set_size scenefx_compat_rect_set_size
#define wlr_scene_node_set_enabled scenefx_compat_node_set_enabled
#define wlr_scene_node_set_position scenefx_compat_node_set_position
#define wlr_scene_node_raise_to_top scenefx_compat_node_raise_to_top
#define wlr_scene_node_lower_to_bottom scenefx_compat_node_lower_to_bottom
#define wlr_scene_node_place_above scenefx_compat_node_place_above
#define wlr_scene_node_place_below scenefx_compat_node_place_below
#define wlr_scene_node_reparent scenefx_compat_node_reparent
#endif

static inline void
wlr_scene_buffer_set_corner_radii(struct wlr_scene_buffer *b,
								  struct fx_corner_radii corners) {}

static inline struct wlr_renderer *fx_renderer_create(struct wlr_backend *b) {
	return wlr_renderer_autocreate(b);
}

/* 0 when the renderer is not GLES2 (WLR_RENDERER=vulkan or pixman). The
 * callers check for 0 and skip the GL work. */
static inline GLuint fx_renderer_get_buffer_fbo(struct wlr_renderer *r,
												struct wlr_buffer *buffer) {
	return wlr_renderer_is_gles2(r)
			   ? wlr_gles2_renderer_get_buffer_fbo(r, buffer)
			   : 0;
}

#endif
