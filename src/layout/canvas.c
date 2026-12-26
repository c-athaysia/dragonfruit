#include "mango/script/wren.h"
#include "mango/layout/canvas.h"
#include "mango/animation/client.h"
#include "mango/animation/common.h"
#include "mango/common/log.h"
#include "mango/common/server.h"
#include "mango/common/types.h"
#include "mango/common/util.h"
#include "mango/draw/borders.h"
#include "mango/ext-protocol/xdg-activation.h"
#include "mango/input/keyboard.h"
#include "mango/input/pointer.h"
#include "mango/input/seat.h"
#include "mango/ipc/ipc.h"
#include "mango/layout/arrange.h"
#include "mango/layout/canvas_desktop.h"
#include "mango/layout/canvas_pack.h"
#include "mango/layout/canvas_precompute.h"
#include "mango/layout/layout.h"
#include "mango/manage/client.h"
#include "mango/manage/drag_drop.h"
#include "mango/manage/layer.h"
#include "mango/manage/misc.h"
#include "mango/manage/monitor.h"
#include "mango/switcher/switcher.h"
#include "mango/workspace_overview/workspace_overview.h"
#include <errno.h>
#include <linux/input-event-codes.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_scene.h>
#include <wlr/types/wlr_subcompositor.h>
#include <wlr/types/wlr_xcursor_manager.h>
#include <wlr/types/wlr_xdg_shell.h>
#include <wordexp.h>

// true while the camera drives the layout
// windows follow it stiffly with no animation
static bool camera_rigid;
static bool canvas_overview_fit(Monitor *m);
static void canvas_layout_pos(Monitor *m, Client *c, double *x, double *y);

// moves camera and zoom anchor together
// leave the anchor behind and the next zoom tick yanks the view back
static void canvas_shift(Monitor *m, double dx, double dy) {
	m->cam_x += dx;
	m->cam_y += dy;
	m->zoom_anchor_cx += dx;
	m->zoom_anchor_cy += dy;
	m->anchor_from_cx += dx;
	m->anchor_from_cy += dy;
}

bool canvas_active(Monitor *m) {
	if (!m || !m->pertag)
		return false;
	const Layout *lt = m->pertag->ltidxs[get_mon_curtag(m)];
	return lt && lt->id == CANVAS;
}

// gap between two windows same as tile() uses
// gappih side by side gappiv stacked and zero when gaps are off
// snap and placement use it so it looks tiled
static double canvas_gap_h(Monitor *m) {
	return server.enable_gaps && m ? (double)m->gappih : 0.0;
}

static double canvas_gap_v(Monitor *m) {
	return server.enable_gaps && m ? (double)m->gappiv : 0.0;
}

// view is the usable area m->w but the camera maps to the monitor origin m->m
// any middle of the view goes through these two or a top bar puts it too high
// anchor c* is the canvas point at this middle
static double view_off_x(Monitor *m) {
	return (double)(m->w.x - m->m.x) + (double)m->w.width / 2.0;
}

static double view_off_y(Monitor *m) {
	return (double)(m->w.y - m->m.y) + (double)m->w.height / 2.0;
}

void canvas_view_centre(Monitor *m, double *cx, double *cy) {
	*cx = m->cam_x + view_off_x(m) / m->zoom;
	*cy = m->cam_y + view_off_y(m) / m->zoom;
}

// camera position that puts canvas point cx cy in the middle of the view
static void canvas_cam_for_centre(Monitor *m, double cx, double cy,
								  double zoom) {
	m->cam_x = cx - view_off_x(m) / zoom;
	m->cam_y = cy - view_off_y(m) / zoom;
}

// usable area in canvas units
void canvas_viewport(Monitor *m, double *x, double *y, double *w, double *h) {
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	*x = m->cam_x + (double)(m->w.x - m->m.x) / z;
	*y = m->cam_y + (double)(m->w.y - m->m.y) / z;
	*w = (double)m->w.width / z;
	*h = (double)m->w.height / z;
}

// visible windows for cascade placement and precompute
// ids and canvas boxes minus exclude
int canvas_cluster(Monitor *m, Client *exclude, Client **ids, pack_rect *r) {
	int n = 0;
	Client *c = NULL;
	wl_list_for_each(c, &server.clients, link) {
		if (c == exclude || !VISIBLEON(c, m) || !ISFAKETILED(c) ||
			!c->canvas_placed || c->canvas_dragspawn_hold || c->isminimized ||
			c->iskilling || n >= 64)
			continue;
		ids[n] = c;
		r[n] = (pack_rect){c->canvas_geom.x, c->canvas_geom.y,
						   c->canvas_geom.width, c->canvas_geom.height};
		n++;
	}
	return n;
}

// biggest empty gap that still links two windows into one cluster
// with snap its just the tiling gap plus a hair for float noise
double canvas_cluster_reach(Monitor *m) {
	if (config.canvas_cluster_snap)
		return fmax(canvas_gap_h(m), canvas_gap_v(m)) + 1.0;
	return config.canvas_cluster_distance;
}

// labels each window with a cluster number
// big enough groups get 0 to count-1 and small groups are loose and get -1
// returns cluster count
// cascade overview and precompute all use this so they agree
int canvas_cluster_labels(Monitor *m, const pack_rect *r, int n, int *label) {
	int raw[64], size[64] = {0};
	int ng = pack_clusters(r, n, canvas_cluster_reach(m), raw);
	for (int i = 0; i < n; i++)
		size[raw[i]]++;
	int map[64], count = 0;
	for (int g = 0; g < ng; g++)
		map[g] = size[g] >= config.canvas_cluster_min_size ? count++ : -1;
	for (int i = 0; i < n; i++)
		label[i] = map[raw[i]];
	return count;
}

// on the plane means placed and not floating
// a floating window keeps its old canvas_geom but isnt drawn there
// so dont navigate to it or avoid it. Nor to a window_rule canvas_dragspawn
// window that waits hidden for its box: placement avoided it, so the next
// window opened beside an empty spot, off toward the top left
bool canvas_on_plane(Client *c) {
	return c && c->canvas_placed && ISFAKETILED(c) &&
		   !c->canvas_dragspawn_hold;
}

// auto-recent remembers the window you work in
// a focus right after placement is the auto focus on map not a choice so skip
// it else a burst of new windows clusters around the wrong one
void canvas_note_focus(Client *c) {
	if (!c || !c->mon || !canvas_on_plane(c) ||
		get_now_in_ms() - c->canvas_seeded_ms < 300)
		return;
	c->mon->canvas_work_anchor = c;
}

// true if a canvas rect overlaps any placed client on m
static bool canvas_spot_free(Monitor *m, Client *skip, double x, double y,
							 double w, double h) {
	// free means at least a tiling gap from everything
	// half a unit less so a spot exactly one gap away isnt touching
	const double pad_h = canvas_gap_h(m) - 0.5, pad_v = canvas_gap_v(m) - 0.5;
	Client *o = NULL;
	wl_list_for_each(o, &server.clients, link) {
		// not gated on VISIBLEON on purpose
		// a client being seeded has no tags yet so every window looked
		// invisible and new windows piled on one spot
		if (o == skip || o->mon != m || !canvas_on_plane(o))
			continue;
		if (x < o->canvas_geom.x + o->canvas_geom.width + pad_h &&
			o->canvas_geom.x < x + w + pad_h &&
			y < o->canvas_geom.y + o->canvas_geom.height + pad_v &&
			o->canvas_geom.y < y + h + pad_v)
			return false;
	}
	return true;
}

static bool canvas_dragspawn_take(Client *c, Monitor *m);
static void dragspawn_hold(Client *c, Monitor *m);
static const char *dragspawn_cursor_name(void);
static void canvas_clamp_size(Client *c, double *w, double *h);

// above 1 is canvas units, up to 1 is a share of the usable screen at 100%.
// unset is half of what is in view, which grows as you zoom out
static double canvas_spawn_axis(double set, double screen, double z) {
	double v = set > 1.0 ? set : set > 0.0 ? set * screen : screen / z / 2.0;
	return fmax((double)(int32_t)v, 1.0);
}

void canvas_spawn_size(Client *c, Monitor *m, double *w, double *h) {
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	// a window_rule beats the global keys, each axis on its own
	double sw = c && c->canvas_rule_width > 0.0f ? c->canvas_rule_width
												 : config.canvas_spawn_width;
	double sh = c && c->canvas_rule_height > 0.0f ? c->canvas_rule_height
												  : config.canvas_spawn_height;
	*w = canvas_spawn_axis(sw, m->w.width, z);
	*h = canvas_spawn_axis(sh, m->w.height, z);
	// a chosen size the app refuses would leave canvas_resize_pending waiting
	if (c && (sw > 0.0 || sh > 0.0))
		canvas_clamp_size(c, w, h);
}

void canvas_seed_client(Client *c, Monitor *m) {
	if (!c || !m)
		return;
	if (canvas_dragspawn_take(c, m))
		return;
	dragspawn_hold(c, m);

	// size for a new window
	// placeholder c->geom is the whole screen so it cant come from there
	// clients that need their own size float and arent laid out here
	double dw, dh;
	canvas_spawn_size(c, m, &dw, &dh);
	int32_t w = (int32_t)dw, h = (int32_t)dh;
	// client still has the old size so canvas() must not learn from it until it
	// catches up
	c->canvas_resize_pending = true;

	// centred in the view in canvas units, or on the pointer for the cursor
	// placement while it is on this monitor
	int mode = config.canvas_placement;
	double cx, cy;
	canvas_view_centre(m, &cx, &cy);
	if ((mode == CANVAS_PLACE_SEMIAUTO_CURSOR || mode == CANVAS_PLACE_CURSOR) &&
		m->zoom > 0.0 &&
		wlr_box_contains_point(&m->m, server.cursor->x, server.cursor->y)) {
		cx = m->cam_x + (server.cursor->x - m->m.x) / m->zoom;
		cy = m->cam_y + (server.cursor->y - m->m.y) / m->zoom;
	}
	cx -= w / 2.0;
	cy -= h / 2.0;

	c->canvas_geom.width = w;
	c->canvas_geom.height = h;
	c->canvas_placed = true;
	c->canvas_seeded_ms = get_now_in_ms();

	// auto modes put the window where the cluster outline grows least see
	// canvas_pack.c focused is on the focused one and recent on the one you
	// were working in and compact on any with a one step lookahead usually
	// precomputed and no free border means best spot by any window then the
	// spiral below
	if (mode == CANVAS_PLACE_FOCUSED || mode == CANVAS_PLACE_RECENT ||
		mode == CANVAS_PLACE_COMPACT) {
		Client *anchor =
			m->sel && m->sel != c && canvas_on_plane(m->sel) ? m->sel : NULL;
		if (mode == CANVAS_PLACE_RECENT) {
			Client *w0 = m->canvas_work_anchor, *o = NULL;
			bool alive = false;
			wl_list_for_each(o, &server.clients, link) alive |= o == w0;
			if (alive && w0 != c && canvas_on_plane(w0) && VISIBLEON(w0, m))
				anchor = w0;
			else
				m->canvas_work_anchor = anchor; // this bursts base
		}
		double px, py;
		if (anchor && canvas_precompute_spot(m, c, anchor, w, h, &px, &py)) {
			mango_error(true, WLR_DEBUG, "canvas: placement from precompute");
			c->canvas_geom.x = px;
			c->canvas_geom.y = py;
			return;
		}
		Client *ids[64];
		pack_rect r[65];
		int n = canvas_cluster(m, c, ids, r);
		double gh = canvas_gap_h(m), gv = canvas_gap_v(m);
		int a = 0;
		while (anchor && a < n && ids[a] != anchor)
			a++;
		bool found = false;
		if (mode == CANVAS_PLACE_COMPACT) {
			double fx, fy;
			canvas_view_centre(m, &fx, &fy);
			if (anchor && a < n)
				fx = r[a].x + r[a].w / 2, fy = r[a].y + r[a].h / 2;
			found = pack_place_compact(r, n, w, h, gh, gv, fx, fy, &px, &py);
		} else if (anchor && a < n) {
			found = pack_place_adjacent(r, n, a, w, h, gh, gv, &px, &py);
		}
		// anchor border is full so best spot beside any window
		if (!found && n > 0 && anchor && a < n)
			found = pack_place_cluster(r, n, w, h, gh, gv, r[a].x + r[a].w / 2,
									   r[a].y + r[a].h / 2, &px, &py);
		if (found) {
			mango_error(true, WLR_DEBUG,
						"canvas: placement from a live search");
			c->canvas_geom.x = px;
			c->canvas_geom.y = py;
			return;
		}
	}

	if (mode == CANVAS_PLACE_CENTER || mode == CANVAS_PLACE_CURSOR) {
		c->canvas_geom.x = cx;
		c->canvas_geom.y = cy;
		return;
	}

	// the semiauto modes try that point then spiral out in steps of window
	// size. step must scale with the window, a fixed 48px nudge is smaller
	// than any window so it all piled on the fallback
	double sx = w + canvas_gap_h(m), sy = h + canvas_gap_v(m);
	for (int ring = 0; ring < 6; ring++) {
		for (int dy = -ring; dy <= ring; dy++) {
			for (int dx = -ring; dx <= ring; dx++) {
				// only the ring edge the inside was covered by a smaller ring
				if (ring > 0 && abs(dx) != ring && abs(dy) != ring)
					continue;
				double x = cx + dx * sx, y = cy + dy * sy;
				if (canvas_spot_free(m, c, x, y, w, h)) {
					c->canvas_geom.x = x;
					c->canvas_geom.y = y;
					return;
				}
			}
		}
	}
	c->canvas_geom.x = cx;
	c->canvas_geom.y = cy;
}

// canvas_cascade packs every visible window into a tidy group around the view
// middle biggest first sizes kept no layout to fall back on here so this is the
// tidy up
int32_t canvas_cascade(const Arg *arg) {
	(void)arg;
	Monitor *m = server.selected_monitor;
	if (!m || !canvas_active(m))
		return 0;

	// repack into the cluster with the smallest outline sizes kept see
	// canvas_pack.c usually already computed by the precompute worker so the
	// key just applies it
	Client *all[64], *list[64];
	pack_rect ra[64], r[64];
	int na = canvas_cluster(m, NULL, all, ra);
	if (na == 0)
		return 0;

	// scope is the focused windows cluster
	// but everything when theres nothing to tell apart
	// scope=all or one cluster or none or every window alone or focused one is
	// loose no focused window means the one nearest the view middle stands in
	int lab[64], n = 0;
	double vcx, vcy;
	canvas_view_centre(m, &vcx, &vcy);
	int nc = canvas_cluster_labels(m, ra, na, lab);
	int focus = -1;
	for (int i = 0; i < na; i++)
		if (all[i] == m->sel)
			focus = i;
	if (focus < 0) {
		double cx = vcx, cy = vcy, bd = INFINITY;
		for (int i = 0; i < na; i++) {
			double dx = ra[i].x + ra[i].w / 2 - cx;
			double dy = ra[i].y + ra[i].h / 2 - cy;
			if (dx * dx + dy * dy < bd)
				bd = dx * dx + dy * dy, focus = i;
		}
	}
	bool everything = config.canvas_cascade_scope == CANVAS_SCOPE_ALL ||
					  nc <= 1 || nc == na || lab[focus] < 0;
	int lead = 0; // the focused window in list
	for (int i = 0; i < na; i++)
		if (everything || lab[i] == lab[focus]) {
			if (i == focus)
				lead = n;
			list[n] = all[i], r[n++] = ra[i];
		}

	// travel is measured from where each window is drawn now
	pack_rect from[64];
	for (int i = 0; i < n; i++) {
		from[i] = r[i];
		canvas_layout_pos(m, list[i], &from[i].x, &from[i].y);
	}

	// the precompute has the final positions ready for a resting layout, mid
	// glide the windows arent where it saw them
	const char *src = "precomputed positions";
	if (m->canvas_layout_animating ||
		!canvas_precompute_cascade(m, list, n, r, everything)) {
		// where the cluster is now so it can stay there with anchor=cluster
		double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
		for (int i = 0; i < n; i++) {
			x0 = fmin(x0, r[i].x), y0 = fmin(y0, r[i].y);
			x1 = fmax(x1, r[i].x + r[i].w), y1 = fmax(y1, r[i].y + r[i].h);
		}
		double ccx = (x0 + x1) / 2, ccy = (y0 + y1) / 2;
		if (config.canvas_cascade_anchor == CANVAS_ANCHOR_VIEWPORT)
			ccx = vcx, ccy = vcy;

		// every other window, to keep clear of
		pack_rect fixed[64];
		int f = 0;
		if (!everything)
			for (int i = 0; i < na; i++)
				if (lab[i] != lab[focus])
					fixed[f++] = ra[i];

		// the packing search is the slow part and only depends on sizes so
		// its often ready when the positions arent
		src = "a cached packing";
		if (!canvas_precompute_packed(m, list, n, r, everything)) {
			pack_min_perimeter(r, n, canvas_gap_h(m), canvas_gap_v(m));
			src = "a live search";
		}
		pack_cascade(r, from, n, ccx, ccy, fixed, f,
					 canvas_cluster_reach(m) + 1.0);
	}
	mango_error(true, WLR_DEBUG, "canvas: cascade of %d (%s) from %s", n,
				everything ? "everything" : "one cluster", src);

	for (int i = 0; i < n; i++) {
		// glide from wherever its drawn now even mid glide
		list[i]->canvas_from_x = from[i].x;
		list[i]->canvas_from_y = from[i].y;
		list[i]->canvas_layout_moving = !m->canvas_overview;
		list[i]->canvas_geom.x = r[i].x;
		list[i]->canvas_geom.y = r[i].y;
	}

	// in the overview the layout changed under it
	// refit the view to the new layout or the cluster animates around an old
	// zoom and aim the way back at the cluster leaving used the old camera
	// which looked at nothing here
	if (m->canvas_overview) {
		double rx0 = 1e18, ry0 = 1e18, rx1 = -1e18, ry1 = -1e18;
		for (int i = 0; i < n; i++) {
			rx0 = fmin(rx0, r[i].x), ry0 = fmin(ry0, r[i].y);
			rx1 = fmax(rx1, r[i].x + r[i].w), ry1 = fmax(ry1, r[i].y + r[i].h);
		}
		m->ov_restore_cx = (rx0 + rx1) / 2;
		m->ov_restore_cy = (ry0 + ry1) / 2;
		canvas_overview_fit(m);
	}

	int32_t dur = config.animation_duration_move > 0
					  ? config.animation_duration_move
					  : 300;
	if (m->canvas_overview) {
		// in overview the card positions come from the targets so the glide is
		// mango per window animation camera_rigid has to stay off or windows
		// teleport
		m->layout_anim_until = get_now_in_ms() + dur;
		arrange(m, true, false);
	} else {
		// canvas glide through canvas_layout_pos()
		// camera tick rearranges every frame until it lands and stays rigid
		// window animation would ease again each frame and lag
		m->canvas_layout_start = get_now_in_ms();
		m->canvas_layout_dur = dur;
		m->canvas_layout_animating = true;
		// the camera goes with the focused window, on the same clock and curve,
		// so it keeps its place on screen. anchor=viewport already brings the
		// cluster to the view
		if (config.canvas_cascade_anchor != CANVAS_ANCHOR_VIEWPORT) {
			canvas_fly_to(m, vcx + r[lead].x - from[lead].x,
						  vcy + r[lead].y - from[lead].y, false);
			m->zoom_anim_start = m->cam_last_tick_ms = m->canvas_layout_start;
			m->zoom_anim_duration = dur;
		}
		bool was = camera_rigid;
		camera_rigid = true;
		arrange(m, false, false);
		camera_rigid = was;
	}
	wlr_output_schedule_frame(m->wlr_output);
	return 0;
}

// edge snap like mango apply_window_snap() but rests at canvas_gap_h/v and not
// flush closes the smallest facing gap under snap_distance and runs once on
// release a drop up to snap_distance into a neighbour gets pushed back out
// unlike mango canvas units so zoom doesnt matter and no monitor edges because
// the plane has none a neighbour only counts if the two windows face each other
// across the other axis
// o moves with c - c itself, or both are in the multi select on c's monitor
bool canvas_in_group(Client *c, Client *o) {
	// by shared tag, not by view, so a drag keeps its group when the tag shown
	// changes under it
	return o == c ||
		   (c->canvas_selected && o->canvas_selected && o->mon == c->mon &&
			(o->tags & c->tags) && !o->isminimized && ISFAKETILED(o));
}

// nearest gap each way (left right up down in s) from one window at bx by to
// the windows outside its group - only lowers what s already holds
// snap reach multiplier, the workspace overview previews are drawn so small
// that snap_distance canvas units is a few pixels there
static double snap_reach_scale = 1.0;

static void canvas_snap_dists(Client *c, Monitor *m, double bx, double by,
							  double s[4]) {
	double thr = (double)config.snap_distance * snap_reach_scale;
	double w = c->canvas_geom.width, h = c->canvas_geom.height;
	double gh = canvas_gap_h(m), gv = canvas_gap_v(m);
	const double reach_h = gh + thr, reach_v = gv + thr;
	double *snap_left = &s[0], *snap_right = &s[1], *snap_up = &s[2],
		   *snap_down = &s[3];

	Client *o = NULL;
	wl_list_for_each(o, &server.clients, link) {
		if (o == c || o->mon != m || !canvas_on_plane(o) || !VISIBLEON(o, m))
			continue;
		if (c->canvas_selected && o->canvas_selected)
			continue; // its own group moves with it
		double ox = o->canvas_geom.x, oy = o->canvas_geom.y;
		double ow = o->canvas_geom.width, oh = o->canvas_geom.height;

		// dropped slightly into a neighbour so push it back out to the gap
		// along the shallowest side only if that side is within snap_distance
		// mango ignores negative gaps so never snaps an overlap
		// only for real intersections
		// a window stacked below and shifted sideways must not get shoved
		if (bx < ox + ow && ox < bx + w && by < oy + oh && oy < by + h) {
			double pen[4] = {bx - (ox + ow), ox - (bx + w), by - (oy + oh),
							 oy - (by + h)}; // all negative l r u d
			int k = 0;
			for (int i = 1; i < 4; i++)
				if (pen[i] > pen[k])
					k = i;
			if (pen[k] > -thr && pen[k] < s[k])
				s[k] = pen[k];
			continue;
		}

		bool vspan = by < oy + oh + reach_v && oy < by + h + reach_v;
		bool hspan = bx < ox + ow + reach_h && ox < bx + w + reach_h;

		if (vspan) {
			double gap_l = bx - (ox + ow); // my left to their right
			double gap_r = ox - (bx + w);  // my right to their left
			if (gap_l >= 0.0 && gap_l < *snap_left)
				*snap_left = gap_l;
			if (gap_r >= 0.0 && gap_r < *snap_right)
				*snap_right = gap_r;
		}
		if (hspan) {
			double gap_u = by - (oy + oh); // my top to their bottom
			double gap_d = oy - (by + h);  // my bottom to their top
			if (gap_u >= 0.0 && gap_u < *snap_up)
				*snap_up = gap_u;
			if (gap_d >= 0.0 && gap_d < *snap_down)
				*snap_down = gap_d;
		}
	}
}

// c dropped at x y snaps - a multi select snaps as one shape, every member's
// gaps count and they all shift by the same amount
static void canvas_snap_edges(Client *c, Monitor *m, double *x, double *y) {
	if (!config.enable_floating_snap)
		return;
	double thr = (double)config.snap_distance * snap_reach_scale;
	if (thr <= 0.0)
		return;

	double bx = *x, by = *y;
	double gh = canvas_gap_h(m), gv = canvas_gap_v(m);
	const double reach_h = gh + thr, reach_v = gv + thr;
	double s[4] = {reach_h, reach_h, reach_v, reach_v};
	double dx = bx - c->canvas_geom.x, dy = by - c->canvas_geom.y;
	Client *g = NULL;
	wl_list_for_each(g, &server.clients, link) if (canvas_in_group(c, g))
		canvas_snap_dists(g, m, g->canvas_geom.x + dx, g->canvas_geom.y + dy,
						  s);
	double snap_left = s[0], snap_right = s[1], snap_up = s[2],
		   snap_down = s[3];

	// closer side wins like mango and ties go to the second test like its <=
	// each leaves exactly the tiling gap
	if (snap_left < snap_right && snap_left < reach_h)
		*x = bx - (snap_left - gh);
	else if (snap_right <= snap_left && snap_right < reach_h)
		*x = bx + (snap_right - gh);

	if (snap_up < snap_down && snap_up < reach_v)
		*y = by - (snap_up - gv);
	else if (snap_down <= snap_up && snap_down < reach_v)
		*y = by + (snap_down - gv);
}

