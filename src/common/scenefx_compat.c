/*
 * The holed-rect ring for builds without scenefx (meson -Dscenefx=disabled).
 * See include/mango/common/scenefx_compat.h. With scenefx this file is empty.
 */
#define SCENEFX_COMPAT_IMPL
#include "mango/common/scenefx_compat.h"

#ifndef MANGO_SCENEFX

#include <stdlib.h>
#include <string.h>
#include <wlr/util/addon.h>

enum { RING_TOP, RING_BOTTOM, RING_LEFT, RING_RIGHT, RING_STRIPS };

struct ring_strip {
	struct wlr_scene_rect *rect; /* NULL once destroyed */
	struct wl_listener destroy;
};

struct ring {
	struct wlr_addon addon;
	struct wlr_scene_rect *rect;
	struct ring_strip strip[RING_STRIPS];
	struct wlr_box hole; /* rect-local; empty draws the rect solid */
	float color[4];		 /* the color the caller set */
};

static void ring_addon_destroy(struct wlr_addon *addon);

static const struct wlr_addon_interface ring_impl = {
	.name = "dragonfruit_ring",
	.destroy = ring_addon_destroy,
};

static struct ring *ring_from_node(struct wlr_scene_node *node) {
	if (!node || node->type != WLR_SCENE_NODE_RECT)
		return NULL;
	struct wlr_addon *addon = wlr_addon_find(&node->addons, node, &ring_impl);
	return addon ? wl_container_of(addon, (struct ring *)NULL, addon) : NULL;
}

static void ring_strip_destroy(struct wl_listener *listener, void *data) {
	struct ring_strip *strip = wl_container_of(listener, strip, destroy);
	wl_list_remove(&strip->destroy.link);
	strip->rect = NULL;
}

/*
 * The strips sit directly below the rect in the same parent. A parent tree
 * destroys its children in list order, so the strips go before the rect and
 * are already gone (pointers cleared) when the rect's addon runs.
 */
static void ring_sync(struct ring *ring) {
	struct wlr_scene_rect *r = ring->rect;
	struct wlr_box full = {0, 0, r->width, r->height};
	struct wlr_box h;
	bool holed = wlr_box_intersection(&h, &ring->hole, &full);
	static const float clear[4] = {0, 0, 0, 0};

	wlr_scene_rect_set_color(r, holed ? clear : ring->color);

	struct wlr_box box[RING_STRIPS] = {
		[RING_TOP] = {0, 0, full.width, h.y},
		[RING_BOTTOM] = {0, h.y + h.height, full.width,
						 full.height - h.y - h.height},
		[RING_LEFT] = {0, h.y, h.x, h.height},
		[RING_RIGHT] = {h.x + h.width, h.y, full.width - h.x - h.width,
						h.height},
	};

	for (int i = 0; i < RING_STRIPS; i++) {
		struct wlr_scene_rect *s = ring->strip[i].rect;
		if (!s)
			continue;
		if (s->node.parent != r->node.parent)
			wlr_scene_node_reparent(&s->node, r->node.parent);
		wlr_scene_node_place_below(&s->node, &r->node);
		bool on = holed && r->node.enabled && !wlr_box_empty(&box[i]);
		wlr_scene_node_set_enabled(&s->node, on);
		if (!on)
			continue;
		wlr_scene_node_set_position(&s->node, r->node.x + box[i].x,
									r->node.y + box[i].y);
		wlr_scene_rect_set_size(s, box[i].width, box[i].height);
		wlr_scene_rect_set_color(s, ring->color);
	}
}

static void ring_addon_destroy(struct wlr_addon *addon) {
	struct ring *ring = wl_container_of(addon, ring, addon);
	for (int i = 0; i < RING_STRIPS; i++) {
		struct wlr_scene_rect *s = ring->strip[i].rect;
		if (!s)
			continue;
		wl_list_remove(&ring->strip[i].destroy.link);
		wlr_scene_node_destroy(&s->node);
	}
	wlr_addon_finish(addon);
	free(ring);
}

