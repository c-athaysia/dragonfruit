// background precompute for cascade and auto placement, see canvas_precompute.h
// one worker thread, one job slot that only holds the newest snapshot so a
// burst of changes is one job, one result slot worker sleeps on a condition
// variable when idle so no wakeups results get read under the mutex so the main
// loop never gets woken either clients and monitors only cross threads as
// opaque ids for matching, the worker never dereferences them
#include "mango/layout/canvas_precompute.h"
#include "mango/common/server.h"
#include "mango/config/parse.h"
#include "mango/input/pointer.h"
#include "mango/layout/canvas.h"
#include "mango/manage/client.h"
#include "mango/manage/monitor.h"
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <string.h>

#define PC_MAX 64

typedef struct {
	Monitor *mon;
	uint64_t pack_sig, cascade_sig, place_sig;
	int n;
	Client *ids[PC_MAX];
	pack_rect r[PC_MAX];
	double gx, gy, seed_w, seed_h;
	int mode;		   // config.canvas_placement it was made for
	int scope;		   // config.canvas_cascade_scope
	int label[PC_MAX]; // cluster of each window, all 0 for scope all
	bool at_view;	   // canvas_cascade_anchor is viewport
	double vx, vy;	   // view centre, only set then
	double sep;		   // space a repacked cluster keeps from the others
} pc_snapshot;

typedef struct {
	pc_snapshot in;
	pack_rect packed[PC_MAX];	  // each cluster on its own
	pack_rect packed_all[PC_MAX]; // everything at once
	pack_rect final[PC_MAX];	  // where a cascade of its cluster puts it
	pack_rect final_all[PC_MAX];  // and where a cascade of everything does
	bool spot_ok[PC_MAX];
	double spot_x[PC_MAX], spot_y[PC_MAX];
} pc_result;

static pthread_mutex_t pc_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t pc_wake = PTHREAD_COND_INITIALIZER;
static bool pc_started, pc_pending;
static pc_snapshot pc_job, pc_last_sent;
static pc_result pc_done;
static bool pc_have_result;

// fnv-1a over values rounded to 1/100 of a canvas unit
static uint64_t mix(uint64_t h, double v) {
	int64_t q = llround(v * 100.0);
	for (int i = 0; i < 8; i++) {
		h ^= (uint64_t)((q >> (8 * i)) & 0xff);
		h *= 1099511628211ull;
	}
	return h;
}

static void snapshot(Monitor *m, Client *exclude, pc_snapshot *s) {
	s->mon = m;
	s->n = canvas_cluster(m, exclude, s->ids, s->r);
	s->gx = server.enable_gaps ? m->gappih : 0;
	s->gy = server.enable_gaps ? m->gappiv : 0;
	// the usual size, a window with its own rule size misses and searches live
	canvas_spawn_size(NULL, m, &s->seed_w, &s->seed_h);
	s->mode = config.canvas_placement;
	s->scope = config.canvas_cascade_scope;
	if (s->scope == CANVAS_SCOPE_CLUSTER)
		canvas_cluster_labels(m, s->r, s->n, s->label);
	else
		memset(s->label, 0, sizeof(s->label));
	// cascade depends on which windows and their sizes
	// placement also depends on positions and the size a new window would get
	uint64_t h = 1469598103934665603ull;
	h = mix(h, (double)(uintptr_t)m);
	h = mix(h, s->gx);
	h = mix(h, s->gy);
	// and per cluster on which windows are in it
	// moving a window inside its cluster keeps the arrangement, moving it to
	// another one doesnt
	h = mix(h, s->scope);
	for (int i = 0; i < s->n; i++) {
		h = mix(h, (double)(uintptr_t)s->ids[i]);
		h = mix(h, s->r[i].w);
		h = mix(h, s->r[i].h);
		h = mix(h, s->label[i]);
	}
	s->pack_sig = h;
	// the finished cascade also depends on where everything is
	s->at_view = config.canvas_cascade_anchor == CANVAS_ANCHOR_VIEWPORT;
	s->vx = s->vy = 0.0;
	if (s->at_view)
		canvas_view_centre(m, &s->vx, &s->vy);
	s->sep = canvas_cluster_reach(m) + 1.0;
	for (int i = 0; i < s->n; i++) {
		h = mix(h, s->r[i].x);
		h = mix(h, s->r[i].y);
	}
	h = mix(h, s->at_view);
	h = mix(h, s->vx);
	h = mix(h, s->vy);
	h = mix(h, s->sep);
	s->cascade_sig = h;
	h = mix(h, s->seed_w);
	h = mix(h, s->seed_h);
	h = mix(h, s->mode);
	s->place_sig = h;
}

