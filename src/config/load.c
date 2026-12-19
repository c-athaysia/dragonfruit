#include "mango/config/convert.h"
#include "mango/config/internal.h"
#include "mango/config/migrate_borders.h"
#include "mango/config/migrate_select.h"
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
static int current_line;
// set while a config that was just migrated is read again
static bool borders_migrated;
static bool select_migrated;

void config_note_border_key(int key) {
	if (current_file_index >= 0)
		migrate_borders_note(key, file_paths[current_file_index], current_line);
}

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

static bool parse_conf_stream(Config *config, FILE *file,
							  const char *full_path);
static ConfigFileFormat detect_config_format(const char *full_path, FILE *file);
static bool resolve_config_path(const char *file_path, char *full_path,
								size_t size);
static void resolve_keybinding_layout(struct xkb_keymap *keymap,
									  KeyBinding *binding);
static void resolve_bindings_to_configured_layouts(Config *config);

bool parse_config_line(Config *config, const char *line, int line_number) {
	char processed_line[512];
	strncpy(processed_line, line, sizeof(processed_line) - 1);
	processed_line[sizeof(processed_line) - 1] = '\0';

	remove_comment(processed_line);

	char key[256], value[256];
	if (sscanf(processed_line, "%255[^=]=%255[^\n]", key, value) != 2) {
		mango_error(false, WLR_ERROR,
					"Invalid line format: \033[1m\033[31m%s\033[0m\n", line);
		return false;
	}

	char *equals = strchr(processed_line, '=');
	if (equals && strcspn(equals + 1, "\n") >= sizeof(value)) {
		mango_error(false, WLR_ERROR,
					"Configuration value exceeds %zu bytes: "
					"\033[1m\033[31m%s\033[0m\n",
					sizeof(value) - 1, line);
		return false;
	}

	trim_whitespace(key);
	trim_whitespace(value);
	strip_quotes(value);

	return apply_option_expanded(config, key, value, line_number);
}

static bool parse_conf_stream(Config *config, FILE *file,
							  const char *full_path) {
	char line[512];
	bool parse_correct = true;
	uint32_t line_count = 0;

	while (fgets(line, sizeof(line), file)) {
		line_count++;
		if (line[0] == '#' || line[0] == '\n')
			continue;
		current_line = line_count;

		if (!parse_config_line(config, line, line_count)) {
			parse_correct = false;
			report_config_line_error(full_path, line_count, line);
		}
	}

	return parse_correct;
}

static ConfigFileFormat detect_config_format(const char *full_path,
											 FILE *file) {
	const char *dot = strrchr(full_path, '.');
	if (dot != NULL && strcasecmp(dot, ".toml") == 0)
		return CONFIG_FORMAT_TOML;
	if (dot != NULL && strcasecmp(dot, ".conf") == 0)
		return CONFIG_FORMAT_CONF;

	int c;
	while ((c = fgetc(file)) != EOF) {
		if (c == '#') {
			while ((c = fgetc(file)) != EOF && c != '\n')
				;
			continue;
		}
		if (isspace(c))
			continue;
		ungetc(c, file);
		return c == '[' ? CONFIG_FORMAT_TOML : CONFIG_FORMAT_CONF;
	}
	return CONFIG_FORMAT_CONF;
}

static bool resolve_config_path(const char *file_path, char *full_path,
								size_t size) {
	if (file_path[0] == '.' && file_path[1] == '/') {
		const char *rel = file_path + 2;
		if (server.cli_config_path[0]) {
			char *config_path = strdup(server.cli_config_path);
			char *config_dir = dirname(config_path);
			snprintf(full_path, size, "%s/%s", config_dir, rel);
			free(config_path);
		} else {
			const char *home = getenv("HOME");
			if (!home) {
				mango_error(false, WLR_ERROR,
							"HOME environment variable not set.\n");
				return false;
			}
			// same two name search as the main config so a sourced file is
			// found wherever the config is
			snprintf(full_path, size, "%s/.config/dragonfruit/%s", home, rel);
			if (access(full_path, F_OK) != 0)
				snprintf(full_path, size, "%s/.config/mango/%s", home, rel);
		}
	} else if (file_path[0] == '~' &&
			   (file_path[1] == '/' || file_path[1] == '\0')) {
		const char *home = getenv("HOME");
		if (!home) {
			mango_error(false, WLR_ERROR,
						"HOME environment variable not set.\n");
			return false;
		}
		snprintf(full_path, size, "%s%s", home, file_path + 1);
	} else {
		snprintf(full_path, size, "%s", file_path);
	}
	return true;
}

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