void wlr_scene_rect_set_clipped_region(struct wlr_scene_rect *r,
									   struct clipped_region region) {
	struct ring *ring = ring_from_node(&r->node);
	if (!ring) {
		if (wlr_box_empty(&region.area))
			return;
		ring = calloc(1, sizeof(*ring));
		if (!ring)
			return;
		ring->rect = r;
		memcpy(ring->color, r->color, sizeof(ring->color));
		for (int i = 0; i < RING_STRIPS; i++) {
			struct ring_strip *strip = &ring->strip[i];
			strip->rect =
				wlr_scene_rect_create(r->node.parent, 0, 0, ring->color);
			if (!strip->rect)
				continue;
			strip->destroy.notify = ring_strip_destroy;
			wl_signal_add(&strip->rect->node.events.destroy, &strip->destroy);
		}
		wlr_addon_init(&ring->addon, &r->node.addons, &r->node, &ring_impl);
	}
	ring->hole = region.area;
	ring_sync(ring);
}

bool scenefx_compat_rect_hole_contains(struct wlr_scene_rect *r, double x,
									   double y) {
	struct ring *ring = ring_from_node(&r->node);
	return ring && !wlr_box_empty(&ring->hole) &&
		   wlr_box_contains_point(&ring->hole, x, y);
}

void scenefx_compat_rect_set_color(struct wlr_scene_rect *r,
								   const float color[static 4]) {
	struct ring *ring = ring_from_node(&r->node);
	if (!ring) {
		wlr_scene_rect_set_color(r, color);
		return;
	}
	memcpy(ring->color, color, sizeof(ring->color));
	ring_sync(ring);
}

void scenefx_compat_rect_set_size(struct wlr_scene_rect *r, int w, int h) {
	wlr_scene_rect_set_size(r, w, h);
	struct ring *ring = ring_from_node(&r->node);
	if (ring)
		ring_sync(ring);
}

#define SYNC_AFTER(node)                                                       \
	do {                                                                       \
		struct ring *ring_ = ring_from_node(node);                             \
		if (ring_)                                                             \
			ring_sync(ring_);                                                  \
	} while (0)

void scenefx_compat_node_set_enabled(struct wlr_scene_node *n, bool enabled) {
	wlr_scene_node_set_enabled(n, enabled);
	SYNC_AFTER(n);
}

void scenefx_compat_node_set_position(struct wlr_scene_node *n, int x, int y) {
	wlr_scene_node_set_position(n, x, y);
	SYNC_AFTER(n);
}

void scenefx_compat_node_raise_to_top(struct wlr_scene_node *n) {
	wlr_scene_node_raise_to_top(n);
	SYNC_AFTER(n);
}

void scenefx_compat_node_lower_to_bottom(struct wlr_scene_node *n) {
	wlr_scene_node_lower_to_bottom(n);
	SYNC_AFTER(n);
}

void scenefx_compat_node_place_above(struct wlr_scene_node *n,
									 struct wlr_scene_node *sibling) {
	wlr_scene_node_place_above(n, sibling);
	SYNC_AFTER(n);
}

/* Below a ringed rect means below its strips too. The lowest strip is the
 * first one that exists: ring_sync stacks them 0..3 below the rect. */
void scenefx_compat_node_place_below(struct wlr_scene_node *n,
									 struct wlr_scene_node *sibling) {
	struct ring *ring = ring_from_node(sibling);
	if (ring) {
		for (int i = 0; i < RING_STRIPS; i++) {
			if (ring->strip[i].rect) {
				sibling = &ring->strip[i].rect->node;
				break;
			}
		}
	}
	if (n != sibling)
		wlr_scene_node_place_below(n, sibling);
	SYNC_AFTER(n);
}

void scenefx_compat_node_reparent(struct wlr_scene_node *n,
								  struct wlr_scene_tree *parent) {
	wlr_scene_node_reparent(n, parent);
	SYNC_AFTER(n);
}

#endif
