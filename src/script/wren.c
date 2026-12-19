// config.wren: runs the config script in a Wren VM and keeps the VM for its
// handlers. The user API is the "dragonfruit" module (dragonfruit.wren,
// embedded as wren_prelude); it reaches C only through the foreign methods
// of class Df below.
#include "mango/script/wren.h"

#ifdef DRAGONFRUIT_WREN

#include <ctype.h>
#include <libgen.h>
#include <limits.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wren.h>

#include "mango/common/log.h"
#include "mango/common/server.h"
#include "mango/config/internal.h"
#include "mango/config/parse.h"
#include "mango/dispatch/bind.h"
#include "mango/ipc/ipc.h"
#include "mango/manage/client.h"
#include "mango/manage/misc.h"
#include "mango/manage/monitor.h"
#include <wlr/types/wlr_cursor.h>

extern const char wren_prelude[]; // generated from src/script/dragonfruit.wren

// Run limits (wrenSetBudget, subprojects/packagefiles/wren-dragonfruit.patch).
// A unit is one loop step or one call: 10M units are about 33 ms of a plain
// loop, 1M about 3 ms (measured).
#define LOAD_BUDGET 10000000
#define CALL_BUDGET 1000000
#define MAX_FRAMES 1000
#define PRELUDE "dragonfruit"

enum {
	EV_START,
	EV_RELOAD,
	EV_OPEN,
	EV_CLOSE,
	EV_FOCUS,
	EV_TAG,
	EV_MONITOR,
	EV_COUNT
};
static const char *event_names[EV_COUNT] = {
	"start", "reload", "open", "close", "focus", "tag", "monitor"};

typedef struct {
	WrenVM *vm;
	// Df and "fire_(_,_)": every handler and bind closure is called through
	// Df.fire_(fn, window id), which passes a Window to a function that takes
	// one
	WrenHandle *df, *fire;
	// Df.fireTag_(fn, tag, monitor) and Df.fireMonitor_(fn, name)
	WrenHandle *fire_tag, *fire_monitor;
	WrenHandle **handlers[EV_COUNT];
	int handler_count[EV_COUNT];
	WrenHandle **closures; // bind actions, numbered for "wren_call,<n>"
	int closure_count;
} Script;

// what the foreign methods of the running VM act on
typedef struct {
	Config *config;		 // NULL for a precheck: options are not applied
	char dir[PATH_MAX];	 // directory of the main script, for imports
	char main[PATH_MAX]; // the main script, also its module name
	bool loading;		 // top level of the script, not a handler
	bool failed;		 // an option or the script failed
	Script *script;
	// error of the runtime error now being reported (wren sends the message
	// first, then one stack trace line per frame)
	char runtime_error[512];
	bool runtime_reported;
	// " name name ... ": the property names the script sets (scan_names)
	char *used;
	size_t used_len;
	// the script names Window or has a function with a parameter; Monitor
	bool uses_window, uses_monitor;
} Run;

static Script live, building;
static bool reload_pending;
// A handler or bind can reload the config, which replaces the live VM while
// that VM is still running the call: the old one is freed when the
// outermost call returns.
static int calls_running;
static Script retired;

// the window whose Window.onOpen handlers run now, and the window rule text
// ("field:value,...") they set
static Client *opening;
static char *opening_rule;
// the window whose Window.onClose handlers run now: it is half closed, so
// only starting programs is safe
static Client *closing;
// a focus change waiting for the idle callback (0: none), and the window the
// last onFocus was for: client_focus() runs often, arrange() can set sel
// before it, so the change is found here
static uint32_t focus_pending, focus_reported;
static struct wl_event_source *focus_idle;
// the output whose Monitor.onAdd handlers run now, and the monitor_rule text
// they set; a tag change waiting for the idle callback
static Monitor *opening_monitor;
static char *opening_mrule;
static struct wl_event_source *tag_idle;
// a reload asked for by a script runs when the script call has returned:
// the call's VM must stay alive until then, and two reloads in one call
// would free it while it runs. Only the last request is kept
static struct wl_event_source *reload_idle;
static FuncType reload_func;
static char *reload_path; // load_config_file's file
// onReload is running: a reload from it would reload again without end
static bool in_reload_event;

static Run *run_of(WrenVM *vm) { return wrenGetUserData(vm); }

// a module name as a file: the main script has its path as its name, an
// import "a/b" is <dir>/a/b.wren
static void module_path(Run *run, const char *module, char *out, size_t size) {
	int n;
	if (!module || strcmp(module, run->main) == 0)
		n = snprintf(out, size, "%s", run->main);
	else
		n = snprintf(out, size, "%s/%s.wren", run->dir, module);
	if (n < 0 || (size_t)n >= size)
		out[0] = '\0'; // too long: no file, not a wrong one
}

static void report(Run *run, const char *module, int line, const char *message) {
	char path[PATH_MAX];
	module_path(run, module, path, sizeof(path));
	mango_error(false, WLR_ERROR, "%s\n", message);
	report_config_line_error(path, line, message);
	run->failed = true;
}

