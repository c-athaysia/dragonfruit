// desktop icons on the canvas, see include/mango/layout/canvas_desktop.h
// built with meson -Dcanvas_desktop=true only
#ifdef DRAGONFRUIT_CANVAS_DESKTOP

#include "mango/layout/canvas_desktop.h"
#include "mango/animation/common.h"
#include "mango/common/scene_node.h"
#include "mango/common/server.h"
#include "mango/config/parse.h"
#include "mango/input/pointer.h"
#include "mango/layout/canvas.h"
#include "mango/manage/client.h"
#include "mango/manage/layer.h"
#include "mango/manage/monitor.h"
#include "mango/workspace_overview/workspace_overview.h"
#include <drm_fourcc.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wlr/render/allocator.h>
#include <wlr/render/drm_format_set.h>
#include <wlr/render/pass.h>
#include <wlr/render/wlr_renderer.h>
#include <wlr/render/wlr_texture.h>
#include <wlr/types/wlr_buffer.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/util/box.h>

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
// ---- animations ----
// icons leave (exit) and come back (enter) when an overview opens and closes,
// and glide to a new spot (move: a grid snap, a key move), with the
// canvas_desktop_animation_* durations and curves, the move animation's by
// default. a curve that overshoots goes past the end and back

static bool animating; // place() saw an animation still running

