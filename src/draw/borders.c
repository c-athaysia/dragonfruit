#include "mango/draw/borders.h"
#include "mango/draw/border_widths.h"
#include "mango/common/log.h"
#include "mango/common/scenefx_compat.h"
#include "mango/common/server.h"
#include "mango/common/util.h"
#include "mango/manage/client.h"
#include "mango/manage/monitor.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static void push_color(struct color_list *l, const float color[4]) {
	float (*grown)[4] = realloc(l->c, (l->n + 1) * sizeof(*l->c));
	if (!grown)
		return;
	l->c = grown;
	memcpy(l->c[l->n++], color, sizeof(l->c[0]));
}

static void push_width(struct width_list *l, int32_t px) {
	int32_t *grown = realloc(l->v, (l->n + 1) * sizeof(*l->v));
	if (!grown)
		return;
	l->v = grown;
	l->v[l->n++] = px;
}

void border_color_add(Config *config, int key, float scalar[4], uint32_t hex) {
	struct color_list *l = &config->border_colors[key];
	// outside the config files (setoption) a value replaces, it never adds
	// the note is ignored outside them too
	config_note_border_key(key);
	if (!config->borders_append)
		l->n = 0;
	float color[4];
	convert_hex_to_rgba(color, hex);
	push_color(l, color);
	// the scalar is the outermost border, the last definition
	memcpy(scalar, color, sizeof(color));
}

void border_width_add(Config *config, int key, int32_t *scalar, int32_t px) {
	struct width_list *l =
		key == BR_WIDTH ? &config->widths : &config->preview_widths;
	config_note_border_key(key);
	if (!config->borders_append)
		l->n = 0;
	push_width(l, CLAMP_INT(px, 0, 200));
	*scalar = l->v[l->n - 1];
}

void border_old_inner_width(Config *config, int32_t px) {
	config_note_border_key(BR_OLD_PX);
	config->old_inner.px = CLAMP_INT(px, 0, 200);
}

bool border_old_inner_color(Config *config, int key, const char *name,
							const char *value) {
	int64_t hex = parse_color(value);
	if (hex == -1) {
		mango_error(false, WLR_ERROR, "Invalid %s format: %s\n", name, value);
		return false;
	}
	config_note_border_key(key);
	struct old_inner_border *o = &config->old_inner;
	float *dst = key == BR_OLD_BORDER	? o->border
				 : key == BR_OLD_FOCUS	? o->focus
				 : key == BR_OLD_SELECT ? o->select
										: o->preview;
	bool *has = key == BR_OLD_BORDER   ? &o->has_border
				: key == BR_OLD_FOCUS  ? &o->has_focus
				: key == BR_OLD_SELECT ? &o->has_select
									   : &o->has_preview;
	convert_hex_to_rgba(dst, hex);
	*has = true;
	return true;
}

// a double border's inner border goes in front of the key's list, outer is what
// was drawn outside it and stays last
static void inner_color(Config *config, int key, const float outer[4],
						const float inner[4]) {
	struct color_list *l = &config->border_colors[key];
	if (!l->n)
		push_color(l, outer);
	push_color(l, inner);
	if (l->n < 2)
		return;
	float last[4];
	memcpy(last, l->c[l->n - 1], sizeof(last));
	memmove(l->c + 1, l->c, (l->n - 1) * sizeof(*l->c));
	memcpy(l->c[0], last, sizeof(last));
}

static void inner_width(struct width_list *l, int32_t outer, int32_t inner) {
	if (!l->n)
		push_width(l, outer);
	push_width(l, inner);
	if (l->n < 2)
		return;
	int32_t last = l->v[l->n - 1];
	memmove(l->v + 1, l->v, (l->n - 1) * sizeof(*l->v));
	l->v[0] = last;
}

void border_apply_old_inner(Config *config) {
	struct old_inner_border *o = &config->old_inner;
	if (o->px <= 0)
		return;
	if (config->border_outer_px > 0)
		inner_width(&config->widths, config->border_outer_px, o->px);
	// a color left out followed the outer border, which repeating does too
	if (o->has_border)
		inner_color(config, BR_BORDER, config->bordercolor, o->border);
	if (o->has_focus)
		inner_color(config, BR_FOCUS, config->focuscolor, o->focus);

	canvas_box_style *st = &config->canvas_preview;
	if (o->has_select) {
		const float *first = config->canvas_select_window_color_set
								 ? config->canvas_select_window_color
							 : st->border_color_set ? st->border_color
													: config->urgentcolor;
		float copy[4];
		memcpy(copy, first, sizeof(copy));
		memcpy(config->canvas_select_window_color, copy, sizeof(copy));
		config->canvas_select_window_color_set = true;
		inner_color(config, BR_SELECT, copy, o->select);
	}
	if (st->border_width <= 0)
		return;
	inner_width(&config->preview_widths, st->border_width, o->px);
	if (o->has_preview || (o->has_focus && st->border_color_set)) {
		if (!st->border_color_set) {
			memcpy(st->border_color, config->focuscolor,
				   sizeof(st->border_color));
			st->border_color_set = true;
		}
		inner_color(config, BR_PREVIEW, st->border_color,
					o->has_preview ? o->preview : o->focus);
	}
}

