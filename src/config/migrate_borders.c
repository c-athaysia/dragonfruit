/*
 * One time config fix for borders.
 *
 * Before borders, the last definition of a color or width won, and a second
 * border came from inner_border_px and the inner colors. Now every definition
 * adds a border. The first time a config is read it is read the old way, then
 * rewritten to look the same under the new one: earlier repeats and the double
 * border keys are commented out, and the second border is written as a repeat
 * of the key. Changed files are backed up next to themselves. The marker
 * <config>.borders-ok records that it ran, after that repeated keys mean
 * borders.
 */
#include "mango/config/migrate_borders.h"
#include "mango/common/log.h"
#include "mango/config/parse.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define LINE 512 // the parser's line buffer, line numbers count its reads

struct definition {
	int key, line;
	char *path;
};
static struct definition *defs;
static int ndefs;

void migrate_borders_forget(void) {
	for (int i = 0; i < ndefs; i++)
		free(defs[i].path);
	free(defs);
	defs = NULL;
	ndefs = 0;
}

void migrate_borders_note(int key, const char *path, int line) {
	if (!path || line <= 0)
		return;
	struct definition *grown = realloc(defs, (ndefs + 1) * sizeof(*defs));
	if (!grown)
		return;
	defs = grown;
	defs[ndefs] = (struct definition){key, line, strdup(path)};
	if (defs[ndefs].path)
		ndefs++;
}

static bool same_place(const struct definition *a, const struct definition *b) {
	return a->line == b->line && strcmp(a->path, b->path) == 0;
}

// a later definition of the same key sits somewhere else
static bool superseded(int i) {
	int last = i;
	for (int j = i + 1; j < ndefs; j++)
		if (defs[j].key == defs[i].key)
			last = j;
	return !same_place(&defs[i], &defs[last]);
}

char *migrate_slurp(const char *path, size_t *len) {
	FILE *f = fopen(path, "r");
	if (!f)
		return NULL;
	char *data = NULL;
	size_t n = 0, got;
	char buf[4096];
	while ((got = fread(buf, 1, sizeof(buf), f)) > 0) {
		char *grown = realloc(data, n + got);
		if (!grown) {
			free(data);
			fclose(f);
			return NULL;
		}
		data = grown;
		memcpy(data + n, buf, got);
		n += got;
	}
	fclose(f);
	*len = n;
	return data;
}

bool migrate_spill(const char *path, const char *data, size_t len) {
	FILE *f = fopen(path, "w");
	if (!f)
		return false;
	bool ok = fwrite(data, 1, len, f) == len;
	return fclose(f) == 0 && ok;
}

// lines to write after line `line` of `path`
struct insertion {
	const char *path;
	int line;
	bool before; // above the line, not after it
	char text[96];
};
static struct insertion *adds;
static int nadds;

// the definition of key that was in effect, NULL when there is none
static const struct definition *last_of(int key) {
	for (int i = ndefs - 1; i >= 0; i--)
		if (defs[i].key == key)
			return &defs[i];
	return NULL;
}

// what this run has to fix
static bool fix_borders, fix_placement;

// a line the fix comments out
static bool goes(int i) {
	if (defs[i].key == OLD_PLACE_CENTER)
		return false;
	return fix_borders && (defs[i].key >= BR_OLD_PX || superseded(i));
}

// a line the fix renames the placement mode on
static bool renames(int i) {
	return fix_placement && defs[i].key == OLD_PLACE_CENTER;
}

// the borders the double border keys made, as repeats of the real keys
static void plan_borders(const Config *config) {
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
	const struct definition *anchor = last_of(BR_OLD_PX);
	if (!fix_borders || !anchor)
		return;
	for (size_t k = 0; k < sizeof(keys) / sizeof(keys[0]); k++) {
		const struct width_list *w = keys[k].key == BR_WIDTH ? &config->widths
									 : keys[k].key == BR_PREVIEW_WIDTH
										 ? &config->preview_widths
										 : NULL;
		int n = w ? w->n : config->border_colors[keys[k].key].n;
		if (n < 2)
			continue;
		// the inner borders go above the key's own line, which is the outer
		// one. a key with no line gets the whole list
		const struct definition *at = last_of(keys[k].key);
		for (int i = 0; i < (at ? n - 1 : n); i++) {
			struct insertion *grown =
				realloc(adds, (nadds + 1) * sizeof(*adds));
			if (!grown)
				return;
			adds = grown;
			struct insertion *add = &adds[nadds++];
			add->path = (at ? at : anchor)->path;
			add->line = (at ? at : anchor)->line;
			add->before = at != NULL;
			if (w) {
				snprintf(add->text, sizeof(add->text), "%s=%d\n", keys[k].name,
						 w->v[i]);
			} else {
				const float *c = config->border_colors[keys[k].key].c[i];
				snprintf(add->text, sizeof(add->text),
						 "%s=0x%02lx%02lx%02lx%02lx\n", keys[k].name,
						 lroundf(c[0] * 255), lroundf(c[1] * 255),
						 lroundf(c[2] * 255), lroundf(c[3] * 255));
			}
		}
	}
}

