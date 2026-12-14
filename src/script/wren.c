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

enum { EV_START, EV_RELOAD, EV_OPEN, EV_CLOSE, EV_FOCUS, EV_COUNT };
static const char *event_names[EV_COUNT] = {"start", "reload", "open", "close",
											"focus"};

typedef struct {
	WrenVM *vm;
	// Df and "fire_(_,_)": every handler and bind closure is called through
	// Df.fire_(fn, window id), which passes a Window to a function that takes
	// one
	WrenHandle *df, *fire;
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
	// the script names Window or has a function with a parameter
	bool uses_window;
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
// a focus change waiting for the idle callback (0: none), and the window the
// last onFocus was for: client_focus() runs often, arrange() can set sel
// before it, so the change is found here
static uint32_t focus_pending, focus_reported;
static struct wl_event_source *focus_idle;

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

static void on_error(WrenVM *vm, WrenErrorType type, const char *module,
					 int line, const char *message) {
	Run *run = run_of(vm);
	switch (type) {
	case WREN_ERROR_COMPILE:
		report(run, module, line, message);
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

// Collects every "name" in ".name =" (not "==") of [text], then does the
// same for the files it imports. Comments and strings can add names too:
// that only keeps a setter that is not needed.
static void scan_names(Run *run, const char *text, int depth) {
	for (const char *p = text; *p; p++) {
		if ((*p == '{' && (p[1] == '|' || (p[1] == ' ' && p[2] == '|'))) ||
			(strncmp(p, "Window", 6) == 0 &&
			 (p == text || !(isalnum((unsigned char)p[-1]) || p[-1] == '_')) &&
			 !(isalnum((unsigned char)p[6]) || p[6] == '_')))
			run->uses_window = true;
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
static char *prelude_for(Run *run) {
	size_t size = strlen(wren_prelude) + 32; // + the empty class Window
	char *out = malloc(size);
	if (!out)
		return NULL;
	char *o = out;
	bool in_setters = false, in_window = false;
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
		if (in_window) {
			if (strncmp(line, "// end window class", 19) == 0)
				in_window = false;
			keep = false;
		} else if (strncmp(line, "  // generated: setters", 23) == 0)
			in_setters = true;
		else if (in_setters && strncmp(line, "  // end generated", 18) == 0)
			in_setters = false;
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
	if (opening && strcmp(name, "spawn") != 0 &&
		strcmp(name, "spawn_shell") != 0) {
		abort_with(vm, "Window.onOpen sets window rules and can start "
					   "programs; other actions go in onFocus or a bind.");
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
	arg.tc = target;
	func(&arg);
	free(arg.v);
	free(arg.v2);
	free(arg.v3);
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
	if (opening) {
		abort_with(vm, "Window.onOpen cannot move the focus; use onFocus or "
					   "a bind.");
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
	if (strcmp(signature, "client_(_,_)") == 0)
		return df_client;
	if (strcmp(signature, "rule_(_,_,_)") == 0)
		return df_rule;
	if (strcmp(signature, "focus_(_)") == 0)
		return df_focus;
	if (strcmp(signature, "focused_") == 0)
		return df_focused;
	if (strcmp(signature, "on_(_,_)") == 0)
		return df_on;
	if (strcmp(signature, "closure_(_)") == 0)
		return df_closure;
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
static void call_handle(Script *s, WrenHandle *fn, uint32_t id) {
	if (!s->fire)
		return;
	calls_running++;
	wrenSetBudget(s->vm, CALL_BUDGET, MAX_FRAMES);
	// a runtime error drops the slot stack (wren 0.4.0)
	wrenEnsureSlots(s->vm, 3);
	wrenSetSlotHandle(s->vm, 0, s->df);
	wrenSetSlotHandle(s->vm, 1, fn);
	if (id)
		wrenSetSlotDouble(s->vm, 2, id);
	else
		wrenSetSlotNull(s->vm, 2);
	wrenCall(s->vm, s->fire);
	if (--calls_running == 0)
		script_free(&retired);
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
	run_handlers(ev, 0);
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
		if (live.handler_count[EV_CLOSE] > 0 && c->id)
			run_handlers(EV_CLOSE, c->id);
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

#endif
