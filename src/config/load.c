#include "mango/config/convert.h"
#include "mango/config/internal.h"
#include "mango/config/parse.h"
#include "mango/draw/borders.h"

#include <ctype.h>
#include <libgen.h>
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "mango/animation/common.h"
#include "mango/common/input-event-codes.h"
#include "mango/common/log.h"
#include "mango/common/scenefx_compat.h"
#include "mango/common/server.h"
#include "mango/common/util.h"
#include "mango/config/error_nag.h"
#include "mango/config/error_store.h"
#include "mango/config/watcher.h"
#include "mango/dispatch/bind.h"
#include "mango/ext-protocol/hdr.h"
#include "mango/input/device.h"
#include "mango/input/keyboard.h"
#include "mango/input/pointer.h"
#include "mango/ipc/ipc.h"
#include "mango/layout/arrange.h"
#include "mango/layout/layout.h"
#include "mango/manage/client.h"
#include "mango/manage/layer.h"
#include "mango/manage/misc.h"
#include "mango/manage/monitor.h"
#include "mango/manage/tab.h"
#include "mango/script/wren.h"
#include "mango/switcher/switcher.h"
#include <unistd.h>
#include <wlr/backend/libinput.h>
#include <wlr/interfaces/wlr_keyboard.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard_group.h>
#include <wlr/types/wlr_layer_shell_v1.h>
#include <wlr/types/wlr_output_layout.h>
#include <wlr/types/wlr_xcursor_manager.h>

#ifndef SYSCONFDIR
#define SYSCONFDIR "/etc"
#endif

Config config;
uint32_t config_generation;

const char default_jump_labels[] = "HJKLASDFGQWERTYUIOPZXCVBNM";

static char **file_paths = NULL;
static int file_paths_count = 0;
static int current_file_index = -1;