// snaps a layout space box to neighbour edges
// has to hit the box given to resize() and not just canvas_geom or the drag
// overwrites it call it after canvas_commit_box() or the rounded box undoes the
// exact position where a frame would rest if released now in canvas units and
// false if no snap
static bool canvas_snap_point(Client *c, Monitor *m, double *nx, double *ny);
static bool canvas_snap_target(Client *c, struct wlr_box box, double *nx,
							   double *ny) {
	if (!c || !c->mon || !canvas_active(c->mon) || !ISFAKETILED(c))
		return false;
	Monitor *m = c->mon;
	if (m->canvas_overview)
		return false; // overview positions are fake
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	*nx = (double)(box.x - m->m.x) / z + m->cam_x;
	*ny = (double)(box.y - m->m.y) / z + m->cam_y;
	return canvas_snap_point(c, m, nx, ny);
}

// snaps canvas position nx ny for c against windows visible on m
static bool canvas_snap_point(Client *c, Monitor *m, double *nx, double *ny) {
	double ox = *nx, oy = *ny;
	canvas_snap_edges(c, m, nx, ny);
	if (*nx == ox && *ny == oy)
		return false;
	// canvas_snap_no_overlap refuses a snap that would land on another window
	// touching at the gap is fine
	// window stays where dropped and no preview shows
	// the box only promises spots it can deliver
	// every member of a multi select has to land clear
	if (config.canvas_snap_no_overlap) {
		double dx = *nx - c->canvas_geom.x, dy = *ny - c->canvas_geom.y;
		Client *g = NULL, *o = NULL;
		wl_list_for_each(g, &server.clients, link) {
			if (!canvas_in_group(c, g))
				continue;
			double gx = g->canvas_geom.x + dx, gy = g->canvas_geom.y + dy;
			double w = g->canvas_geom.width, h = g->canvas_geom.height;
			wl_list_for_each(o, &server.clients, link) {
				if (canvas_in_group(c, o) || o->mon != m || !canvas_on_plane(o) ||
					!VISIBLEON(o, m))
					continue;
				if (gx < o->canvas_geom.x + o->canvas_geom.width &&
					o->canvas_geom.x < gx + w &&
					gy < o->canvas_geom.y + o->canvas_geom.height &&
					o->canvas_geom.y < gy + h) {
					// the coasts take the point without the result
					*nx = ox, *ny = oy;
					return false;
				}
			}
		}
	}
	return true;
}

// workspace overview drop
// snaps against the windows of the tag it lands on not the shown one
// z is the preview's screen pixels per canvas unit, reach is snap_distance
// screen pixels there like it is on the canvas at zoom 1
bool canvas_snap_on_tags(Client *c, uint32_t tags, double z, double *nx,
						 double *ny) {
	if (!c || !c->mon || !canvas_active(c->mon) || !ISFAKETILED(c))
		return false;
	Monitor *m = c->mon;
	uint32_t saved = m->tagset[m->seltags];
	m->tagset[m->seltags] = tags;
	snap_reach_scale = z > 0.0 && z < 1.0 ? 1.0 / z : 1.0;
	bool snapped = canvas_snap_point(c, m, nx, ny);
	snap_reach_scale = 1.0;
	m->tagset[m->seltags] = saved;
	return snapped;
}

void canvas_snap_layout(Client *c, struct wlr_box *box) {
	double nx, ny;
	if (!box || !canvas_snap_target(c, *box, &nx, &ny))
		return;
	Monitor *m = c->mon;
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	// store the snapped position itself not one from the pixel box
	// box->x is rounded to a whole pixel so at 50 percent zoom a 5 unit gap
	// came out 6 callers commit the box first and snap after so this wins
	box->x = m->m.x + (int32_t)lround((nx - m->cam_x) * z);
	box->y = m->m.y + (int32_t)lround((ny - m->cam_y) * z);
	c->canvas_geom.x = nx;
	c->canvas_geom.y = ny;
}

// drop preview is mango dropcolor box but for the canvas
// shows where the release snap lands and only while a snap would happen
// made from the same scenefx bits as a window and sits just above the dragged
// one canvas_drop_* options default to the window ones one tree for the whole
// server and off when not dragging
typedef struct {
	struct wlr_scene_tree *tree;
	struct wlr_scene_shadow *shadow;
	struct wlr_scene_blur *blur;
	struct wlr_scene_rect *fill, *border;
	struct wlr_scene_rect *
		*inner_borders; // the borders inside border, grown on use
	int inner_borders_n;
} canvas_box;

static canvas_box selbox;
static canvas_box *drops; // one per window in the dragged group, grown on use
static size_t ndrops;

static void canvas_box_hide(canvas_box *b) {
	if (b->tree)
		wlr_scene_node_set_enabled(&b->tree->node, false);
}

void canvas_drops_hide_from(size_t i) {
	for (; i < ndrops; i++)
		canvas_box_hide(&drops[i]);
}

void canvas_drop_preview_hide(void) { canvas_drops_hide_from(0); }

static canvas_box *canvas_drop_box(size_t i) {
	if (i >= ndrops) {
		canvas_box *d = realloc(drops, (i + 1) * sizeof(*d));
		if (!d)
			return NULL;
		for (drops = d; ndrops <= i; ndrops++)
			drops[ndrops] = (canvas_box){0};
	}
	return &drops[i];
}

// make it on first use and keep it a child of parent
// creation order is stacking order shadow blur fill border
static void canvas_box_ensure(canvas_box *b, struct wlr_scene_tree *parent) {
	if (!b->tree) {
		b->tree = wlr_scene_tree_create(parent);
		b->shadow = wlr_scene_shadow_create(b->tree, 0, 0, 0, 0.0f,
											config.shadowscolor);
		b->blur = wlr_scene_blur_create(b->tree, 0, 0);
		b->fill = wlr_scene_rect_create(b->tree, 0, 0, config.dropcolor);
		b->border = wlr_scene_rect_create(b->tree, 0, 0, config.focuscolor);
	} else if (b->tree->node.parent != parent) {
		wlr_scene_node_reparent(&b->tree->node, parent);
	}
}

// wlr_scene_rect blends premultiplied colours see HANDOFF 4.7 but config
// colours are straight unconverted a 30 percent border came out brighter than
// its own colour measured c594a3 for 0xA67C8E4D over 0x2C221E when 513d40 is
// right text-node.c does the same
static void premultiply(const float in[4], float out[4]) {
	out[0] = in[0] * in[3];
	out[1] = in[1] * in[3];
	out[2] = in[2] * in[3];
	out[3] = in[3];
}

// draws a box of w x h screen pixels in a canvas_box_style
// same scenefx pieces as a window a fill a border a shadow and a backdrop
// blur placed and clipped like client_draw_border() and client_draw_shadow()
// unset style fields use the window option and border width and radius follow
// zoom
static void canvas_box_decorate(canvas_box *b, const canvas_box_style *st,
								double zoom, int32_t w, int32_t h) {
	const float *fill = st->fill_set ? st->fill : config.dropcolor;
	double z = zoom > 0.0 && zoom < 1.0 ? zoom : 1.0;
	// border_width is the outer border like border_px. more definitions of the
	// preview width or color add borders inside it the same as on a window
	int count = st->border_width > 0 ? border_preview_count() : 0;
	int32_t gap = (int32_t)lround(config.inner_border_gap * z);
	int32_t r = st->radius >= 0 ? st->radius : (int32_t)config.border_radius;
	r = (int32_t)lround(r * z);
	int32_t tw = 0; // the fill starts inside every border
	for (int i = 0; i < count; i++)
		tw += border_preview_width(i, z) + (i ? gap : 0);
	if (tw > MANGO_MIN(w, h) / 2 && count > 1) {
		count = 1; // too small for every border, one border like a window
		tw = border_preview_width(0, z);
	}
	tw = MANGO_MIN(tw, MANGO_MIN(w, h) / 2);
	struct fx_corner_radii corners = corner_radii_all(r);

	float col[4];
	premultiply(fill, col);
	wlr_scene_rect_set_color(b->fill, col);
	wlr_scene_node_set_position(&b->fill->node, tw, tw);
	wlr_scene_rect_set_size(b->fill, w - 2 * tw, h - 2 * tw);
	wlr_scene_rect_set_corner_radii(b->fill, corners);

	while (b->inner_borders_n < count - 1) {
		struct wlr_scene_rect **grown =
			realloc(b->inner_borders,
					(b->inner_borders_n + 1) * sizeof(*b->inner_borders));
		if (!grown)
			break;
		b->inner_borders = grown;
		struct wlr_scene_rect *rect =
			wlr_scene_rect_create(b->tree, 0, 0, config.focuscolor);
		if (!rect)
			break;
		// above the border outside it
		wlr_scene_node_place_above(
			&rect->node, b->inner_borders_n
							 ? &b->inner_borders[b->inner_borders_n - 1]->node
							 : &b->border->node);
		b->inner_borders[b->inner_borders_n++] = rect;
	}

	wlr_scene_node_set_enabled(&b->border->node, count > 0);
	int32_t inset = 0;
	for (int i = 0; i <= b->inner_borders_n; i++) {
		struct wlr_scene_rect *rect = i ? b->inner_borders[i - 1] : b->border;
		if (i > 0)
			wlr_scene_node_set_enabled(&rect->node, i < count);
		if (i >= count)
			continue;
		int32_t width = count == 1 ? tw : border_preview_width(i, z);
		premultiply(border_preview_color(i), col);
		wlr_scene_rect_set_color(rect, col);
		wlr_scene_node_set_position(&rect->node, inset, inset);
		wlr_scene_rect_set_size(rect, w - 2 * inset, h - 2 * inset);
		wlr_scene_rect_set_corner_radii(rect, corners);
		wlr_scene_rect_set_clipped_region(
			rect, (struct clipped_region){
					  .area = {width, width, w - 2 * (inset + width),
							   h - 2 * (inset + width)},
					  .corners = corners,
				  });
		inset += width + gap;
	}

	wlr_scene_node_set_enabled(&b->shadow->node, st->shadow);
	if (st->shadow) {
		int32_t ss =
			st->shadow_size >= 0 ? st->shadow_size : config.shadows_size;
		int32_t px = st->shadow_position_x != INT32_MIN
						 ? st->shadow_position_x
						 : config.shadows_position_x;
		int32_t py = st->shadow_position_y != INT32_MIN
						 ? st->shadow_position_y
						 : config.shadows_position_y;
		struct wlr_box box = {0, 0, w, h};
		struct wlr_box sbox = {px, py, w + 2 * ss, h + 2 * ss};
		struct wlr_box hole;
		wlr_box_intersection(&hole, &box, &sbox);
		hole.x -= px;
		hole.y -= py;
		wlr_scene_shadow_set_color(b->shadow, st->shadow_color_set
												  ? st->shadow_color
												  : config.shadowscolor);
		wlr_scene_shadow_set_blur_sigma(b->shadow, st->shadow_blur >= 0.0f
													   ? st->shadow_blur
													   : config.shadows_blur);
		wlr_scene_shadow_set_corner_radius(b->shadow, r);
		wlr_scene_node_set_position(&b->shadow->node, px, py);
		wlr_scene_shadow_set_size(b->shadow, sbox.width, sbox.height);
		wlr_scene_shadow_set_clipped_region(
			b->shadow,
			(struct clipped_region){.area = hole, .corners = corners});
	}

	wlr_scene_node_set_enabled(&b->blur->node, st->blur);
	if (st->blur) {
		wlr_scene_blur_set_size(b->blur, w, h);
		wlr_scene_blur_set_corner_radii(b->blur, corners);
		wlr_scene_blur_set_strength(b->blur, 1.0f);
		wlr_scene_blur_set_alpha(b->blur, 1.0f);
	}
}

// resize snap with canvas_resize_snap=edge
// only the dragged edges snap each to the nearest facing neighbour edge and
// rest a tiling gap away same reach and overlap rule as a move and the window
// never gets too small call it after canvas_commit_box() since it works on
// canvas_geom false means no snap
// has c a neighbour in snap reach on both of two facing sides, so that its
// between them and a resize there is never meant as a move
static bool canvas_wedged(Client *c, double thr) {
	Monitor *m = c->mon;
	double gh = canvas_gap_h(m), gv = canvas_gap_v(m);
	double x0 = c->canvas_geom.x, y0 = c->canvas_geom.y;
	double x1 = x0 + c->canvas_geom.width, y1 = y0 + c->canvas_geom.height;
	bool l = false, r = false, t = false, b = false;
	Client *o = NULL;
	wl_list_for_each(o, &server.clients, link) {
		if (o == c || o->mon != m || !canvas_on_plane(o) || o->isminimized ||
			o->iskilling || !VISIBLEON(o, m))
			continue;
		double ox0 = o->canvas_geom.x, oy0 = o->canvas_geom.y;
		double ox1 = ox0 + o->canvas_geom.width;
		double oy1 = oy0 + o->canvas_geom.height;
		// side by side with it, not only at a corner
		bool row = y0 < oy1 && oy0 < y1, col = x0 < ox1 && ox0 < x1;
		double dl = x0 - ox1, dr = ox0 - x1, dt = y0 - oy1, db = oy0 - y1;
		l |= row && ox0 < x0 && dl > -thr && dl < gh + thr;
		r |= row && ox1 > x1 && dr > -thr && dr < gh + thr;
		t |= col && oy0 < y0 && dt > -thr && dt < gv + thr;
		b |= col && oy1 > y1 && db > -thr && db < gv + thr;
	}
	return (l && r) || (t && b);
}

// where the dragged edges snap to. held_only keeps just the axes where a move
// cant fit the window: the opposite side has a neighbour in reach too, or the
// window is wedged
static bool canvas_resize_snap_target(Client *c, bool held_only, double *rx,
									  double *ry, double *rw, double *rh) {
	if (!c || !c->mon || !canvas_active(c->mon) || c->mon->canvas_overview ||
		!config.enable_floating_snap || config.snap_distance <= 0)
		return false;
	Monitor *m = c->mon;
	double thr = (double)config.snap_distance;
	double gh = canvas_gap_h(m), gv = canvas_gap_v(m);
	double x0 = c->canvas_geom.x, y0 = c->canvas_geom.y;
	double x1 = x0 + c->canvas_geom.width, y1 = y0 + c->canvas_geom.height;
	// a border grab drags one edge, a drag_corner grab two - only snap those
	uint32_t e = server.resize_edge;
	bool right = e & WLR_EDGE_RIGHT, bottom = e & WLR_EDGE_BOTTOM;
	bool hx = e & (WLR_EDGE_LEFT | WLR_EDGE_RIGHT);
	bool vy = e & (WLR_EDGE_TOP | WLR_EDGE_BOTTOM);
	double bx = INFINITY, by = INFINITY, ex = 0, ey = 0;
	bool held_x = false, held_y = false;

	Client *o = NULL;
	wl_list_for_each(o, &server.clients, link) {
		if (o == c || o->mon != m || !o->canvas_placed || o->isminimized ||
			o->iskilling || o->canvas_dragspawn_hold || !VISIBLEON(o, m))
			continue;
		double ox0 = o->canvas_geom.x, oy0 = o->canvas_geom.y;
		double ox1 = ox0 + o->canvas_geom.width;
		double oy1 = oy0 + o->canvas_geom.height;
		// facing across the dragged vertical edge
		if (hx && y0 < oy1 + gv + thr && oy0 < y1 + gv + thr) {
			double d = right ? ox0 - x1 : x0 - ox1;
			bool ahead = right ? ox0 > x0 : ox1 < x1;
			double back = right ? x0 - ox1 : ox0 - x1;
			held_x |=
				back > -thr && back < gh + thr && (right ? ox0 < x0 : ox1 > x1);
			if (ahead && d > -thr && d < gh + thr && fabs(d - gh) < bx)
				bx = fabs(d - gh), ex = right ? ox0 - gh : ox1 + gh;
		}
		// facing across the dragged horizontal edge
		if (vy && x0 < ox1 + gh + thr && ox0 < x1 + gh + thr) {
			double d = bottom ? oy0 - y1 : y0 - oy1;
			bool ahead = bottom ? oy0 > y0 : oy1 < y1;
			double back = bottom ? y0 - oy1 : oy0 - y1;
			held_y |= back > -thr && back < gv + thr &&
					  (bottom ? oy0 < y0 : oy1 > y1);
			if (ahead && d > -thr && d < gv + thr && fabs(d - gv) < by)
				by = fabs(d - gv), ey = bottom ? oy0 - gv : oy1 + gv;
		}
	}
	bool wedged = held_only && canvas_wedged(c, thr);
	if (held_only && !held_x && !wedged)
		bx = INFINITY;
	if (held_only && !held_y && !wedged)
		by = INFINITY;
	if (!isfinite(bx) && !isfinite(by))
		return false;
	if (isfinite(bx)) {
		if (right)
			x1 = ex;
		else
			x0 = ex;
	}
	if (isfinite(by)) {
		if (bottom)
			y1 = ey;
		else
			y0 = ey;
	}
	double minw = 2.0 * config.borderpx + 32.0;
	if (x1 - x0 < minw || y1 - y0 < minw)
		return false;
	if (config.canvas_snap_no_overlap) {
		wl_list_for_each(o, &server.clients, link) {
			if (o == c || o->mon != m || !o->canvas_placed || o->isminimized ||
				o->iskilling || o->canvas_dragspawn_hold || !VISIBLEON(o, m))
				continue;
			if (x0 < o->canvas_geom.x + o->canvas_geom.width &&
				o->canvas_geom.x < x1 &&
				y0 < o->canvas_geom.y + o->canvas_geom.height &&
				o->canvas_geom.y < y1)
				return false;
		}
	}
	*rx = x0, *ry = y0, *rw = x1 - x0, *rh = y1 - y0;
	return true;
}

// canvas rect with unscaled border as the layout frame canvas() would make
static struct wlr_box canvas_rect_to_layout(Monitor *m, double x, double y,
											double w, double h) {
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	int32_t bw2 = 2 * (int32_t)canvas_border_width(m);
	double cb2 = 2.0 * config.borderpx;
	return (struct wlr_box){
		.x = m->m.x + (int32_t)lround((x - m->cam_x) * z),
		.y = m->m.y + (int32_t)lround((y - m->cam_y) * z),
		.width = (int32_t)lround((w - cb2) * z) + bw2,
		.height = (int32_t)lround((h - cb2) * z) + bw2,
	};
}

// release of a resize with canvas_resize_snap=edge
// applies the edge snap to canvas_geom exact and float_geom for the animation
// false if nothing snaps
bool canvas_resize_snap_apply(Client *c, bool held_only) {
	double x, y, w, h;
	if (!canvas_resize_snap_target(c, held_only, &x, &y, &w, &h))
		return false;
	c->canvas_geom.x = x, c->canvas_geom.y = y;
	c->canvas_geom.width = w, c->canvas_geom.height = h;
	c->float_geom = canvas_rect_to_layout(c->mon, x, y, w, h);
	return true;
}

// box b in layout pixels on top of window c
static void canvas_drop_show(size_t i, Client *c, Monitor *m,
							 struct wlr_box b) {
	canvas_box *d = canvas_drop_box(i);
	if (!d || !c->scene)
		return;
	canvas_box_ensure(d, c->scene->node.parent);
	canvas_box_decorate(d, &config.canvas_preview, m->zoom, b.width, b.height);
	wlr_scene_node_set_position(&d->tree->node, b.x, b.y);
	wlr_scene_node_place_above(&d->tree->node, &c->scene->node);
	wlr_scene_node_set_enabled(&d->tree->node, true);
}

// workspace overview drop preview i (0 the dragged window, then the rest of
// its selection), box b in screen pixels at preview zoom z. parented next to
// the overview so it outlives a rebuild of the overview tree
void canvas_wsov_drop_show(size_t i, struct wlr_scene_tree *parent,
						   struct wlr_box b, double z) {
	canvas_box *d = canvas_drop_box(i);
	if (!d)
		return;
	canvas_box_ensure(d, parent);
	canvas_box_decorate(d, &config.canvas_preview, z, b.width, b.height);
	wlr_scene_node_set_position(&d->tree->node, b.x, b.y);
	wlr_scene_node_raise_to_top(&d->tree->node);
	wlr_scene_node_set_enabled(&d->tree->node, true);
}

// snap highlight for whatever release will do
// move snaps the position canvas_snap_target
// resize does what canvas_resize_snap says move beside a neighbour or snap the
// dragged edges or nothing
void canvas_drop_preview(Client *c) {
	if (!c || !c->scene || !c->mon || !config.enable_floating_snap) {
		canvas_drop_preview_hide();
		return;
	}
	Monitor *m = c->mon;
	bool resizing = server.cursor_mode == CurResize;
	struct wlr_box b;
	double nx, ny, nw, nh;
	size_t n = 0; // boxes past the first
	if (resizing && config.canvas_resize_snap == CANVAS_RESIZE_SNAP_OFF) {
		canvas_drop_preview_hide();
		return;
	} else if (resizing &&
			   config.canvas_resize_snap == CANVAS_RESIZE_SNAP_EDGE) {
		if (!canvas_resize_snap_target(c, false, &nx, &ny, &nw, &nh)) {
			canvas_drop_preview_hide();
			return;
		}
		b = canvas_rect_to_layout(m, nx, ny, nw, nh);
	} else {
		// a resize first snaps the edges a move couldnt, like the release does
		__typeof__(c->canvas_geom) geom = c->canvas_geom;
		struct wlr_box frame = c->float_geom;
		bool edged = resizing && canvas_resize_snap_apply(c, true);
		bool moved = canvas_snap_target(c, c->float_geom, &nx, &ny);
		if (!moved)
			nx = c->canvas_geom.x, ny = c->canvas_geom.y;
		struct wlr_box rest = c->float_geom;
		c->canvas_geom = geom;
		c->float_geom = frame;
		if (!edged && !moved) {
			canvas_drop_preview_hide();
			return;
		}
		double z = m->zoom > 0.0 ? m->zoom : 1.0;
		b = (struct wlr_box){m->m.x + (int32_t)lround((nx - m->cam_x) * z),
							 m->m.y + (int32_t)lround((ny - m->cam_y) * z),
							 rest.width, rest.height};
		// the rest of a multi select lands shifted the same as c
		double dx = nx - c->canvas_geom.x, dy = ny - c->canvas_geom.y;
		Client *g = NULL;
		wl_list_for_each(g, &server.clients, link) {
			if (g == c || !canvas_in_group(c, g))
				continue;
			canvas_drop_show(++n, g, m,
							 canvas_rect_to_layout(m, g->canvas_geom.x + dx,
												   g->canvas_geom.y + dy,
												   g->canvas_geom.width,
												   g->canvas_geom.height));
		}
	}
	canvas_drop_show(0, c, m, b);
	canvas_drops_hide_from(n + 1);
}

// multi select
// a canvas_select bind draws a rubber band (a move bind did too before the
// select migration, migrate_select.c)
// windows it touches join live or only fully inside with
// canvas_select_mode=contain dragging a selected window moves them all and a
// plain click clears it
// the band lives on the plane in canvas units so a pan or zoom during the drag
// keeps its press point where it was on the canvas arrange() ends in
// pointer_process_motion() which redraws it when the camera moves
static struct {
	Monitor *m;
	double x0, y0, x1, y1; // press point and pointer, canvas units
} sel;

static void canvas_to_plane(Monitor *m, double x, double y, double *px,
							double *py) {
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	*px = (x - m->m.x) / z + m->cam_x;
	*py = (y - m->m.y) / z + m->cam_y;
}

bool canvas_select_begin(double x, double y) {
	Monitor *m = monitor_at_point(x, y);
	if (!m || !canvas_active(m) || m->canvas_overview)
		return false;
	sel.m = m;
	canvas_to_plane(m, x, y, &sel.x0, &sel.y0);
	sel.x1 = sel.x0, sel.y1 = sel.y0;
	canvas_select_save();
	ipc_canvas_select("begin", m, (double[4]){sel.x0, sel.y0}, false);
	server.cursor_mode = CurCanvasSelect;
	wlr_cursor_set_xcursor(server.cursor, server.cursor_manager, "crosshair");
	return true;
}