// finishes the cascade of cluster l, or of every window for l < 0
static void finish(const pc_snapshot *in, const pack_rect *packed, int l,
				   pack_rect *out) {
	pack_rect r[PC_MAX], from[PC_MAX], fixed[PC_MAX];
	int idx[PC_MAX], k = 0, f = 0;
	double x0 = 1e18, y0 = 1e18, x1 = -1e18, y1 = -1e18;
	for (int i = 0; i < in->n; i++) {
		const pack_rect *a = &in->r[i];
		if (l >= 0 && in->label[i] != l) {
			fixed[f++] = *a;
			continue;
		}
		idx[k] = i, r[k] = packed[i], from[k++] = *a;
		x0 = fmin(x0, a->x), y0 = fmin(y0, a->y);
		x1 = fmax(x1, a->x + a->w), y1 = fmax(y1, a->y + a->h);
	}
	pack_cascade(r, from, k, in->at_view ? in->vx : (x0 + x1) / 2,
				 in->at_view ? in->vy : (y0 + y1) / 2, fixed, f, in->sep);
	for (int j = 0; j < k; j++)
		out[idx[j]] = r[j];
}

static void compute(const pc_snapshot *in, pc_result *out) {
	out->in = *in;
	// each cluster packed on its own, one cluster is everything for scope all
	// positions are relative to that clusters packing
	int nl = 0;
	for (int i = 0; i < in->n; i++)
		nl = in->label[i] + 1 > nl ? in->label[i] + 1 : nl;
	memcpy(out->packed_all, in->r, sizeof(pack_rect) * in->n);
	pack_min_perimeter(out->packed_all, in->n, in->gx, in->gy);
	for (int l = 0; l < nl; l++) {
		pack_rect sub[PC_MAX];
		int idx[PC_MAX], k = 0;
		for (int i = 0; i < in->n; i++)
			if (in->label[i] == l)
				idx[k] = i, sub[k++] = in->r[i];
		pack_min_perimeter(sub, k, in->gx, in->gy);
		for (int j = 0; j < k; j++)
			out->packed[idx[j]] = sub[j];
	}
	// whichever window is focused at the keypress, its answer is here
	finish(in, out->packed_all, -1, out->final_all);
	for (int l = 0; l < nl; l++)
		finish(in, out->packed, l, out->final);
	// per window, where a new one goes if THAT window is the anchor
	// (auto-focused / auto-recent, on its border) or the focused one
	// (auto-compact, anywhere, ties toward it) same fallback as
	// canvas_seed_client
	for (int i = 0; i < in->n; i++) {
		const pack_rect *a = &in->r[i];
		double cx = a->x + a->w / 2, cy = a->y + a->h / 2;
		bool ok = false;
		if (in->mode == CANVAS_PLACE_COMPACT)
			ok = pack_place_compact(in->r, in->n, in->seed_w, in->seed_h,
									in->gx, in->gy, cx, cy, &out->spot_x[i],
									&out->spot_y[i]);
		else
			ok = pack_place_adjacent(in->r, in->n, i, in->seed_w, in->seed_h,
									 in->gx, in->gy, &out->spot_x[i],
									 &out->spot_y[i]);
		if (!ok)
			ok = pack_place_cluster(in->r, in->n, in->seed_w, in->seed_h,
									in->gx, in->gy, cx, cy, &out->spot_x[i],
									&out->spot_y[i]);
		out->spot_ok[i] = ok;
	}
}

static void *worker(void *arg) {
	(void)arg;
	static pc_snapshot job; // worker only copies, too big for the stack
	static pc_result res;
	pthread_mutex_lock(&pc_lock);
	for (;;) {
		while (!pc_pending)
			pthread_cond_wait(&pc_wake, &pc_lock);
		job = pc_job;
		pc_pending = false;
		pthread_mutex_unlock(&pc_lock);
		compute(&job, &res);
		pthread_mutex_lock(&pc_lock);
		pc_done = res;
		pc_have_result = true;
	}
	return NULL;
}

