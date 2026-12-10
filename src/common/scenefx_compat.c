/*
 * The holed-rect border for builds without scenefx (meson -Dscenefx=disabled).
 * See include/mango/common/scenefx_compat.h. With scenefx this file is empty.
 */
#define SCENEFX_COMPAT_IMPL
#include "mango/common/scenefx_compat.h"

#ifndef MANGO_SCENEFX

#include <stdlib.h>
#include <string.h>
#include <wlr/util/addon.h>

enum { HOLLOW_TOP, HOLLOW_BOTTOM, HOLLOW_LEFT, HOLLOW_RIGHT, HOLLOW_STRIPS };

struct hollow_strip {
	struct wlr_scene_rect *rect; /* NULL once destroyed */
	struct wl_listener destroy;
};

struct hollow {
	struct wlr_addon addon;
	struct wlr_scene_rect *rect;
	struct hollow_strip strip[HOLLOW_STRIPS];
	struct wlr_box hole; /* rect-local; empty draws the rect solid */
	float color[4];		 /* the color the caller set */
};

static void hollow_addon_destroy(struct wlr_addon *addon);

static const struct wlr_addon_interface hollow_impl = {
	.name = "dragonfruit_hollow",
	.destroy = hollow_addon_destroy,
};

static struct hollow *hollow_from_node(struct wlr_scene_node *node) {
	if (!node || node->type != WLR_SCENE_NODE_RECT)
		return NULL;
	struct wlr_addon *addon = wlr_addon_find(&node->addons, node, &hollow_impl);
	return addon ? wl_container_of(addon, (struct hollow *)NULL, addon) : NULL;
}

static void hollow_strip_destroy(struct wl_listener *listener, void *data) {
	struct hollow_strip *strip = wl_container_of(listener, strip, destroy);
	wl_list_remove(&strip->destroy.link);
	strip->rect = NULL;
}

/*
 * The strips sit directly below the rect in the same parent. A parent tree
 * destroys its children in list order, so the strips go before the rect and
 * are already gone (pointers cleared) when the rect's addon runs.
 */
static void hollow_sync(struct hollow *hollow) {
	struct wlr_scene_rect *r = hollow->rect;
	struct wlr_box full = {0, 0, r->width, r->height};
	struct wlr_box h;
	bool holed = wlr_box_intersection(&h, &hollow->hole, &full);
	static const float clear[4] = {0, 0, 0, 0};

	wlr_scene_rect_set_color(r, holed ? clear : hollow->color);

	struct wlr_box box[HOLLOW_STRIPS] = {
		[HOLLOW_TOP] = {0, 0, full.width, h.y},
		[HOLLOW_BOTTOM] = {0, h.y + h.height, full.width,
						   full.height - h.y - h.height},
		[HOLLOW_LEFT] = {0, h.y, h.x, h.height},
		[HOLLOW_RIGHT] = {h.x + h.width, h.y, full.width - h.x - h.width,
						  h.height},
	};

	// a fixed chain below the rect, strip 0 lowest, so a sync that changes
	// nothing moves nothing. placing each strip right below the rect reordered
	// all four every sync, and each move recomputes the whole scene
	struct wlr_scene_node *above = &r->node;
	for (int i = HOLLOW_STRIPS - 1; i >= 0; i--) {
		struct wlr_scene_rect *s = hollow->strip[i].rect;
		if (!s)
			continue;
		if (s->node.parent != r->node.parent)
			wlr_scene_node_reparent(&s->node, r->node.parent);
		wlr_scene_node_place_below(&s->node, above);
		above = &s->node;
		bool on = holed && r->node.enabled && !wlr_box_empty(&box[i]);
		wlr_scene_node_set_enabled(&s->node, on);
		if (!on)
			continue;
		wlr_scene_node_set_position(&s->node, r->node.x + box[i].x,
									r->node.y + box[i].y);
		wlr_scene_rect_set_size(s, box[i].width, box[i].height);
		wlr_scene_rect_set_color(s, hollow->color);
	}
}

static void hollow_addon_destroy(struct wlr_addon *addon) {
	struct hollow *hollow = wl_container_of(addon, hollow, addon);
	for (int i = 0; i < HOLLOW_STRIPS; i++) {
		struct wlr_scene_rect *s = hollow->strip[i].rect;
		if (!s)
			continue;
		wl_list_remove(&hollow->strip[i].destroy.link);
		wlr_scene_node_destroy(&s->node);
	}
	wlr_addon_finish(addon);
	free(hollow);
}

void wlr_scene_rect_set_clipped_region(struct wlr_scene_rect *r,
									   struct clipped_region region) {
	struct hollow *hollow = hollow_from_node(&r->node);
	if (!hollow) {
		if (wlr_box_empty(&region.area))
			return;
		hollow = calloc(1, sizeof(*hollow));
		if (!hollow)
			return;
		hollow->rect = r;
		memcpy(hollow->color, r->color, sizeof(hollow->color));
		for (int i = 0; i < HOLLOW_STRIPS; i++) {
			struct hollow_strip *strip = &hollow->strip[i];
			strip->rect =
				wlr_scene_rect_create(r->node.parent, 0, 0, hollow->color);
			if (!strip->rect)
				continue;
			strip->destroy.notify = hollow_strip_destroy;
			wl_signal_add(&strip->rect->node.events.destroy, &strip->destroy);
		}
		wlr_addon_init(&hollow->addon, &r->node.addons, &r->node, &hollow_impl);
	}
	hollow->hole = region.area;
	hollow_sync(hollow);
}

bool scenefx_compat_rect_hole_contains(struct wlr_scene_rect *r, double x,
									   double y) {
	struct hollow *hollow = hollow_from_node(&r->node);
	return hollow && !wlr_box_empty(&hollow->hole) &&
		   wlr_box_contains_point(&hollow->hole, x, y);
}

void scenefx_compat_rect_set_color(struct wlr_scene_rect *r,
								   const float color[static 4]) {
	struct hollow *hollow = hollow_from_node(&r->node);
	if (!hollow) {
		wlr_scene_rect_set_color(r, color);
		return;
	}
	memcpy(hollow->color, color, sizeof(hollow->color));
	hollow_sync(hollow);
}

void scenefx_compat_rect_set_size(struct wlr_scene_rect *r, int w, int h) {
	wlr_scene_rect_set_size(r, w, h);
	struct hollow *hollow = hollow_from_node(&r->node);
	if (hollow)
		hollow_sync(hollow);
}

#define SYNC_AFTER(node)                                                       \
	do {                                                                       \
		struct hollow *hollow_ = hollow_from_node(node);                       \
		if (hollow_)                                                           \
			hollow_sync(hollow_);                                              \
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

/* Below a bordered rect means below its strips too. The lowest strip is the
 * first one that exists: hollow_sync stacks them 0..3 below the rect. */
void scenefx_compat_node_place_below(struct wlr_scene_node *n,
									 struct wlr_scene_node *sibling) {
	struct hollow *hollow = hollow_from_node(sibling);
	if (hollow) {
		for (int i = 0; i < HOLLOW_STRIPS; i++) {
			if (hollow->strip[i].rect) {
				sibling = &hollow->strip[i].rect->node;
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
