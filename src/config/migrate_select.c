/*
 * One time config fix for the select box.
 *
 * A move bind (moveresize,curmove) on empty canvas used to draw the select
 * box too, so a config that also bound canvas_select got two of them. Now
 * only canvas_select draws it. A config that relied on its move binds gets,
 * above each one that could run on empty canvas, a canvas_select on the same
 * button limited to empty canvas, and the move bind is limited to windows (two
 * binds of one button on empty canvas are a conflict). A config that binds
 * canvas_select itself or set canvas_select_enabled=0 needs nothing. Changed
 * files are backed up next to themselves, and the marker <config>.select-ok
 * records that it ran.
 */
#include "mango/config/migrate_select.h"
#include "mango/common/log.h"
#include "mango/config/internal.h"
#include "mango/config/migrate_borders.h"
#include "mango/dispatch/bind.h"
#include "mango/input/pointer.h"
#include "mango/layout/canvas.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define LINE 512 // the parser's line buffer, line numbers count its reads

// a move bind that drew the box, and where it sits
struct target {
	const char *path;
	int line;
	uint8_t scope; // its canvas_bind_on
};
static struct target *targets;
static int ntargets;

static void plan(const Config *config) {
	if (!config->canvas_select_enabled)
		return;
	for (int i = 0; i < config->mouse_bindings_count; i++)
		if (config->mouse_bindings[i].func == canvas_select)
			return;
	for (int i = 0; i < config->mouse_bindings_count; i++) {
		const MouseBinding *m = &config->mouse_bindings[i];
		const char *path = config_file_path_at(m->file_index);
		if (m->func != move_resize || m->arg.ui != CurMove ||
			m->canvas_on == CANVAS_BIND_WINDOW || !path || m->line_number <= 0)
			continue;
		struct target *grown =
			realloc(targets, (ntargets + 1) * sizeof(*targets));
		if (!grown)
			return;
		targets = grown;
		targets[ntargets++] =
			(struct target){path, m->line_number, m->canvas_on};
	}
}

// "mousebind=SUPER,btn_right,moveresize,curmove" gives "SUPER,btn_right"
static bool mods_and_button(const char *line, char *out, size_t size) {
	const char *v = strchr(line, '=');
	if (!v)
		return false;
	v++;
	while (*v == ' ' || *v == '\t')
		v++;
	const char *comma = strchr(v, ',');
	comma = comma ? strchr(comma + 1, ',') : NULL;
	if (!comma || (size_t)(comma - v) >= size)
		return false;
	memcpy(out, v, comma - v);
	out[comma - v] = '\0';
	return true;
}

static bool rewrite(const char *path) {
	char backup[1100];
	snprintf(backup, sizeof(backup), "%s.bak-select", path);
	size_t len = 0;
	char *original = migrate_slurp(path, &len);
	if (!original)
		return false;
	if (access(path, W_OK) != 0 ||
		(access(backup, F_OK) != 0 && !migrate_spill(backup, original, len))) {
		free(original);
		return false;
	}

	// write through the path itself so a symlinked config stays a symlink
	FILE *in = fmemopen(original, len, "r");
	FILE *out = in ? fopen(path, "w") : NULL;
	if (!out) {
		if (in)
			fclose(in);
		free(original);
		return false;
	}
	char line[LINE], bind[256];
	for (int n = 1; fgets(line, sizeof(line), in); n++) {
		const struct target *t = NULL;
		for (int i = 0; i < ntargets && !t; i++)
			if (targets[i].line == n && strcmp(targets[i].path, path) == 0 &&
				mods_and_button(line, bind, sizeof(bind)))
				t = &targets[i];
		if (!t) {
			fputs(line, out);
			continue;
		}
		// the move bind keeps windows, canvas_select takes empty canvas. the
		// two never overlap: binds on one button that both run on empty
		// canvas are a conflict and the config is refused
		fprintf(out,
				"# a move bind no longer draws the select box, "
				"canvas_select does:\n"
				"canvas_bind_on=canvas\n"
				"mousebind=%s,canvas_select\n"
				"canvas_bind_on=window\n",
				bind);
		fputs(line, out);
		if (line[strlen(line) - 1] != '\n')
			fputc('\n', out);
		fprintf(out, "canvas_bind_on=%s\n",
				t->scope == CANVAS_BIND_CANVAS ? "canvas" : "everywhere");
		mango_error(true, WLR_INFO,
					"config: %s:%d gets a canvas_select bind above it", path,
					n);
	}
	fclose(in);
	free(original);
	return fclose(out) == 0;
}

static void marker_path(char *marker, size_t size, const char *config_path) {
	snprintf(marker, size, "%s.select-ok", config_path);
}

bool migrate_select_pending(const char *config_path) {
	char marker[1100];
	marker_path(marker, sizeof(marker), config_path);
	return access(marker, F_OK) != 0 && access(config_path, R_OK) == 0;
}

int migrate_select(const char *config_path, const Config *config) {
	plan(config);
	int changed = 0;
	for (int i = 0; i < ntargets; i++) {
		bool done = false; // one rewrite per file
		for (int j = 0; j < i; j++)
			done |= strcmp(targets[j].path, targets[i].path) == 0;
		if (done)
			continue;
		if (!rewrite(targets[i].path)) {
			mango_error(true, WLR_ERROR,
						"config: %s cannot be rewritten for canvas_select, "
						"its move binds draw no select box",
						targets[i].path);
			changed = -1;
			break;
		}
		changed = 1;
	}
	free(targets);
	targets = NULL;
	ntargets = 0;
	if (changed >= 0) {
		// a read only config directory just means this runs again
		char marker[1100];
		marker_path(marker, sizeof(marker), config_path);
		migrate_spill(marker, "", 0);
	}
	return changed;
}
