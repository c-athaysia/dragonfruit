#ifndef MANGO_SCRIPT_WREN_H
#define MANGO_SCRIPT_WREN_H 1

// config.wren: the config as a Wren script (src/script/wren.c). The script
// runs once per load and its VM stays alive for its handlers. A build
// without -Dwren has stubs that refuse a .wren config.

#include <stdbool.h>
#include <string.h>
#include <strings.h>

#include "mango/common/log.h"
#include "mango/config/parse.h"

static inline bool script_is_wren_path(const char *path) {
	const char *dot = strrchr(path, '.');
	return dot && strcasecmp(dot, ".wren") == 0;
}

#ifdef DRAGONFRUIT_WREN

// Runs the script at [path] into [config], in a new VM. The VM becomes the
// live one at script_commit(). Returns false on any error.
bool script_parse_file(Config *config, const char *path);
// Runs the script at [path] with no effects, to find errors before a reload
// frees the config. Returns false on a compile or runtime error.
bool script_precheck(const char *path);
// After parse_config(): the VM of the last script_parse_file() becomes the
// live one and the old one is freed. With -p it is freed.
void script_commit(void);
// True while a script VM is live.
bool script_live(void);
// Calls the "start" handlers (once, at session start) or, after a reload
// that committed a new VM, the "reload" handlers.
void script_run_event(const char *event);
// The dispatcher of a config.wren bind (dispatcher name "wren_call"): calls
// closure number arg->i of the live VM, with the focused window (arg->i2 0)
// or the window under the pointer (1). Returns 1 after a reload, so the
// bind loop stops, else 0.
int32_t script_bind_call(const Arg *arg);
// From the window rule pass: runs Window.onOpen once per window, then
// returns the window rule its handlers set (c->script_rule) as a rule to
// apply after the config's own, or NULL. Free it with
// script_window_rule_free().
ConfigWinRule *script_window_rule(Client *c);
void script_window_rule_free(ConfigWinRule *rule);
// "close" runs Window.onClose now; "focus" runs Window.onFocus when the
// compositor is idle.
void script_window_event(const char *event, Client *c);
// The viewed tag of [m] may have changed (canvas_tag_camera_sync, inside an
// arrange): when the compositor is idle, Canvas.onTag runs for each monitor
// whose tag changed since the last report.
void script_tag_event(Monitor *m);
// From output creation and reapply_monitor_rules(): runs Monitor.onAdd once
// per output and script, then returns the monitor_rule its handlers set
// (m->script_rule), or NULL. Free it with script_monitor_rule_free().
ConfigMonitorRule *script_monitor_rule(Monitor *m);
void script_monitor_rule_free(ConfigMonitorRule *rule);

#else

static inline bool script_parse_file(Config *config, const char *path) {
	(void)config;
	mango_error(false, WLR_ERROR,
				"%s: this Dragonfruit is built without Wren (-Dwren)\n", path);
	return false;
}
static inline bool script_precheck(const char *path) {
	(void)path;
	return true;
}
static inline void script_commit(void) {}
static inline bool script_live(void) { return false; }
static inline void script_run_event(const char *event) { (void)event; }
static inline int32_t script_bind_call(const Arg *arg) {
	(void)arg;
	return 0;
}
static inline ConfigWinRule *script_window_rule(Client *c) {
	(void)c;
	return NULL;
}
static inline void script_window_rule_free(ConfigWinRule *rule) { (void)rule; }
static inline void script_window_event(const char *event, Client *c) {
	(void)event;
	(void)c;
}
static inline void script_tag_event(Monitor *m) { (void)m; }
static inline ConfigMonitorRule *script_monitor_rule(Monitor *m) {
	(void)m;
	return NULL;
}
static inline void script_monitor_rule_free(ConfigMonitorRule *rule) {
	(void)rule;
}

#endif

#endif