void canvas_select_motion(double x, double y) {
	Monitor *m = sel.m;
	if (!m)
		return;
	canvas_to_plane(m, x, y, &sel.x1, &sel.y1);
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	double l = fmin(sel.x0, sel.x1), t = fmin(sel.y0, sel.y1);
	double r = fmax(sel.x0, sel.x1), b = fmax(sel.y0, sel.y1);
	ipc_canvas_select("motion", m, (double[4]){l, t, r, b}, false);
	int32_t bx = m->m.x + (int32_t)lround((l - m->cam_x) * z);
	int32_t by = m->m.y + (int32_t)lround((t - m->cam_y) * z);
	int32_t bw = (int32_t)lround((r - l) * z);
	int32_t bh = (int32_t)lround((b - t) * z);
	if (bw < 2 || bh < 2) {
		canvas_box_hide(&selbox);
		return;
	}
	canvas_box_ensure(&selbox, server.layers[LyrFloat]);
	canvas_box_decorate(&selbox, &config.canvas_preview, m->zoom, bw, bh);
	wlr_scene_node_set_position(&selbox.tree->node, bx, by);
	wlr_scene_node_raise_to_top(&selbox.tree->node);
	wlr_scene_node_set_enabled(&selbox.tree->node, true);

	// live what is in the band right now is the selection
	// tested on the plane so windows panned off screen still count
	Client *c = NULL;
	wl_list_for_each(c, &server.clients, link) {
		if (!VISIBLEON(c, m) || !canvas_on_plane(c))
			continue;
		double gx = c->canvas_geom.x, gy = c->canvas_geom.y;
		double gr = gx + c->canvas_geom.width;
		double gb = gy + c->canvas_geom.height;
		bool hit = config.canvas_select_mode == CANVAS_SELECT_CONTAIN
					   ? gx >= l && gy >= t && gr <= r && gb <= b
					   : gx < r && l < gr && gy < b && t < gb;
		if (hit != c->canvas_selected) {
			c->canvas_selected = hit;
			client_update_border_color(c);
		}
	}
}

void canvas_select_end(void) {
	server.cursor_mode = CurNormal;
	wlr_cursor_set_xcursor(server.cursor, server.cursor_manager, "default");
	canvas_box_hide(&selbox);
	// click without a drag clears the selection, judged in screen pixels
	double z = sel.m && sel.m->zoom > 0.0 ? sel.m->zoom : 1.0;
	bool click = fabs(sel.x1 - sel.x0) * z < 2 && fabs(sel.y1 - sel.y0) * z < 2;
	if (sel.m)
		ipc_canvas_select(
			"end", sel.m,
			(double[4]){fmin(sel.x0, sel.x1), fmin(sel.y0, sel.y1),
						fmax(sel.x0, sel.x1), fmax(sel.y0, sel.y1)},
			click);
	if (click)
		canvas_select_clear();
	sel.m = NULL;
}

void canvas_select_clear(void) {
	ipc_canvas_select("clear", NULL, NULL, false);
	Client *c = NULL;
	wl_list_for_each(c, &server.clients, link) if (c->canvas_selected) {
		c->canvas_selected = false;
		client_update_border_color(c);
	}
}

// click on empty canvas clears the selection canvas_select_clear_on_click
// only a click though
// a press that turns into a drag is a pan and leaves it alone so wait for
// release
static struct {
	bool armed;
	double x, y;
} click;

void canvas_select_press(bool on_empty_canvas, double x, double y) {
	click.armed = on_empty_canvas && config.canvas_select_clear_on_click;
	click.x = x, click.y = y;
}

void canvas_select_release(double x, double y) {
	if (click.armed && fabs(x - click.x) < 3 && fabs(y - click.y) < 3)
		canvas_select_clear();
	click.armed = false;
}

// a bound selectbox, drawn by the button that ran it, so only from a press
int32_t canvas_select(const Arg *arg) {
	(void)arg;
	// bound in key_mode=workspace_overview
	if (workspace_overview_is_active_on(
			monitor_at_point(server.cursor->x, server.cursor->y)))
		workspace_overview_selectbox_begin();
	else if (server.cursor_mode == CurPressed)
		canvas_select_begin(server.cursor->x, server.cursor->y);
	return 0;
}

// empty canvas is nothing under the pointer or only the wallpaper, a bar or
// panel is neither canvas nor window
// what is under the pointer, as CANVAS_PLACE_ON_*
static int canvas_pointer_place(void) {
	struct wlr_surface *surface = NULL;
	Client *c = NULL, *hc = NULL;
	LayerSurface *hl = NULL;
	MangoBarDecoration *bar = NULL;
	node_at_point(server.cursor->x, server.cursor->y, &surface, &c, NULL, &bar,
				  NULL, NULL);
	toplevel_from_wlr_surface(surface, &hc, &hl);
	if (c || hc || (bar && bar->node_data))
		return CANVAS_PLACE_ON_WINDOW;
	if (hl && canvas_desktop_is_icon(hl))
		return CANVAS_PLACE_ON_DESKTOP;
	if (!bar && (!hl || hl->layer_surface->current.layer ==
							ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND))
		return CANVAS_PLACE_ON_CANVAS;
	return CANVAS_PLACE_ON_OTHER;
}

// the state bit of the pointer over place, with the dragspawn as it is now
uint8_t canvas_bind_state_at(int place) {
	return (uint8_t)(1u << (place + (canvas_dragspawn_active() ? 4 : 0)));
}

bool canvas_bind_on_matches(uint8_t on) {
	if (on == CANVAS_BIND_EVERYWHERE)
		return true;
	return on & canvas_bind_state_at(canvas_pointer_place());
}

// upstream's overview input barrier, its old overview module is gone here
bool mango_overview_blocks_client_input_on(const Monitor *m) {
	return m && (m->overview_input_blocked || m->canvas_overview ||
				 m->is_ws_overview);
}

void mango_overview_input_barrier_begin(Monitor *m) {
	if (!m)
		return;
	m->overview_input_blocked = true;
	pointer_deactivate_constraints_for_monitor(m);
	mango_seat_pointer_clear_focus(server.seat);
}

void mango_overview_input_barrier_end(Monitor *m) {
	if (m)
		m->overview_input_blocked = false;
}

// canvas_dragspawn
// drag a box and the command opens its window in it
// from a mousebind the press that ran it starts the box, from a key it arms
// and the next left click starts it, any other click or the bind again cancels
// canvas_dragspawn_on picks the button, for launchers and IPC. it waits for
// that button and leaves all other input alone, a click with it that draws
// nothing cancels
// the window is matched by pid so the command or a child of it has to open it
// a client that hands the window to a running server like footclient is not
// matched and opens where canvas_placement puts it
static struct {
	char *cmd;		 // set while armed or dragging
	Client *client;	 // or a window_rule canvas_dragspawn window that waits
	uint32_t button; // the button that draws the box
	bool waits;		 // canvas_dragspawn_on, other input works until its button
	Monitor *m;		 // set while dragging
	double ax, ay;	 // press point, canvas units so a pan keeps it in place
	double x, y, w, h; // the box in canvas units, w 0 while it is only a click
	double drawn_w, drawn_h; // what the pointer drew, screen pixels (the box
							 // is grown to the smallest window)
} dsp;

// a dragspawn is armed, waits for its press, or draws its box: the
// "dragspawn" of a bind scope
bool canvas_dragspawn_active(void) { return dsp.cmd || dsp.client; }
static canvas_box spawnbox;

// boxes waiting for their window, canvas_seed_client takes them
#define DRAGSPAWN_SLOTS 8
#define DRAGSPAWN_WAIT_MS 30000
static struct {
	pid_t pid;
	Monitor *m;
	double x, y, w, h;
	uint32_t ms;
} dsp_wait[DRAGSPAWN_SLOTS];

static void dragspawn_release_client(bool place);
static bool canvas_follow_fly(Client *c);
static void canvas_window_fling_settle(void);

// canvas_dragspawn_cursor, or NULL for none
static const char *dragspawn_cursor_name(void) {
	const char *n = config.canvas_dragspawn_cursor;
	return n[0] && strcmp(n, "none") != 0 ? n : NULL;
}

// the cursor a waiting dragspawn shows, or NULL: none set, or no dragspawn
// waiting for its press. The pointer keeps it over windows too
const char *canvas_dragspawn_cursor(void) {
	if ((!dsp.cmd && !dsp.client) || dsp.m)
		return NULL;
	return dragspawn_cursor_name();
}

// "waiting" for its press, "drawing" its box, or NULL, for dfmsg
const char *canvas_dragspawn_state(void) {
	if (!dsp.cmd && !dsp.client)
		return NULL;
	return dsp.m ? "drawing" : "waiting";
}

// show the waiting cursor now, before the pointer moves
static void dragspawn_cursor_show(void) {
	const char *n = canvas_dragspawn_cursor();
	if (n && !server.cursor_hidden)
		wlr_cursor_set_xcursor(server.cursor, server.cursor_manager, n);
}

static void dragspawn_stop(void) {
	// a waiting canvas_dragspawn_on holds no cursor mode to give back
	bool holds = !dsp.waits || dsp.m;
	bool shown = canvas_dragspawn_cursor() != NULL;
	free(dsp.cmd);
	dsp.cmd = NULL;
	if (dsp.client)
		dragspawn_release_client(false); // cancelled: shown where it was put
	dsp.m = NULL;
	canvas_box_hide(&spawnbox);
	if (!holds) {
		if (shown) {
			// the app under the pointer sends its own cursor again on enter
			wlr_cursor_set_xcursor(server.cursor, server.cursor_manager,
								   "default");
			mango_seat_pointer_clear_focus(server.seat);
			pointer_process_motion(0, NULL, 0, 0, 0, 0);
		}
		return;
	}
	server.cursor_mode = CurNormal;
	wlr_cursor_set_xcursor(server.cursor, server.cursor_manager, "default");
	pointer_process_motion(0, NULL, 0, 0, 0, 0);
}

// a cancelled dragspawn opens nothing, and a window held by the window rule
// is closed (user's call: cancel means the window was not wanted). It stays
// hidden while it closes
static void dragspawn_cancel(void) {
	Client *c = dsp.client;
	if (c) {
		dsp.client = NULL; // dragspawn_stop would release it at its spot
		pending_kill_client(c);
	}
	dragspawn_stop();
}

static bool dragspawn_begin(double x, double y) {
	Monitor *m = monitor_at_point(x, y);
	if (!m || !canvas_active(m) || m->canvas_overview ||
		workspace_overview_is_active())
		return false;
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	dsp.m = m;
	dsp.ax = (x - m->m.x) / z + m->cam_x;
	dsp.ay = (y - m->m.y) / z + m->cam_y;
	dsp.w = dsp.h = 0.0;
	dsp.drawn_w = dsp.drawn_h = 0.0;
	server.grab_client = NULL;
	server.cursor_mode = CurCanvasSpawn;
	wlr_cursor_set_xcursor(server.cursor, server.cursor_manager,
						   dragspawn_cursor_name() ? dragspawn_cursor_name()
												   : "crosshair");
	return true;
}

// box edges e = x0 x1 y0 y1 in canvas units each snap to the nearest window
// edge within snap_distance either a tiling gap outside it or in line with
// its edge on the same side only windows level with the box on the other axis
// count like the resize snap
static void dragspawn_snap(Monitor *m, double e[4]) {
	double thr = (double)config.snap_distance;
	if (!config.canvas_dragspawn_snap || thr <= 0.0)
		return;
	double gh = canvas_gap_h(m), gv = canvas_gap_v(m);
	double best[4] = {thr, thr, thr, thr}, to[4] = {e[0], e[1], e[2], e[3]};
	Client *o = NULL;
	wl_list_for_each(o, &server.clients, link) {
		if (o->mon != m || !canvas_on_plane(o) || o->isminimized ||
			o->iskilling || !VISIBLEON(o, m))
			continue;
		double l = o->canvas_geom.x, t = o->canvas_geom.y;
		double r = l + o->canvas_geom.width, b = t + o->canvas_geom.height;
		double cand[4][2] = {
			{r + gh, l}, {l - gh, r}, {b + gv, t}, {t - gv, b}};
		bool level[2] = {e[2] < b + gv + thr && t < e[3] + gv + thr,
						 e[0] < r + gh + thr && l < e[1] + gh + thr};
		for (int i = 0; i < 4; i++) {
			if (!level[i / 2])
				continue;
			for (int j = 0; j < 2; j++) {
				double d = fabs(e[i] - cand[i][j]);
				if (d < best[i])
					best[i] = d, to[i] = cand[i][j];
			}
		}
	}
	// both edges on one line would leave nothing so that axis stays as drawn
	double minw = 2.0 * config.borderpx + 32.0;
	for (int i = 0; i < 4; i += 2)
		if (to[i + 1] - to[i] >= minw)
			e[i] = to[i], e[i + 1] = to[i + 1];
}

void canvas_dragspawn_motion(double x, double y) {
	Monitor *m = dsp.m;
	if (!m)
		return; // armed, nothing to draw before the click
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	double px = (x - m->m.x) / z + m->cam_x, py = (y - m->m.y) / z + m->cam_y;
	dsp.drawn_w = fabs(px - dsp.ax) * z;
	dsp.drawn_h = fabs(py - dsp.ay) * z;
	// under 8 pixels either way is a click and opens nothing
	if (fabs(px - dsp.ax) * z < 8.0 || fabs(py - dsp.ay) * z < 8.0) {
		dsp.w = dsp.h = 0.0;
		canvas_box_hide(&spawnbox);
		return;
	}
	double e[4] = {fmin(dsp.ax, px), fmax(dsp.ax, px), fmin(dsp.ay, py),
				   fmax(dsp.ay, py)};
	dragspawn_snap(m, e);
	// smallest window the resize snap allows, grown away from the press point
	double minw = 2.0 * config.borderpx + 32.0;
	if (e[1] - e[0] < minw)
		px < dsp.ax ? (e[0] = e[1] - minw) : (e[1] = e[0] + minw);
	if (e[3] - e[2] < minw)
		py < dsp.ay ? (e[2] = e[3] - minw) : (e[3] = e[2] + minw);
	dsp.x = e[0], dsp.y = e[2], dsp.w = e[1] - e[0], dsp.h = e[3] - e[2];

	// drawn as the frame canvas() will give the window so it lands on the box
	struct wlr_box b = canvas_rect_to_layout(m, dsp.x, dsp.y, dsp.w, dsp.h);
	canvas_box_ensure(&spawnbox, server.layers[LyrFloat]);
	canvas_box_decorate(&spawnbox, &config.canvas_preview, m->zoom, b.width,
						b.height);
	wlr_scene_node_set_position(&spawnbox.tree->node, b.x, b.y);
	wlr_scene_node_raise_to_top(&spawnbox.tree->node);
	wlr_scene_node_set_enabled(&spawnbox.tree->node, true);
}

// runs dsp.cmd like spawn does and remembers the box for its window
static void dragspawn_launch(void) {
	const char *activation_token = xdg_activation_v1_export_token();
	pid_t pid = fork();
	if (pid == 0) {
		if (activation_token)
			setenv("XDG_ACTIVATION_TOKEN", activation_token, 1);
		dup2(STDERR_FILENO, STDOUT_FILENO);
		setsid();
		wordexp_t p;
		if (wordexp(dsp.cmd, &p, 0) != 0) {
			mango_error(true, WLR_DEBUG, "mango: wordexp failed for '%s'\n",
						dsp.cmd);
			_exit(EXIT_FAILURE);
		}
		execvp(p.we_wordv[0], p.we_wordv);
		mango_error(true, WLR_DEBUG, "mango: execvp '%s' failed: %s\n",
					p.we_wordv[0], strerror(errno));
		_exit(EXIT_FAILURE);
	}
	if (pid < 0)
		return;
	// a free or stale slot, else the oldest
	uint32_t now = get_now_in_ms();
	int k = 0;
	for (int i = 0; i < DRAGSPAWN_SLOTS; i++) {
		if (!dsp_wait[i].pid || now - dsp_wait[i].ms > DRAGSPAWN_WAIT_MS) {
			k = i;
			break;
		}
		if (dsp_wait[i].ms < dsp_wait[k].ms)
			k = i;
	}
	dsp_wait[k].pid = pid;
	dsp_wait[k].m = dsp.m;
	dsp_wait[k].x = dsp.x, dsp_wait[k].y = dsp.y;
	dsp_wait[k].w = dsp.w, dsp_wait[k].h = dsp.h;
	dsp_wait[k].ms = now;
}

// a window_rule canvas_dragspawn window ends its wait: shown, focused, and
// with [place] in the drawn box, on the monitor and tag it was drawn on
static void dragspawn_release_client(bool place) {
	Client *c = dsp.client;
	dsp.client = NULL;
	if (!c)
		return;
	c->canvas_dragspawn_hold = false;
	Monitor *m = dsp.m;
	if (place && m) {
		uint32_t tags = m->tagset[m->seltags];
		if (c->mon != m) {
			client_set_monitor(c, m, tags, false);
		} else if (!(c->tags & tags)) {
			uint32_t old_tags = c->tags;
			c->tags = tags;
			canvas_client_tags_changed(c, old_tags);
			client_reparent_group(c);
		}
		c->canvas_geom.x = dsp.x;
		c->canvas_geom.y = dsp.y;
		c->canvas_geom.width = dsp.w;
		c->canvas_geom.height = dsp.h;
		c->canvas_placed = true;
		c->canvas_seeded_ms = get_now_in_ms();
		c->canvas_resize_pending = true;
	}
	// it opens where it shows, as a new window does: its open animation ran
	// while it was hidden, and a move from where it was seeded flew it in
	// from that spot, often the top left
	c->is_pending_open_animation = true;
	client_update_visibility(c);
	client_focus(c, 1);
	if (c->mon)
		arrange(c->mon, false, false);
	// it opens now, so canvas_follow_new_windows follows it now (follow focus
	// already flew there from the focus above)
	if (c->mon && config.canvas_follow_new_windows &&
		!config.canvas_follow_focus && !c->mon->canvas_overview)
		canvas_follow_fly(c);
}

// window_rule canvas_dragspawn: however the window was started, it waits
// hidden and without focus, and the next press of btn_left draws its box, as
// for canvas_dragspawn_on. Other input works until then. It still gets its
// usual spot, for a click that draws nothing. A pending dragspawn wins: this
// window then opens as usual
static void dragspawn_hold(Client *c, Monitor *m) {
	if (c->canvas_dragspawn <= 0 || dsp.cmd || dsp.client ||
		m->canvas_overview || workspace_overview_is_active())
		return;
	dsp.client = c;
	// canvas_dragspawn_button, or none: then only a canvas_dragspawn_box bind
	// (scope dragspawn) draws its box
	dsp.button = config.canvas_dragspawn_button;
	dsp.waits = true;
	c->canvas_dragspawn_hold = true;
	if (m->sel == c)
		client_focus(client_focus_top(m), 1);
	client_update_visibility(c);
	dragspawn_cursor_show();
}

void canvas_dragspawn_forget(Client *c) {
	if (!c || dsp.client != c)
		return;
	dsp.client = NULL;
	c->canvas_dragspawn_hold = false;
	dragspawn_stop();
}

// canvas_seed_client asks this first, true when c got a dragged box
static bool canvas_dragspawn_take(Client *c, Monitor *m) {
	uint32_t now = get_now_in_ms();
	pid_t pid = 0;
	for (int i = 0; i < DRAGSPAWN_SLOTS; i++) {
		if (!dsp_wait[i].pid)
			continue;
		if (now - dsp_wait[i].ms > DRAGSPAWN_WAIT_MS) {
			dsp_wait[i].pid = 0;
			continue;
		}
		if (dsp_wait[i].m != m)
			continue;
		if (!pid)
			pid = client_get_pid(c);
		if (pid <= 0 || !is_descendant_process(dsp_wait[i].pid, pid))
			continue;
		c->canvas_geom.x = dsp_wait[i].x;
		c->canvas_geom.y = dsp_wait[i].y;
		c->canvas_geom.width = dsp_wait[i].w;
		c->canvas_geom.height = dsp_wait[i].h;
		c->canvas_placed = true;
		c->canvas_seeded_ms = now;
		c->canvas_resize_pending = true;
		dsp_wait[i].pid = 0;
		return true;
	}
	return false;
}

int32_t canvas_dragspawn(const Arg *arg) {
	// canvas_dragspawn_on names its button and always waits for the next press
	bool named = arg->ui != 0;
	if (dsp.cmd || dsp.client) {
		dragspawn_stop(); // the bind again cancels
		if (!named)
			return 0; // a named call replaces what was pending
	}
	Monitor *m = server.selected_monitor;
	if (!arg->v || !*arg->v || !m || !canvas_active(m) || m->canvas_overview ||
		workspace_overview_is_active())
		return 0;
	bool pressed = server.cursor_mode == CurPressed;
	if (!named && !pressed && server.cursor_mode != CurNormal)
		return 0;
	dsp.cmd = strdup(arg->v);
	if (!dsp.cmd)
		return 0;
	dsp.button = named ? arg->ui : BTN_LEFT;
	dsp.waits = named;
	if (named) {
		dragspawn_cursor_show();
		return 0; // pan, focus and click until that button
	}
	if (pressed) {
		if (!dragspawn_begin(server.cursor->x, server.cursor->y))
			dragspawn_stop();
		return 0;
	}
	// armed, a mode of its own so clients get no motion and cannot change the
	// cursor until the click
	server.cursor_mode = CurCanvasSpawn;
	wlr_cursor_set_xcursor(server.cursor, server.cursor_manager,
						   dragspawn_cursor_name() ? dragspawn_cursor_name()
												   : "crosshair");
	return 0;
}

bool canvas_dragspawn_press(uint32_t button) {
	if ((!dsp.cmd && !dsp.client) || dsp.m)
		return false;
	if (dsp.waits) {
		// anything else, or a spot with no canvas, goes on as usual
		return button == dsp.button &&
			   dragspawn_begin(server.cursor->x, server.cursor->y);
	}
	if (button != dsp.button ||
		!dragspawn_begin(server.cursor->x, server.cursor->y))
		dragspawn_stop();
	return true;
}

// canvas_dragspawn_box: a bind (scope dragspawn) starts the box of the
// dragspawn that waits, as its own button would
int32_t canvas_dragspawn_box(const Arg *arg) {
	(void)arg;
	if ((!dsp.cmd && !dsp.client) || dsp.m)
		return 0;
	dragspawn_begin(server.cursor->x, server.cursor->y);
	return 0;
}

// canvas_dragspawn_cancel: ends a waiting or drawing dragspawn as a cancel
int32_t canvas_dragspawn_cancel(const Arg *arg) {
	(void)arg;
	if (dsp.cmd || dsp.client)
		dragspawn_cancel();
	return 0;
}

// a dragspawn waits for a press of [button] to start its box
bool canvas_dragspawn_waits_for(uint32_t button) {
	return (dsp.cmd || dsp.client) && !dsp.m && dsp.button == button;
}

bool canvas_dragspawn_release(void) {
	if (server.cursor_mode != CurCanvasSpawn)
		return false;
	if (!dsp.m)
		return true; // armed and still waiting for the click
	// a drag under canvas_dragspawn_min_size screen pixels, a click too,
	// cancels. What the pointer drew counts, not the box grown to a window
	int32_t min = config.canvas_dragspawn_min_size;
	if (min > 0 && (dsp.drawn_w < min || dsp.drawn_h < min)) {
		dragspawn_cancel();
		return true;
	}
	if (dsp.w > 0.0 && dsp.h > 0.0) {
		if (dsp.client)
			dragspawn_release_client(true);
		else
			dragspawn_launch();
	}
	dragspawn_stop();
	return true;
}

// a second button during a canvas grab
// the press handler sets CurPressed for every press so the grab lost its mode
// and its release never ran, a select band then stayed on screen
// end the old grab first, the new press then starts what its bind says and
// only the release of that button ends the new grab
static uint32_t grab_button;

static bool canvas_grab_active(void) {
	return server.cursor_mode == CurCanvasSelect ||
		   server.cursor_mode == CurCanvasPan ||
		   server.cursor_mode == CurDesktopDrag ||
		   (server.cursor_mode == CurCanvasSpawn && dsp.m);
}

uint32_t canvas_grab_button(void) { return grab_button; }

void canvas_grab_press(uint32_t button) {
	if (server.cursor_mode == CurCanvasSelect) {
		canvas_select_end();
	} else if (server.cursor_mode == CurCanvasPan) {
		canvas_pan_end();
		server.cursor_mode = CurNormal;
		wlr_cursor_set_xcursor(server.cursor, server.cursor_manager, "default");
	} else if (server.cursor_mode == CurCanvasSpawn && dsp.m) {
		dragspawn_cancel(); // a second button cancels the box
	} else if (server.cursor_mode == CurDesktopDrag) {
		canvas_desktop_drag_release();
	}
	grab_button = button;
}

bool canvas_grab_release_other(uint32_t button) {
	return canvas_grab_active() && button != grab_button;
}

// the rest of the selection goes where c went: c was on old_tags and now has
// its new ones, dx dy is how far it moved on the plane
void canvas_group_retag(Client *c, uint32_t old_tags, double dx, double dy) {
	if (!c || !c->mon || !c->canvas_selected)
		return;
	Client *o = NULL;
	wl_list_for_each(o, &server.clients, link) {
		if (o == c || !o->canvas_selected || o->mon != c->mon || o->isglobal ||
			o->isminimized || !ISFAKETILED(o) || !(o->tags & old_tags))
			continue;
		o->canvas_geom.x += dx;
		o->canvas_geom.y += dy;
		if (o->tags != c->tags) {
			o->tags = c->tags;
			client_reparent_group(o);
		}
	}
}