// "Error at 'Blur': Variable is used but not defined." for a name the prelude
// has: the script lacks it in its import line, so say that
static bool prelude_hint(const char *message, char *out, size_t size) {
	const char *head = "Error at '", *tail = "': Variable is used but not defined.";
	if (strncmp(message, head, strlen(head)) != 0)
		return false;
	const char *name = message + strlen(head);
	const char *end = strstr(name, tail);
	int len = end ? (int)(end - name) : 0;
	if (len <= 0 || len > 64)
		return false;
	char var[80], cls[80];
	snprintf(var, sizeof(var), "\nvar %.*s =", len, name);
	snprintf(cls, sizeof(cls), "\nclass %.*s ", len, name);
	if (!strstr(wren_prelude, var) && !strstr(wren_prelude, cls))
		return false;
	snprintf(out, size,
			 "%s %.*s comes from the prelude: add it to the line "
			 "import \"dragonfruit\" for ...",
			 message, len, name);
	return true;
}

static void on_error(WrenVM *vm, WrenErrorType type, const char *module,
					 int line, const char *message) {
	Run *run = run_of(vm);
	char hint[512];
	switch (type) {
	case WREN_ERROR_COMPILE:
		report(run, module, line,
			   prelude_hint(message, hint, sizeof(hint)) ? hint : message);
		break;
	case WREN_ERROR_RUNTIME:
		snprintf(run->runtime_error, sizeof(run->runtime_error), "%s",
				 message);
		run->runtime_reported = false;
		break;
	case WREN_ERROR_STACK_TRACE:
		// the first frame in the user's files is the line to show
		if (!run->runtime_reported && module && strcmp(module, PRELUDE) != 0) {
			report(run, module, line, run->runtime_error);
			run->runtime_reported = true;
		}
		break;
	}
}

static void on_write(WrenVM *vm, const char *text) {
	(void)vm;
	fputs(text, stderr);
}

static void free_source(WrenVM *vm, const char *name,
						WrenLoadModuleResult result) {
	(void)vm;
	(void)name;
	free((void *)result.source);
}

static char *read_file(const char *path) {
	FILE *file = fopen(path, "rb");
	if (!file)
		return NULL;
	char *text = NULL;
	if (fseek(file, 0, SEEK_END) == 0) {
		long size = ftell(file);
		if (size >= 0 && fseek(file, 0, SEEK_SET) == 0) {
			text = malloc((size_t)size + 1);
			if (text && fread(text, 1, (size_t)size, file) != (size_t)size) {
				free(text);
				text = NULL;
			}
			if (text)
				text[size] = '\0';
		}
	}
	fclose(file);
	return text;
}

static void add_used(Run *run, const char *name, size_t len) {
	char word[128];
	if (len + 3 > sizeof(word))
		return;
	snprintf(word, sizeof(word), " %.*s ", (int)len, name);
	if (run->used && strstr(run->used, word))
		return;
	char *grown = realloc(run->used, run->used_len + len + 3);
	if (!grown)
		return;
	if (!run->used)
		grown[0] = '\0';
	run->used = grown;
	// keep one space between words: " a b " + "c " = " a b c "
	snprintf(run->used + run->used_len, len + 3, "%s", run->used_len ? word + 1 : word);
	run->used_len = strlen(run->used);
}

// [p] is a '{' that opens a function with a parameter: {|w| or { |w| with
// any spaces or tabs before the bar
static bool bind_param(const char *p) {
	const char *q = p + 1;
	while (*q == ' ' || *q == '\t')
		q++;
	return *q == '|';
}

// Collects every "name" in ".name =" (not "==") of [text], then does the
// same for the files it imports. Comments and strings can add names too:
// that only keeps a setter that is not needed.
static void scan_names(Run *run, const char *text, int depth) {
	for (const char *p = text; *p; p++) {
		if ((*p == '{' && bind_param(p)) ||
			(strncmp(p, "Window", 6) == 0 &&
			 (p == text || !(isalnum((unsigned char)p[-1]) || p[-1] == '_')) &&
			 !(isalnum((unsigned char)p[6]) || p[6] == '_')))
			run->uses_window = true;
		if (strncmp(p, "Monitor", 7) == 0 &&
			(p == text || !(isalnum((unsigned char)p[-1]) || p[-1] == '_')) &&
			!(isalnum((unsigned char)p[7]) || p[7] == '_'))
			run->uses_monitor = true;
		if (*p == '.' && (isalpha((unsigned char)p[1]) || p[1] == '_')) {
			const char *start = p + 1, *end = start;
			while (isalnum((unsigned char)*end) || *end == '_')
				end++;
			const char *q = end;
			while (*q == ' ' || *q == '\t')
				q++;
			if (q[0] == '=' && q[1] != '=')
				add_used(run, start, (size_t)(end - start));
			p = end - 1;
		} else if (depth < 8 && strncmp(p, "import", 6) == 0 &&
				   (p == text || !isalnum((unsigned char)p[-1]))) {
			const char *q = p + 6;
			while (*q == ' ' || *q == '\t')
				q++;
			const char *close = *q == '"' ? strchr(q + 1, '"') : NULL;
			if (close && (size_t)(close - q - 1) < 256) {
				char module[256], path[PATH_MAX];
				snprintf(module, sizeof(module), "%.*s", (int)(close - q - 1), q + 1);
				if (strcmp(module, PRELUDE) != 0) {
					module_path(run, module, path, sizeof(path));
					char *imported = path[0] ? read_file(path) : NULL;
					if (imported) {
						scan_names(run, imported, depth + 1);
						free(imported);
					}
				}
			}
		}
	}
}