// DRAGONFRUIT_TRACE_OPTIONS=1: the border lists a config ended with, the
// double border keys applied, as "BORDERS key=v,v key=v". conf2wren.sh writes
// those keys as repeats of these
void border_trace_lists(const Config *config) {
	const char *e = getenv("DRAGONFRUIT_TRACE_OPTIONS");
	if (!e || *e != '1')
		return;
	// the order of plan_borders() in migrate_borders.c
	static const struct {
		int key;
		const char *name;
	} keys[] = {
		{BR_WIDTH, "border_px"},
		{BR_BORDER, "border_color"},
		{BR_FOCUS, "focus_color"},
		{BR_SELECT, "canvas_select_window_color"},
		{BR_PREVIEW_WIDTH, "canvas_preview_border_width"},
		{BR_PREVIEW, "canvas_preview_border_color"},
	};
	fprintf(stderr, "BORDERS");
	for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
		const struct width_list *w = keys[k].key == BR_WIDTH ? &config->widths
									 : keys[k].key == BR_PREVIEW_WIDTH
										 ? &config->preview_widths
										 : NULL;
		const struct color_list *l =
			w ? NULL : &config->border_colors[keys[k].key];
		int n = w ? w->n : l->n;
		for (int i = 0; i < n; i++) {
			fprintf(stderr, "%s", i ? "," : " ");
			if (!i)
				fprintf(stderr, "%s=", keys[k].name);
			if (w)
				fprintf(stderr, "%d", w->v[i]);
			else
				fprintf(stderr, "0x%02lx%02lx%02lx%02lx",
						lroundf(l->c[i][0] * 255), lroundf(l->c[i][1] * 255),
						lroundf(l->c[i][2] * 255), lroundf(l->c[i][3] * 255));
		}
	}
	fputc('\n', stderr);
}

void border_colors_free(Config *config) {
	for (int k = 0; k < BR_COLORS; k++) {
		free(config->border_colors[k].c);
		config->border_colors[k] = (struct color_list){0};
	}
	free(config->widths.v);
	free(config->preview_widths.v);
	config->widths = config->preview_widths = (struct width_list){0};
}

int border_count(void) {
	int n = MANGO_MAX(1, config.widths.n);
	for (int k = BR_BORDER; k <= BR_SELECT; k++)
		n = MANGO_MAX(n, config.border_colors[k].n);
	return n;
}

// the definition border i of count takes, borders are numbered from the frame
// edge in and definitions from the inside out. a short list repeats its last
// one
static int definition(int i, int count, int n) {
	return MANGO_MIN(count - 1 - i, n - 1);
}

// width of border i at zoom 1
static int32_t nominal(int i) {
	const struct width_list *l = &config.widths;
	return l->n ? l->v[definition(i, border_count(), l->n)]
				: (int32_t)config.border_outer_px;
}

uint32_t border_total_width(void) {
	if (nominal(0) == 0)
		return 0;
	int n = border_count();
	uint32_t total = (n - 1) * config.inner_border_gap;
	for (int i = 0; i < n; i++)
		total += nominal(i);
	return total;
}

// the rings for the width math in border_widths.c
#define MAX_RINGS 64
static void rings(struct border_rings *r, int32_t *buf) {
	int n = MANGO_MIN(border_count(), MAX_RINGS);
	for (int i = 0; i < n; i++)
		buf[i] = nominal(i);
	*r = (struct border_rings){
		.nominal = buf,
		.n = n,
		.gap = config.inner_border_gap,
		.total = (int32_t)config.borderpx,
	};
}

uint32_t border_frame_width(double z) {
	int32_t buf[MAX_RINGS];
	struct border_rings r;
	rings(&r, buf);
	return (uint32_t)border_rings_frame(&r, z);
}

int border_count_at(int32_t bw) {
	int32_t buf[MAX_RINGS], widths[MAX_RINGS], gap;
	struct border_rings r;
	rings(&r, buf);
	return border_rings_split(&r, bw, widths, &gap);
}

void border_geom(int32_t bw, int i, int32_t *inset, int32_t *width,
				 int32_t *overlap) {
	int32_t buf[MAX_RINGS], widths[MAX_RINGS], gap;
	struct border_rings r;
	rings(&r, buf);
	int count = border_rings_split(&r, bw, widths, &gap);
	int32_t in = 0, wd = widths[0];
	for (int k = 1; k <= i && k < count; k++) {
		in += wd + gap;
		wd = widths[k];
	}
	*inset = in;
	*width = wd;
	// with no gap the two antialiased edges meet and the background showed
	// through them on the corner arcs, so a border reaches under the next one
	*overlap = gap == 0 && i < count - 1 ? 1 : 0;
}