// group move
// moves every other selected visible window on the monitor by the same dx dy
// does nothing unless the dragged one is selected
// glide=false while dragging or they trail the pointer measured 88px behind
// glide=true for the release snap
void canvas_group_follow(Client *c, double dx, double dy, bool glide) {
	if (!c || !c->canvas_selected || !c->mon || (dx == 0.0 && dy == 0.0))
		return;
	Client *o = NULL;
	bool any = false;
	wl_list_for_each(o, &server.clients, link) {
		if (o == c || !canvas_in_group(c, o))
			continue;
		o->canvas_geom.x += dx;
		o->canvas_geom.y += dy;
		any = true;
	}
	if (!any)
		return;
	bool was = camera_rigid;
	camera_rigid = !glide;
	arrange(c->mon, false, false);
	camera_rigid = was;
}

void canvas_commit_box(Client *c, struct wlr_box layout_geom) {
	// floating isnt on the plane
	// it stays put on screen while the camera moves so a canvas position for it
	// is just a stale obstacle
	if (!c || !c->mon || !canvas_active(c->mon) || !ISFAKETILED(c))
		return;
	Monitor *m = c->mon;
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	// keep it double
	// rounding to ints makes drags step by 1/zoom pixels and at 200 percent it
	// jumps two pixels at a time
	c->canvas_geom.x = (double)(layout_geom.x - m->m.x) / z + m->cam_x;
	c->canvas_geom.y = (double)(layout_geom.y - m->m.y) / z + m->cam_y;
	// extents are screen space and the border in them is the scaled one
	// canvas_border_width() canvas_geom keeps content plus the unscaled border
	// so take the screen border off then unscale only the content then put the
	// canvas border back get it wrong and every drag resizes the client through
	// resize_apply() thats how dragging while zoomed out grew a window drag
	// after drag
	double bw2 = 2.0 * (double)canvas_frame_bw(c);
	double cbw2 = 2.0 * (double)config.borderpx;
	// a pure move gives back the frame canvas() built so keep that size
	// canvas() rounds content * zoom to whole pixels so the round trip loses
	// half a pixel / zoom at 20 percent 632 wide became 630 and every drag
	// shrank it measured 640x360 to 638x358 in one drag only an axis that
	// really changed is solved backwards
	int32_t fw =
		(int32_t)lround((c->canvas_geom.width - cbw2) * z) + (int32_t)bw2;
	int32_t fh =
		(int32_t)lround((c->canvas_geom.height - cbw2) * z) + (int32_t)bw2;
	if (layout_geom.width != fw)
		c->canvas_geom.width = ((double)layout_geom.width - bw2) / z + cbw2;
	if (layout_geom.height != fh)
		c->canvas_geom.height = ((double)layout_geom.height - bw2) / z + cbw2;
	c->canvas_placed = true;
	c->canvas_layout_moving = false; // the pointer has it now
}

void canvas_pan(Monitor *m, double dx, double dy) {
	if (!m)
		return;
	canvas_shift(m, dx, dy);
	arrange(m, false, false);
}

// where a window is drawn on the canvas right now
// normally canvas_geom but while a cascade glides it its a point on the move
// curve toward canvas_geom cascade animates in canvas space and the camera
// makes screen positions each frame so they compose screen space animation like
// mango per window made windows chase a moving target that was mod+t during a
// follow focus flight
static void canvas_layout_pos(Monitor *m, Client *c, double *x, double *y) {
	*x = c->canvas_geom.x, *y = c->canvas_geom.y;
	if (!c->canvas_layout_moving || !m->canvas_layout_animating)
		return;
	// the clock of the camera, not the time now: a camera that follows a window
	// through the glide has to be at the same point of the curve
	double t = (double)(m->cam_last_tick_ms - m->canvas_layout_start) /
			   (double)(m->canvas_layout_dur > 0 ? m->canvas_layout_dur : 1);
	if (t >= 1.0)
		return;
	double e = find_animation_curve_at(t < 0.0 ? 0.0 : t, MOVE);
	*x = c->canvas_from_x + (c->canvas_geom.x - c->canvas_from_x) * e;
	*y = c->canvas_from_y + (c->canvas_geom.y - c->canvas_from_y) * e;
}

// centres a windows jump letter on it, the label is a child of c->scene so
// the position is relative to the frame
static void canvas_jump_label_place(Client *c) {
	if (!c->mon || !c->mon->is_jump_mode || !c->jump_char ||
		!c->jump_label_node)
		return;
	struct wlr_scene_node *label = &c->jump_label_node->scene->node;
	int32_t lw = c->jump_label_node->logical_width;
	int32_t lh = c->jump_label_node->logical_height;
	if (lw <= 0 || lh <= 0 || lw > c->geom.width || lh > c->geom.height) {
		wlr_scene_node_set_enabled(label, false);
		return;
	}
	wlr_scene_node_set_position(label, (c->geom.width - lw) / 2,
								(c->geom.height - lh) / 2);
	wlr_scene_node_set_enabled(label, true);
	wlr_scene_node_raise_to_top(label);
}

static bool canvas_follow_fly(Client *c);

void canvas(Monitor *m) {
	Client *c = NULL;
	struct wlr_box geom;

	if (!m)
		return;

	canvas_tag_camera_sync(m);

	// overview positions are made for the whole set at once
	// relaxation is pairwise so no doing it one client at a time
	if (m->canvas_overview || m->ov_blend > 0.0)
		canvas_overview_layout(m);

	Client *seeded = NULL; // newest window placed this pass
	wl_list_for_each(c, &server.clients, link) {
		if (!VISIBLEON(c, m) || !ISFAKETILED(c))
			continue;

		// fullscreen or maximized isnt on the canvas while it is one
		// skip the write-back below or the monitor size gets saved as its
		// canvas size nothing restores it and 748x564 came back 1284x724
		if (c->isfullscreen || c->ismaximizescreen)
			continue;

		if (!c->canvas_placed) {
			canvas_seed_client(c, m);
			// a window waiting for its dragspawn box is not there yet: the
			// camera follows it when it opens (dragspawn_release_client)
			if (!c->canvas_dragspawn_hold)
				seeded = c;
		}

		double z = m->zoom > 0.0 ? m->zoom : 1.0;

		// chrome scales with the camera border shadow position
		// in overview position is log compressed toward the centroid
		// canvas_geom is never touched so leaving restores the real layout
		double px, py;
		canvas_layout_pos(m, c, &px, &py);
		if (m->ov_blend > 0.0) {
			// blend dont snap
			// switching straight from compressed to true sent every window off
			// screen while the camera took 300ms to catch up
			px += (c->ov_x - px) * m->ov_blend;
			py += (c->ov_y - py) * m->ov_blend;
		}
		geom.x = m->m.x + (int32_t)lround((px - m->cam_x) * z);
		geom.y = m->m.y + (int32_t)lround((py - m->cam_y) * z);

		// size the frame from the content not the other way
		// surface is scaled to window geometry * zoom
		// making the frame separately from canvas_geom drifts when a client
		// picks its own size like kitty rounding to cells then content sat a
		// few pixels inside the border on the right and bottom use the same
		// number as the content and the border hugs it at any zoom
		struct wlr_box wingeo = {0};
		client_get_geometry(c, &wingeo);
		if (wingeo.width > 0 && wingeo.height > 0) {
			int32_t cbw = (int32_t)canvas_frame_bw(c);
			// while a restore is pending the client size means nothing its just
			// what fullscreen left so build the frame from the stored canvas
			// size and let resize_apply() hand it back learning starts again
			// when the client catches up
			if (c->canvas_resize_pending) {
				double want_w = c->canvas_geom.width - 2.0 * config.borderpx;
				double want_h = c->canvas_geom.height - 2.0 * config.borderpx;
				if (fabs((double)wingeo.width - want_w) < 2.0 &&
					fabs((double)wingeo.height - want_h) < 2.0)
					c->canvas_resize_pending = false;
				geom.width = (int32_t)lround(want_w * z) + 2 * cbw;
				geom.height = (int32_t)lround(want_h * z) + 2 * cbw;
			} else {
				geom.width =
					(int32_t)lround((double)wingeo.width * z) + 2 * cbw;
				geom.height =
					(int32_t)lround((double)wingeo.height * z) + 2 * cbw;
				// keep canvas_geom in step so drags and seeding agree
				c->canvas_geom.width =
					(double)wingeo.width + 2.0 * config.borderpx;
				c->canvas_geom.height =
					(double)wingeo.height + 2.0 * config.borderpx;
			}
		} else {
			geom.width = (int32_t)lround(c->canvas_geom.width * z);
			geom.height = (int32_t)lround(c->canvas_geom.height * z);
		}

		client_tile_resize(c, geom, 0);
		canvas_jump_label_place(c);
	}
	// the overview closed by click or canvas_overview while letters were up
	// mangos grid overview arranges with its own layout so this never sees it
	if (m->is_jump_mode && !m->canvas_overview)
		finish_jump_mode(m);
	// canvas_follow_new_windows pans to a window that just landed even with
	// canvas_follow_focus off, canvas_follow_focus already covers it when on
	if (seeded && config.canvas_follow_new_windows && !m->canvas_overview)
		canvas_follow_fly(seeded);
	canvas_precompute_note(m);
	canvas_desktop_place_all(m);
}

// interactive pan

// pan anchor in cursor coordinates
// has to be double
// an int differenced against the double cursor leaves a sub pixel delta that
// never goes to zero
static double pan_anchor_x, pan_anchor_y;
static int64_t pan_anchor_ms;

// camera physics constants
// camera is not run through mango per window easing
// that eases each window alone so a pan looks like windows sliding on the plane
// and not the plane moving camera has its own velocity and windows are placed
// rigidly see canvas_camera_is_rigid
// the canvas_camera_* settings, defaults in option_defs.c:
// friction 6.0 exponential decay per second, rest speed 8 px/s below which the
// camera is at rest, pan accel 6000 px/s^2 while a pan key is held (top speed
// is accel over friction so 1000 px/s), and a release more than fling window
// (50 ms) after the last drag motion doesnt fling
#define CAM_FRICTION config.canvas_camera_friction
#define CAM_MIN_VELOCITY config.canvas_camera_rest_speed
#define CAM_KEY_ACCEL config.canvas_camera_pan_accel
#define CANVAS_PAN_REF_MAG 5.0 // the canvas_pan magnitude that means normal
#define CAM_MAX_DT 0.1 // clamp so a stalled frame cant teleport the camera
#define CAM_FLING_STALE_MS config.canvas_camera_fling_window

// pan keys push with constant force while held not a one shot
// holding an arrow should speed up smooth to a cruise not stutter on the key
// repeat held keys are tracked by keycode canvas_pan_action() records it from
// server.binding_press_keycode and canvas_pan_key_released() clears it tracking
// a set is what makes diagonals work
#define CANVAS_MAX_HELD 4
struct pan_hold {
	uint32_t keycode;
	double nx, ny;
	double speed; // multiple of base pan speed and 1.0 is normal
	bool active;
};
static struct pan_hold pan_held[CANVAS_MAX_HELD];
// the same for canvas_pan_window, which pushes a window instead of the camera
static struct pan_hold win_held[CANVAS_MAX_HELD];

// true when this starts a new hold and false when it just refreshes one already
// down caller must not restart the camera clock on a key repeat
static bool pan_held_add(struct pan_hold *set, uint32_t keycode, double nx,
						 double ny, double speed) {
	int free_slot = -1;
	for (int i = 0; i < CANVAS_MAX_HELD; i++) {
		if (set[i].active && set[i].keycode == keycode) {
			set[i].nx =
				nx; // key repeat refreshes it so adding twice is fine
			set[i].ny = ny;
			set[i].speed = speed;
			return false;
		}
		if (!set[i].active && free_slot < 0)
			free_slot = i;
	}
	if (free_slot < 0)
		return false;
	set[free_slot] = (struct pan_hold){
		.keycode = keycode, .nx = nx, .ny = ny, .speed = speed, .active = true};
	return true;
}

void canvas_pan_key_released(uint32_t keycode) {
	for (int i = 0; i < CANVAS_MAX_HELD; i++) {
		if (pan_held[i].active && pan_held[i].keycode == keycode)
			pan_held[i].active = false;
		if (win_held[i].active && win_held[i].keycode == keycode)
			win_held[i].active = false;
	}
}

// adds up the held directions into one force and gives the speed to use along
// it direction is normalised so diagonals arent faster speed is the biggest of
// the held keys own magnitudes fast key plus normal key gives a fast diagonal
// and not some average nobody wanted
static bool pan_held_force_in(const struct pan_hold *set, double *fx,
							  double *fy, double *speed) {
	*fx = 0.0;
	*fy = 0.0;
	*speed = 0.0;
	bool any = false;
	for (int i = 0; i < CANVAS_MAX_HELD; i++) {
		if (!set[i].active)
			continue;
		*fx += set[i].nx;
		*fy += set[i].ny;
		if (set[i].speed > *speed)
			*speed = set[i].speed;
		any = true;
	}
	if (!any)
		return false;
	double len = sqrt((*fx) * (*fx) + (*fy) * (*fy));
	if (len > 0.0) { // normalise so diagonals arent faster
		*fx /= len;
		*fy /= len;
	}
	if (*speed <= 0.0)
		*speed = 1.0;
	return true;
}

static bool pan_held_force(double *fx, double *fy, double *speed) {
	return pan_held_force_in(pan_held, fx, fy, speed);
}

// re-entry guard
// arrange() ends by calling pointer_process_motion() which comes straight back
// here canvas_pan() to arrange() to motion to canvas_pan() until the stack dies
// the guard makes that impossible instead of hoping the delta hits zero
static bool pan_in_progress;

// camera is moving
// plane grabbed or pan key held or coasting
// window positions on the plane cant change from that alone
bool canvas_camera_moving(Monitor *m) {
	double hfx, hfy, hsp;
	double rest = CAM_MIN_VELOCITY / (m->zoom > 0.0 ? m->zoom : 1.0);
	return server.cursor_mode == CurCanvasPan ||
		   pan_held_force(&hfx, &hfy, &hsp) || fabs(m->cam_vx) >= rest ||
		   fabs(m->cam_vy) >= rest;
}

bool canvas_camera_is_rigid(void) {
	return camera_rigid || server.cursor_mode == CurCanvasPan;
}

// monitor whose plane is grabbed
// fixed for the whole drag
// with sloppy focus selected_monitor follows the pointer to another output mid
// drag and gave it the rest of the drag and the release the grabbed one coasted
// on its last velocity looked up in the list each time so an unplugged output
// reads NULL
static Monitor *pan_mon;
// the view centre the drag began at, a cancel flies back to it
static double pan_from_cx, pan_from_cy;

static Monitor *pan_monitor(void) {
	Monitor *m = NULL;
	wl_list_for_each(m, &server.monitors, link) if (m == pan_mon) return m;
	return NULL;
}

// a swipe holds the plane without CurCanvasPan, its anchors are finger travel
// and pointer motion must not feed them cursor coordinates
static bool gesture_panning;
void canvas_gesture_pan(bool held) { gesture_panning = held; }

void canvas_pan_begin(double cx, double cy) {
	pan_anchor_x = cx;
	pan_anchor_y = cy;
	pan_anchor_ms = get_now_in_ms();

	// grabbing the plane kills any fling still going
	Monitor *m = pan_mon = server.selected_monitor;
	if (m) {
		canvas_view_centre(m, &pan_from_cx, &pan_from_cy);
		m->cam_vx = 0.0;
		m->cam_vy = 0.0;
	}
}

// releasing the plane
// velocity is the last motion sample so after holding still its a movement from
// long ago drag stop hold release and the camera flung anyway only a release
// while the pointer still moves flings
void canvas_pan_end(void) {
	Monitor *m = pan_monitor();
	pan_mon = NULL;
	if (m && get_now_in_ms() - pan_anchor_ms > CAM_FLING_STALE_MS) {
		m->cam_vx = 0.0;
		m->cam_vy = 0.0;
	} else if (m) {
		// canvas_camera_fling scales the release speed, 0 turns flings off
		m->cam_vx *= config.canvas_camera_fling;
		m->cam_vy *= config.canvas_camera_fling;
	}
}

void canvas_pan_motion(double cx, double cy) {
	if (pan_in_progress)
		return;

	Monitor *m = pan_monitor();
	if (!m || !canvas_active(m))
		return;

	double dx = cx - pan_anchor_x;
	double dy = cy - pan_anchor_y;
	pan_anchor_x = cx;
	pan_anchor_y = cy;

	if (dx == 0.0 && dy == 0.0)
		return;

	// camera is in canvas units and the cursor moves in screen pixels
	// one pixel is 1/zoom canvas units so divide by zoom to track the pointer
	// 1:1 without it a drag at 200 percent moved the canvas twice as far as the
	// cursor
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	dx /= z;
	dy /= z;

	// track 1:1 with the cursor while dragging so it feels direct not eased
	// velocity is only recorded so release can fling
	int64_t now = get_now_in_ms();
	double dt = (double)(now - pan_anchor_ms) / 1000.0;
	pan_anchor_ms = now;
	// no upper bound on dt
	// a slow move after a pause is a slow velocity and skipping it kept the old
	// fast one
	if (dt > 0.0) {
		m->cam_vx = -dx / dt;
		m->cam_vy = -dy / dt;
	}

	pan_in_progress = true;
	camera_rigid = true;
	canvas_pan(m, -dx, -dy);
	camera_rigid = false;
	pan_in_progress = false;
}

// steps the camera one frame
// true while moving so frames keep coming and false when it settles or it burns
// frames forever overview transitions stay rigid on purpose windows eased on
// their own lag the background shader and the grid slides out from under them
// ov_blend is already eased on the zoom clock so only real layout changes like
// canvas_cascade() want layout_anim_until
// window physics
// a move drag of a canvas window released while the pointer still moves
// flings it on with canvas_window_fling times the speed of its last drag
// motion. A free coast slowed by canvas_window_friction would stop speed /
// friction further on; that spot is snapped at the release, as a drop there
// would be, and the window eases toward the snapped spot from the start
// (speed proportional to the distance left, so the same exponential slow down
// as the camera). Snapping only after the window had stopped made it jump at
// the end. Positions are in canvas units, so a pan or zoom during the coast
// does not bend it
static struct {
	uint32_t id; // the window of the last drag sample
	double x, y; // its canvas position then
	double vx, vy;
	int64_t ms;
} wdrag;
static struct {
	uint32_t id;	// the coasting window, 0 for none
	double tx, ty;	// where it comes to rest, snapped
	int64_t last_ms;
	bool alone;		// the rest of its selection stays (canvas_move_window,focused)
	bool follow;	// the camera moves with it (canvas_move_window,...,follow)
} wfling;

// window pan: canvas_pan_window pushes a window the way canvas_pan pushes the
// camera. Its held keys (win_held) add up into one force, so two keys give a
// diagonal; canvas_camera_pan_accel speeds it up, canvas_window_friction slows
// it, and it stops under canvas_window_rest_speed. Canvas units per second
static struct {
	uint32_t id; // the window pushed, 0 for none
	double vx, vy;
	bool alone, follow;
	int64_t last_ms;
} wpan;

void canvas_window_drag_sample(Client *c) {
	if (!c || !c->mon || !canvas_active(c->mon) || !ISFAKETILED(c))
		return;
	int64_t now = get_now_in_ms();
	if (wdrag.id == c->id && now > wdrag.ms) {
		double dt = (double)(now - wdrag.ms) / 1000.0;
		wdrag.vx = (c->canvas_geom.x - wdrag.x) / dt;
		wdrag.vy = (c->canvas_geom.y - wdrag.y) / dt;
	} else if (wdrag.id != c->id) {
		wdrag.vx = wdrag.vy = 0.0;
	}
	wdrag.id = c->id;
	wdrag.x = c->canvas_geom.x;
	wdrag.y = c->canvas_geom.y;
	wdrag.ms = now;
	wfling.id = 0; // a grab ends any coast of its own
	wpan.id = 0;
}

bool canvas_window_fling_begin(Client *c) {
	int64_t now = get_now_in_ms();
	bool fresh = c && wdrag.id == c->id &&
				 now - wdrag.ms <= config.canvas_window_fling_window;
	wdrag.id = 0;
	if (!fresh || config.canvas_window_fling <= 0.0 || !c->mon ||
		!canvas_active(c->mon) || !canvas_on_plane(c))
		return false;
	double vx = wdrag.vx * config.canvas_window_fling;
	double vy = wdrag.vy * config.canvas_window_fling;
	double z = c->mon->zoom > 0.0 ? c->mon->zoom : 1.0;
	// a release slower than the rest speed (screen pixels) does not fling
	if (hypot(vx, vy) * z < config.canvas_window_rest_speed)
		return false;
	// the free coast would end speed / friction further on; snap that spot
	double f = config.canvas_window_friction;
	double tx = c->canvas_geom.x + vx / f, ty = c->canvas_geom.y + vy / f;
	canvas_snap_point(c, c->mon, &tx, &ty);
	wfling.id = c->id;
	wfling.tx = tx;
	wfling.ty = ty;
	wfling.last_ms = now;
	wfling.alone = false;
	wfling.follow = false;
	wlr_output_schedule_frame(c->mon->wlr_output);
	return true;
}

static Client *canvas_window_fling_client(void) {
	Client *c = NULL;
	wl_list_for_each(c, &server.clients, link) if (c->id == wfling.id) return c;
	return NULL;
}

// moves c (and its group, the camera) by dx dy for one step of a coast
static void canvas_window_step(Monitor *m, Client *c, double dx, double dy,
							   bool rest, bool alone, bool follow) {
	if (follow)
		canvas_shift(m, dx, dy);
	c->canvas_geom.x += dx;
	c->canvas_geom.y += dy;
	c->float_geom =
		canvas_rect_to_layout(m, c->canvas_geom.x, c->canvas_geom.y,
							  c->canvas_geom.width, c->canvas_geom.height);
	resize(c, c->float_geom, (ResizeOpts){.interact = !rest});
	if (!alone)
		canvas_group_follow(c, dx, dy, false);
}

static void canvas_window_fling_step(Monitor *m, Client *c, double dx,
									 double dy, bool rest) {
	canvas_window_step(m, c, dx, dy, rest, wfling.alone, wfling.follow);
}


static Client *canvas_client_by_id(uint32_t id) {
	Client *c = NULL;
	wl_list_for_each(c, &server.clients, link) if (c->id == id) return c;
	return NULL;
}

// one frame of the window pan on m, true while it still moves
static bool canvas_window_pan_tick(Monitor *m, int64_t now) {
	if (!wpan.id)
		return false;
	Client *c = canvas_client_by_id(wpan.id);
	if (!c || c->mon != m)
		return false;
	if (server.grab_client == c || c->iskilling || !canvas_on_plane(c) ||
		!VISIBLEON(c, m) || m->canvas_overview) {
		wpan.id = 0;
		memset(win_held, 0, sizeof(win_held));
		return false;
	}
	double dt = (double)(now - wpan.last_ms) / 1000.0;
	wpan.last_ms = now;
	if (dt <= 0.0) {
		wlr_output_schedule_frame(m->wlr_output);
		return true;
	}
	if (dt > CAM_MAX_DT)
		dt = 1.0 / 60.0;
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	double fx, fy, speed;
	bool forced = pan_held_force_in(win_held, &fx, &fy, &speed);
	if (forced) {
		// as the camera: a screen feel turned into canvas units at this zoom
		wpan.vx += fx * (CAM_KEY_ACCEL * speed / z) * dt;
		wpan.vy += fy * (CAM_KEY_ACCEL * speed / z) * dt;
	} else if (hypot(wpan.vx, wpan.vy) * z >= config.canvas_window_rest_speed) {
		// the keys are up: the free coast would stop speed / friction further
		// on. Snap that spot, as a fling does, and hand the coast to the fling,
		// which closes the same share of the distance left each frame as this
		// speed decays, so an unsnapped coast runs as before and a snapped one
		// heads for its spot from the start, with no jump at the end
		double f = config.canvas_window_friction;
		double tx = c->canvas_geom.x + wpan.vx / f;
		double ty = c->canvas_geom.y + wpan.vy / f;
		canvas_snap_point(c, m, &tx, &ty);
		if (wfling.id && wfling.id != c->id)
			canvas_window_fling_settle();
		wfling.id = c->id;
		wfling.tx = tx;
		wfling.ty = ty;
		wfling.last_ms = now;
		wfling.alone = wpan.alone;
		wfling.follow = wpan.follow;
		wpan.id = 0;
		wpan.vx = wpan.vy = 0.0;
		wlr_output_schedule_frame(m->wlr_output);
		return true;
	}
	if (!forced &&
		hypot(wpan.vx, wpan.vy) * z < config.canvas_window_rest_speed) {
		wpan.id = 0;
		wpan.vx = wpan.vy = 0.0;
		// the last step was interactive: settle the size the client has
		canvas_window_step(m, c, 0.0, 0.0, true, wpan.alone, wpan.follow);
		return false;
	}
	canvas_window_step(m, c, wpan.vx * dt, wpan.vy * dt, false, wpan.alone,
					   wpan.follow);
	double decay = exp(-config.canvas_window_friction * dt);
	wpan.vx *= decay;
	wpan.vy *= decay;
	wlr_output_schedule_frame(m->wlr_output);
	return true;
}