// the prelude with only the setter lines of the names the script uses (the
// format of the "generated: setters" block in dragonfruit.wren)
// a stub setter for each name the script assigns (.name =) that no class in
// the prelude has: a typo such as Canvas.zoomStepp reports its line and the
// script goes on, as a bad key does in a .conf, instead of stopping it
static char *add_stubs(Run *run, char *o) {
	for (const char *w = run->used; w && *w;) {
		while (*w == ' ')
			w++;
		size_t n = strcspn(w, " ");
		char pat[160];
		if (n > 0 && n < 120) {
			snprintf(pat, sizeof(pat), "\n  %.*s=(", (int)n, w);
			if (!strstr(wren_prelude, pat))
				o += sprintf(o,
							 "  %.*s=(v) { Df.warn_(\"%%(_name) has no "
							 "setting %.*s.\") }\n",
							 (int)n, w, (int)n, w);
		}
		w += n;
	}
	return o;
}

static char *prelude_for(Run *run) {
	// + the empty classes, + a stub of at most 64 + 2 * 120 bytes per name
	size_t used = run->used ? strlen(run->used) : 0;
	size_t size = strlen(wren_prelude) + 64 + used / 2 * 310;
	char *out = malloc(size);
	if (!out)
		return NULL;
	char *o = out;
	bool in_setters = false, in_settings = false, in_window = false,
		 in_monitor = false;
	for (const char *line = wren_prelude; *line;) {
		const char *nl = strchr(line, '\n');
		size_t len = nl ? (size_t)(nl - line + 1) : strlen(line);
		bool keep = true;
		if (!run->uses_window && strncmp(line, "// window class:", 16) == 0) {
			// Df.fire_ names the class, so an empty one stays
			static const char empty[] = "class Window {}\n";
			memcpy(o, empty, sizeof(empty) - 1);
			o += sizeof(empty) - 1;
			in_window = true;
		}
		if (!run->uses_monitor && strncmp(line, "// monitor class:", 17) == 0) {
			// Df.fireMonitor_ names the class, so an empty one stays
			static const char empty[] = "class Monitor {}\n";
			memcpy(o, empty, sizeof(empty) - 1);
			o += sizeof(empty) - 1;
			in_monitor = true;
		}
		if (in_window || in_monitor) {
			if (strncmp(line, "// end window class", 19) == 0)
				in_window = false;
			if (strncmp(line, "// end monitor class", 20) == 0)
				in_monitor = false;
			keep = false;
		} else if (strncmp(line, "  // generated: setters", 23) == 0) {
			in_setters = true;
			// the block of Settings, not "setters window" or "monitor"
			in_settings = strncmp(line, "  // generated: setters\n", 24) == 0;
		} else if (in_setters && strncmp(line, "  // end generated", 18) == 0) {
			if (in_settings)
				o = add_stubs(run, o);
			in_setters = in_settings = false;
		}
		else if (in_setters) {
			const char *eq = memchr(line, '=', len);
			char word[128];
			size_t n = eq ? (size_t)(eq - line - 2) : 0;
			keep = false;
			if (eq && n + 3 <= sizeof(word) && run->used) {
				snprintf(word, sizeof(word), " %.*s ", (int)n, line + 2);
				keep = strstr(run->used, word) != NULL;
			}
		}
		if (keep) {
			memcpy(o, line, len);
			o += len;
		}
		line += len;
	}
	*o = '\0';
	return out;
}

static WrenLoadModuleResult load_module(WrenVM *vm, const char *name) {
	WrenLoadModuleResult result = {0};
	if (strcmp(name, PRELUDE) == 0) {
		result.source = prelude_for(run_of(vm));
		if (result.source)
			result.onComplete = free_source;
		return result;
	}
	Run *run = run_of(vm);
	char path[PATH_MAX];
	module_path(run, name, path, sizeof(path));
	result.source = read_file(path);
	if (result.source) {
		result.onComplete = free_source;
		if (run->config)
			config_add_file_path(path); // the watcher reloads on it too
	}
	return result;
}

static void abort_with(WrenVM *vm, const char *message) {
	wrenSetSlotString(vm, 0, message);
	wrenAbortFiber(vm, 0);
}

// Df.option_(key, value)
static void df_option(WrenVM *vm) {
	Run *run = run_of(vm);
	if (wrenGetSlotType(vm, 1) != WREN_TYPE_STRING ||
		wrenGetSlotType(vm, 2) != WREN_TYPE_STRING) {
		wrenSetSlotString(vm, 0, "An option needs a text key and value.");
		wrenAbortFiber(vm, 0);
		return;
	}
	char key[256];
	snprintf(key, sizeof(key), "%s", wrenGetSlotString(vm, 1));
	// a value can be long (canvas_desktop_css): parse_option() cuts it up,
	// so it gets its own copy
	char *value = strdup(wrenGetSlotString(vm, 2));
	char *text = value ? malloc(strlen(key) + strlen(value) + 4) : NULL;
	if (!value || !text) {
		free(value);
		free(text);
		abort_with(vm, "Out of memory for an option.");
		return;
	}

	if (!run->loading) {
		// nothing would apply a change to the live config
		free(value);
		free(text);
		abort_with(vm, "Settings are set while the config loads, not in a "
					   "handler.");
		return;
	}
	const char *module = NULL;
	int line = 0;
	wrenGetCallerLocation(vm, PRELUDE, &module, &line);
	bool ok = true;
	if (strcmp(key, "source") == 0 || strcmp(key, "source_optional") == 0) {
		// config.wren is the whole config: use import for more files
		report(run, module, line, "source is not read from config.wren: use import");
		ok = false;
	} else if (run->config) {
		// parse_option() cuts the value up (strtok): report the original
		sprintf(text, "%s = %s", key, value);
		ok = parse_option(run->config, key, value, line);
		if (!ok)
			report(run, module, line, text);
	}
	free(value);
	free(text);
	if (!ok)
		run->failed = true;
	wrenSetSlotBool(vm, 0, ok);
}