#define CHVT(n)                                                                \
	{                                                                          \
		WLR_MODIFIER_CTRL | WLR_MODIFIER_ALT,                                  \
			{.keysym = XKB_KEY_XF86Switch_VT_##n, .type = KEY_TYPE_SYM},       \
			change_vt, {                                                       \
			.ui = (n)                                                          \
		}                                                                      \
	}

static KeyBinding default_key_bindings[] = {
	CHVT(1), CHVT(2), CHVT(3), CHVT(4),	 CHVT(5),  CHVT(6),
	CHVT(7), CHVT(8), CHVT(9), CHVT(10), CHVT(11), CHVT(12)};

static void resolve_keybinding_layout(struct xkb_keymap *keymap,
									  KeyBinding *binding);
static void resolve_bindings_to_configured_layouts(Config *config);

void config_add_file_path(const char *path) {
	char **grown =
		realloc(file_paths, (file_paths_count + 1) * sizeof(char *));
	if (!grown)
		return;
	file_paths = grown;
	file_paths[file_paths_count] = strdup(path);
	if (file_paths[file_paths_count])
		file_paths_count++;
}

// config.wren is the only config: a script, which imports its own files
static bool read_config(Config *config, const char *path) {
	if (!script_is_wren_path(path)) {
		mango_error(false, WLR_ERROR,
					"Only a config.wren is read, not \033[1m\033[31m%s\033[0m. "
					"dragonfruit-conf2wren writes one from a .conf\n",
					path);
		return false;
	}
	if (access(path, R_OK) != 0) {
		mango_error(false, WLR_ERROR,
					"Failed to open config file: \033[1m\033[31m%s\033[0m\n",
					path);
		return false;
	}
	// binds made by the script name this file in conflict messages
	int saved_file_index = current_file_index;
	config_add_file_path(path);
	if (file_paths_count > 0)
		current_file_index = file_paths_count - 1;
	bool ok = script_parse_file(config, path);
	current_file_index = saved_file_index;
	return ok;
}

static void resolve_keybinding_layout(struct xkb_keymap *keymap,
									  KeyBinding *binding) {
	if (binding->keysymcode.keysym == XKB_KEY_NoSymbol)
		return;

	if (binding->keysymcode.type != KEY_TYPE_CODE &&
		!binding->keysymcode.unresolved) {
		return;
	}

	MultiKeycode keycode = {0};

	if (find_keycodes_for_keysym(keymap, binding->keysymcode.keysym, &keycode) >
		0) {
		binding->keysymcode.keycode = keycode;
		binding->keysymcode.type = KEY_TYPE_CODE;
		binding->keysymcode.unresolved = false;
		return;
	}

	if (!binding->keysymcode.unresolved)
		return;

	char name[64] = {0};

	xkb_keysym_get_name(binding->keysymcode.keysym, name, sizeof(name));
	mango_error(false, WLR_ERROR,
				"Key '\033[1m\033[31m%s\033[0m' has no keycode in the "
				"configured layouts; it is matched by keysym, which depends "
				"on the active layout\n",
				name);
}

static void resolve_bindings_to_configured_layouts(Config *config) {
	if (config->keymap != NULL) {
		xkb_keymap_unref(config->keymap);
		config->keymap = NULL;
	}

	if (config->ctx != NULL) {
		config->keymap = xkb_keymap_new_from_names(
			config->ctx, &config->xkb_rules, XKB_KEYMAP_COMPILE_NO_FLAGS);
	}

	if (config->keymap == NULL) {
		mango_error(false, WLR_ERROR,
					"Invalid xkb_rules_* layout; key names are resolved with "
					"the us layout\n");

		if (config->ctx != NULL) {
			config->keymap = xkb_keymap_new_from_names(
				config->ctx, &xkb_fallback_rules, XKB_KEYMAP_COMPILE_NO_FLAGS);
		}
	}

	for (int32_t i = 0; i < config->key_bindings_count; i++) {
		resolve_keybinding_layout(config->keymap, &config->key_bindings[i]);
	}

	for (int32_t i = 0; i < config->window_rules_count; i++) {
		ConfigWinRule *rule = &config->window_rules[i];

		if (rule->globalkeybinding.mod != 0) {
			resolve_keybinding_layout(config->keymap, &rule->globalkeybinding);
		}
	}
}

void set_default_key_bindings(Config *config) {
	KeyBinding *b = NULL;

	// Computes the default key binding count.
	size_t default_key_bindings_count =
		sizeof(default_key_bindings) / sizeof(KeyBinding);

	// Reallocates memory to hold the new default bindings.
	config->key_bindings =
		realloc(config->key_bindings,
				(config->key_bindings_count + default_key_bindings_count) *
					sizeof(KeyBinding));
	if (!config->key_bindings) {
		return;
	}

	// Copies the default bindings into the config key binding array.
	for (size_t i = 0; i < default_key_bindings_count; i++) {
		config->key_bindings[config->key_bindings_count + i] =
			default_key_bindings[i];
		b = &config->key_bindings[config->key_bindings_count + i];
		b->iscommonmode = true;
		b->islockapply = true;
		b->line_number = 0;
		strcpy(b->mode, "common");
	}

	// Updates the total binding count.
	config->key_bindings_count += default_key_bindings_count;
}

bool parse_config(void) {
	char filename[1024];
	static bool convert_tried;

	config_error_store_begin();

	if (server.cli_config_path[0]) {
		snprintf(filename, sizeof(filename), "%s", server.cli_config_path);
	} else {
		// Gets the current user home directory.
		const char *homedir = getenv("HOME");
		if (!homedir) {
			// Cannot continue if that fails.
			config_error_store_end();
			return false;
		}
		// the user's config.wren, else the system one. a .conf of the user's
		// (or of mango) without a config.wren is written as one first, once
		// (convert.c), and read from then on. never with -p, which must not
		// write
		snprintf(filename, sizeof(filename),
				 "%s/.config/dragonfruit/config.wren", homedir);
		if (access(filename, F_OK) != 0) {
			const char *dirs[] = {"dragonfruit", "mango"};
			char old[1024] = "";
			for (size_t i = 0; i < LENGTH(dirs) && !old[0]; i++) {
				snprintf(old, sizeof(old), "%s/.config/%s/config.conf",
						 homedir, dirs[i]);
				if (access(old, F_OK) != 0)
					old[0] = '\0';
			}
			bool converted = false;
			if (old[0] && !server.cli_check_only && !convert_tried) {
				convert_tried = true;
				converted =
					config_convert_to_wren(old, filename, sizeof(filename));
			} else if (old[0]) {
				mango_error(false, WLR_ERROR,
							"%s is not read: Dragonfruit reads config.wren. "
							"dragonfruit-conf2wren writes one from it\n",
							old);
			}
			for (size_t i = 0; i < LENGTH(dirs) && !old[0]; i++) {
				char toml[1024];
				snprintf(toml, sizeof(toml), "%s/.config/%s/config.toml",
						 homedir, dirs[i]);
				if (access(toml, F_OK) == 0)
					mango_error(false, WLR_ERROR,
								"%s is not read: Dragonfruit reads "
								"config.wren, write one in its place\n",
								toml);
			}
			if (!converted)
				snprintf(filename, sizeof(filename),
						 "%s/dragonfruit/config.wren", SYSCONFDIR);
		}
	}

	// a reload checks the new script before the running config is freed, so
	// a typo keeps the binds and settings that work
	bool wren = script_is_wren_path(filename);
	if (wren && script_live() && !script_precheck(filename)) {
		config_error_store_end();
		config_error_nag_update();
		return false;
	}

	if (file_paths) {
		for (int i = 0; i < file_paths_count; i++) {
			free(file_paths[i]);
		}
		free(file_paths);
		file_paths = NULL;
		file_paths_count = 0;
	}

	free_config();
	config_generation++;

	memset(&config, 0, sizeof(config));

	// Points the xkb_rules pointers back to the static arrays.
	config.xkb_rules.layout = config.xkb_rules_layout;
	config.xkb_rules.variant = config.xkb_rules_variant;
	config.xkb_rules.options = config.xkb_rules_options;
	config.xkb_rules.rules = config.xkb_rules_rules;
	config.xkb_rules.model = config.xkb_rules_model;

	// Initializes dynamic array pointers to NULL to avoid dangling pointers.
	config.window_rules = NULL;
	config.window_rules_count = 0;
	config.monitor_rules = NULL;
	config.monitor_rules_count = 0;
	config.device_rules = NULL;
	config.device_rules_count = 0;
	config.key_bindings = NULL;
	config.key_bindings_count = 0;
	config.mouse_bindings = NULL;
	config.mouse_bindings_count = 0;
	config.axis_bindings = NULL;
	config.axis_bindings_count = 0;
	config.switch_bindings = NULL;
	config.switch_bindings_count = 0;
	config.gesture_bindings = NULL;
	config.gesture_bindings_count = 0;
	config.env = NULL;
	config.env_count = 0;
	config.vars = NULL;
	config.vars_count = 0;
	config.exec = NULL;
	config.exec_count = 0;
	config.exec_once = NULL;
	config.exec_once_count = 0;
	config.scroller_proportion_preset = NULL;
	config.scroller_proportion_preset_count = 0;
	config.circle_layout = NULL;
	config.circle_layout_count = 0;
	config.tag_rules = NULL;
	config.tag_rules_count = 0;
	config.cursor_theme = NULL;
	config.jumplabeldata.font_desc = NULL;
	config.groupbardata.font_desc = NULL;
	config.title_message_bardata.font_desc = NULL;
	config.jump_labels = NULL;
	strcpy(config.keymode, "default");
	config.canvas_bind_on = CANVAS_BIND_EVERYWHERE;

	create_config_keymap();


	bool parse_correct = true;
	bool keybindings_conflict = false;
	set_value_default();
	// every definition of a border key adds a border; outside the config
	// (setoption) a value replaces
	config.borders_append = true;
	parse_correct = read_config(&config, filename);
	config.borders_append = false;
	border_apply_old_inner(&config);
	border_trace_lists(&config);
	resolve_bindings_to_configured_layouts(&config);
	set_default_key_bindings(&config);
	override_config();

	keybindings_conflict = check_key_binding_conflicts(&config);
	keybindings_conflict |= check_mouse_binding_conflicts(&config);
	keybindings_conflict |= check_axis_binding_conflicts(&config);
	keybindings_conflict |= check_switch_binding_conflicts(&config);
	keybindings_conflict |= check_gesture_binding_conflicts(&config);

	bool result = parse_correct && !keybindings_conflict;
	if (wren)
		script_commit();
	config_error_store_end();
	config_error_nag_update();

	return result;
}

char **config_get_file_paths(int *count) {
	if (count) {
		*count = file_paths_count;
	}
	return file_paths;
}

int config_current_file_index(void) { return current_file_index; }

const char *config_file_path_at(int index) {
	if (index < 0 || index >= file_paths_count)
		return NULL;
	return file_paths[index];
}