// a coasting window goes to its spot at once (another window starts one)
static void canvas_window_fling_settle(void) {
	Client *c = canvas_window_fling_client();
	if (c && c->mon && canvas_on_plane(c)) {
		canvas_window_fling_step(c->mon, c, wfling.tx - c->canvas_geom.x,
								 wfling.ty - c->canvas_geom.y, true);
		c->canvas_geom.x = wfling.tx;
		c->canvas_geom.y = wfling.ty;
		arrange(c->mon, false, false);
	}
	wfling.id = 0;
}

// canvas_move_window by keys: c coasts dx dy on, as a flung window does,
// slowed by canvas_window_friction. A second press while it still moves adds
// to where it goes. alone: its selection stays; follow: the camera comes along
static void canvas_window_glide(Client *c, double dx, double dy, bool alone,
								bool follow) {
	if (wfling.id && wfling.id != c->id)
		canvas_window_fling_settle();
	if (wfling.id == c->id) {
		wfling.tx += dx;
		wfling.ty += dy;
	} else {
		wfling.tx = c->canvas_geom.x + dx;
		wfling.ty = c->canvas_geom.y + dy;
		wfling.last_ms = get_now_in_ms();
	}
	wfling.id = c->id;
	wfling.alone = alone;
	wfling.follow = follow;
	c->canvas_layout_moving = false;
	wlr_output_schedule_frame(c->mon->wlr_output);
}

// canvas_pan_window,0,0 on a swipe: the window goes where the fingers go. The
// travel adds up between frames and moves the window once per frame, and the
// release coasts and snaps like a flung window
static struct {
	uint32_t id; // the window held, 0 for none
	bool alone, follow;
	double dx, dy; // travel not applied yet, screen pixels
	double sx, sy; // travel since the last speed sample
	double vx, vy; // screen pixels per second
	int64_t ms;	   // time of the last speed sample
} wswipe;

static bool canvas_window_swipe_tick(Monitor *m) {
	if (!wswipe.id)
		return false;
	Client *c = canvas_client_by_id(wswipe.id);
	if (c && c->mon != m)
		return false;
	if (!c || server.grab_client == c || c->iskilling || !canvas_on_plane(c) ||
		!VISIBLEON(c, m) || m->canvas_overview) {
		wswipe.id = 0;
		return false;
	}
	if (wswipe.dx == 0.0 && wswipe.dy == 0.0)
		return false; // fingers at rest, the next motion asks for a frame
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	double dx = wswipe.dx / z, dy = wswipe.dy / z;
	wswipe.dx = wswipe.dy = 0.0;
	canvas_window_step(m, c, dx, dy, false, wswipe.alone, wswipe.follow);
	return true;
}

void canvas_window_swipe_motion(double dx, double dy) {
	Client *c = wswipe.id ? canvas_client_by_id(wswipe.id) : NULL;
	if (!c || !c->mon)
		return;
	wswipe.dx += dx;
	wswipe.dy += dy;
	wswipe.sx += dx;
	wswipe.sy += dy;
	// events can arrive together, one alone then has no usable time step
	int64_t now = get_now_in_ms();
	double dt = (double)(now - wswipe.ms) / 1000.0;
	if (dt >= 0.004) {
		wswipe.vx = (wswipe.vx + wswipe.sx / dt) / 2.0;
		wswipe.vy = (wswipe.vy + wswipe.sy / dt) / 2.0;
		wswipe.sx = wswipe.sy = 0.0;
		wswipe.ms = now;
	}
	wlr_output_schedule_frame(c->mon->wlr_output);
}

void canvas_window_swipe_end(void) {
	Client *c = wswipe.id ? canvas_client_by_id(wswipe.id) : NULL;
	wswipe.id = 0;
	if (!c || !c->mon || server.grab_client == c || c->iskilling ||
		!canvas_active(c->mon) || !canvas_on_plane(c))
		return;
	Monitor *m = c->mon;
	int64_t now = get_now_in_ms();
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	double vx = wswipe.vx * config.canvas_window_fling;
	double vy = wswipe.vy * config.canvas_window_fling;
	// held still before the release, or slow: a drop, snapped where it is
	if (now - wswipe.ms > config.canvas_window_fling_window ||
		hypot(vx, vy) < config.canvas_window_rest_speed)
		vx = vy = 0.0;
	double f = config.canvas_window_friction;
	wfling.tx = c->canvas_geom.x + (wswipe.dx + vx / f) / z;
	wfling.ty = c->canvas_geom.y + (wswipe.dy + vy / f) / z;
	canvas_snap_point(c, m, &wfling.tx, &wfling.ty);
	wfling.id = c->id;
	wfling.last_ms = now;
	wfling.alone = wswipe.alone;
	wfling.follow = wswipe.follow;
	wlr_output_schedule_frame(m->wlr_output);
}

bool canvas_window_coasting(Client *c) {
	return c && wfling.id && wfling.id == c->id;
}

// one frame of the coast on m, true while it still moves
static bool canvas_window_fling_tick(Monitor *m, int64_t now) {
	if (!wfling.id)
		return false;
	Client *c = NULL, *found = NULL;
	wl_list_for_each(c, &server.clients, link) {
		if (c->id == wfling.id) {
			found = c;
			break;
		}
	}
	if (!found || found->mon != m)
		return false;
	c = found;
	// a grab, a close or a move off the canvas ends the coast where it is
	if (server.grab_client == c || c->iskilling || !canvas_on_plane(c) ||
		!VISIBLEON(c, m) || m->canvas_overview) {
		wfling.id = 0;
		return false;
	}
	double dt = (double)(now - wfling.last_ms) / 1000.0;
	wfling.last_ms = now;
	if (dt <= 0.0) {
		wlr_output_schedule_frame(m->wlr_output);
		return true;
	}
	if (dt > CAM_MAX_DT)
		dt = 1.0 / 60.0;
	// close the distance left by the share friction takes this frame
	double k = 1.0 - exp(-config.canvas_window_friction * dt);
	double rx = wfling.tx - c->canvas_geom.x, ry = wfling.ty - c->canvas_geom.y;
	double dx = rx * k, dy = ry * k;
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	// under half a screen pixel left: on the spot
	bool rest = hypot(rx - dx, ry - dy) * z < 0.5;
	if (rest)
		dx = rx, dy = ry;
	canvas_window_fling_step(m, c, dx, dy, rest);
	if (rest) {
		wfling.id = 0;
		// it is on its snapped spot already: keep the exact canvas position,
		// not one rounded from the pixel box
		c->canvas_geom.x = wfling.tx;
		c->canvas_geom.y = wfling.ty;
		return false;
	}
	wlr_output_schedule_frame(m->wlr_output);
	return true;
}

bool canvas_camera_tick(Monitor *m) {
	if (!m || !canvas_active(m))
		return false;

	bool busy = false;
	int64_t now = get_now_in_ms();
	if (canvas_window_fling_tick(m, now))
		busy = true;
	if (canvas_window_pan_tick(m, now))
		busy = true;
	if (canvas_window_swipe_tick(m))
		busy = true;
	// a cascade gliding in canvas space needs a rigid arrange every frame until
	// it lands the last one puts every window on target
	if (m->canvas_layout_animating) {
		busy = true;
		if (now - m->canvas_layout_start >= m->canvas_layout_dur) {
			m->canvas_layout_animating = false;
			Client *c = NULL;
			wl_list_for_each(c, &server.clients, link) if (c->mon == m)
				c->canvas_layout_moving = false;
		}
	}
	double dt = (double)(now - m->cam_last_tick_ms) / 1000.0;
	// no time passed means nothing to integrate
	// this used to fake a 1/60 s here and a same millisecond frame lurched the
	// camera forward v/60 fast overlapping arrow presses hit it easily
	if (dt <= 0.0)
		dt = 0.0;
	else if (dt > CAM_MAX_DT)
		dt = 1.0 / 60.0;

	// translation
	// runs always even during a zoom because the two are separate and have to
	// compose
	bool dragging = server.cursor_mode == CurCanvasPan || gesture_panning;
	double fx, fy, fspeed;
	bool forced = pan_held_force(&fx, &fy, &fspeed);
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	double rest = CAM_MIN_VELOCITY / z;

	if (dragging) {
		// motion events drive the camera directly so nothing to integrate
		// keep frames coming so the drag stays smooth
		busy = true;
	} else if (forced || fabs(m->cam_vx) >= rest || fabs(m->cam_vy) >= rest) {
		if (forced) {
			// the constant is a screen feel so turn it into canvas units at the
			// current zoom speed scales the force so it scales terminal
			// velocity CAM_KEY_ACCEL * speed / CAM_FRICTION a magnitude of 10
			// cruises twice as fast as 5
			m->cam_vx += fx * (CAM_KEY_ACCEL * fspeed / z) * dt;
			m->cam_vy += fy * (CAM_KEY_ACCEL * fspeed / z) * dt;
		}
		canvas_shift(m, m->cam_vx * dt, m->cam_vy * dt);
		double decay = exp(-CAM_FRICTION * dt);
		m->cam_vx *= decay;
		m->cam_vy *= decay;
		busy = true;
	} else {
		m->cam_vx = 0.0;
		m->cam_vy = 0.0;
	}

	// zoom
	// eased through mango curves unlike translation which is physical
	// recomputing the camera from the anchor keeps the focal point fixed
	// panning shifted the anchor too so a pan mid zoom survives
	if (m->zoom_animating) {
		double t = m->zoom_anim_duration > 0
					   ? (double)(now - m->zoom_anim_start) /
							 (double)m->zoom_anim_duration
					   : 1.0;
		if (t >= 1.0) {
			t = 1.0;
			m->zoom_animating = false;
		}
		double f = find_animation_curve_at(t, MOVE);
		m->zoom = m->zoom_from + (m->zoom_target - m->zoom_from) * f;
		m->ov_blend =
			m->ov_blend_from + (m->ov_blend_to - m->ov_blend_from) * f;
		// the curve ends a hair short of 1, a closed overview kept a blend
		// of 9e-10 and every arrange after it ran the overview layout
		if (!m->zoom_animating)
			m->ov_blend = m->ov_blend_to;
		// interpolating the anchor too lets this do a pure camera move
		// with zoom_from == zoom_target the view glides to a new centre and
		// doesnt snap
		double ax =
			m->anchor_from_cx + (m->zoom_anchor_cx - m->anchor_from_cx) * f;
		double ay =
			m->anchor_from_cy + (m->zoom_anchor_cy - m->anchor_from_cy) * f;
		canvas_cam_for_centre(m, ax, ay, m->zoom);
		busy = true;
	}

	m->cam_last_tick_ms = now;
	if (!busy) {
		// the arranges while the camera moved skipped the snapshot, and with
		// canvas_cascade_anchor=viewport the result depends on where it stopped
		if (m->canvas_precompute_stale)
			canvas_precompute_note(m);
		return false;
	}

	// rigid is right for a plain camera move
	// wrong while a layout change eases in because no per window animation
	// makes cascade and overview teleport
	bool rigid = now >= m->layout_anim_until;

	pan_in_progress = true;
	camera_rigid = rigid;
	arrange(m, !rigid, false);
	camera_rigid = false;
	pan_in_progress = false;
	return true;
}

// eases the camera to a canvas point at the current zoom through mango
// animation curves used by fly-to centre-on-window and overview exit
void canvas_fly_to(Monitor *m, double cx, double cy, bool animate_layout) {
	if (!m)
		return;
	int64_t now = get_now_in_ms();
	// canvas_camera_fly_duration, else the move animation
	int32_t dur = config.canvas_camera_fly_duration > 0
					  ? config.canvas_camera_fly_duration
					  : (config.animation_duration_move > 0
							 ? config.animation_duration_move
							 : 300);
	// compose with an animation already running dont cancel it
	// fly-to restarts the shared animation clock so always writing zoom_target
	// = m->zoom threw away the target mid flight thats how leaving overview
	// lost its zoom restore exit animation still ran when arrange() to
	// pointer_process_motion() to client_focus() to canvas_follow_focus() made
	// a fly-to that pinned zoom at the overview scale same for the overview
	// blend so keep its destination and restart its clock from where it is
	bool inflight = m->zoom_animating;
	canvas_view_centre(m, &m->anchor_from_cx, &m->anchor_from_cy);
	m->zoom_anchor_cx = cx;
	m->zoom_anchor_cy = cy;
	m->zoom_from = m->zoom;
	if (!inflight)
		m->zoom_target = m->zoom;
	m->ov_blend_from = m->ov_blend;
	if (!inflight)
		m->ov_blend_to = m->ov_blend;
	m->zoom_anim_start = now;
	m->zoom_anim_duration = dur;
	m->zoom_animating = true;
	m->cam_last_tick_ms = now;
	if (animate_layout)
		m->layout_anim_until = now + dur;
	wlr_output_schedule_frame(m->wlr_output);
}

// dispatch actions

// canvas_pan,dx,dy pans while the key is held
// direction is the ratio and magnitude is the speed 5 is normal
int32_t canvas_pan_action(const Arg *arg) {
	Monitor *m = server.selected_monitor;
	if (!m || !canvas_active(m))
		return 0;

	// registers a held direction
	// force is applied per frame in canvas_camera_tick() while the key is down
	double nx = (double)arg->i, ny = (double)arg->i2;
	double len = sqrt(nx * nx + ny * ny);
	if (len == 0.0)
		return 0;
	// the magnitude is the speed so canvas_pan,-9,0 is faster than
	// canvas_pan,-5,0 CANVAS_PAN_REF_MAG 5 is normal because old bindings
	// carried 5 so canvas_pan,-1,0 is a fifth of normal now watch that when
	// copying old binds direction is normalised below so a diagonal never beats
	// an axis
	double speed = len / CANVAS_PAN_REF_MAG;
	// only a new hold from rest restarts the camera clock
	// restarting on every key repeat or overlapping press dropped part of a
	// frame and the speed wobbled once auto repeat kicked in a fresh hold still
	// resets it so a pan after a long idle skips a huge stale dt
	double hfx, hfy, hsp;
	double rest = CAM_MIN_VELOCITY / (m->zoom > 0.0 ? m->zoom : 1.0);
	bool moving = pan_held_force(&hfx, &hfy, &hsp) || m->zoom_animating ||
				  fabs(m->cam_vx) >= rest || fabs(m->cam_vy) >= rest;
	// only a key bind press can be held because release ends it
	// from dfmsg or a mouse or axis or gesture bind there is no key and a hold
	// under a stale keycode never ended so those get one push to this pans
	// cruise speed never above what it had and friction stops it
	uint32_t key = server.binding_press_keycode;
	if (!key) {
		double v = CAM_KEY_ACCEL * speed / CAM_FRICTION /
				   (m->zoom > 0.0 ? m->zoom : 1.0);
		double cap = fmax(v, hypot(m->cam_vx, m->cam_vy));
		m->cam_vx += nx / len * v;
		m->cam_vy += ny / len * v;
		double now = hypot(m->cam_vx, m->cam_vy);
		if (now > cap) {
			m->cam_vx *= cap / now;
			m->cam_vy *= cap / now;
		}
	} else if (!pan_held_add(pan_held, key, nx / len, ny / len, speed)) {
		moving = true; // a key repeat so the clock is live
	}
	if (!moving)
		m->cam_last_tick_ms = get_now_in_ms();
	wlr_output_schedule_frame(m->wlr_output);
	return 0;
}

// canvas_center_window puts the focused window in the view middle
// camera moves and the window doesnt
int32_t canvas_center_window(const Arg *arg) {
	(void)arg;
	Monitor *m = server.selected_monitor;
	if (!m || !canvas_active(m))
		return 0;
	Client *c = m->sel;
	if (!canvas_on_plane(c))
		return 0;
	canvas_fly_to(m, c->canvas_geom.x + c->canvas_geom.width / 2.0,
				  c->canvas_geom.y + c->canvas_geom.height / 2.0, false);
	return 0;
}

// keyboard move and resize

// on the plane and has a position a bind can change
static bool canvas_editable(Client *c) {
	return c && c->mon && canvas_active(c->mon) && !c->isfullscreen &&
		   !c->ismaximizescreen && !c->iskilling && !c->isminimized &&
		   (c->isfloating || (canvas_on_plane(c) && c->canvas_placed));
}

// the size a client will accept, frame included. asking for less than its
// minimum would leave canvas_resize_pending waiting for good
static void canvas_clamp_size(Client *c, double *w, double *h) {
	double bw2 = 2.0 * config.borderpx;
	double min = 32.0 + bw2;
	double minw = min, minh = min, maxw = 0.0, maxh = 0.0;
	if (!client_is_x11(c)) {
		struct wlr_xdg_toplevel_state *s = &c->surface.xdg->toplevel->current;
		minw = fmax(minw, s->min_width + bw2);
		minh = fmax(minh, s->min_height + bw2);
		maxw = s->max_width ? s->max_width + bw2 : 0.0;
		maxh = s->max_height ? s->max_height + bw2 : 0.0;
	}
	*w = fmax(*w, minw);
	*h = fmax(*h, minh);
	if (maxw > 0.0)
		*w = fmin(*w, maxw);
	if (maxh > 0.0)
		*h = fmin(*h, maxh);
}

// one keyboard edit: move by dx,dy, then change the size by dw,dh. ax and ay
// say which part of the window stays put while it changes size: 0 the
// left/top edge, 1 the right/bottom edge, 0.5 the middle
// scale > 0 sizes each window by that factor instead, keeping its shape
struct canvas_edit {
	double dx, dy, dw, dh;
	double ax, ay;
	double scale;
};

// w,h scaled by s, held to the size the client accepts: a limit on one side
// holds the other to the same factor, so the shape stays
static double canvas_clamp_scale(Client *c, double w, double h, double s) {
	double cw = w * s, ch = h * s;
	canvas_clamp_size(c, &cw, &ch);
	double sw = cw / w, sh = ch / h;
	return s < 1.0 ? fmax(sw, sh) : fmin(sw, sh);
}

// the new size of an edit: by dw,dh, or by the scale
static void canvas_edit_size(Client *c, const struct canvas_edit *e, double w0,
							 double h0, double *w, double *h) {
	if (e->scale > 0.0) {
		double s = canvas_clamp_scale(c, w0, h0, e->scale);
		*w = w0 * s, *h = h0 * s;
		return;
	}
	*w = w0 + e->dw, *h = h0 + e->dh;
	canvas_clamp_size(c, w, h);
}

static void canvas_edit_one(Client *c, const struct canvas_edit *e) {
	if (c->isfloating) {
		// not on the plane, so screen pixels
		struct wlr_box b = c->geom;
		double w, h;
		canvas_edit_size(c, e, b.width, b.height, &w, &h);
		b.x += (int32_t)lround(e->dx + (b.width - w) * e->ax);
		b.y += (int32_t)lround(e->dy + (b.height - h) * e->ay);
		b.width = (int32_t)w, b.height = (int32_t)h;
		c->iscustomsize = 1;
		c->float_geom = b;
		resize(c, b, (ResizeOpts){.interact = 0});
		return;
	}
	c->canvas_geom.x += e->dx;
	c->canvas_geom.y += e->dy;
	c->canvas_layout_moving = false;
	if (e->dw != 0.0 || e->dh != 0.0 || e->scale > 0.0) {
		double w, h;
		canvas_edit_size(c, e, c->canvas_geom.width, c->canvas_geom.height, &w,
						 &h);
		c->canvas_geom.x += (c->canvas_geom.width - w) * e->ax;
		c->canvas_geom.y += (c->canvas_geom.height - h) * e->ay;
		c->canvas_geom.width = w;
		c->canvas_geom.height = h;
		c->canvas_resize_pending = true;
		c->iscustomsize = 1;
	}
}

// a client named over ipc, else by arg->ui the selection or the focused window
static void canvas_edit(const Arg *arg, const struct canvas_edit *e) {
	Monitor *m = arg->tc ? arg->tc->mon : server.selected_monitor;
	if (!m || !canvas_active(m) || m->canvas_overview ||
		workspace_overview_is_active())
		return;
	bool done = false;
	if (!arg->tc && arg->ui != CANVAS_TARGET_FOCUSED) {
		Client *c = NULL;
		wl_list_for_each(c, &server.clients, link) {
			if (c->mon != m || !c->canvas_selected || !VISIBLEON(c, m) ||
				!canvas_editable(c))
				continue;
			canvas_edit_one(c, e);
			done = true;
		}
		if (!done && arg->ui == CANVAS_TARGET_SELECTED)
			return;
	}
	if (!done) {
		Client *c = arg->tc ? arg->tc : m->sel;
		if (!canvas_editable(c))
			return;
		canvas_edit_one(c, e);
	}
	arrange(m, false, false);
}

// the window that canvas_move_window and canvas_pan_window move on the plane:
// the first of the selection (alone false, the rest follow it), else the
// focused window, by arg->ui and arg->tc. NULL when there is none on the plane
static Client *canvas_move_lead(const Arg *arg, Monitor *m, bool *alone) {
	Client *lead = NULL, *c = NULL;
	*alone = true;
	if (!arg->tc && arg->ui != CANVAS_TARGET_FOCUSED) {
		wl_list_for_each(c, &server.clients, link) {
			if (c->mon == m && c->canvas_selected && VISIBLEON(c, m) &&
				canvas_editable(c) && !c->isfloating) {
				lead = c;
				*alone = false;
				break;
			}
		}
	}
	if (!lead && (arg->tc || arg->ui != CANVAS_TARGET_SELECTED)) {
		c = arg->tc ? arg->tc : m->sel;
		if (canvas_editable(c) && !c->isfloating &&
			(arg->tc || arg->ui == CANVAS_TARGET_FOCUSED ||
			 !c->canvas_selected))
			lead = c;
	}
	return lead;
}

bool canvas_window_swipe_begin(const Arg *arg) {
	Monitor *m = server.selected_monitor;
	if (!m || !canvas_active(m) || m->canvas_overview || server.grab_client ||
		workspace_overview_is_active())
		return false;
	bool alone;
	Client *lead = canvas_move_lead(arg, m, &alone);
	if (!lead)
		return false;
	// the fingers take over from a coast or a held key
	if (wfling.id && wfling.id != lead->id)
		canvas_window_fling_settle();
	wfling.id = 0;
	wpan.id = 0;
	memset(win_held, 0, sizeof(win_held));
	if (arg->ui2)
		m->cam_vx = m->cam_vy = 0.0;
	lead->canvas_layout_moving = false;
	memset(&wswipe, 0, sizeof(wswipe));
	wswipe.id = lead->id;
	wswipe.alone = alone;
	wswipe.follow = arg->ui2;
	wswipe.ms = get_now_in_ms();
	return true;
}

// canvas_pan_window,dx,dy[,target][,follow]: pushes the window (and its
// selection) like canvas_pan pushes the camera, while the key is held. The
// direction is dx dy, the magnitude the speed (5 is normal). Without a held
// key (dfmsg, a mouse bind) it is one push to cruise speed
int32_t canvas_pan_window(const Arg *arg) {
	Monitor *m = arg->tc ? arg->tc->mon : server.selected_monitor;
	if (!m || !canvas_active(m) || m->canvas_overview ||
		workspace_overview_is_active())
		return 0;
	double nx = (double)arg->i, ny = (double)arg->i2;
	double len = hypot(nx, ny);
	bool alone;
	Client *lead = canvas_move_lead(arg, m, &alone);
	if (len == 0.0 || !lead)
		return 0;
	int64_t now = get_now_in_ms();
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	double hfx, hfy, hsp;
	bool coasting = wfling.id == lead->id;
	if (coasting) {
		// a key while it coasts after a pan: it goes on from the speed it
		// still has (distance left times friction), it does not jump
		double f = config.canvas_window_friction;
		wpan.vx = (wfling.tx - lead->canvas_geom.x) * f;
		wpan.vy = (wfling.ty - lead->canvas_geom.y) * f;
		wpan.id = lead->id;
		wpan.last_ms = wfling.last_ms;
		wfling.id = 0;
	} else if (wfling.id) {
		canvas_window_fling_settle();
	}
	bool moving =
		coasting ||
		(wpan.id == lead->id &&
		 (pan_held_force_in(win_held, &hfx, &hfy, &hsp) ||
		  hypot(wpan.vx, wpan.vy) * z >= config.canvas_window_rest_speed));
	if (wpan.id != lead->id) {
		// another window: its push starts from rest
		wpan.vx = wpan.vy = 0.0;
		memset(win_held, 0, sizeof(win_held));
	}
	wpan.id = lead->id;
	wpan.alone = alone;
	wpan.follow = arg->ui2;
	lead->canvas_layout_moving = false;
	double speed = len / CANVAS_PAN_REF_MAG;
	uint32_t key = server.binding_press_keycode;
	if (!key) {
		// one push to the cruise speed of this pan, never above it
		double v = CAM_KEY_ACCEL * speed / config.canvas_window_friction / z;
		double cap = fmax(v, hypot(wpan.vx, wpan.vy));
		wpan.vx += nx / len * v;
		wpan.vy += ny / len * v;
		double got = hypot(wpan.vx, wpan.vy);
		if (got > cap) {
			wpan.vx *= cap / got;
			wpan.vy *= cap / got;
		}
	} else if (!pan_held_add(win_held, key, nx / len, ny / len, speed)) {
		moving = true; // a key repeat, the clock is live
	}
	if (!moving)
		wpan.last_ms = now;
	wlr_output_schedule_frame(m->wlr_output);
	return 0;
}