// the client of a window id in slot [slot], or NULL (also for a closed one)
static Client *slot_client(WrenVM *vm, int slot) {
	if (wrenGetSlotType(vm, slot) != WREN_TYPE_NUM)
		return NULL;
	uint32_t id = (uint32_t)wrenGetSlotDouble(vm, slot);
	if (opening && opening->id == id)
		return opening; // not in the client list yet at an initial commit
	return client_by_id(id);
}

// Df.dispatch_(name, args, window id or null): the comma separated args as
// in a bind; a window becomes the dispatcher's target (arg.tc)
static void run_reload(void *data) {
	(void)data;
	reload_idle = NULL;
	Arg arg = {.v = reload_path};
	reload_path = NULL;
	reload_func(&arg);
	free(arg.v);
}

static void df_dispatch(WrenVM *vm) {
	Run *run = run_of(vm);
	if (run->loading) {
		abort_with(vm, "Dragonfruit.dispatch runs in handlers, such as "
					   "onStart, not while the config loads.");
		return;
	}
	char name[256], args[1024];
	snprintf(name, sizeof(name), "%s", wrenGetSlotString(vm, 1));
	snprintf(args, sizeof(args), "%s", wrenGetSlotString(vm, 2));
	// in the middle of a window's map only starting programs is safe
	if ((opening || opening_monitor || closing) &&
		strcmp(name, "spawn") != 0 && strcmp(name, "spawn_shell") != 0) {
		abort_with(vm, opening ? "Window.onOpen sets window rules and can "
								 "start programs; other actions go in "
								 "onFocus or a bind."
					   : opening_monitor
						   ? "Monitor.onAdd sets monitor settings and can "
							 "start programs; other actions go in a "
							 "handler such as onStart."
						   : "Window.onClose can only start programs: the "
							 "window is closing.");
		return;
	}
	Client *target = NULL;
	if (wrenGetSlotType(vm, 3) != WREN_TYPE_NULL &&
		!(target = slot_client(vm, 3)))
		return; // the window is gone

	char values[5][sizeof(args)] = {{0}};
	char *rest = args;
	for (int i = 0; i < 5 && rest; i++) {
		char *comma = i < 4 ? strchr(rest, ',') : NULL;
		if (comma)
			*comma = '\0';
		snprintf(values[i], sizeof(values[i]), "%s", rest);
		rest = comma ? comma + 1 : NULL;
	}
	Arg arg = {0};
	FuncType func = parse_func_name(name, &arg, values[0], values[1],
									values[2], values[3], values[4]);
	if (!func) {
		abort_with(vm, "Unknown dispatcher.");
		return;
	}
	if (func == script_bind_call) {
		abort_with(vm, "wren_call is for binds: call the function itself.");
		free(arg.v);
		free(arg.v2);
		free(arg.v3);
		return;
	}
	if (func == reload_config || func == load_config_file) {
		if (in_reload_event) {
			abort_with(vm, "A reload from onReload would reload again "
						   "without end.");
		} else {
			reload_func = func;
			free(reload_path);
			reload_path = func == load_config_file && arg.v ? strdup(arg.v)
														   : NULL;
			if (!reload_idle)
				reload_idle =
					wl_event_loop_add_idle(server.event_loop, run_reload, NULL);
		}
		free(arg.v);
		free(arg.v2);
		free(arg.v3);
		return;
	}
	arg.tc = target;
	func(&arg);
	free(arg.v);
	free(arg.v2);
	free(arg.v3);
}

// Df.spawn_(command): Spawn.run. The whole command goes to sh -c: no comma
// split and no length cut, unlike Dragonfruit.dispatch("spawn_shell", ...)
static void df_spawn(WrenVM *vm) {
	if (run_of(vm)->loading) {
		abort_with(vm, "Spawn.run runs in handlers, such as onStart, not "
					   "while the config loads.");
		return;
	}
	if (wrenGetSlotType(vm, 1) != WREN_TYPE_STRING) {
		abort_with(vm, "Spawn.run needs a text command.");
		return;
	}
	Arg arg = {0};
	arg.v = strdup(wrenGetSlotString(vm, 1));
	if (!arg.v) {
		abort_with(vm, "Out of memory for a command.");
		return;
	}
	spawn_shell(&arg);
	free(arg.v);
}

// Df.on_(event, fn)
static void df_on(WrenVM *vm) {
	Run *run = run_of(vm);
	const char *event = wrenGetSlotString(vm, 1);
	int ev = -1;
	for (int i = 0; i < EV_COUNT; i++)
		if (strcmp(event, event_names[i]) == 0)
			ev = i;
	if (ev < 0 || wrenGetSlotType(vm, 2) == WREN_TYPE_NULL) {
		wrenSetSlotString(vm, 0, "A handler needs a known event and a function.");
		wrenAbortFiber(vm, 0);
		return;
	}
	if (!run->config || !run->script)
		return; // precheck
	Script *s = run->script;
	WrenHandle **grown = realloc(s->handlers[ev], (s->handler_count[ev] + 1) *
													  sizeof(WrenHandle *));
	if (!grown)
		return;
	s->handlers[ev] = grown;
	s->handlers[ev][s->handler_count[ev]++] = wrenGetSlotHandle(vm, 2);
}