static int64_t now_ms(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

// how far along, eased, or -1 when it has ended
static double ease_at(int64_t start, uint32_t duration,
					  const AnimationCurve *curve, int64_t now) {
	if (!start || !config.animations)
		return -1;
	double t = (double)(now - start) / duration;
	if (t >= 1.0)
		return -1;
	animating = true;
	return animation_curve_ease(curve, fmax(t, 0.0));
}

// a monitor's icons in (0) or out (1)
struct exit_anim {
	const Monitor *m; // compared only
	bool out;
	double from;
	int64_t start;
};
static struct exit_anim *exits;
static int nexits;

static bool overview_open(Monitor *m) {
	return m->canvas_overview || (workspace_overview_is_active_on(m) &&
								  !workspace_overview_is_closing_on(m));
}

static double exit_value(struct exit_anim *a, int64_t now) {
	double to = a->out ? 1.0 : 0.0;
	double f =
		a->out
			? ease_at(a->start, config.canvas_desktop_animation_duration_exit,
					  &config.canvas_desktop_animation_curve_exit, now)
			: ease_at(a->start, config.canvas_desktop_animation_duration_enter,
					  &config.canvas_desktop_animation_curve_enter, now);
	if (f < 0) {
		a->start = 0;
		return to;
	}
	return a->from + (to - a->from) * f;
}

// how far the icons have left: 0 in, 1 out, past either with an overshoot
static double exit_of(Monitor *m) {
	struct exit_anim *a = NULL;
	for (int i = 0; i < nexits && !a; i++)
		if (exits[i].m == m)
			a = &exits[i];
	bool out = overview_open(m);
	if (!a) {
		struct exit_anim *grown = realloc(exits, (nexits + 1) * sizeof(*exits));
		if (!grown)
			return out ? 1.0 : 0.0;
		exits = grown;
		a = &exits[nexits++];
		*a = (struct exit_anim){m, out, out ? 1.0 : 0.0, 0};
	}
	int64_t now = now_ms();
	if (out != a->out) {
		// from where it is now, so an overview closed while opening turns
		// the icons around instead of jumping
		a->from = exit_value(a, now);
		a->out = out;
		a->start = now;
		animating = true;
	}
	return exit_value(a, now);
}

// an icon gliding to its spot, by id: its surfaces on every monitor share it
struct move_anim {
	uint32_t id;
	bool have;
	double tx, ty; // where it goes, canvas units
	double fx, fy; // where it went from
	int64_t start;
};
static struct move_anim *moves;
static int nmoves;

static struct move_anim *move_of(uint32_t id) {
	for (int i = 0; i < nmoves; i++)
		if (moves[i].id == id)
			return &moves[i];
	struct move_anim *grown = realloc(moves, (nmoves + 1) * sizeof(*moves));
	if (!grown)
		return NULL;
	moves = grown;
	moves[nmoves] = (struct move_anim){.id = id};
	return &moves[nmoves++];
}

// a new surface for an id is a new icon: nothing to glide from
static void move_forget(uint32_t id) {
	struct move_anim *a = id ? move_of(id) : NULL;
	if (a)
		a->have = false;
}

static void move_value(struct move_anim *a, int64_t now, double *x, double *y) {
	double f = ease_at(a->start, config.canvas_desktop_animation_duration_move,
					   &config.canvas_desktop_animation_curve_move, now);
	if (f < 0) {
		a->start = 0;
		*x = a->tx, *y = a->ty;
		return;
	}
	*x = a->fx + (a->tx - a->fx) * f;
	*y = a->fy + (a->ty - a->fy) * f;
}

// where an icon whose spot is x, y is drawn now. a drag carries it exactly,
// a new spot starts a glide from where it is drawn
static void move_to(uint32_t id, Monitor *m, bool carried, double *x,
					double *y) {
	struct move_anim *a = id ? move_of(id) : NULL;
	if (!a)
		return;
	int64_t now = now_ms();
	if (carried || !a->have) {
		*a = (struct move_anim){id, true, *x, *y, *x, *y, 0};
		return;
	}
	if (fabs(*x - a->tx) > 0.5 || fabs(*y - a->ty) > 0.5) {
		double cx, cy;
		move_value(a, now, &cx, &cy);
		a->fx = cx, a->fy = cy;
		a->tx = *x, a->ty = *y;
		a->start = config.animations ? now : 0;
		if (m && m->wlr_output->enabled)
			wlr_output_schedule_frame(m->wlr_output);
	}
	move_value(a, now, x, y);
}

#define EXIT_SCALE 0.3 // fully out, an icon is this much smaller

// fully out, alpha is 0: past 1 with an overshoot it stays hidden
static bool visible(LayerSurface *l) {
	Monitor *m = l->mon;
	struct wlr_layer_surface_v1 *ls = l->layer_surface;
	return m && ls->surface->mapped && ls->surface->buffer &&
		   canvas_active(m) && exit_of(m) < 1.0;
}

// ---- dragged icons are over everything ----
// while a drag carries them they live in a tree in the overlay layer, which
// takes no input: the pointer sees what is under them
static struct wlr_scene_tree *lift;

static struct wlr_scene_tree *lift_tree(void) {
	if (!lift) {
		lift = wlr_scene_tree_create(server.layers[LyrOverlay]);
		MangoSceneNode *data =
			lift ? mango_scene_node_set(&lift->node, LayerShell, NULL) : NULL;
		if (data)
			data->ignore_hit = true;
	}
	return lift ? lift : server.layers[LyrOverlay];
}

// ---- a drag's icons as one buffer ----
// drawing 60 icons is 60 quads a frame. while a drag carries them they do not
// change, so the ones on screen are drawn once into one buffer per monitor,
// which moves instead. icons off screen at the start stay themselves, the
// scene skips them until they come into view
struct group {
	Monitor *m;
	struct wlr_scene_buffer *node;
	double cx, cy, cw, ch;	// the buffer on the plane without the drag's shift
	double z;				// the zoom it was drawn at
	LayerSurface **members; // compared, never read: one may go mid drag
	int n;
};
static struct group *groups;
static int ngroups;

static bool in_group(LayerSurface *l, struct group **g) {
	for (int i = 0; i < ngroups; i++)
		for (int j = 0; j < groups[i].n; j++)
			if (groups[i].members[j] == l) {
				if (g)
					*g = &groups[i];
				return true;
			}
	return false;
}

static const struct wlr_drm_format *group_format(void) {
	const struct wlr_drm_format_set *formats = wlr_renderer_get_texture_formats(
		server.renderer, server.allocator->buffer_caps);
	static const uint32_t want[] = {DRM_FORMAT_ARGB8888, DRM_FORMAT_ABGR8888};
	for (size_t i = 0; formats && i < sizeof(want) / sizeof(want[0]); i++) {
		const struct wlr_drm_format *f =
			wlr_drm_format_set_get(formats, want[i]);
		if (f)
			return f;
	}
	return NULL;
}

// the texture of what a surface shows now
static struct wlr_texture *surface_texture(struct wlr_scene_buffer *b,
										   bool *owned) {
	*owned = false;
	struct wlr_client_buffer *cb =
		b->buffer ? wlr_client_buffer_get(b->buffer) : NULL;
	if (cb && cb->texture)
		return cb->texture;
	if (b->WLR_PRIVATE.texture)
		return b->WLR_PRIVATE.texture;
	if (!b->buffer)
		return NULL;
	*owned = true;
	return wlr_texture_from_buffer(server.renderer, b->buffer);
}

struct group_draw {
	struct wlr_render_pass *pass;
	int ox, oy; // the buffer's top left in the layout
};

static void group_draw_buffer(struct wlr_scene_buffer *b, int sx, int sy,
							  void *data) {
	struct group_draw *d = data;
	bool owned;
	struct wlr_texture *t = surface_texture(b, &owned);
	if (!t)
		return;
	int w = b->dst_width > 0 ? b->dst_width : t->width;
	int h = b->dst_height > 0 ? b->dst_height : t->height;
	wlr_render_pass_add_texture(
		d->pass, &(struct wlr_render_texture_options){
					 .texture = t,
					 .dst_box = {sx - d->ox, sy - d->oy, w, h},
					 .alpha = &b->opacity,
					 .filter_mode = WLR_SCALE_FILTER_BILINEAR,
					 .blend_mode = WLR_RENDER_BLEND_MODE_PREMULTIPLIED,
				 });
	if (owned)
		wlr_texture_destroy(t);
}

static void group_make(Monitor *m) {
	struct group g = {.m = m, .z = zoom_of(m)};
	struct wlr_box box = {0};
	LayerSurface *l;
	wl_list_for_each(l, &m->layers[ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM], link) {
		double dx, dy;
		struct wlr_box on;
		if (!is_desktop(l) || !l->mapped || !l->scene->node.enabled ||
			!canvas_desktop_carry_offset(icon_id(l), l, &dx, &dy) ||
			!wlr_box_intersection(&on, &l->geom, &m->m))
			continue;
		LayerSurface **grown = realloc(g.members, (g.n + 1) * sizeof(*grown));
		if (!grown)
			break;
		g.members = grown;
		g.members[g.n++] = l;
		if (g.n == 1) {
			box = l->geom;
		} else { // grows to hold it
			int x2 = MAX(box.x + box.width, l->geom.x + l->geom.width);
			int y2 = MAX(box.y + box.height, l->geom.y + l->geom.height);
			box.x = MIN(box.x, l->geom.x), box.y = MIN(box.y, l->geom.y);
			box.width = x2 - box.x, box.height = y2 - box.y;
		}
	}
	struct wlr_box clipped;
	if (g.n < 2 || !wlr_box_intersection(&clipped, &box, &m->m)) {
		free(g.members); // one icon is one quad already
		return;
	}
	const struct wlr_drm_format *format = group_format();
	struct wlr_buffer *buf =
		format ? wlr_allocator_create_buffer(server.allocator, clipped.width,
											 clipped.height, format)
			   : NULL;
	struct wlr_render_pass *pass =
		buf ? wlr_renderer_begin_buffer_pass(server.renderer, buf, NULL) : NULL;
	if (!pass) {
		if (buf)
			wlr_buffer_drop(buf);
		free(g.members);
		return;
	}
	wlr_render_pass_add_rect(pass,
							 &(struct wlr_render_rect_options){
								 .box = {0, 0, clipped.width, clipped.height},
								 .color = {0, 0, 0, 0},
								 .blend_mode = WLR_RENDER_BLEND_MODE_NONE,
							 });
	struct group_draw d = {pass, clipped.x, clipped.y};
	for (int i = 0; i < g.n; i++) {
		wlr_scene_node_for_each_buffer(&g.members[i]->scene->node,
									   group_draw_buffer, &d);
	}
	if (!wlr_render_pass_submit(pass)) {
		wlr_buffer_drop(buf);
		free(g.members);
		return;
	}
	g.node = wlr_scene_buffer_create(lift_tree(), buf);
	wlr_buffer_drop(buf); // the node holds it
	if (!g.node) {
		free(g.members);
		return;
	}
	wlr_scene_node_raise_to_top(&g.node->node); // above the icons left behind
	if (getenv("DRAGONFRUIT_DEBUG_GROUP"))
		fprintf(stderr, "desktop group: %d icons in %dx%d on %s\n", g.n,
				clipped.width, clipped.height, m->wlr_output->name);
	double dx = 0, dy = 0;
	canvas_desktop_carry_offset(icon_id(g.members[0]), g.members[0], &dx, &dy);
	g.cx = (clipped.x - m->m.x) / g.z + m->cam_x - dx;
	g.cy = (clipped.y - m->m.y) / g.z + m->cam_y - dy;
	g.cw = clipped.width / g.z, g.ch = clipped.height / g.z;
	struct group *grown = realloc(groups, (ngroups + 1) * sizeof(*groups));
	if (!grown) {
		wlr_scene_node_destroy(&g.node->node);
		free(g.members);
		return;
	}
	groups = grown;
	groups[ngroups++] = g;
}

static void group_place(struct group *g) {
	Monitor *m = g->m;
	double dx = 0, dy = 0;
	if (g->n)
		canvas_desktop_carry_offset(icon_id(g->members[0]), g->members[0], &dx,
									&dy);
	bool show = canvas_active(m) && exit_of(m) <= 0.0;
	wlr_scene_node_set_enabled(&g->node->node, show);
	if (!show)
		return;
	double z = zoom_of(m);
	wlr_scene_node_set_position(
		&g->node->node, m->m.x + (int32_t)lround((g->cx + dx - m->cam_x) * z),
		m->m.y + (int32_t)lround((g->cy + dy - m->cam_y) * z));
	if (z == g->z)
		wlr_scene_buffer_set_dest_size(g->node, 0, 0);
	else
		wlr_scene_buffer_set_dest_size(g->node, (int)ceil(g->cw * z - 1e-6),
									   (int)ceil(g->ch * z - 1e-6));
}

void canvas_desktop_group_begin(void) {
	canvas_desktop_group_end();
	Monitor *m;
	wl_list_for_each(m, &server.monitors, link) {
		if (m->wlr_output->enabled && canvas_active(m))
			group_make(m);
	}
	for (int i = 0; i < ngroups; i++) {
		for (int j = 0; j < groups[i].n; j++)
			wlr_scene_node_set_enabled(&groups[i].members[j]->scene->node,
									   false);
		group_place(&groups[i]);
	}
}

void canvas_desktop_group_end(void) {
	for (int i = 0; i < ngroups; i++) {
		wlr_scene_node_destroy(&groups[i].node->node);
		free(groups[i].members);
	}
	free(groups);
	groups = NULL;
	ngroups = 0;
}

static void place(LayerSurface *l) {
	Monitor *m = l->mon;
	struct wlr_layer_surface_v1 *ls = l->layer_surface;
	double left = ls->current.margin.left, top = ls->current.margin.top;
	double dx, dy; // a drag carrying it
	bool carried = canvas_desktop_carry_offset(icon_id(l), l, &dx, &dy);
	if (carried)
		left += dx, top += dy;
	struct wlr_scene_tree *parent =
		carried ? lift_tree() : server.layers[LyrBottom];
	if (l->scene->node.parent != parent)
		wlr_scene_node_reparent(&l->scene->node, parent);
	// also while it is in a drag's group, so the drop glides from there
	move_to(icon_id(l), m, carried, &left, &top);
	struct group *g;
	if (ngroups && in_group(l, &g)) {
		wlr_scene_node_set_enabled(&l->scene->node, false);
		group_place(g);
		return;
	}
	bool show = visible(l);
	wlr_scene_node_set_enabled(&l->scene->node, show);
	if (!show)
		return;
	double e = exit_of(m), s = 1.0 - EXIT_SCALE * e;
	struct look look = {zoom_of(m) * s, (float)fmax(0.0, fmin(1.0, 1.0 - e))};
	double z = zoom_of(m);
	double w = ls->surface->current.width, h = ls->surface->current.height;
	// shrunk (or with an overshoot, grown) about its own centre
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
	if (mapped_changed)
		move_forget(icon_id(l));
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
bool canvas_desktop_frame(LayerSurface *l) {
	if (!is_desktop(l) || !l->mapped || l->being_unmapped)
		return false;
	animating = false;
	place(l);
	// the scene sends frame callbacks only to what is on screen, so an icon
	// off screen held its redraw (a resize, a selection) until it scrolled
	// into view and showed one stale frame then. sends only what it asked for
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	wlr_surface_send_frame_done(l->layer_surface->surface, &now);
	return animating; // another frame for it
}

bool canvas_desktop_is_icon(LayerSurface *l) { return is_desktop(l); }

double canvas_desktop_input_scale(struct wlr_surface *surface) {
	struct wlr_layer_surface_v1 *ls =
		surface ? wlr_layer_surface_v1_try_from_wlr_surface(surface) : NULL;
	LayerSurface *l = ls ? ls->data : NULL;
	return is_desktop(l) ? zoom_of(l->mon) : 1.0;
}

#endif