// canvas_move_window,dx,dy[,target][,follow]: a window on the canvas coasts
// there, slowed by canvas_window_friction; a floating one moves at once. The
// selection moves as one: its first window leads, the rest follow
int32_t canvas_move_window(const Arg *arg) {
	Monitor *m = arg->tc ? arg->tc->mon : server.selected_monitor;
	bool follow = arg->ui2;
	if (!m || !canvas_active(m) || m->canvas_overview ||
		workspace_overview_is_active())
		return 0;
	Client *c = NULL;
	bool alone;
	Client *lead = canvas_move_lead(arg, m, &alone);
	if (!lead) {
		// floating windows move at once
		canvas_edit(arg, &(struct canvas_edit){.dx = arg->i, .dy = arg->i2});
		return 0;
	}
	// a floating window in the selection is not on the plane: at once
	if (!alone) {
		wl_list_for_each(c, &server.clients, link) {
			if (c->mon == m && c->canvas_selected && VISIBLEON(c, m) &&
				canvas_editable(c) && c->isfloating)
				canvas_edit_one(c, &(struct canvas_edit){.dx = arg->i,
														 .dy = arg->i2});
		}
	}
	canvas_window_glide(lead, arg->i, arg->i2, alone, follow);
	return 0;
}

int32_t canvas_resize_window(const Arg *arg) {
	canvas_edit(arg, &(struct canvas_edit){.dw = arg->i, .dh = arg->i2});
	return 0;
}

// canvas_resize_edge,<left|right|up|down>,<px>: that side moves out by px
// (in by a negative px) and the side across from it stays
int32_t canvas_resize_edge(const Arg *arg) {
	double px = arg->i;
	struct canvas_edit e = {0};
	switch (arg->i2) {
	case CANVAS_SIDE_LEFT:
		e.dw = px, e.ax = 1.0;
		break;
	case CANVAS_SIDE_RIGHT:
		e.dw = px;
		break;
	case CANVAS_SIDE_UP:
		e.dh = px, e.ay = 1.0;
		break;
	default:
		e.dh = px;
		break;
	}
	canvas_edit(arg, &e);
	return 0;
}

// canvas_resize_aspect,<percent>: width and height by that percent about the
// middle of each window, so the shape stays
int32_t canvas_resize_aspect(const Arg *arg) {
	if (arg->i <= 0)
		return 0;
	canvas_edit(arg, &(struct canvas_edit){.scale = arg->i / 100.0,
										   .ax = 0.5,
										   .ay = 0.5});
	return 0;
}

// a resize drag of a canvas window works in canvas units, like the select
// band: the camera can pan or zoom while the button is held, and the edges
// that are not dragged must stay where they are on the canvas while the
// dragged ones follow the pointer. canvas() ends in pointer_process_motion(),
// so a camera move alone resizes again
static struct {
	bool active;
	uint32_t edge;
	int mode;		   // enum canvas_resize_mode
	double px, py;	   // press point, canvas units
	double x, y, w, h; // the window at the press, canvas units
} rsz;

// the mode of the next resize grab, set by canvas_resize_drag and taken once
// by pointer_begin_move_resize, so a later moveresize never inherits it
static int rsz_next = CANVAS_RESIZE_FREE;

int canvas_resize_take_mode(void) {
	int mode = rsz_next;
	rsz_next = CANVAS_RESIZE_FREE;
	return mode;
}

uint32_t canvas_resize_mode_edges(int mode) {
	switch (mode) {
	case CANVAS_RESIZE_HORIZONTAL:
		return WLR_EDGE_LEFT | WLR_EDGE_RIGHT;
	case CANVAS_RESIZE_VERTICAL:
		return WLR_EDGE_TOP | WLR_EDGE_BOTTOM;
	default:
		return WLR_EDGE_LEFT | WLR_EDGE_RIGHT | WLR_EDGE_TOP | WLR_EDGE_BOTTOM;
	}
}

// canvas_resize_drag,<free|horizontal|vertical>: a resize grab of the window
// under the pointer, like moveresize,curresize, in that mode
int32_t canvas_resize_drag(const Arg *arg) {
	if (server.cursor_mode != CurNormal && server.cursor_mode != CurPressed)
		return 0;
	Client *c = NULL;
	node_at_point(server.cursor->x, server.cursor->y, NULL, &c, NULL, NULL,
				  NULL, NULL);
	rsz_next = arg->i;
	pointer_begin_move_resize(c, CurResize, server.cursor->x, server.cursor->y,
							  0);
	rsz_next = CANVAS_RESIZE_FREE; // taken, or no window to take it
	return 0;
}

void canvas_resize_set_next_mode(int mode) { rsz_next = mode; }

bool canvas_resize_begin(Client *c, double x, double y, uint32_t edge,
						 int mode) {
	rsz.active = false;
	if (!c || !c->mon || !canvas_active(c->mon) || c->isfloating ||
		!canvas_on_plane(c))
		return false;
	canvas_to_plane(c->mon, x, y, &rsz.px, &rsz.py);
	rsz.x = c->canvas_geom.x, rsz.y = c->canvas_geom.y;
	rsz.w = c->canvas_geom.width, rsz.h = c->canvas_geom.height;
	rsz.edge = edge;
	rsz.mode = mode;
	rsz.active = true;
	// the rest of a selection resizes with it, like the bind edits do
	Client *o = NULL;
	wl_list_for_each(o, &server.clients, link) {
		o->canvas_rsz_follow = o != c && c->canvas_selected &&
							   o->canvas_selected && o->mon == c->mon &&
							   VISIBLEON(o, c->mon) && !o->isfloating &&
							   canvas_editable(o);
		o->canvas_rsz_from.x = o->canvas_geom.x;
		o->canvas_rsz_from.y = o->canvas_geom.y;
		o->canvas_rsz_from.width = o->canvas_geom.width;
		o->canvas_rsz_from.height = o->canvas_geom.height;
	}
	return true;
}

bool canvas_resize_active(void) { return rsz.active; }

void canvas_resize_end(void) {
	rsz.active = false;
	Client *o = NULL;
	wl_list_for_each(o, &server.clients, link) o->canvas_rsz_follow = false;
}

// c at x,y with size w,h in canvas units, shown at once like a drag frame
static void canvas_resize_place(Client *c, double x, double y, double w,
								double h) {
	c->canvas_geom.x = x, c->canvas_geom.y = y;
	c->canvas_geom.width = w, c->canvas_geom.height = h;
	c->iscustomsize = 1;
	c->float_geom = canvas_rect_to_layout(c->mon, x, y, w, h);
	resize(c, c->float_geom, (ResizeOpts){.interact = 1, .drag_edge = rsz.edge});
}

void canvas_resize_motion(Client *c, double x, double y) {
	if (!rsz.active || !c || !c->mon)
		return;
	double px, py;
	canvas_to_plane(c->mon, x, y, &px, &py);
	double dx = px - rsz.px, dy = py - rsz.py;
	double w = rsz.w, h = rsz.h;
	if (rsz.edge & WLR_EDGE_RIGHT)
		w += dx;
	else if (rsz.edge & WLR_EDGE_LEFT)
		w -= dx;
	if (rsz.edge & WLR_EDGE_BOTTOM)
		h += dy;
	else if (rsz.edge & WLR_EDGE_TOP)
		h -= dy;
	// which part stays put: the edge across from a dragged one, the middle
	// of an axis the drag does not hold (a side border in aspect mode)
	bool hx = rsz.edge & (WLR_EDGE_LEFT | WLR_EDGE_RIGHT);
	bool hy = rsz.edge & (WLR_EDGE_TOP | WLR_EDGE_BOTTOM);
	double ax = rsz.edge & WLR_EDGE_LEFT ? 1.0 : hx ? 0.0 : 0.5;
	double ay = rsz.edge & WLR_EDGE_TOP ? 1.0 : hy ? 0.0 : 0.5;
	bool aspect = rsz.mode == CANVAS_RESIZE_ASPECT;
	double s = 1.0;
	if (aspect) {
		// one factor for both axes: the one the pointer moved more
		double sx = w / rsz.w, sy = h / rsz.h;
		s = !hy || (hx && fabs(sx - 1.0) >= fabs(sy - 1.0)) ? sx : sy;
		s = canvas_clamp_scale(c, rsz.w, rsz.h, s);
		w = rsz.w * s, h = rsz.h * s;
	} else {
		canvas_clamp_size(c, &w, &h);
	}
	double nx = rsz.x + (rsz.w - w) * ax;
	double ny = rsz.y + (rsz.h - h) * ay;
	canvas_resize_place(c, nx, ny, w, h);
	// the selection: each window keeps its own shape and its own fixed edge,
	// and gets the same factor (aspect) or the same size change (the others)
	double dw = w - rsz.w, dh = h - rsz.h;
	Client *o = NULL;
	wl_list_for_each(o, &server.clients, link) {
		if (!o->canvas_rsz_follow || o->mon != c->mon || !canvas_editable(o))
			continue;
		__typeof__(o->canvas_rsz_from) f = o->canvas_rsz_from;
		double ow, oh;
		if (aspect) {
			double os = canvas_clamp_scale(o, f.width, f.height, s);
			ow = f.width * os, oh = f.height * os;
		} else {
			ow = f.width + dw, oh = f.height + dh;
			canvas_clamp_size(o, &ow, &oh);
		}
		canvas_resize_place(o, f.x + (f.width - ow) * ax,
							f.y + (f.height - oh) * ay, ow, oh);
	}
}

static void canvas_set_selected(Client *c, bool on) {
	if (c->canvas_selected == on)
		return;
	c->canvas_selected = on;
	client_update_border_color(c);
}

// adds or drops the focused window (or an ipc client) from the selection
int32_t canvas_select_window(const Arg *arg) {
	Client *c = arg->tc					  ? arg->tc
				: server.selected_monitor ? server.selected_monitor->sel
										  : NULL;
	if (arg->ui == CANVAS_MARK_NONE) {
		canvas_select_clear();
		return 0;
	}
	if (!c || !canvas_on_plane(c) || !c->canvas_placed)
		return 0;
	if (arg->ui == CANVAS_MARK_ONLY)
		canvas_select_clear();
	canvas_set_selected(c, arg->ui == CANVAS_MARK_TOGGLE
							   ? !c->canvas_selected
							   : arg->ui != CANVAS_MARK_REMOVE);
	return 0;
}

// canvas_focus_follows_camera pans to whatever the pointer focuses so the view
// follows you without a drag called from the sloppy focus path and does nothing
// unless the option is on the flight itself split out so the debounce timer can
// reach it everything is worked out when it runs not when focus changed the
// camera may have moved or the window may already be centred by then
static bool canvas_follow_fly(Client *c) {
	if (!c || !c->mon)
		return false;
	Monitor *m = c->mon;
	// a tag switch focuses the new tag's window before canvas() syncs the
	// tag camera: flying then saved this flight's target as the old tag's
	// camera and loaded the new tag's stale one, so each tag ended up on the
	// other tag's window. Sync first, so the flight starts from this tag's
	// own camera
	canvas_tag_camera_sync(m);

	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	double vw = (double)m->w.width / z, vh = (double)m->w.height / z;
	double wcx = c->canvas_geom.x + c->canvas_geom.width / 2.0;
	double wcy = c->canvas_geom.y + c->canvas_geom.height / 2.0;
	double vcx, vcy;
	canvas_view_centre(m, &vcx, &vcy);

	// small dead zone only so the camera doesnt jitter when the window is
	// already centred
	if (fabs(wcx - vcx) < vw * 0.05 && fabs(wcy - vcy) < vh * 0.05)
		return false;

	// already on the way there
	// restarting the clock only stretches the flight out one frame at a time
	if (m->zoom_animating && fabs(m->zoom_anchor_cx - wcx) < 1.0 &&
		fabs(m->zoom_anchor_cy - wcy) < 1.0)
		return false;

	canvas_fly_to(m, wcx, wcy, false);
	return true;
}

// debounce on the leading edge
// first focus change after a quiet time flies right away and only ones within
// the delay get held sweeping a row flies once then lands where the pointer
// stops only a real flight opens a quiet period so passing a centred window
// doesnt eat it client is kept by id since a window can close during the wait
// and zero delay arms nothing
static struct wl_event_source *follow_timer;
static uint32_t follow_pending_id;
static int64_t follow_last_fly_ms;

static int32_t canvas_follow_timer_fire(void *data) {
	(void)data;
	uint32_t want = follow_pending_id;
	follow_pending_id = 0;
	if (!want)
		return 0;

	Monitor *m = server.selected_monitor;
	if (!m || !canvas_active(m) || m->canvas_overview ||
		server.cursor_mode == CurCanvasPan || server.grab_client)
		return 0;

	Client *c = NULL, *found = NULL;
	wl_list_for_each(c, &server.clients, link) {
		if (c->id == want) {
			found = c;
			break;
		}
	}
	// focus has to still be where it was when the timer was armed
	if (found && found == m->sel && canvas_on_plane(found) &&
		VISIBLEON(found, m) && canvas_follow_fly(found))
		follow_last_fly_ms = get_now_in_ms();
	return 0;
}

void canvas_follow_focus(Client *c) {
	if (!c || !c->mon || !config.canvas_follow_focus || !canvas_active(c->mon))
		return;
	Monitor *m = c->mon;
	if (m->canvas_overview || server.cursor_mode == CurCanvasPan ||
		server.grab_client)
		return; // never fight a drag or hijack the overview
	// only windows the canvas positions
	// floating isnt on the plane and canvas() skips it so its canvas_geom is
	// stale or nothing flying at one sent the view to a bad coordinate
	if (!canvas_on_plane(c))
		return;

	// re-entry guard
	// arrange() ends in pointer_process_motion() to client_focus() to
	// canvas_follow_focus the camera tick calls arrange() every frame so each
	// frame re-armed the flight it was running camera never moved and it
	// rendered nonstop
	if (pan_in_progress)
		return;

	// small dead zone only so the camera doesnt jitter when the window is
	// already centred it was a quarter of the viewport and never fired to focus
	// a window with the pointer you can see it so its centre is nearly always
	// inside a quarter viewport of the middle the guard against twitching
	// blocked the feature
	if (config.canvas_follow_focus_delay > 0) {
		int64_t now = get_now_in_ms();
		if (now - follow_last_fly_ms >= config.canvas_follow_focus_delay) {
			// quiet long enough so this is the leading edge so go now
			// drop any trailing fire still armed or it yanks the camera again
			// after this lands
			follow_pending_id = 0;
			if (follow_timer)
				wl_event_source_timer_update(follow_timer, 0);
			if (canvas_follow_fly(c))
				follow_last_fly_ms = now;
			return;
		}

		// inside the quiet period so hold it for the trailing edge
		follow_pending_id = c->id;
		if (!follow_timer)
			follow_timer = wl_event_loop_add_timer(
				server.event_loop, canvas_follow_timer_fire, NULL);
		if (follow_timer) {
			wl_event_source_timer_update(follow_timer,
										 config.canvas_follow_focus_delay);
			return;
		}
		// no timer to be had so act like theres no delay
	}

	canvas_follow_fly(c);
}

// canvas_focus_dir,dx,dy focuses the nearest window in a direction
// nearest means in that direction or a far left window a pixel up wins a press
// of Up drop whats behind or outside a 45 degree cone then score along + 2 *
// across starts from the focused window or the view centre if none
int32_t canvas_focus_dir(const Arg *arg) {
	Monitor *m = server.selected_monitor;
	if (!m || !canvas_active(m))
		return 0;

	double dx = (double)arg->i, dy = (double)arg->i2;
	double len = sqrt(dx * dx + dy * dy);
	if (len == 0.0)
		return 0;
	dx /= len;
	dy /= len;

	double vx, vy, vw, vh;
	canvas_viewport(m, &vx, &vy, &vw, &vh);

	Client *cur = m->sel;
	// canvas_focus_dir_from=center steps from the window nearest the view
	// middle, so a camera panned away from focus navigates from what you see
	if (config.canvas_focus_dir_from) {
		// mid flight the view middle is where the camera is going, so quick
		// presses step on from the window just picked not one passed on the way
		double mx = vx + vw / 2.0, my = vy + vh / 2.0, bd = INFINITY;
		if (m->zoom_animating)
			mx = m->zoom_anchor_cx, my = m->zoom_anchor_cy;
		Client *c = NULL;
		cur = NULL;
		wl_list_for_each(c, &server.clients, link) {
			if (!VISIBLEON(c, m) || !ISFAKETILED(c) || !c->canvas_placed ||
				c->isminimized || !canvas_on_plane(c))
				continue;
			double ox = c->canvas_geom.x + c->canvas_geom.width / 2.0 - mx;
			double oy = c->canvas_geom.y + c->canvas_geom.height / 2.0 - my;
			if (ox * ox + oy * oy < bd)
				bd = ox * ox + oy * oy, cur = c;
		}
	}
	double rx, ry;
	if (canvas_on_plane(cur) && VISIBLEON(cur, m)) {
		rx = cur->canvas_geom.x + cur->canvas_geom.width / 2.0;
		ry = cur->canvas_geom.y + cur->canvas_geom.height / 2.0;
	} else {
		cur = NULL;
		rx = vx + vw / 2.0;
		ry = vy + vh / 2.0;
	}

	Client *best = NULL;
	double best_score = 0.0;
	Client *c = NULL;
	wl_list_for_each(c, &server.clients, link) {
		if (c == cur || !VISIBLEON(c, m) || !canvas_on_plane(c) ||
			c->isminimized)
			continue;
		double cx = c->canvas_geom.x + c->canvas_geom.width / 2.0;
		double cy = c->canvas_geom.y + c->canvas_geom.height / 2.0;
		double ox = cx - rx, oy = cy - ry;
		double along = ox * dx + oy * dy;
		if (along <= 0.0)
			continue; // behind or dead abeam
		double across = fabs(ox * -dy + oy * dx);
		if (across > along)
			continue; // outside the cone
		double score = along + 2.0 * across;
		if (!best || score < best_score) {
			best_score = score;
			best = c;
		}
	}
	if (!best)
		return 0;

	client_focus(best, 1);

	// bring it into view if its not already
	// follow focus may be off but a directional focus that leaves you on empty
	// canvas did half the job so only fires when the target is off screen and
	// windows already in view stay put
	// except with canvas_focus_dir_from=center which steps from the window in
	// the middle, so the target has to become that window or the next press
	// starts from the old one
	double l = vx, t = vy, r = l + vw, b = t + vh;
	if (config.canvas_focus_dir_from || best->canvas_geom.x < l ||
		best->canvas_geom.y < t ||
		best->canvas_geom.x + best->canvas_geom.width > r ||
		best->canvas_geom.y + best->canvas_geom.height > b)
		canvas_fly_to(m, best->canvas_geom.x + best->canvas_geom.width / 2.0,
					  best->canvas_geom.y + best->canvas_geom.height / 2.0,
					  false);
	return 0;
}

// canvas_reset_camera sends the camera to the canvas origin
// goes through canvas_fly_to() not a write to cam_x/cam_y
// a zoom or fly in flight recomputes the camera from its anchor next tick and a
// fling keeps integrating so a direct write got undone at once and the view
// snapped back or coasted off target is the view centre that leaves the camera
// at 0,0 at the zoom being flown to
int32_t canvas_reset_camera(const Arg *arg) {
	(void)arg;
	Monitor *m = server.selected_monitor;
	if (!m || !canvas_active(m))
		return 0;
	m->cam_vx = 0.0;
	m->cam_vy = 0.0;
	double z = m->zoom_animating ? m->zoom_target : m->zoom;
	canvas_fly_to(m, view_off_x(m) / z, view_off_y(m) / z, false);
	return 0;
}

// canvas_drag begins a camera pan
// bind it as a mousebind like mousebind=SUPER,btn_left,canvas_drag
// pointer grabs the plane and motion is handled in pointer_process_motion
int32_t canvas_drag(const Arg *arg) {
	(void)arg;
	Monitor *m = server.selected_monitor;
	if (!m || !canvas_active(m))
		return 0;

	server.grab_client = NULL;
	canvas_pan_begin(server.cursor->x, server.cursor->y);
	server.cursor_mode = CurCanvasPan;
	wlr_cursor_set_xcursor(server.cursor, server.cursor_manager, "grabbing");
	return 0;
}

// zoom

#define CANVAS_ZOOM_MIN 0.2
// 1.0 is native resolution and no magnification same as driftwm
// above 1.0 the compositor upsamples a 1x render so text is soft however you
// scale fixing that means clients re-render and re-layout every zoom step so no
// zooming out downsamples and seeing more is the point anyway
#define CANVAS_ZOOM_MAX 1.0

// scales one scene buffer to the camera zoom
// base size has to be stable across frames
// scaling buffer->dst_width compounds when the clip covers the whole surface
// and 7x4 became 1x1 and the window vanished so use the clip rect for the root
// surface and the surfaces own size for subsurfaces
struct canvas_zoom_ctx {
	double zoom;
	struct wlr_surface *root;
	int32_t root_w, root_h;
};

// the surface a subsurface scene subtree draws
// wlr_scene_subsurface_tree_create() gives every surface its own tree with its
// buffer plus a tree per child subsurface so the first scene_surface directly
// inside a tree is the surface that tree is for
static struct wlr_surface *canvas_subtree_surface(struct wlr_scene_tree *tree) {
	struct wlr_scene_node *n = NULL;
	wl_list_for_each(n, &tree->children, link) {
		if (n->type != WLR_SCENE_NODE_BUFFER)
			continue;
		struct wlr_scene_buffer *buf = wlr_scene_buffer_from_node(n);
		struct wlr_scene_surface *ss = wlr_scene_surface_try_from_buffer(buf);
		if (ss && ss->surface)
			return ss->surface;
	}
	return NULL;
}

// scale subsurface positions not just buffers
// wlroots offsets are unscaled so a subsurface 200px in stayed 200px and slid
// out of place terminals dont show it but browsers and CSD apps do done every
// frame from the output handler because a commit puts the old offset back
// (ox, oy) is the clip origin, the CSD margin. the xdg tree and the root
// buffer carry it unscaled and cancel, so a top level subsurface scales from
// there and not from the surface origin. scaling from 0 put librewolf's page
// 20 * (1 - z) up and left, and wlroots works out a subsurface clip from its
// tree position, so a root commit (focus change) and a page commit each left
// a different offset - the page jumped 6px at 73% until its next commit
// one that starts in the margin gets cut by wlroots, canvas_scale_buffer()
// scales that cut offset so it lands right either way
static void canvas_scale_subsurfaces(struct wlr_scene_node *node, double z,
									 int32_t ox, int32_t oy) {
	if (!node || node->type != WLR_SCENE_NODE_TREE)
		return;
	struct wlr_scene_tree *tree = wlr_scene_tree_from_node(node);
	struct wlr_scene_node *child = NULL;
	wl_list_for_each(child, &tree->children, link) {
		if (child->type != WLR_SCENE_NODE_TREE)
			continue;
		struct wlr_scene_tree *ct = wlr_scene_tree_from_node(child);
		struct wlr_surface *surf = canvas_subtree_surface(ct);
		if (surf) {
			struct wlr_subsurface *sub =
				wlr_subsurface_try_from_wlr_surface(surf);
			if (sub) {
				wlr_scene_node_set_position(
					child,
					ox + (int32_t)lround((double)(sub->current.x - ox) * z),
					oy + (int32_t)lround((double)(sub->current.y - oy) * z));
				// nested ones are relative to their parent surface
				canvas_scale_subsurfaces(child, z, 0, 0);
				continue;
			}
		}
		canvas_scale_subsurfaces(child, z, ox, oy);
	}
}