// Df.closure_(fn): keeps [fn] for a bind and returns its number
static void df_closure(WrenVM *vm) {
	Run *run = run_of(vm);
	if (wrenGetSlotType(vm, 1) == WREN_TYPE_NULL) {
		wrenSetSlotString(vm, 0, "A bind needs a function or a dispatcher name.");
		wrenAbortFiber(vm, 0);
		return;
	}
	if (!run->loading) {
		wrenSetSlotString(vm, 0, "Binds are made while the config loads, not in a handler.");
		wrenAbortFiber(vm, 0);
		return;
	}
	if (!run->config || !run->script) { // precheck
		wrenSetSlotDouble(vm, 0, 0);
		return;
	}
	Script *s = run->script;
	WrenHandle **grown =
		realloc(s->closures, (s->closure_count + 1) * sizeof(WrenHandle *));
	if (!grown) {
		wrenSetSlotString(vm, 0, "Out of memory for a bind.");
		wrenAbortFiber(vm, 0);
		return;
	}
	s->closures = grown;
	s->closures[s->closure_count] = wrenGetSlotHandle(vm, 1);
	wrenSetSlotDouble(vm, 0, s->closure_count++);
}

// Df.client_(id, field): a property of a window, null for a closed one
static void df_client(WrenVM *vm) {
	Client *c = slot_client(vm, 1);
	const char *field = wrenGetSlotString(vm, 2);
	if (!c) {
		wrenSetSlotNull(vm, 0);
	} else if (strcmp(field, "appId") == 0) {
		const char *s = client_get_appid(c);
		s ? wrenSetSlotString(vm, 0, s) : wrenSetSlotNull(vm, 0);
	} else if (strcmp(field, "title") == 0) {
		const char *s = client_get_title(c);
		s ? wrenSetSlotString(vm, 0, s) : wrenSetSlotNull(vm, 0);
	} else if (strcmp(field, "floating") == 0) {
		wrenSetSlotBool(vm, 0, c->isfloating);
	} else if (strcmp(field, "fullscreen") == 0) {
		wrenSetSlotBool(vm, 0, c->isfullscreen);
	} else if (strcmp(field, "focused") == 0) {
		wrenSetSlotBool(vm, 0, c->mon && c->mon->sel == c);
	} else if (strcmp(field, "tags") == 0) {
		wrenSetSlotDouble(vm, 0, c->tags);
	} else if (strcmp(field, "x") == 0) {
		wrenSetSlotDouble(vm, 0, c->geom.x);
	} else if (strcmp(field, "y") == 0) {
		wrenSetSlotDouble(vm, 0, c->geom.y);
	} else if (strcmp(field, "width") == 0) {
		wrenSetSlotDouble(vm, 0, c->geom.width);
	} else if (strcmp(field, "height") == 0) {
		wrenSetSlotDouble(vm, 0, c->geom.height);
	} else {
		abort_with(vm, "Unknown window property.");
	}
}

// Df.rule_(id, field, value): a window rule field, in Window.onOpen only
static void df_rule(WrenVM *vm) {
	Client *c = slot_client(vm, 1);
	if (!opening || c != opening) {
		abort_with(vm, "Window rules are set in Window.onOpen, on its window.");
		return;
	}
	const char *field = wrenGetSlotString(vm, 2);
	const char *value = wrenGetSlotString(vm, 3);
	if (strchr(value, ',') || strchr(value, ':')) {
		abort_with(vm, "A window rule value cannot hold , or :.");
		return;
	}
	size_t old = opening_rule ? strlen(opening_rule) : 0;
	size_t add = strlen(field) + strlen(value) + 3;
	char *grown = realloc(opening_rule, old + add);
	if (!grown)
		return;
	opening_rule = grown;
	snprintf(opening_rule + old, add, "%s%s:%s", old ? "," : "", field, value);
}

// Df.focus_(id)
static void df_focus(WrenVM *vm) {
	if (opening || opening_monitor || closing) {
		abort_with(vm, "Window.onOpen, Window.onClose and Monitor.onAdd "
					   "cannot move the focus; use onFocus or a bind.");
		return;
	}
	Client *c = slot_client(vm, 1);
	if (c)
		client_focus(c, 1);
}

// Df.focused_: the focused window's id, or null
static void df_focused(WrenVM *vm) {
	Client *c = server.selected_monitor ? server.selected_monitor->sel : NULL;
	c ? wrenSetSlotDouble(vm, 0, c->id) : wrenSetSlotNull(vm, 0);
}

// the output named in slot [slot], or NULL
static Monitor *slot_monitor(WrenVM *vm, int slot) {
	if (wrenGetSlotType(vm, slot) != WREN_TYPE_STRING)
		return NULL;
	const char *name = wrenGetSlotString(vm, slot);
	if (opening_monitor && strcmp(opening_monitor->wlr_output->name, name) == 0)
		return opening_monitor;
	Monitor *m;
	wl_list_for_each(m, &server.monitors, link) {
		if (strcmp(m->wlr_output->name, name) == 0)
			return m;
	}
	return NULL;
}