void canvas_precompute_note(Monitor *m) {
	if (!config.canvas_precompute || !m || !canvas_active(m))
		return;
	// skip while dragging, the drop arrange takes the snapshot, same for a zoom
	// in flight pan fling and fly rearrange every frame without moving anything
	// on the plane each of those frames rebuilt the whole snapshot (clusters,
	// O(n^2) pack_clusters, the hash) and the signature was the same not
	// camera_rigid though, cascade arranges rigidly AFTER moving canvas_geom
	// its glide frames are skipped too since canvas_geom is already final
	// the camera tick clears canvas_layout_animating before the landing arrange
	// and that one takes the snapshot
	if (server.cursor_mode == CurMove || server.cursor_mode == CurResize ||
		m->zoom_animating || m->canvas_layout_animating ||
		canvas_camera_moving(m)) {
		m->canvas_precompute_stale = true;
		return;
	}
	m->canvas_precompute_stale = false;
	pc_snapshot s;
	snapshot(m, NULL, &s);
	// one window or none has one layout and a live search for the next spot
	// is instant. every lookup checks the signature and searches live on a
	// miss. at startup this also keeps the worker thread from being made
	if (s.n <= 1)
		return;
	if (s.mon == pc_last_sent.mon && s.place_sig == pc_last_sent.place_sig)
		return;
	pc_last_sent = s;
	pthread_mutex_lock(&pc_lock);
	pc_job = s;
	pc_pending = true;
	if (!pc_started) {
		// thread is never joined, it dies with the process
		pthread_t t;
		pc_started = pthread_create(&t, NULL, worker, NULL) == 0;
		if (pc_started)
			pthread_detach(t);
	}
	pthread_cond_signal(&pc_wake);
	pthread_mutex_unlock(&pc_lock);
}

// copies the cascade answer for list[] out of the last result, the finished
// positions or just the packing, if it still matches the current state
static bool cascade_lookup(Monitor *m, Client **list, int n, pack_rect *out,
						   bool all, bool finished) {
	if (!config.canvas_precompute || !pc_started)
		return false;
	pc_snapshot s;
	snapshot(m, NULL, &s);
	bool ok = false;
	pthread_mutex_lock(&pc_lock);
	if (pc_have_result && pc_done.in.mon == m &&
		(finished ? pc_done.in.cascade_sig == s.cascade_sig
				  : pc_done.in.pack_sig == s.pack_sig)) {
		const pack_rect *from =
			finished ? (all ? pc_done.final_all : pc_done.final)
					 : (all ? pc_done.packed_all : pc_done.packed);
		pack_rect found[PC_MAX];
		ok = true;
		for (int i = 0; i < n && ok; i++) {
			int j = 0;
			while (j < pc_done.in.n && pc_done.in.ids[j] != list[i])
				j++;
			if (j == pc_done.in.n)
				ok = false;
			else
				found[i] = from[j];
		}
		// out is untouched on a miss, the caller still needs it
		if (ok)
			memcpy(out, found, sizeof(pack_rect) * n);
	}
	pthread_mutex_unlock(&pc_lock);
	return ok;
}

bool canvas_precompute_packed(Monitor *m, Client **list, int n, pack_rect *out,
							  bool all) {
	return cascade_lookup(m, list, n, out, all, false);
}

bool canvas_precompute_cascade(Monitor *m, Client **list, int n, pack_rect *out,
							   bool all) {
	return cascade_lookup(m, list, n, out, all, true);
}

bool canvas_precompute_spot(Monitor *m, Client *exclude, Client *anchor,
							double w, double h, double *x, double *y) {
	if (!config.canvas_precompute || !pc_started)
		return false;
	pc_snapshot s;
	snapshot(m, exclude, &s);
	bool ok = false;
	pthread_mutex_lock(&pc_lock);
	if (pc_have_result && pc_done.in.mon == m && pc_done.in.mode == s.mode &&
		pc_done.in.place_sig == s.place_sig &&
		fabs(pc_done.in.seed_w - w) < 0.5 && fabs(pc_done.in.seed_h - h) < 0.5)
		for (int j = 0; j < pc_done.in.n; j++)
			if (pc_done.in.ids[j] == anchor && pc_done.spot_ok[j]) {
				*x = pc_done.spot_x[j];
				*y = pc_done.spot_y[j];
				ok = true;
			}
	pthread_mutex_unlock(&pc_lock);
	return ok;
}