// the part of a surface a scene buffer still shows after the wlroots clip, in
// surface px. wlroots crops a subsurface that runs past the window clip by
// shrinking src_box, so a dest size from the whole surface stretched what was
// left over the cut part (100px of a subsurface hanging off the right edge
// drew 300px wide, past the border)
static struct wlr_fbox scene_buffer_visible_box(struct wlr_scene_buffer *buffer,
												struct wlr_surface *surface) {
	struct wlr_fbox vis = {0, 0, surface->current.width,
						   surface->current.height};
	struct wlr_fbox full, cur = buffer->src_box;
	wlr_surface_get_buffer_source_box(surface, &full);
	if (wlr_fbox_empty(&cur) || wlr_fbox_empty(&full))
		return vis;
	// same buffer to surface orientation wlroots uses for the crop
	int32_t bw = surface->current.buffer_width;
	int32_t bh = surface->current.buffer_height;
	wlr_fbox_transform(&full, &full, surface->current.transform, bw, bh);
	wlr_fbox_transform(&cur, &cur, surface->current.transform, bw, bh);
	vis.x = (cur.x - full.x) / full.width * vis.width;
	vis.y = (cur.y - full.y) / full.height * vis.height;
	vis.width *= cur.width / full.width;
	vis.height *= cur.height / full.height;
	return vis;
}

static void canvas_scale_buffer(struct wlr_scene_buffer *buffer, int32_t sx,
								int32_t sy, void *data) {
	(void)sx;
	(void)sy;
	const struct canvas_zoom_ctx *ctx = data;

	struct wlr_scene_surface *scene_surface =
		wlr_scene_surface_try_from_buffer(buffer);
	if (!scene_surface || !scene_surface->surface)
		return;

	struct wlr_surface *surface = scene_surface->surface;
	double base_w, base_h;
	if (surface == ctx->root) {
		base_w = ctx->root_w;
		base_h = ctx->root_h;
	} else {
		// a subsurface the clip cut keeps only its visible part, and wlroots
		// leaves the node at the cut offset in surface px so that scales too.
		// the root's offset cancels the xdg tree's unscaled one and stays
		struct wlr_fbox vis = scene_buffer_visible_box(buffer, surface);
		base_w = vis.width;
		base_h = vis.height;
		wlr_scene_node_set_position(&buffer->node,
									(int32_t)lround(vis.x * ctx->zoom),
									(int32_t)lround(vis.y * ctx->zoom));
	}

	// ceil not lround
	// frame inner edge is lround(base * zoom) and if content rounds down it
	// falls a pixel short the blend between black content and a light border
	// reads as a dark seam rounding outward makes it meet or overlap by 1px at
	// most and the border draws on top so you cant see it
	int32_t w = (int32_t)ceil(base_w * ctx->zoom - 1e-6);
	int32_t h = (int32_t)ceil(base_h * ctx->zoom - 1e-6);
	if (w > 0 && h > 0)
		wlr_scene_buffer_set_dest_size(buffer, w, h);
}

// zoom a wayland clients surfaces
// the clip has to stay because its offset is the CSD margin and dropping it
// shifted content down and right the clip size has to be un-zoomed because
// c->geom is scaled and the surface isnt or it crops instead of shrinks
// set_clip() sets dest_size as a side effect so scale dest_size after it not
// before
// every buffer under node, hidden ones too, with layout coordinates like
// wlr_scene_node_for_each_buffer(), which skips disabled nodes: a window
// scaled while hidden (the workspace overview close arranges the view before
// it shows the windows) kept its full size buffers and was drawn zoomed in
// for one frame when shown
static void canvas_each_buffer(struct wlr_scene_node *node, int lx, int ly,
							   wlr_scene_buffer_iterator_func_t fn,
							   void *data) {
	lx += node->x;
	ly += node->y;
	if (node->type == WLR_SCENE_NODE_BUFFER) {
		fn(wlr_scene_buffer_from_node(node), lx, ly, data);
	} else if (node->type == WLR_SCENE_NODE_TREE) {
		struct wlr_scene_tree *tree = wlr_scene_tree_from_node(node);
		struct wlr_scene_node *child;
		wl_list_for_each(child, &tree->children, link)
			canvas_each_buffer(child, lx, ly, fn, data);
	}
}

void canvas_apply_zoom_scale(Client *c) {
	if (!c || !c->mon || !c->scene || !c->scene_surface)
		return;
	// xwayland content is scaled by client_update_xwayland_clip() instead
	// it owns the source box and dest_size for the X11 root buffer and redoes
	// them after every commit scaling dest_size here too makes them fight over
	// the same buffer every frame
	if (client_is_x11(c))
		return;
	// also run while a window animation is going at zoom 1.0
	// frame still eases to its new size so content has to scale with it even at
	// native scale both conditions are false at rest so an idle canvas stays
	// free
	if (!canvas_zoomed(c->mon) &&
		!(canvas_active(c->mon) && c->animation.running))
		return;

	double z = c->mon->zoom;
	if (z <= 0.0)
		return;

	struct wlr_box clip;
	client_get_clip(c, &clip);

	// client_get_clip() takes width and height from c->geom which is already
	// scaled but the surface isnt right unscaled size is the clients own
	// logical window geometry not rebuilt from canvas_geom which drifts when a
	// client picks its own size like kitty rounding to cells that left content
	// inset from the frame at the bottom and right when zoomed in
	struct wlr_box wingeo = {0};
	client_get_geometry(c, &wingeo);
	if (wingeo.width > 0 && wingeo.height > 0) {
		clip.width = wingeo.width;
		clip.height = wingeo.height;
	}

	// never let the clip run past the surface or the window goes empty
	struct wlr_surface *surf = client_surface(c);
	if (surf) {
		if (clip.x + clip.width > surf->current.width)
			clip.width = surf->current.width - clip.x;
		if (clip.y + clip.height > surf->current.height)
			clip.height = surf->current.height - clip.y;
	}
	if (clip.width <= 0 || clip.height <= 0)
		return;

	wlr_scene_subsurface_tree_set_clip(&c->scene_surface->node, &clip);

	// scale the content to the frame actually on screen not the camera zoom
	// the border draws from c->animation.current which eases and trails its
	// target scaling by m->zoom put content at full size at once and it spilled
	// past the border during overview exit and fly to focus width only so two
	// axes rounding differently cant squash the aspect ratio
	int32_t frame_bw = 2 * (int32_t)canvas_frame_bw(c);
	if (wingeo.width > 0 && c->animation.current.width > frame_bw)
		z = (double)(c->animation.current.width - frame_bw) /
			(double)wingeo.width;

	struct canvas_zoom_ctx ctx = {
		.zoom = z,
		.root = surf,
		.root_w = clip.width,
		.root_h = clip.height,
	};
	canvas_each_buffer(&c->scene->node, 0, 0, canvas_scale_buffer, &ctx);
	canvas_scale_subsurfaces(&c->scene_surface->node, z, clip.x, clip.y);
}

// corner radius for a canvas client scaled by the camera
// it can scale safely because its one number given to the renderer from
// set_client_corner_location() unscaled a 12px radius at 25 percent zoom looked
// like 48px rounded and floored at zero and never bigger than the unzoomed
// radius
uint32_t canvas_corner_radius(Monitor *m) {
	if (!m || !canvas_active(m))
		return config.border_radius;
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	if (z >= 1.0)
		return config.border_radius;
	double r = (double)config.border_radius * z;
	return r > 0.0 ? (uint32_t)lround(r) : 0;
}

// border width for a canvas client is borderpx scaled by the camera
// so frame border and content shrink together and gaps stay the same on screen
// every write of c->bw goes through here and its plain borderpx off the canvas
// or at 100 percent worked out fresh every call so a stale scaled value cant
// stick or get clobbered floored at 1px so focus stays visible
uint32_t canvas_border_width(Monitor *m) {
	if (!m || !canvas_active(m) || m->zoom >= 1.0 || m->zoom <= 0.0 ||
		config.borderpx == 0)
		return config.borderpx;
	return border_frame_width(m->zoom);
}

// border width for one client. a floating window isnt on the plane, the
// camera doesnt scale it, so neither does its border (it went 4px to 2px at
// 50% while the window kept its size)
uint32_t canvas_client_border_width(Client *c) {
	if (c && c->isfloating)
		return config.borderpx;
	return canvas_border_width(c ? c->mon : NULL);
}

// border a canvas client is actually drawn with on screen
// 0 when it has none by the same tests resize_apply() uses to zero c->bw
// using canvas_border_width() anyway made a borderless window at 100 percent
// grow 2*borderpx every arrange resize_apply() configured it at the whole frame
// and the client committed that and the next arrange added the border again
// canvas_geom keeps the nominal border either way like the zoomed configure
// path that subtracts config.borderpx
uint32_t canvas_frame_bw(Client *c) {
	// fullscreen has no border (client_set_fullscreen zeroes c->bw): with the
	// border taken off, a fullscreen window on a zoomed canvas was drawn and
	// hit 2*border px too small
	if (c->no_border || c->iskilling || c->isfullscreen ||
		check_hit_no_border(c))
		return 0;
	return canvas_client_border_width(c);
}

bool canvas_zoomed(Monitor *m) {
	return m && m->zoom != 1.0 && canvas_active(m);
}

// the scale c's content is drawn at, so the pointer can be mapped back into
// it: the frame on screen over the client's own size, as
// canvas_apply_zoom_scale() and client_update_xwayland_clip() draw it. It is
// not the camera zoom: a fullscreen, maximized or floating window is drawn
// 1:1 on a zoomed canvas, and dividing by the zoom sent its clicks to a spot
// away from the pointer
double canvas_client_input_scale(Client *c) {
	if (!c || !c->mon || !canvas_active(c->mon))
		return 1.0;
	if (!canvas_zoomed(c->mon) && !c->animation.running)
		return 1.0;
	struct wlr_box wingeo = {0};
	client_get_geometry(c, &wingeo);
	int32_t frame = client_is_x11(c) ? 2 * (int32_t)c->bw
									 : 2 * (int32_t)canvas_frame_bw(c);
	if (wingeo.width <= 0 || c->animation.current.width <= frame)
		return c->mon->zoom > 0.0 ? c->mon->zoom : 1.0;
	return (double)(c->animation.current.width - frame) / (double)wingeo.width;
}

// canvas_zoom,relative,percent
// canvas_zoom,0,100 is absolute 100 percent
// canvas_zoom,1,125 is relative 125 percent of now
// applies a relative zoom step clamped and eased and pct is a percentage
static void canvas_zoom_by(Monitor *m, double pct);

// canvas_zoom_in and canvas_zoom_out step by config.canvas_zoom_step
int32_t canvas_zoom_in(const Arg *arg) {
	(void)arg;
	Monitor *m = server.selected_monitor;
	if (!m || !canvas_active(m))
		return 0;
	double step =
		config.canvas_zoom_step > 0.0 ? config.canvas_zoom_step : 112.0;
	canvas_zoom_by(m, step);
	return 0;
}

int32_t canvas_zoom_out(const Arg *arg) {
	(void)arg;
	Monitor *m = server.selected_monitor;
	if (!m || !canvas_active(m))
		return 0;
	double step =
		config.canvas_zoom_step > 0.0 ? config.canvas_zoom_step : 112.0;
	// inverse of the in step so in then out ends up exactly where it started
	canvas_zoom_by(m, 100.0 * 100.0 / step);
	return 0;
}

int32_t canvas_zoom_action(const Arg *arg) {
	Monitor *m = server.selected_monitor;
	if (!m || !canvas_active(m))
		return 0;
	double pct = (double)arg->i2;
	if (pct <= 0.0)
		return 0;
	if (arg->i) {
		canvas_zoom_by(m, pct);
	} else {
		// absolute so turn it into the relative step that gets there
		double base = m->zoom_animating ? m->zoom_target : m->zoom;
		if (base > 0.0)
			canvas_zoom_by(m, pct / base);
	}
	return 0;
}

static void canvas_zoom_by(Monitor *m, double pct) {
	if (!m || pct <= 0.0)
		return;

	bool inflight = m->zoom_animating;
	double base = inflight ? m->zoom_target : m->zoom;
	double target = base * (pct / 100.0);

	if (target < CANVAS_ZOOM_MIN)
		target = CANVAS_ZOOM_MIN;
	if (target > CANVAS_ZOOM_MAX)
		target = CANVAS_ZOOM_MAX;
	if (target == m->zoom && !m->zoom_animating)
		return;

	if (!m->zoom_animating) {
		// anchor only when starting fresh
		// re-deriving mid animation drifts the centre every notch
		canvas_view_centre(m, &m->zoom_anchor_cx, &m->zoom_anchor_cy);
	}
	// where the camera is starting from which isnt where its heading
	// mid animation zoom_anchor is where the running transition is going not
	// where the camera is copying it into anchor_from made the camera jump to
	// the overview centre on a scroll notch so start from where the camera
	// really is and keep heading where it was
	if (inflight) {
		canvas_view_centre(m, &m->anchor_from_cx, &m->anchor_from_cy);
	} else {
		m->anchor_from_cx = m->zoom_anchor_cx;
		m->anchor_from_cy = m->zoom_anchor_cy;
	}
	// hold the overview blend across a zoom step
	// ov_blend uses this same animation clock
	// leaving ov_blend_from/to at whatever the last overview transition wrote
	// made every notch replay that transition windows snapped to true positions
	// at t=0 and eased back to compressed a twitch every step for as long as a
	// stale ov_blend_to sat there
	m->ov_blend_from = m->ov_blend;
	if (!inflight)
		m->ov_blend_to = m->ov_blend;
	m->zoom_from = m->zoom;
	m->zoom_target = target;
	m->zoom_anim_start = get_now_in_ms();
	m->zoom_anim_duration = config.animation_duration_move > 0
								? config.animation_duration_move
								: 300;
	m->zoom_animating = true;
	m->cam_last_tick_ms = get_now_in_ms();
	wlr_output_schedule_frame(m->wlr_output);
}

// a pinch follows the fingers with no easing, scale about the view centre and
// pan by how far the fingers travelled
void canvas_pinch(Monitor *m, double factor, double dx, double dy) {
	if (!m || !canvas_active(m) || !(factor > 0.0) || !(m->zoom > 0.0))
		return;
	double cx, cy;
	canvas_view_centre(m, &cx, &cy);
	cx -= dx / m->zoom;
	cy -= dy / m->zoom;
	double z = m->zoom * factor;
	if (z < CANVAS_ZOOM_MIN)
		z = CANVAS_ZOOM_MIN;
	if (z > CANVAS_ZOOM_MAX)
		z = CANVAS_ZOOM_MAX;

	m->zoom = m->zoom_target = z;
	m->zoom_animating = false;
	m->cam_vx = m->cam_vy = 0.0;
	m->zoom_anchor_cx = cx;
	m->zoom_anchor_cy = cy;
	canvas_cam_for_centre(m, cx, cy, z);

	pan_in_progress = true;
	camera_rigid = true;
	arrange(m, false, false);
	camera_rigid = false;
	pan_in_progress = false;
	wlr_output_schedule_frame(m->wlr_output);
}

// only does something bound to a pinch, trackpad.c drives it
int32_t canvas_pinch_zoom(const Arg *arg) {
	(void)arg;
	return 0;
}

// overview

// log distance compression
// zoom to fit is useless on an infinite plane because one far window makes the
// rest specks so remap each windows distance from the centroid r' = k * ln(1 +
// r/k) near identity for small r and a window ten times further lands only
// about 2.4x further out direction is untouched and canvas_geom is never
// written so leaving restores the real layout canvas_overview_compression is k
// default 1200 canvas units

static void canvas_overview_centroid(Monitor *m, double *ox, double *oy) {
	double sx = 0.0, sy = 0.0;
	int n = 0;
	Client *c = NULL;
	wl_list_for_each(c, &server.clients, link) {
		if (!VISIBLEON(c, m) || !ISFAKETILED(c))
			continue;
		sx += c->canvas_geom.x + c->canvas_geom.width / 2.0;
		sy += c->canvas_geom.y + c->canvas_geom.height / 2.0;
		n++;
	}
	*ox = n ? sx / n : m->cam_x;
	*oy = n ? sy / n : m->cam_y;
}

// works out every windows overview position for this frame compress then push
// apart compression alone stacks windows because pulling everything to a
// centroid is what makes far things collide so after it a few relax passes push
// overlapping pairs apart along the line between their centres results are
// cached on the client for the frame canvas_geom is never touched so leaving
// restores the real layout
static void canvas_overview_layout_windows(Monitor *m) {
	Client *list[64];
	int n = 0;
	Client *c = NULL;
	wl_list_for_each(c, &server.clients, link) {
		if (!VISIBLEON(c, m) || !ISFAKETILED(c) || n >= 64)
			continue;
		canvas_overview_point(m, c->canvas_geom.x, c->canvas_geom.y, &c->ov_x,
							  &c->ov_y);
		list[n++] = c;
	}
	if (n < 2)
		return;

	const double gap = config.canvas_overview_spacing;
	for (int pass = 0; pass < 12; pass++) {
		bool moved = false;
		for (int i = 0; i < n; i++) {
			for (int j = i + 1; j < n; j++) {
				Client *a = list[i], *b = list[j];
				double aw = a->canvas_geom.width, ah = a->canvas_geom.height;
				double bw = b->canvas_geom.width, bh = b->canvas_geom.height;
				double acx = a->ov_x + aw / 2.0, acy = a->ov_y + ah / 2.0;
				double bcx = b->ov_x + bw / 2.0, bcy = b->ov_y + bh / 2.0;
				double dx = bcx - acx, dy = bcy - acy;
				double ox = (aw + bw) / 2.0 + gap - fabs(dx);
				double oy = (ah + bh) / 2.0 + gap - fabs(dy);
				if (ox <= 0.0 || oy <= 0.0)
					continue; // not overlapping
				// separate along the shallower axis
				// smaller correction disturbs the remembered arrangement least
				if (ox < oy) {
					double push = (dx >= 0 ? ox : -ox) / 2.0;
					a->ov_x -= push;
					b->ov_x += push;
				} else {
					double push = (dy >= 0 ? oy : -oy) / 2.0;
					a->ov_y -= push;
					b->ov_y += push;
				}
				moved = true;
			}
		}
		if (!moved)
			break;
	}
}

// canvas_overview_mode=clusters
// compress the distances between clusters with the log but keep each clusters
// own layout linear each window moves by its cluster offset so an island looks
// like it does on the canvas just nearer the others clusters that end up
// overlapping get pushed apart as rigid blocks canvas_overview_spacing apart
// along the shallower axis
static void canvas_overview_layout_clusters(Monitor *m) {
	Client *ids[64];
	pack_rect r[64];
	int n = canvas_cluster(m, NULL, ids, r);
	if (n == 0)
		return;
	// true clusters keep their layout
	// loose windows groups below canvas_cluster_min_size are each spaced out
	// alone
	int lab[64];
	int nl = canvas_cluster_labels(m, r, n, lab);
	for (int i = 0; i < n; i++)
		if (lab[i] < 0)
			lab[i] = nl++;
	double bx0[64], by0[64], bx1[64], by1[64], offx[64], offy[64];
	for (int l = 0; l < nl; l++)
		bx0[l] = by0[l] = 1e18, bx1[l] = by1[l] = -1e18;
	for (int i = 0; i < n; i++) {
		int l = lab[i];
		bx0[l] = fmin(bx0[l], r[i].x), by0[l] = fmin(by0[l], r[i].y);
		bx1[l] = fmax(bx1[l], r[i].x + r[i].w);
		by1[l] = fmax(by1[l], r[i].y + r[i].h);
	}
	for (int l = 0; l < nl; l++) {
		double cx = (bx0[l] + bx1[l]) / 2, cy = (by0[l] + by1[l]) / 2, px, py;
		canvas_overview_point(m, cx, cy, &px, &py);
		offx[l] = px - cx, offy[l] = py - cy;
	}
	const double gap = config.canvas_overview_spacing;
	for (int pass = 0; pass < 12; pass++) {
		bool moved = false;
		for (int a = 0; a < nl; a++)
			for (int b = a + 1; b < nl; b++) {
				double aw = bx1[a] - bx0[a], ah = by1[a] - by0[a];
				double bw = bx1[b] - bx0[b], bh = by1[b] - by0[b];
				double acx = bx0[a] + offx[a] + aw / 2,
					   acy = by0[a] + offy[a] + ah / 2;
				double bcx = bx0[b] + offx[b] + bw / 2,
					   bcy = by0[b] + offy[b] + bh / 2;
				double dx = bcx - acx, dy = bcy - acy;
				double ox = (aw + bw) / 2 + gap - fabs(dx);
				double oy = (ah + bh) / 2 + gap - fabs(dy);
				if (ox <= 0.0 || oy <= 0.0)
					continue;
				if (ox < oy) {
					double push = (dx >= 0 ? ox : -ox) / 2;
					offx[a] -= push, offx[b] += push;
				} else {
					double push = (dy >= 0 ? oy : -oy) / 2;
					offy[a] -= push, offy[b] += push;
				}
				moved = true;
			}
		if (!moved)
			break;
	}
	for (int i = 0; i < n; i++) {
		ids[i]->ov_x = r[i].x + offx[lab[i]];
		ids[i]->ov_y = r[i].y + offy[lab[i]];
	}
}

void canvas_overview_layout(Monitor *m) {
	if (config.canvas_overview_mode == CANVAS_OVERVIEW_WINDOWS)
		canvas_overview_layout_windows(m);
	else
		canvas_overview_layout_clusters(m);
}

// leaves overview and goes to one window the click target
// frames it at the zoom the overview was entered from so picking a window puts
// you back at the scale you were working at
void canvas_overview_pick(Client *c) {
	if (!c || !c->mon || !c->mon->canvas_overview)
		return;
	Monitor *m = c->mon;
	m->canvas_overview = false;
	m->ov_blend_from = m->ov_blend;
	m->ov_blend_to = 0.0;
	canvas_view_centre(m, &m->anchor_from_cx, &m->anchor_from_cy);
	m->zoom_anchor_cx = c->canvas_geom.x + c->canvas_geom.width / 2.0;
	m->zoom_anchor_cy = c->canvas_geom.y + c->canvas_geom.height / 2.0;
	m->zoom_from = m->zoom;
	m->zoom_target = m->ov_restore_zoom;
	m->zoom_anim_start = get_now_in_ms();
	m->zoom_anim_duration = config.animation_duration_move > 0
								? config.animation_duration_move
								: 300;
	m->zoom_animating = true;
	m->cam_last_tick_ms = get_now_in_ms();
	wlr_output_schedule_frame(m->wlr_output);
}

void canvas_overview_point(Monitor *m, double x, double y, double *outx,
						   double *outy) {
	double cx, cy;
	canvas_overview_centroid(m, &cx, &cy);
	double dx = x - cx, dy = y - cy;
	double r = sqrt(dx * dx + dy * dy);
	if (r < 1e-6) {
		*outx = x;
		*outy = y;
		return;
	}
	double k = config.canvas_overview_compression;
	double rr = k * log(1.0 + r / k);
	double f = rr / r;
	*outx = cx + dx * f;
	*outy = cy + dy * f;
}

// frame the overview on the layout it actually shows compressed then relaxed
// measuring only the compressed positions framed the wrong box and cards left
// the screen edges measured 2 windows spanning x -6..1286 on 1280px starts the
// zoom and camera animation and is used on entry and after any layout change
// while open false when theres nothing to show
static bool canvas_overview_fit(Monitor *m) {
	double minx = 1e18, miny = 1e18, maxx = -1e18, maxy = -1e18;
	int n = 0;
	Client *c = NULL;
	canvas_overview_layout(m);
	wl_list_for_each(c, &server.clients, link) {
		if (!VISIBLEON(c, m) || !ISFAKETILED(c))
			continue;
		double px = c->ov_x, py = c->ov_y;
		if (px < minx)
			minx = px;
		if (py < miny)
			miny = py;
		if (px + c->canvas_geom.width > maxx)
			maxx = px + c->canvas_geom.width;
		if (py + c->canvas_geom.height > maxy)
			maxy = py + c->canvas_geom.height;
		n++;
	}
	if (n == 0)
		return false;

	const double margin = 1.0 + config.canvas_overview_margin / 100.0;
	double bw = (maxx - minx) * margin, bh = (maxy - miny) * margin;
	double zx = bw > 0 ? (double)m->w.width / bw : 1.0;
	double zy = bh > 0 ? (double)m->w.height / bh : 1.0;
	double target = zx < zy ? zx : zy;
	if (target > 1.0)
		target = 1.0; // never magnify
	if (target < CANVAS_ZOOM_MIN)
		target = CANVAS_ZOOM_MIN;

	canvas_view_centre(m, &m->anchor_from_cx, &m->anchor_from_cy);
	m->zoom_anchor_cx = (minx + maxx) / 2.0;
	m->zoom_anchor_cy = (miny + maxy) / 2.0;
	m->zoom_from = m->zoom;
	m->zoom_target = target;
	m->zoom_anim_start = get_now_in_ms();
	m->zoom_anim_duration = config.animation_duration_move > 0
								? config.animation_duration_move
								: 300;
	m->zoom_animating = true;
	m->cam_last_tick_ms = get_now_in_ms();
	wlr_output_schedule_frame(m->wlr_output);
	return true;
}