bool parse_config_file(Config *config, const char *file_path, bool must_exist) {
	char full_path[1024];

	if (!resolve_config_path(file_path, full_path, sizeof(full_path)))
		return false;

	if (script_is_wren_path(full_path)) {
		// a script is the whole config, never a source= of another file
		if (file_paths_count > 0) {
			mango_error(false, WLR_ERROR,
						"Only the main config can be a .wren file: "
						"\033[1m\033[31m%s\033[0m\n",
						full_path);
			return false;
		}
		// binds made by the script name this file in conflict messages
		int saved_file_index = current_file_index;
		config_add_file_path(full_path);
		if (file_paths_count > 0)
			current_file_index = file_paths_count - 1;
		bool ok = script_parse_file(config, full_path);
		current_file_index = saved_file_index;
		return ok;
	}

	FILE *file = fopen(full_path, "r");

	// Saves the current file index to restore after recursion.
	int saved_file_index = current_file_index;

	// Adds the file path to the global list.
	file_paths = realloc(file_paths, (file_paths_count + 1) * sizeof(char *));
	file_paths[file_paths_count] =
		strdup(full_path); // Needs strdup for independent memory.
	current_file_index = file_paths_count;
	file_paths_count++;

	if (!file) {
		current_file_index = saved_file_index;
		if (must_exist) {
			mango_error(false, WLR_ERROR,
						"Failed to open "
						"config file: \033[1m\033[31m%s\033[0m\n",
						file_path);
			return false;
		} else {
			return true;
		}
	}

	ConfigFileFormat format = detect_config_format(full_path, file);
	bool parse_correct = (format == CONFIG_FORMAT_TOML)
							 ? parse_toml_stream(config, file, full_path)
							 : parse_conf_stream(config, file, full_path);

	fclose(file);

	current_file_index = saved_file_index;
	return parse_correct;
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
	// an old .conf or .toml written as config.wren this time (convert.c)
	char converted_from[1024] = "";
	static bool convert_tried;
	static char convert_note[2600]; // a failed conversion, for the next parse

	config_error_store_begin();
	if (convert_note[0]) {
		mango_error(false, WLR_ERROR, "%s\n", convert_note);
		convert_note[0] = '\0';
	}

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
		// first hit wins - mango paths stay on purpose so an existing mango
		// config works as is. a config.wren is the whole config, so it comes
		// first and nothing else is read
		const char *fmts[] = {
			"%s/.config/dragonfruit/config.wren",
			"%s/.config/dragonfruit/config.conf",
			"%s/.config/dragonfruit/config.toml",
			"%s/.config/mango/config.conf",
			"%s/.config/mango/config.toml",
			"%s/dragonfruit/config.wren",
			"%s/dragonfruit/config.conf",
			"%s/dragonfruit/config.toml",
			"%s/mango/config.conf",
			"%s/mango/config.toml",
		};
		size_t found = LENGTH(fmts);
		for (size_t i = 0; i < LENGTH(fmts); i++) {
			snprintf(filename, sizeof(filename), fmts[i],
					 i < 5 ? homedir : SYSCONFDIR);
			if (access(filename, F_OK) == 0) {
				found = i;
				break;
			}
		}
		// the user's own .conf or .toml, once: written as config.wren, which
		// is read from then on. never with -p, which must not write, nor for
		// the system config
		char wren_path[1024];
		if (found >= 1 && found <= 4 && !server.cli_check_only &&
			!convert_tried) {
			convert_tried = true;
			if (config_convert_to_wren(filename, wren_path,
									   sizeof(wren_path))) {
				snprintf(converted_from, sizeof(converted_from), "%s",
						 filename);
				snprintf(filename, sizeof(filename), "%s", wren_path);
			}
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
	migrate_borders_forget();
	// a config from before multiple borders is read the old way first, -p too
	// so it reports what a load applies (conf2wren.sh reads that). -p only
	// checks, it must never touch files
	// the migrations rewrite conf text, a script has no old keys
	bool read_old = !borders_migrated && !wren;
	bool may_fix = !server.cli_check_only && read_old;
	bool old = read_old && migrate_borders_pending(filename);
	bool old_select = !server.cli_check_only && !select_migrated && !wren &&
					  migrate_select_pending(filename);
	config.borders_append = !old;
	config.placement_old = read_old && migrate_placement_pending(filename);
	bool fix = may_fix && (old || config.placement_old);
	parse_correct = parse_config_file(&config, filename, true);
	config.borders_append = false;
	border_apply_old_inner(&config);
	border_trace_lists(&config);
	current_line = 0;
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

	if (converted_from[0] && !result) {
		config_convert_failed(filename, converted_from, convert_note,
							  sizeof(convert_note));
		return parse_config();
	}
	if (fix && migrate_borders(filename, &config) > 0) {
		borders_migrated = true;
		result = parse_config();
		borders_migrated = false;
	} else if (old_select && migrate_select(filename, &config) > 0) {
		// a move bind no longer draws the select box, canvas_select does
		select_migrated = true;
		result = parse_config();
		select_migrated = false;
	}
	migrate_borders_forget();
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