// Df.monitor_(name, field): a property of an output, null for a gone one
static void df_monitor(WrenVM *vm) {
	Monitor *m = slot_monitor(vm, 1);
	const char *field = wrenGetSlotString(vm, 2);
	struct wlr_output *o = m ? m->wlr_output : NULL;
	if (!o) {
		wrenSetSlotNull(vm, 0);
	} else if (strcmp(field, "make") == 0 || strcmp(field, "model") == 0 ||
			   strcmp(field, "serial") == 0) {
		const char *v = field[0] == 'm' ? (field[1] == 'a' ? o->make : o->model)
										: o->serial;
		v ? wrenSetSlotString(vm, 0, v) : wrenSetSlotNull(vm, 0);
	} else if (strcmp(field, "width") == 0) {
		wrenSetSlotDouble(vm, 0, o->width);
	} else if (strcmp(field, "height") == 0) {
		wrenSetSlotDouble(vm, 0, o->height);
	} else if (strcmp(field, "scale") == 0) {
		wrenSetSlotDouble(vm, 0, o->scale);
	} else if (strcmp(field, "enabled") == 0) {
		wrenSetSlotBool(vm, 0, o->enabled);
	} else if (strcmp(field, "tag") == 0) {
		wrenSetSlotDouble(vm, 0, m->pertag->curtag);
	} else {
		abort_with(vm, "Unknown monitor property.");
	}
}

// Df.mrule_(name, field, value): a monitor_rule field, in Monitor.onAdd only
static void df_mrule(WrenVM *vm) {
	Monitor *m = slot_monitor(vm, 1);
	if (!opening_monitor || m != opening_monitor) {
		abort_with(vm, "Monitor settings are set in Monitor.onAdd, on its "
					   "monitor.");
		return;
	}
	const char *field = wrenGetSlotString(vm, 2);
	const char *value = wrenGetSlotString(vm, 3);
	if (strchr(value, ',') || strchr(value, ':')) {
		abort_with(vm, "A monitor setting cannot hold , or :.");
		return;
	}
	size_t old = opening_mrule ? strlen(opening_mrule) : 0;
	size_t add = strlen(field) + strlen(value) + 3;
	char *grown = realloc(opening_mrule, old + add);
	if (!grown)
		return;
	opening_mrule = grown;
	snprintf(opening_mrule + old, add, "%s%s:%s", old ? "," : "", field, value);
}

// Df.warn_(text): an error at the script line that called the prelude; the
// script goes on, as after a bad value
static void df_warn(WrenVM *vm) {
	if (wrenGetSlotType(vm, 1) != WREN_TYPE_STRING)
		return;
	const char *module = NULL;
	int line = 0;
	wrenGetCallerLocation(vm, PRELUDE, &module, &line);
	report(run_of(vm), module, line, wrenGetSlotString(vm, 1));
}

static WrenForeignMethodFn bind_foreign(WrenVM *vm, const char *module,
										const char *class_name, bool is_static,
										const char *signature) {
	(void)vm;
	if (strcmp(module, PRELUDE) != 0 || strcmp(class_name, "Df") != 0 ||
		!is_static)
		return NULL;
	if (strcmp(signature, "option_(_,_)") == 0)
		return df_option;
	if (strcmp(signature, "dispatch_(_,_,_)") == 0)
		return df_dispatch;
	if (strcmp(signature, "spawn_(_)") == 0)
		return df_spawn;
	if (strcmp(signature, "client_(_,_)") == 0)
		return df_client;
	if (strcmp(signature, "rule_(_,_,_)") == 0)
		return df_rule;
	if (strcmp(signature, "focus_(_)") == 0)
		return df_focus;
	if (strcmp(signature, "focused_") == 0)
		return df_focused;
	if (strcmp(signature, "monitor_(_,_)") == 0)
		return df_monitor;
	if (strcmp(signature, "mrule_(_,_,_)") == 0)
		return df_mrule;
	if (strcmp(signature, "on_(_,_)") == 0)
		return df_on;
	if (strcmp(signature, "closure_(_)") == 0)
		return df_closure;
	if (strcmp(signature, "warn_(_)") == 0)
		return df_warn;
	return NULL;
}

static void script_free(Script *s) {
	if (!s->vm)
		return;
	for (int ev = 0; ev < EV_COUNT; ev++) {
		for (int i = 0; i < s->handler_count[ev]; i++)
			wrenReleaseHandle(s->vm, s->handlers[ev][i]);
		free(s->handlers[ev]);
	}
	for (int i = 0; i < s->closure_count; i++)
		wrenReleaseHandle(s->vm, s->closures[i]);
	free(s->closures);
	if (s->df)
		wrenReleaseHandle(s->vm, s->df);
	if (s->fire)
		wrenReleaseHandle(s->vm, s->fire);
	if (s->fire_tag)
		wrenReleaseHandle(s->vm, s->fire_tag);
	if (s->fire_monitor)
		wrenReleaseHandle(s->vm, s->fire_monitor);
	Run *run = wrenGetUserData(s->vm);
	wrenFreeVM(s->vm);
	free(run);
	memset(s, 0, sizeof(*s));
}

static WrenVM *new_vm(Run *run) {
	WrenConfiguration cfg;
	wrenInitConfiguration(&cfg);
	cfg.loadModuleFn = load_module;
	cfg.bindForeignMethodFn = bind_foreign;
	cfg.errorFn = on_error;
	cfg.writeFn = on_write;
	// wren's default waits for 10 MiB before the first collection
	cfg.initialHeapSize = 64 * 1024;
	cfg.minHeapSize = 32 * 1024;
	cfg.userData = run;
	return wrenNewVM(&cfg);
}

