// desktop icons on the canvas, see include/mango/layout/canvas_desktop.h
// built with meson -Dcanvas_desktop=true only
#ifdef DRAGONFRUIT_CANVAS_DESKTOP

#include "mango/layout/canvas_desktop.h"
#include "mango/common/server.h"
#include "mango/config/parse.h"
#include "mango/input/pointer.h"
#include "mango/layout/canvas.h"
#include "mango/manage/layer.h"
#include "mango/manage/monitor.h"
#include "mango/workspace_overview/workspace_overview.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_scene.h>

// a client that sets no size gets one icon cell
#define DESKTOP_DEFAULT_SIZE 96

#define NS_LEN (sizeof(CANVAS_DESKTOP_NAMESPACE) - 1)

// CANVAS_DESKTOP_NAMESPACE, or it with ":<id>"; runs for every layer each frame
static bool is_desktop(LayerSurface *l) {
	if (!l || !l->layer_surface || !l->layer_surface->namespace ||
		l->layer_surface->current.layer != ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM)
		return false;
	const char *ns = l->layer_surface->namespace;
	return strncmp(ns, CANVAS_DESKTOP_NAMESPACE, NS_LEN) == 0 &&
		   (ns[NS_LEN] == '\0' || ns[NS_LEN] == ':');
}

// the id after the colon, 0 for none
static uint32_t icon_id(LayerSurface *l) {
	const char *ns = l->layer_surface->namespace;
	return ns[NS_LEN] == ':' ? (uint32_t)strtoul(ns + NS_LEN + 1, NULL, 10) : 0;
}

static double zoom_of(Monitor *m) { return m && m->zoom > 0.0 ? m->zoom : 1.0; }

// the client draws at canvas size, the buffer is shown at that size times the
// zoom like a window
// the client draws at canvas size, the buffer is shown at that size times the
// zoom like a window, and faded while an overview takes the icons out
struct look {
	double z;
	float alpha;
};

static void scale_buffer(struct wlr_scene_buffer *buffer, int sx, int sy,
						 void *data) {
	(void)sx, (void)sy;
	const struct look *look = data;
	struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(buffer);
	if (!ss || !ss->surface)
		return;
	wlr_scene_buffer_set_opacity(buffer, look->alpha);
	if (look->z == 1.0) {
		wlr_scene_buffer_set_dest_size(buffer, 0, 0);
		return;
	}
	int w = (int)ceil(ss->surface->current.width * look->z - 1e-6);
	int h = (int)ceil(ss->surface->current.height * look->z - 1e-6);
	if (w > 0 && h > 0)
		wlr_scene_buffer_set_dest_size(buffer, w, h);
}

// how far an overview has taken the icons out, 0 to 1: the canvas overview
// compresses the plane and the workspace overview shows tags, the icons have
// no place in either, so they fade and shrink as either opens
static double exit_of(Monitor *m) {
	double e = fmax(m->ov_blend, workspace_overview_progress_on(m));
	if (m->canvas_overview && !(m->ov_blend > 0.0) && !config.animations)
		e = 1.0;
	return fmax(0.0, fmin(1.0, e));
}

#define EXIT_SCALE 0.3 // fully out, an icon is this much smaller

static bool visible(LayerSurface *l) {
	Monitor *m = l->mon;
	struct wlr_layer_surface_v1 *ls = l->layer_surface;
	return m && ls->surface->mapped && ls->surface->buffer &&
		   canvas_active(m) && exit_of(m) < 1.0;
}

static void place(LayerSurface *l) {
	Monitor *m = l->mon;
	struct wlr_layer_surface_v1 *ls = l->layer_surface;
	bool show = visible(l);
	wlr_scene_node_set_enabled(&l->scene->node, show);
	if (!show)
		return;
	double e = exit_of(m), s = 1.0 - EXIT_SCALE * e;
	struct look look = {zoom_of(m) * s, (float)(1.0 - e)};
	double z = zoom_of(m);
	double w = ls->surface->current.width, h = ls->surface->current.height;
	double left = ls->current.margin.left, top = ls->current.margin.top;
	double dx, dy; // a drag carrying it
	if (canvas_desktop_carry_offset(icon_id(l), l, &dx, &dy))
		left += dx, top += dy;
	// shrunk about its own centre
	double cx = m->m.x + (left + w / 2.0 - m->cam_x) * z;
	double cy = m->m.y + (top + h / 2.0 - m->cam_y) * z;
	struct wlr_box box = {
		.width = (int32_t)ceil(w * look.z - 1e-6),
		.height = (int32_t)ceil(h * look.z - 1e-6),
	};
	box.x = (int32_t)lround(cx - w * look.z / 2.0);
	box.y = (int32_t)lround(cy - h * look.z / 2.0);
	wlr_scene_node_set_position(&l->scene->node, box.x, box.y);
	wlr_scene_node_for_each_buffer(&l->scene->node, scale_buffer, &look);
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
	canvas_desktop_carry_committed(l);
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

// each output frame: a commit resets dest_size, and an overview's open and
// close move ov_blend or the workspace overview's progress without an arrange.
// every setter returns early when nothing changed, an idle frame costs nothing
void canvas_desktop_frame(LayerSurface *l) {
	if (!is_desktop(l) || !l->mapped || l->being_unmapped)
		return;
	place(l);
	// the scene sends frame callbacks only to what is on screen, so an icon
	// off screen held its redraw (a resize, a selection) until it scrolled
	// into view and showed one stale frame then. sends only what it asked for
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	wlr_surface_send_frame_done(l->layer_surface->surface, &now);
}

bool canvas_desktop_is_icon(LayerSurface *l) { return is_desktop(l); }

double canvas_desktop_input_scale(struct wlr_surface *surface) {
	struct wlr_layer_surface_v1 *ls =
		surface ? wlr_layer_surface_v1_try_from_wlr_surface(surface) : NULL;
	LayerSurface *l = ls ? ls->data : NULL;
	return is_desktop(l) ? zoom_of(l->mon) : 1.0;
}

#endif
