// desktop icons on the canvas, see include/mango/layout/canvas_desktop.h
// built with meson -Dcanvas_desktop=true only
#ifdef DRAGONFRUIT_CANVAS_DESKTOP

#include "mango/layout/canvas_desktop.h"
#include "mango/common/server.h"
#include "mango/input/pointer.h"
#include "mango/layout/canvas.h"
#include "mango/manage/layer.h"
#include "mango/manage/monitor.h"
#include <math.h>
#include <string.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_scene.h>

// a client that sets no size gets one icon cell
#define DESKTOP_DEFAULT_SIZE 96

static bool is_desktop(LayerSurface *l) {
	return l && l->layer_surface && l->layer_surface->namespace &&
		   l->layer_surface->current.layer ==
			   ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM &&
		   strcmp(l->layer_surface->namespace, CANVAS_DESKTOP_NAMESPACE) == 0;
}

static double zoom_of(Monitor *m) { return m && m->zoom > 0.0 ? m->zoom : 1.0; }

// the client draws at canvas size, the buffer is shown at that size times the
// zoom like a window
static void scale_buffer(struct wlr_scene_buffer *buffer, int sx, int sy,
						 void *data) {
	(void)sx, (void)sy;
	double z = *(double *)data;
	struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(buffer);
	if (!ss || !ss->surface)
		return;
	if (z == 1.0) {
		wlr_scene_buffer_set_dest_size(buffer, 0, 0);
		return;
	}
	int w = (int)ceil(ss->surface->current.width * z - 1e-6);
	int h = (int)ceil(ss->surface->current.height * z - 1e-6);
	if (w > 0 && h > 0)
		wlr_scene_buffer_set_dest_size(buffer, w, h);
}

// the canvas overview compresses the plane, an icon has no place in it
static bool visible(LayerSurface *l) {
	Monitor *m = l->mon;
	struct wlr_layer_surface_v1 *ls = l->layer_surface;
	return m && ls->surface->mapped && ls->surface->buffer &&
		   canvas_active(m) && !m->canvas_overview && !(m->ov_blend > 0.0);
}

static void place(LayerSurface *l) {
	Monitor *m = l->mon;
	struct wlr_layer_surface_v1 *ls = l->layer_surface;
	bool show = visible(l);
	wlr_scene_node_set_enabled(&l->scene->node, show);
	if (!show)
		return;
	double z = zoom_of(m);
	struct wlr_box box = {
		.x = m->m.x + (int32_t)lround((ls->current.margin.left - m->cam_x) * z),
		.y = m->m.y + (int32_t)lround((ls->current.margin.top - m->cam_y) * z),
		.width = (int32_t)ceil(ls->surface->current.width * z - 1e-6),
		.height = (int32_t)ceil(ls->surface->current.height * z - 1e-6),
	};
	wlr_scene_node_set_position(&l->scene->node, box.x, box.y);
	wlr_scene_node_for_each_buffer(&l->scene->node, scale_buffer, &z);
	// what the rest of the layer code reads as its place on screen
	l->geom = l->current = l->pending = l->animainit_geom = box;
	l->animation.current = box;
}

static void configure(LayerSurface *l) {
	struct wlr_layer_surface_v1 *ls = l->layer_surface;
	if (!ls->initialized)
		return;
	uint32_t w = ls->current.desired_width, h = ls->current.desired_height;
	if (!w)
		w = DESKTOP_DEFAULT_SIZE;
	if (!h)
		h = DESKTOP_DEFAULT_SIZE;
	// once per size, not every arrange
	if (ls->initial_commit || ls->current.actual_width != w ||
		ls->current.actual_height != h)
		wlr_layer_surface_v1_configure(ls, w, h);
}

bool canvas_desktop_arrange(LayerSurface *l) {
	if (!is_desktop(l))
		return false;
	configure(l);
	place(l);
	return true;
}

bool canvas_desktop_commit(LayerSurface *l) {
	if (!is_desktop(l))
		return false;
	struct wlr_layer_surface_v1 *ls = l->layer_surface;
	bool mapped_changed = l->mapped != ls->surface->mapped;
	l->mapped = ls->surface->mapped;
	if (ls->current.committed & WLR_LAYER_SURFACE_V1_STATE_DESIRED_SIZE)
		configure(l);
	place(l);
	if (mapped_changed)
		pointer_process_motion(0, NULL, 0, 0, 0, 0);
	return true;
}

void canvas_desktop_place_all(Monitor *m) {
	if (!m)
		return;
	LayerSurface *l;
	wl_list_for_each(l, &m->layers[ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM], link) {
		if (is_desktop(l) && !l->being_unmapped)
			place(l);
	}
}

void canvas_desktop_frame(LayerSurface *l) {
	if (!is_desktop(l) || !l->mapped || !l->scene->node.enabled)
		return;
	double z = zoom_of(l->mon);
	if (z != 1.0)
		wlr_scene_node_for_each_buffer(&l->scene->node, scale_buffer, &z);
}

bool canvas_desktop_is_icon(LayerSurface *l) { return is_desktop(l); }

double canvas_desktop_input_scale(struct wlr_surface *surface) {
	struct wlr_layer_surface_v1 *ls =
		surface ? wlr_layer_surface_v1_try_from_wlr_surface(surface) : NULL;
	LayerSurface *l = ls ? ls->data : NULL;
	return is_desktop(l) ? zoom_of(l->mon) : 1.0;
}

#endif