static int key_of(const float *base) {
	const float *keys[] = {
		[BR_BORDER] = config.bordercolor,
		[BR_FOCUS] = config.focuscolor,
		[BR_URGENT] = config.urgentcolor,
		[BR_MAXIMIZE] = config.maximizescreencolor,
		[BR_SCRATCHPAD] = config.scratchpadcolor,
		[BR_GLOBAL] = config.globalcolor,
		[BR_OVERLAY] = config.overlaycolor,
		[BR_SELECT] = config.canvas_select_window_color,
		[BR_PREVIEW] = config.canvas_preview.border_color,
	};
	for (int k = BR_BORDER; k < BR_COLORS; k++)
		if (keys[k] == base)
			return k;
	return -1;
}

// base is the state's scalar color, which is border 0's
static const float *nth_color(const float *base, int i, int count) {
	int k = i ? key_of(base) : -1;
	if (k < 0 || !config.border_colors[k].n || i >= count)
		return base;
	return config.border_colors[k]
		.c[definition(i, count, config.border_colors[k].n)];
}

const float *border_nth_color(Client *c, int i) {
	return nth_color(get_border_color(c), i, border_count());
}

const float *border_nth_color_unfocused(int i) {
	return nth_color(config.bordercolor, i, border_count());
}

int border_preview_count(void) {
	return MANGO_MAX(1, MANGO_MAX(config.preview_widths.n,
								  config.border_colors[BR_PREVIEW].n));
}

int32_t border_preview_width(int i, double zoom) {
	const struct width_list *l = &config.preview_widths;
	int32_t px = l->n ? l->v[definition(i, border_preview_count(), l->n)]
					  : config.canvas_preview.border_width;
	return px > 0 ? MANGO_MAX(1, (int32_t)lround(px * zoom)) : 0;
}

const float *border_preview_color(int i) {
	// unset it follows focus_color, borders and all
	return nth_color(config.canvas_preview.border_color_set
						 ? config.canvas_preview.border_color
						 : config.focuscolor,
					 i, border_preview_count());
}

void client_free_inner_borders(Client *c) {
	// the rects go with their scene tree
	free(c->inner_borders);
	c->inner_borders = NULL;
	c->inner_borders_n = 0;
}

void client_stack_inner_borders(Client *c) {
	struct wlr_scene_node *below = &c->border->node;
	for (int i = 0; i < c->inner_borders_n; i++) {
		wlr_scene_node_place_above(&c->inner_borders[i].rect->node, below);
		below = &c->inner_borders[i].rect->node;
	}
}

void client_sync_inner_borders(Client *c) {
	int want = border_count() - 1;
	if (!c->border || want == c->inner_borders_n)
		return;
	while (c->inner_borders_n > want)
		wlr_scene_node_destroy(
			&c->inner_borders[--c->inner_borders_n].rect->node);
	if (want == 0) {
		client_free_inner_borders(c);
		return;
	}
	struct inner_border *grown =
		realloc(c->inner_borders, want * sizeof(*c->inner_borders));
	if (!grown)
		return;
	c->inner_borders = grown;
	while (c->inner_borders_n < want) {
		struct inner_border *r = &c->inner_borders[c->inner_borders_n];
		memcpy(r->current, border_nth_color_unfocused(c->inner_borders_n + 1),
			   sizeof(r->current));
		memcpy(r->initial, r->current, sizeof(r->current));
		memcpy(r->target, r->current, sizeof(r->current));
		r->rect =
			wlr_scene_rect_create(c->border->node.parent, 0, 0, r->current);
		if (!r->rect)
			return;
		wlr_scene_node_set_enabled(&r->rect->node, false);
		c->inner_borders_n++;
	}
	client_stack_inner_borders(c);
}

void client_hide_inner_borders(Client *c) {
	for (int i = 0; i < c->inner_borders_n; i++)
		wlr_scene_node_set_enabled(&c->inner_borders[i].rect->node, false);
}

void client_inner_borders_retarget(Client *c) {
	client_sync_inner_borders(c);
	for (int i = 0; i < c->inner_borders_n; i++) {
		struct inner_border *r = &c->inner_borders[i];
		memcpy(r->initial, r->current, sizeof(r->current));
		memcpy(r->target, border_nth_color(c, i + 1), sizeof(r->target));
	}
}

void client_inner_borders_interpolate(Client *c, double progress) {
	for (int i = 0; i < c->inner_borders_n; i++) {
		struct inner_border *r = &c->inner_borders[i];
		for (int k = 0; k < 4; k++)
			r->current[k] =
				r->initial[k] + (r->target[k] - r->initial[k]) * progress;
	}
}

void client_inner_borders_finish(Client *c) {
	for (int i = 0; i < c->inner_borders_n; i++)
		memcpy(c->inner_borders[i].current, c->inner_borders[i].target,
			   sizeof(c->inner_borders[i].current));
}

void client_inner_borders_reset_colors(Client *c) {
	client_sync_inner_borders(c);
	for (int i = 0; i < c->inner_borders_n; i++)
		memcpy(c->inner_borders[i].current, border_nth_color(c, i + 1),
			   sizeof(c->inner_borders[i].current));
}

void client_inner_borders_apply(Client *c) {
	for (int i = 0; i < c->inner_borders_n; i++)
		wlr_scene_rect_set_color(c->inner_borders[i].rect,
								 c->inner_borders[i].current);
}