static bool rewrite(const char *path) {
	char backup[1100];
	snprintf(backup, sizeof(backup), "%s.bak-borders", path);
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
	char line[LINE];
	for (int n = 1; fgets(line, sizeof(line), in); n++) {
		for (int i = 0; i < nadds; i++)
			if (adds[i].before && adds[i].line == n &&
				strcmp(adds[i].path, path) == 0)
				fputs(adds[i].text, out);
		for (int i = 0; i < ndefs; i++) {
			if (defs[i].line == n && strcmp(defs[i].path, path) == 0 &&
				goes(i)) {
				fputs("# replaced by repeated borders: ", out);
				mango_error(true, WLR_INFO, "config: %s:%d replaced: %s", path,
							n, line);
				break;
			}
		}
		char *value = NULL;
		for (int i = 0; i < ndefs && !value; i++)
			if (defs[i].line == n && strcmp(defs[i].path, path) == 0 &&
				renames(i) && strchr(line, '='))
				value = strstr(strchr(line, '='), "center");
		if (value)
			fprintf(out, "%.*ssemiauto-%s", (int)(value - line), line, value);
		else
			fputs(line, out);
		bool newline = line[strlen(line) - 1] == '\n';
		for (int i = 0; i < nadds; i++) {
			if (adds[i].before || adds[i].line != n ||
				strcmp(adds[i].path, path) != 0)
				continue;
			if (!newline) {
				fputc('\n', out);
				newline = true;
			}
			fputs(adds[i].text, out);
		}
	}
	fclose(in);
	free(original);
	return fclose(out) == 0;
}

static void marker_path(char *marker, size_t size, const char *config_path,
						const char *fix) {
	snprintf(marker, size, "%s.%s-ok", config_path, fix);
}

static bool pending(const char *config_path, const char *fix) {
	char marker[1100];
	marker_path(marker, sizeof(marker), config_path, fix);
	return access(marker, F_OK) != 0 && access(config_path, R_OK) == 0;
}

bool migrate_borders_pending(const char *config_path) {
	return pending(config_path, "borders");
}

bool migrate_placement_pending(const char *config_path) {
	return pending(config_path, "placement");
}

// the file changes if a line of it goes or gets one added
static bool touched(const char *path) {
	for (int i = 0; i < ndefs; i++)
		if ((goes(i) || renames(i)) && strcmp(defs[i].path, path) == 0)
			return true;
	return false;
}

int migrate_borders(const char *config_path, const Config *config) {
	fix_borders = migrate_borders_pending(config_path);
	fix_placement = migrate_placement_pending(config_path);
	plan_borders(config);
	int changed = 0;
	for (int i = 0; i < ndefs; i++) {
		if (!touched(defs[i].path))
			continue;
		bool done = false; // one rewrite per file
		for (int j = 0; j < i; j++)
			done |= strcmp(defs[j].path, defs[i].path) == 0;
		if (done)
			continue;
		if (!rewrite(defs[i].path)) {
			mango_error(true, WLR_ERROR,
						"config: %s predates multiple borders and cannot be "
						"rewritten, reading it the old way",
						defs[i].path);
			changed = -1;
			break;
		}
		changed = 1;
	}
	free(adds);
	adds = NULL;
	nadds = 0;
	if (changed >= 0) {
		// a read only config directory just means this runs again
		static const char *fixes[] = {"borders", "placement"};
		for (int i = 0; i < 2; i++) {
			char marker[1100];
			marker_path(marker, sizeof(marker), config_path, fixes[i]);
			migrate_spill(marker, "", 0);
		}
	}
	return changed;
}
