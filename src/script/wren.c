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

extern const char wren_prelude[]; // generated from src/script/dragonfruit.wren

// Run limits (wrenSetBudget, subprojects/packagefiles/wren-dragonfruit.patch).
// A unit is one loop step or one call: 10M units are about 33 ms of a plain
// loop, 1M about 3 ms (measured).
#define LOAD_BUDGET 10000000
#define CALL_BUDGET 1000000
#define MAX_FRAMES 1000
#define PRELUDE "dragonfruit"

enum { EV_START, EV_RELOAD, EV_COUNT };
static const char *event_names[EV_COUNT] = {"start", "reload"};

typedef struct {
	WrenVM *vm;
	WrenHandle *call; // "call()" for handlers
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
} Run;

static Script live, building;
static bool reload_pending;
// A handler or bind can reload the config, which replaces the live VM while
// that VM is still running the call: the old one is freed when the
// outermost call returns.
static int calls_running;
static Script retired;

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
	size_t size = strlen(wren_prelude) + 1;
	char *out = malloc(size);
	if (!out)
		return NULL;
	char *o = out;
	bool in_setters = false;
	for (const char *line = wren_prelude; *line;) {
		const char *nl = strchr(line, '\n');
		size_t len = nl ? (size_t)(nl - line + 1) : strlen(line);
		bool keep = true;
		if (strncmp(line, "  // generated: setters", 23) == 0)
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

// Df.option_(key, value)
static void df_option(WrenVM *vm) {
	Run *run = run_of(vm);
	if (wrenGetSlotType(vm, 1) != WREN_TYPE_STRING ||
		wrenGetSlotType(vm, 2) != WREN_TYPE_STRING) {
		wrenSetSlotString(vm, 0, "An option needs a text key and value.");
		wrenAbortFiber(vm, 0);
		return;
	}
	char key[256], value[1024];
	snprintf(key, sizeof(key), "%s", wrenGetSlotString(vm, 1));
	snprintf(value, sizeof(value), "%s", wrenGetSlotString(vm, 2));

	if (!run->loading) {
		// nothing would apply a change to the live config
		wrenSetSlotString(vm, 0,
						  "Settings are set while the config loads, not in a "
						  "handler.");
		wrenAbortFiber(vm, 0);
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
		ok = parse_option(run->config, key, value, line);
		if (!ok) {
			char text[1400];
			snprintf(text, sizeof(text), "%s = %s", key, value);
			report(run, module, line, text);
		}
	}
	if (!ok)
		run->failed = true;
	wrenSetSlotBool(vm, 0, ok);
}

// Df.dispatch_(name, args): the comma separated args as in a bind
static void df_dispatch(WrenVM *vm) {
	Run *run = run_of(vm);
	if (run->loading) {
		wrenSetSlotString(vm, 0,
						  "Dragonfruit.dispatch runs in handlers, such as "
						  "onStart, not while the config loads.");
		wrenAbortFiber(vm, 0);
		return;
	}
	char name[256], args[1024];
	snprintf(name, sizeof(name), "%s", wrenGetSlotString(vm, 1));
	snprintf(args, sizeof(args), "%s", wrenGetSlotString(vm, 2));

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
		wrenSetSlotString(vm, 0, "Unknown dispatcher.");
		wrenAbortFiber(vm, 0);
		return;
	}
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

static WrenForeignMethodFn bind_foreign(WrenVM *vm, const char *module,
										const char *class_name, bool is_static,
										const char *signature) {
	(void)vm;
	if (strcmp(module, PRELUDE) != 0 || strcmp(class_name, "Df") != 0 ||
		!is_static)
		return NULL;
	if (strcmp(signature, "option_(_,_)") == 0)
		return df_option;
	if (strcmp(signature, "dispatch_(_,_)") == 0)
		return df_dispatch;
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
	if (s->call)
		wrenReleaseHandle(s->vm, s->call);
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
	live.call = wrenMakeCallHandle(live.vm, "call()");
	// the compiler's garbage would wait for the next collection
	wrenCollectGarbage(live.vm);
#ifdef __GLIBC__
	// compiling the script and the prelude freed far more than the VM keeps
	malloc_trim(0);
#endif
}

bool script_live(void) { return live.vm != NULL; }

// calls the function [fn] of the script [s], with its own budget so one slow
// call does not stop the next one
static void call_handle(Script *s, WrenHandle *fn) {
	calls_running++;
	wrenSetBudget(s->vm, CALL_BUDGET, MAX_FRAMES);
	// a runtime error drops the slot stack (wren 0.4.0)
	wrenEnsureSlots(s->vm, 1);
	wrenSetSlotHandle(s->vm, 0, fn);
	wrenCall(s->vm, s->call);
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
	// a handler can reload: keep calling the handlers of this VM
	Script s = live;
	calls_running++; // the whole loop uses this VM
	for (int i = 0; i < s.handler_count[ev]; i++)
		call_handle(&s, s.handlers[ev][i]);
	if (--calls_running == 0)
		script_free(&retired);
}

int32_t script_bind_call(const Arg *arg) {
	if (!live.vm || arg->i < 0 || arg->i >= live.closure_count)
		return 0;
	Script s = live;
	uint32_t generation = config_generation;
	call_handle(&s, s.closures[arg->i]);
	// after a reload the caller's bind array is freed: 1 stops its loop, as
	// reload_config's own 1 does (keyboard_run_keybindings reads the bind
	// after a 0)
	return generation != config_generation;
}

#endif