// runs the script at [path] in a new VM; [config] NULL is a precheck
static bool run_file(Script *s, Config *config, const char *path) {
	Run *run = calloc(1, sizeof(*run));
	if (!run)
		return false;
	run->config = config;
	run->script = s;
	run->loading = true;
	snprintf(run->main, sizeof(run->main), "%s", path);
	char copy[PATH_MAX];
	snprintf(copy, sizeof(copy), "%s", path);
	snprintf(run->dir, sizeof(run->dir), "%s", dirname(copy));

	char *source = read_file(path);
	if (!source) {
		mango_error(false, WLR_ERROR, "Failed to open config file: %s\n", path);
		free(run);
		return false;
	}
	scan_names(run, source, 0);
	s->vm = new_vm(run);
	wrenSetBudget(s->vm, LOAD_BUDGET, MAX_FRAMES);
	WrenInterpretResult result = wrenInterpret(s->vm, run->main, source);
	free(source);
	free(run->used); // the prelude is compiled now
	run->used = NULL;
	run->used_len = 0;
	run->loading = false;
	if (result != WREN_RESULT_SUCCESS)
		run->failed = true;
	return !run->failed;
}

bool script_parse_file(Config *config, const char *path) {
	script_free(&building);
	return run_file(&building, config, path);
}

bool script_precheck(const char *path) {
	Script check = {0};
	bool ok = run_file(&check, NULL, path);
	script_free(&check);
	return ok;
}

void script_commit(void) {
	if (!building.vm)
		return;
	if (server.cli_check_only) {
		script_free(&building);
		return;
	}
	reload_pending = live.vm != NULL;
	if (calls_running > 0) {
		// the old VM is on the stack: free it when the call returns
		script_free(&retired);
		retired = live;
	} else {
		script_free(&live);
	}
	live = building;
	memset(&building, 0, sizeof(building));
	// a script that never imports the module has no handlers to call
	if (wrenHasModule(live.vm, PRELUDE)) {
		wrenEnsureSlots(live.vm, 1);
		wrenGetVariable(live.vm, PRELUDE, "Df", 0);
		live.df = wrenGetSlotHandle(live.vm, 0);
		live.fire = wrenMakeCallHandle(live.vm, "fire_(_,_)");
		live.fire_tag = wrenMakeCallHandle(live.vm, "fireTag_(_,_,_)");
		live.fire_monitor = wrenMakeCallHandle(live.vm, "fireMonitor_(_,_)");
	}
	// a new script runs its Monitor.onAdd again for every output, when
	// reapply_monitor_rules() asks
	// (at the first parse in setup() the list does not exist yet)
	if (server.monitors.next) {
		Monitor *m;
		wl_list_for_each(m, &server.monitors, link) m->script_added = false;
	}
	// the compiler's garbage would wait for the next collection
	wrenCollectGarbage(live.vm);
#ifdef __GLIBC__
	// compiling the script and the prelude freed far more than the VM keeps
	malloc_trim(0);
#endif
}

bool script_live(void) { return live.vm != NULL; }

// calls the function [fn] of the script [s] through Df.fire_, with window
// [id] (0: none), and with its own budget so one slow call does not stop the
// next one
static bool call_begin(Script *s, WrenHandle *method, WrenHandle *fn,
					   int slots) {
	if (!method)
		return false;
	calls_running++;
	wrenSetBudget(s->vm, CALL_BUDGET, MAX_FRAMES);
	// a runtime error drops the slot stack (wren 0.4.0)
	wrenEnsureSlots(s->vm, slots);
	wrenSetSlotHandle(s->vm, 0, s->df);
	wrenSetSlotHandle(s->vm, 1, fn);
	return true;
}

static void call_end(Script *s, WrenHandle *method) {
	wrenCall(s->vm, method);
	if (--calls_running == 0)
		script_free(&retired);
}

static void call_handle(Script *s, WrenHandle *fn, uint32_t id) {
	if (!call_begin(s, s->fire, fn, 3))
		return;
	if (id)
		wrenSetSlotDouble(s->vm, 2, id);
	else
		wrenSetSlotNull(s->vm, 2);
	call_end(s, s->fire);
}

// calls the handlers of [ev] in the live VM
static void run_handlers(int ev, uint32_t id) {
	// a handler can reload: keep calling the handlers of this VM
	Script s = live;
	calls_running++; // the whole loop uses this VM
	for (int i = 0; i < s.handler_count[ev]; i++)
		call_handle(&s, s.handlers[ev][i], id);
	if (--calls_running == 0)
		script_free(&retired);
}

void script_run_event(const char *event) {
	int ev = -1;
	for (int i = 0; i < EV_COUNT; i++)
		if (strcmp(event, event_names[i]) == 0)
			ev = i;
	if (ev < 0 || !live.vm)
		return;
	if (ev == EV_RELOAD) {
		if (!reload_pending)
			return;
		reload_pending = false;
	}
	bool was_reload = in_reload_event;
	in_reload_event = ev == EV_RELOAD;
	run_handlers(ev, 0);
	in_reload_event = was_reload;
}

int32_t script_bind_call(const Arg *arg) {
	if (!live.vm || arg->i < 0 || arg->i >= live.closure_count)
		return 0;
	Client *c = NULL;
	if (arg->i2 == 1) // a mouse bind: the window under the pointer
		node_at_point(server.cursor->x, server.cursor->y, NULL, &c, NULL, NULL,
					  NULL, NULL);
	else if (server.selected_monitor)
		c = server.selected_monitor->sel;
	Script s = live;
	uint32_t generation = config_generation;
	call_handle(&s, s.closures[arg->i], c ? c->id : 0);
	// after a reload the caller's bind array is freed: 1 stops its loop, as
	// reload_config's own 1 does (keyboard_run_keybindings reads the bind
	// after a 0)
	return generation != config_generation;
}

