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
// closure number arg->i of the live VM. Returns 0, like most dispatchers.
int32_t script_bind_call(const Arg *arg);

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

#endif

#endif