// each tag keeps its own camera
// what gets saved is where the camera is going, not where it is mid flight:
// the zoom or fly-to target, where a coasting pan comes to rest, and with the
// overview open the camera to come back to
static void canvas_tag_cam_save(Monitor *m) {
	uint32_t t = m->canvas_cam_tag;
	if (t >= PERTAG_SLOTS)
		return;
	struct Pertag *p = m->pertag;
	if (m->canvas_overview) {
		p->cam_cx[t] = m->ov_restore_cx;
		p->cam_cy[t] = m->ov_restore_cy;
		p->cam_zoom[t] = m->ov_restore_zoom;
	} else if (m->zoom_animating) {
		p->cam_cx[t] = m->zoom_anchor_cx;
		p->cam_cy[t] = m->zoom_anchor_cy;
		p->cam_zoom[t] = m->zoom_target;
	} else {
		canvas_view_centre(m, &p->cam_cx[t], &p->cam_cy[t]);
		p->cam_zoom[t] = m->zoom;
		// a coasting pan moves v*dt a frame while v decays by
		// exp(-CAM_FRICTION*dt), so it comes to rest v/CAM_FRICTION further on;
		// the load zeroes the velocity, so saving the spot as it is now froze a
		// tag switched away from mid coast short of where it was going
		if (server.cursor_mode != CurCanvasPan) {
			p->cam_cx[t] += m->cam_vx / CAM_FRICTION;
			p->cam_cy[t] += m->cam_vy / CAM_FRICTION;
		}
	}
	p->cam_saved[t] = true;
}

static void canvas_tag_cam_load(Monitor *m) {
	uint32_t t = m->canvas_cam_tag;
	struct Pertag *p = m->pertag;
	if (t >= PERTAG_SLOTS || !p->cam_saved[t])
		return;
	m->cam_vx = m->cam_vy = 0.0;
	m->zoom_animating = false;
	if (m->canvas_overview) {
		// the overview stays open and reframes the new tag
		m->ov_restore_cx = p->cam_cx[t];
		m->ov_restore_cy = p->cam_cy[t];
		m->ov_restore_zoom = p->cam_zoom[t];
		m->ov_blend_from = m->ov_blend;
		m->ov_blend_to = 1.0;
		canvas_overview_fit(m);
		return;
	}
	m->ov_blend = m->ov_blend_from = m->ov_blend_to = 0.0;
	m->zoom = m->zoom_target = p->cam_zoom[t];
	canvas_cam_for_centre(m, p->cam_cx[t], p->cam_cy[t], m->zoom);
	wlr_output_schedule_frame(m->wlr_output);
}

static bool wsov_capturing;
static uint32_t wsov_real_tag = UINT32_MAX;

// a tag switch moves the camera at once, the background glides from where it
// was last drawn to the new camera over the tag animation instead of jumping
static void canvas_bg_glide_start(Monitor *m) {
	// the workspace overview already drew the shader at the new camera
	if (wsov_capturing || workspace_overview_is_active() ||
		!config.animations || !config.animation_duration_tag || m->bg_w <= 0 ||
		m->bg_zoom <= 0.0)
		return;
	m->bg_glide_cx = m->bg_cam_x + view_off_x(m) / m->bg_zoom;
	m->bg_glide_cy = m->bg_cam_y + view_off_y(m) / m->bg_zoom;
	m->bg_glide_zoom = m->bg_zoom;
	m->bg_glide_start = get_now_in_ms();
	m->bg_glide = true;
}

// camera the background is drawn with, true while it is still gliding
bool canvas_bg_camera(Monitor *m, double *cam_x, double *cam_y, double *zoom) {
	*cam_x = m->cam_x, *cam_y = m->cam_y, *zoom = m->zoom;
	if (!m->bg_glide)
		return false;
	double t = (double)(get_now_in_ms() - m->bg_glide_start) /
			   config.animation_duration_tag;
	if (t >= 1.0 || !config.animation_duration_tag) {
		m->bg_glide = false;
		return false;
	}
	double e = find_animation_curve_at(t, TAG);
	double cx, cy;
	canvas_view_centre(m, &cx, &cy);
	cx = m->bg_glide_cx + (cx - m->bg_glide_cx) * e;
	cy = m->bg_glide_cy + (cy - m->bg_glide_cy) * e;
	*zoom = m->bg_glide_zoom + (m->zoom - m->bg_glide_zoom) * e;
	*cam_x = cx - view_off_x(m) / *zoom;
	*cam_y = cy - view_off_y(m) / *zoom;
	return true;
}

// called from canvas() so every path that changes curtag is covered
// a tag never visited starts from the camera you leave
void canvas_tag_camera_sync(Monitor *m) {
	uint32_t t = m->pertag->curtag;
	uint32_t old = m->canvas_cam_tag;
	if (t == old || t >= PERTAG_SLOTS)
		return;
	canvas_tag_cam_save(m);
	struct Pertag *p = m->pertag;
	if (!p->cam_saved[t] && old < PERTAG_SLOTS) {
		p->cam_cx[t] = p->cam_cx[old];
		p->cam_cy[t] = p->cam_cy[old];
		p->cam_zoom[t] = p->cam_zoom[old];
		p->cam_saved[t] = true;
	}
	m->canvas_cam_tag = t;
	script_tag_event(m); // config.wren Canvas.onTag, checked when idle
	if (!m->canvas_overview)
		canvas_bg_glide_start(m);
	canvas_tag_cam_load(m);
}

// workspace overview capture
// it arranges every tag in turn, framed like the canvas overview so no window
// is off its preview, then puts the real camera back
void canvas_wsov_begin(Monitor *m) {
	canvas_tag_camera_sync(m);
	wsov_capturing = true;
	canvas_tag_cam_save(m);
	wsov_real_tag = m->canvas_cam_tag;
	// framing lays every tag out at preview zoom keep the real boxes so
	// the restore arrange doesnt configure hidden windows at preview size
	Client *c;
	wl_list_for_each(c, &server.clients, link) {
		if (c->mon == m)
			c->canvas_wsov_geom = c->geom;
	}
}

void canvas_wsov_frame(Monitor *m) {
	m->canvas_cam_tag = m->pertag->curtag;
	m->ov_blend = m->ov_blend_from = m->ov_blend_to = 1.0;
	m->cam_vx = m->cam_vy = 0.0;
	if (canvas_overview_fit(m)) {
		m->zoom_animating = false;
		m->zoom = m->zoom_target;
		canvas_cam_for_centre(m, m->zoom_anchor_cx, m->zoom_anchor_cy, m->zoom);
	} else {
		m->zoom_animating = false;
		m->zoom = 1.0;
		canvas_cam_for_centre(m, 0.0, 0.0, 1.0);
	}
}

// box c has in a wsov preview framed with that camera
// same math as canvas() so recaptures between full captures agree with them,
// animation.current only knows the real camera
// e 0 is the real layout and 1 the overview one, opening the overview blends it
// border a canvas window has when the camera is at zoom z
int32_t canvas_preview_bw(Client *c, double z) {
	Monitor *m = c->mon;
	double saved = m->zoom;
	m->zoom = z; // border width scales with the camera
	int32_t cbw = (int32_t)canvas_frame_bw(c);
	m->zoom = saved;
	return cbw;
}

struct wlr_box canvas_preview_box(Client *c, double ov_x, double ov_y,
								  double cam_x, double cam_y, double z,
								  double e) {
	Monitor *m = c->mon;
	int32_t cbw = canvas_preview_bw(c, z);
	double inner = 2.0 * config.borderpx;
	double px = c->canvas_geom.x + (ov_x - c->canvas_geom.x) * e;
	double py = c->canvas_geom.y + (ov_y - c->canvas_geom.y) * e;
	return (struct wlr_box){
		.x = m->m.x + (int32_t)lround((px - cam_x) * z),
		.y = m->m.y + (int32_t)lround((py - cam_y) * z),
		.width = (int32_t)lround((c->canvas_geom.width - inner) * z) + 2 * cbw,
		.height =
			(int32_t)lround((c->canvas_geom.height - inner) * z) + 2 * cbw,
	};
}

// view centre and zoom tag t is shown with, a tag never visited gets the
// camera you are on like canvas_tag_camera_sync gives it
void canvas_tag_camera(Monitor *m, uint32_t t, double *cx, double *cy,
					   double *zoom) {
	struct Pertag *p = m->pertag;
	if (!wsov_capturing && t == m->canvas_cam_tag)
		canvas_tag_cam_save(m);
	uint32_t s = t < PERTAG_SLOTS && p->cam_saved[t]
					 ? t
					 : (wsov_capturing ? wsov_real_tag : m->canvas_cam_tag);
	if (s < PERTAG_SLOTS && p->cam_saved[s]) {
		*cx = p->cam_cx[s], *cy = p->cam_cy[s], *zoom = p->cam_zoom[s];
		return;
	}
	canvas_view_centre(m, cx, cy);
	*zoom = m->zoom;
}

void canvas_cam_at(Monitor *m, double cx, double cy, double zoom, double *cam_x,
				   double *cam_y) {
	*cam_x = cx - view_off_x(m) / zoom;
	*cam_y = cy - view_off_y(m) / zoom;
}

// tag t centred on c at the zoom the tag was left at, picking a window in the
// workspace overview lands like canvas_overview_pick
void canvas_tag_camera_focus(Monitor *m, uint32_t t, Client *c) {
	if (t >= PERTAG_SLOTS || !c || !c->canvas_placed)
		return;
	double cx, cy, z;
	canvas_tag_camera(m, t, &cx, &cy, &z);
	struct Pertag *p = m->pertag;
	p->cam_cx[t] = c->canvas_geom.x + c->canvas_geom.width / 2.0;
	p->cam_cy[t] = c->canvas_geom.y + c->canvas_geom.height / 2.0;
	p->cam_zoom[t] = z;
	p->cam_saved[t] = true;
	if (t == m->canvas_cam_tag)
		canvas_tag_cam_load(m);
}

// a window sent to an empty tag takes that tag's camera with it, so the tag
// opens on the window and not on the empty spot it was left at
void canvas_client_tags_changed(Client *c, uint32_t old_tags) {
	Monitor *m = c->mon;
	if (!m || !c->canvas_placed)
		return;
	uint32_t added = c->tags & ~old_tags & TAGMASK;
	// a tag never visited counts too: it has no camera of its own yet, and
	// would take the camera of whichever tag the switch comes from
	for (uint32_t t = 1; added && t < PERTAG_SLOTS; t++, added >>= 1) {
		if (!(added & 1))
			continue;
		uint32_t bit = 1u << (t - 1);
		bool empty = true;
		Client *o;
		wl_list_for_each(o, &server.clients, link) {
			if (o != c && o->mon == m && (o->tags & bit)) {
				empty = false;
				break;
			}
		}
		if (empty)
			canvas_tag_camera_focus(m, t, c);
	}
}

void canvas_wsov_end(Monitor *m) {
	Client *c;
	wl_list_for_each(c, &server.clients, link) {
		if (c->mon == m && c->canvas_wsov_geom.width > 0)
			c->geom = c->canvas_wsov_geom;
	}
	wsov_capturing = false;
	m->canvas_cam_tag = m->pertag->curtag;
	if (m->canvas_cam_tag < PERTAG_SLOTS &&
		m->pertag->cam_saved[m->canvas_cam_tag])
		canvas_tag_cam_load(m);
	else
		m->ov_blend = m->ov_blend_from = m->ov_blend_to = 0.0;
}

// canvas_overview toggles
// on entry compress distances and pick the zoom that frames the compressed
// extent on exit put the old camera back
int32_t canvas_overview(const Arg *arg) {
	(void)arg;
	Monitor *m = server.selected_monitor;
	if (!m || !canvas_active(m) || workspace_overview_is_active())
		return 0;

	if (m->canvas_overview) {
		m->canvas_overview = false;
		// aim the blend back at the true layout
		// without it toggling off inherited ov_blend_to = 1.0 from entry and
		// replayed the compression so Mod+Tab left windows stacked where the
		// overview put them
		m->ov_blend_from = m->ov_blend;
		m->ov_blend_to = 0.0;
		m->zoom_anchor_cx = m->ov_restore_cx;
		m->zoom_anchor_cy = m->ov_restore_cy;
		canvas_view_centre(m, &m->anchor_from_cx, &m->anchor_from_cy);
		m->zoom_from = m->zoom;
		m->zoom_target = m->ov_restore_zoom;
		m->zoom_anim_start = get_now_in_ms();
		m->zoom_anim_duration = config.animation_duration_move > 0
									? config.animation_duration_move
									: 300;
		m->zoom_animating = true;
		m->cam_last_tick_ms = get_now_in_ms();
		wlr_output_schedule_frame(m->wlr_output);
		return 0;
	}

	m->canvas_overview = true; // so the layout compresses while we measure
	m->ov_blend_from = m->ov_blend;
	m->ov_blend_to = 1.0;
	canvas_view_centre(m, &m->ov_restore_cx, &m->ov_restore_cy);
	m->ov_restore_zoom = m->zoom;
	if (!canvas_overview_fit(m)) {
		m->canvas_overview = false;
		m->ov_blend_to = 0.0;
	}
	return 0;
}

// the canvas overview with a letter on every window, press one to go to it
// same overview as canvas_overview, clicking still works while the letters are
// up and escape or pressing this again leaves
void begin_jump_mode(Monitor *m) { m->is_jump_mode = 1; }

void finish_jump_mode(Monitor *m) {
	if (!m->is_jump_mode)
		return;

	Client *c;
	wl_list_for_each(c, &server.clients, link) {
		if (c->mon != m)
			continue;

		c->jump_char = '\0';
		c->jump_keycodes = (MultiKeycode){0};

		if (c->jump_label_node && c->jump_label_node->scene->node.enabled) {
			wlr_scene_node_set_enabled(&c->jump_label_node->scene->node, false);
		}
	}
	m->is_jump_mode = 0;
}

int32_t canvas_jump(const Arg *arg) {
	Monitor *m = server.selected_monitor;
	if (!m || !canvas_active(m))
		return 0;
	if (m->canvas_overview && m->is_jump_mode)
		return canvas_overview(arg);
	if (!m->canvas_overview)
		canvas_overview(arg);
	if (!m->canvas_overview)
		return 0;

	const char *labels =
		config.jump_labels ? config.jump_labels : default_jump_labels;
	size_t n = labels ? strlen(labels) : 0, i = 0;
	begin_jump_mode(m);
	Client *c = NULL;
	wl_list_for_each(c, &server.clients, link) {
		if (i >= n)
			break;
		if (!VISIBLEON(c, m) || c->isunglobal || client_is_x11_popup(c) ||
			!c->jump_label_node)
			continue;
		c->jump_char = labels[i++];
		find_keycodes_for_char(c->jump_char, &c->jump_keycodes);
		char text[2] = {c->jump_char, '\0'};
		mango_jump_label_node_update(c->jump_label_node, text,
									 m->wlr_output->scale);
		canvas_jump_label_place(c);
	}
	return 0;
}

// cancel: one key (canvas_cancel_key, Escape) or canvas_cancel ends what is
// open or held, innermost first. Each kind can have its own key
// (canvas_<kind>_cancel_key), none turns its key off

// the held button of a cancelled grab: its release goes nowhere, as its
// press did
static uint32_t cancel_swallow;

bool canvas_cancel_take_release(uint32_t button) {
	if (!cancel_swallow || button != cancel_swallow)
		return false;
	cancel_swallow = 0;
	return true;
}

void canvas_select_save(void) {
	Client *c = NULL;
	wl_list_for_each(c, &server.clients, link) c->canvas_sel_saved =
		c->canvas_selected;
}

void canvas_select_restore(void) {
	Client *c = NULL;
	wl_list_for_each(c, &server.clients, link) {
		if (c->canvas_selected == c->canvas_sel_saved)
			continue;
		c->canvas_selected = c->canvas_sel_saved;
		client_update_border_color(c);
	}
}

void canvas_grab_save(Client *gc) {
	Client *c = NULL;
	wl_list_for_each(c, &server.clients, link) {
		c->canvas_cancel_saved =
			c == gc || (gc->canvas_selected && c->canvas_selected &&
						c->mon == gc->mon);
		if (!c->canvas_cancel_saved)
			continue;
		c->canvas_cancel_from.x = c->canvas_geom.x;
		c->canvas_cancel_from.y = c->canvas_geom.y;
		c->canvas_cancel_from.width = c->canvas_geom.width;
		c->canvas_cancel_from.height = c->canvas_geom.height;
		c->canvas_cancel_box = c->geom;
	}
}

static void select_cancel(void) {
	server.cursor_mode = CurNormal;
	wlr_cursor_set_xcursor(server.cursor, server.cursor_manager, "default");
	canvas_box_hide(&selbox);
	if (sel.m)
		ipc_canvas_select("cancel", sel.m, NULL, false);
	sel.m = NULL;
	click.armed = false;
	canvas_select_restore();
	cancel_swallow = grab_button;
}

static void pan_cancel(void) {
	Monitor *m = pan_monitor();
	pan_mon = NULL;
	server.cursor_mode = CurNormal;
	wlr_cursor_set_xcursor(server.cursor, server.cursor_manager, "default");
	if (m) {
		m->cam_vx = 0.0;
		m->cam_vy = 0.0;
		canvas_fly_to(m, pan_from_cx, pan_from_cy, false);
	}
	cancel_swallow = grab_button;
}

// a window move or resize grab ends with every window it moved back where
// the grab found it: no snap, no fling, no new tag or monitor
static void grab_cancel(void) {
	Client *gc = server.grab_client;
	bool move = server.cursor_mode == CurMove;
	uint32_t button = server.grab_button;
	canvas_drop_preview_hide();
	if (move)
		client_drag_card_cancel(gc);
	canvas_resize_end();
	server.cursor_mode = CurNormal;
	server.grab_client = NULL;
	server.grab_button = 0;
	server.grab_is_border_resize = false;
	server.start_drag_window = false;
	server.drop_to_group = false;
	if (move)
		client_drag_restore_state(gc);
	gc->drag_to_tile = false;
	if (server.drop_client) {
		server.drop_client->enable_drop_area_draw = false;
		client_set_drop_area(server.drop_client);
		server.drop_client = NULL;
	}
	Client *c = NULL;
	wl_list_for_each(c, &server.clients, link) {
		if (!c->canvas_cancel_saved)
			continue;
		c->canvas_cancel_saved = false;
		if (c->mon && canvas_active(c->mon) && !c->isfloating) {
			c->canvas_geom.x = c->canvas_cancel_from.x;
			c->canvas_geom.y = c->canvas_cancel_from.y;
			c->canvas_geom.width = c->canvas_cancel_from.width;
			c->canvas_geom.height = c->canvas_cancel_from.height;
			c->float_geom =
				canvas_rect_to_layout(c->mon, c->canvas_geom.x, c->canvas_geom.y,
									  c->canvas_geom.width,
									  c->canvas_geom.height);
		} else {
			c->float_geom = c->canvas_cancel_box;
		}
		// no grab client: resize glides it back
		resize(c, c->float_geom, (ResizeOpts){.interact = 0});
	}
	wlr_cursor_set_xcursor(server.cursor, server.cursor_manager, "default");
	mango_seat_pointer_clear_focus(server.seat);
	pointer_process_motion(0, NULL, 0, 0, 0, 0);
	cancel_swallow = button;
}

// what can be cancelled now, innermost first. what is the CANVAS_CANCEL_*
// whose key it takes, act how it ends
enum {
	ACT_DRAGSPAWN,
	ACT_SELECT,
	ACT_PAN,
	ACT_GRAB,
	ACT_WSOV_PRESS,
	ACT_SWITCHER,
	ACT_JUMP,
	ACT_OVERVIEW,
	ACT_WSOV,
};
struct cancel_item {
	int what, act;
};

static int cancel_items(struct cancel_item *out) {
	int n = 0;
	Monitor *m = server.selected_monitor;
	bool drawing = server.cursor_mode == CurCanvasSpawn && dsp.m;
	if (drawing)
		out[n++] = (struct cancel_item){CANVAS_CANCEL_DRAGSPAWN, ACT_DRAGSPAWN};
	if (server.cursor_mode == CurCanvasSelect)
		out[n++] = (struct cancel_item){CANVAS_CANCEL_SELECT, ACT_SELECT};
	if (server.cursor_mode == CurCanvasPan)
		out[n++] = (struct cancel_item){CANVAS_CANCEL_DRAG, ACT_PAN};
	if (server.cursor_mode == CurMove && server.grab_client)
		out[n++] = (struct cancel_item){CANVAS_CANCEL_MOVE, ACT_GRAB};
	if (server.cursor_mode == CurResize && server.grab_client)
		out[n++] = (struct cancel_item){CANVAS_CANCEL_RESIZE, ACT_GRAB};
	if (workspace_overview_pointer_is_pressed())
		out[n++] = (struct cancel_item){workspace_overview_press_selects()
											? CANVAS_CANCEL_SELECT
											: CANVAS_CANCEL_MOVE,
										ACT_WSOV_PRESS};
	if (!drawing && canvas_dragspawn_active())
		out[n++] = (struct cancel_item){CANVAS_CANCEL_DRAGSPAWN, ACT_DRAGSPAWN};
	if (switcher_is_active())
		out[n++] = (struct cancel_item){CANVAS_CANCEL_SWITCHER, ACT_SWITCHER};
	if (m && m->is_jump_mode)
		out[n++] = (struct cancel_item){CANVAS_CANCEL_JUMP, ACT_JUMP};
	else if (m && m->canvas_overview)
		out[n++] = (struct cancel_item){CANVAS_CANCEL_OVERVIEW, ACT_OVERVIEW};
	if (workspace_overview_is_active_on(m))
		out[n++] = (struct cancel_item){CANVAS_CANCEL_WORKSPACE_OVERVIEW,
										ACT_WSOV};
	return n;
}

static void cancel_run(int act) {
	switch (act) {
	case ACT_DRAGSPAWN:
		if (server.cursor_mode == CurCanvasSpawn && dsp.m)
			cancel_swallow = grab_button;
		dragspawn_cancel();
		break;
	case ACT_SELECT:
		select_cancel();
		break;
	case ACT_PAN:
		pan_cancel();
		break;
	case ACT_GRAB:
		grab_cancel();
		break;
	case ACT_WSOV_PRESS:
		cancel_swallow = workspace_overview_cancel_press();
		break;
	case ACT_SWITCHER:
		switcher_close();
		break;
	case ACT_JUMP:
		canvas_jump(&(Arg){0});
		break;
	case ACT_OVERVIEW:
		canvas_overview(&(Arg){0});
		break;
	case ACT_WSOV:
		workspace_overview_cancel(server.selected_monitor);
		break;
	}
}

static bool cancel_key_matches(int what, uint32_t mods, xkb_keysym_t sym,
							   uint32_t keycode) {
	const CancelKey *k = &config.canvas_cancel_keys[what];
	if (k->state == CANCEL_KEY_UNSET)
		k = &config.canvas_cancel_key;
	if (k->state != CANCEL_KEY_SET)
		return false;
	// the switcher is open while its modifier is held, so a key without
	// modifiers cancels it with that modifier down
	bool any_mods = what == CANVAS_CANCEL_SWITCHER && !k->mod;
	if (!any_mods && CLEANMASK(mods) != CLEANMASK(k->mod))
		return false;
	if (k->key.type == KEY_TYPE_CODE)
		return keycode == k->key.keycode.keycode1;
	return xkb_keysym_to_lower(sym) == xkb_keysym_to_lower(k->key.keysym);
}

// a key press: true when it was the cancel key of something open or held,
// which it then ended. Runs after the binds of an open view's key_mode and
// before all other binds, so other binds and the app get the key only while
// nothing it cancels is going on
bool canvas_cancel_key(uint32_t mods, xkb_keysym_t sym, uint32_t keycode) {
	if (server.session_locked)
		return false;
	struct cancel_item items[16];
	int n = cancel_items(items);
	for (int i = 0; i < n; i++)
		if (cancel_key_matches(items[i].what, mods, sym, keycode)) {
			cancel_run(items[i].act);
			return true;
		}
	return false;
}

// canvas_cancel[,kind]: from any bind, end the innermost thing that can be
// cancelled, or only that kind
int32_t canvas_cancel(const Arg *arg) {
	const char *only = arg ? arg->v : NULL;
	int what = -1;
	if (only && *only) {
		for (int i = 0; i < CANVAS_CANCEL_COUNT; i++)
			if (!strcmp(only, canvas_cancel_names[i]))
				what = i;
		if (what < 0)
			return 0;
	}
	struct cancel_item items[16];
	int n = cancel_items(items);
	for (int i = 0; i < n; i++)
		if (what < 0 || items[i].what == what) {
			cancel_run(items[i].act);
			break;
		}
	return 0;
}