ConfigWinRule *script_window_rule(Client *c) {
	if (!c->script_opened) {
		c->script_opened = true; // once, even when no script runs
		if (live.vm && live.handler_count[EV_OPEN] > 0) {
			if (!c->id)
				c->id = generate_client_id();
			opening = c;
			opening_rule = NULL;
			run_handlers(EV_OPEN, c->id);
			opening = NULL;
			c->script_rule = opening_rule;
			opening_rule = NULL;
		}
	}
	if (!c->script_rule)
		return NULL;
	// the window_rule parser makes the rule, so each field means what it
	// means in window_rule=
	Config scratch;
	memset(&scratch, 0, sizeof(scratch));
	char key[] = "window_rule";
	char value[1024];
	snprintf(value, sizeof(value), "%s", c->script_rule);
	parse_option(&scratch, key, value, 0);
	if (scratch.window_rules_count != 1) {
		for (int i = 0; i < scratch.window_rules_count; i++)
			free_window_rule(&scratch.window_rules[i]);
		free(scratch.window_rules);
		return NULL;
	}
	return scratch.window_rules;
}

void script_window_rule_free(ConfigWinRule *rule) {
	if (!rule)
		return;
	free_window_rule(rule);
	free(rule);
}

static void run_focus(void *data) {
	(void)data;
	focus_idle = NULL;
	uint32_t id = focus_pending;
	focus_pending = 0;
	if (id && live.vm && client_by_id(id)) {
		focus_reported = id;
		run_handlers(EV_FOCUS, id);
	}
}

void script_window_event(const char *event, Client *c) {
	if (!live.vm || !c)
		return;
	if (strcmp(event, "close") == 0) {
		if (live.handler_count[EV_CLOSE] > 0 && c->id) {
			closing = c;
			run_handlers(EV_CLOSE, c->id);
			closing = NULL;
		}
	} else if (strcmp(event, "focus") == 0) {
		// after client_focus() returns: a handler that moves the focus
		// would re-enter it; many changes in one go fire once
		if (live.handler_count[EV_FOCUS] == 0 || !c->id)
			return;
		focus_pending = c->id == focus_reported ? 0 : c->id;
		if (!focus_idle)
			focus_idle = wl_event_loop_add_idle(server.event_loop, run_focus,
												NULL);
	}
}

static void run_tag(void *data) {
	(void)data;
	tag_idle = NULL;
	if (!live.vm)
		return;
	Script s = live;
	calls_running++; // a handler can reload: keep this VM
	Monitor *m;
	wl_list_for_each(m, &server.monitors, link) {
		uint32_t tag = m->pertag->curtag;
		if (tag == m->script_tag)
			continue;
		m->script_tag = tag;
		for (int i = 0; i < s.handler_count[EV_TAG]; i++) {
			if (!call_begin(&s, s.fire_tag, s.handlers[EV_TAG][i], 4))
				continue;
			wrenSetSlotDouble(s.vm, 2, tag);
			wrenSetSlotString(s.vm, 3, m->wlr_output->name);
			call_end(&s, s.fire_tag);
		}
	}
	if (--calls_running == 0)
		script_free(&retired);
}

// the hook is in canvas(), inside an arrange: handlers run later, when the
// compositor is idle, and fire only for a monitor whose tag changed
void script_tag_event(Monitor *m) {
	(void)m; // every monitor is compared when idle
	if (!live.vm || live.handler_count[EV_TAG] == 0 || tag_idle)
		return;
	tag_idle = wl_event_loop_add_idle(server.event_loop, run_tag, NULL);
}

ConfigMonitorRule *script_monitor_rule(Monitor *m) {
	if (!m->script_added) {
		m->script_added = true; // once per output and script
		free(m->script_rule);
		m->script_rule = NULL;
		if (live.vm && live.handler_count[EV_MONITOR] > 0) {
			Script s = live;
			opening_monitor = m;
			opening_mrule = NULL;
			calls_running++;
			for (int i = 0; i < s.handler_count[EV_MONITOR]; i++) {
				if (!call_begin(&s, s.fire_monitor,
								s.handlers[EV_MONITOR][i], 3))
					continue;
				wrenSetSlotString(s.vm, 2, m->wlr_output->name);
				call_end(&s, s.fire_monitor);
			}
			if (--calls_running == 0)
				script_free(&retired);
			opening_monitor = NULL;
			m->script_rule = opening_mrule;
			opening_mrule = NULL;
		}
	}
	if (!m->script_rule)
		return NULL;
	// the monitor_rule parser makes the rule, so each field means what it
	// means in monitor_rule=; it wants a name to match, the rule is applied
	// without matching
	Config scratch;
	memset(&scratch, 0, sizeof(scratch));
	char key[] = "monitor_rule";
	char value[1024];
	snprintf(value, sizeof(value), "name:%s,%s", m->wlr_output->name,
			 m->script_rule);
	bool ok = parse_option(&scratch, key, value, 0);
	if (!ok || scratch.monitor_rules_count != 1) {
		// a rule that failed its checks is filled but not counted; the
		// parser zeroed it, so freeing it is safe
		int filled = scratch.monitor_rules ? scratch.monitor_rules_count + !ok : 0;
		for (int i = 0; i < filled && i < 2; i++)
			free_monitor_rule(&scratch.monitor_rules[i]);
		free(scratch.monitor_rules);
		return NULL;
	}
	return scratch.monitor_rules;
}

void script_monitor_rule_free(ConfigMonitorRule *rule) {
	if (!rule)
		return;
	free_monitor_rule(rule);
	free(rule);
}

#endif
