// binds for dragonfruit-desktop's icons
// the icons, their files and which are selected live in the client, so these
// dispatchers only forward to it over `watch desktop`, with where the pointer
// is on the canvas. built in every build so a config parses the same, the
// canvas_bind_on=desktop scope needs -Dcanvas_desktop=true to ever match
#include "mango/common/server.h"
#include "mango/config/parse.h"
#include "mango/input/pointer.h"
#include "mango/ipc/ipc.h"
#include "mango/layout/canvas_desktop.h"
#include "mango/manage/monitor.h"
#include <cjson/cJSON.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_output.h>

const char *const canvas_desktop_select_modes[CANVAS_DESKTOP_SELECT_MODES] = {
	"only", "toggle", "add", "remove", "all", "none"};

// an event with the pointer: its canvas point, and whether a mouse press ran
// it (then the client acts on the icon under it)
static cJSON *event_new(const char *action) {
	cJSON *json = cJSON_CreateObject();
	cJSON_AddStringToObject(json, "action", action);
	cJSON_AddBoolToObject(json, "pointer",
						  server.cursor_mode == CurPressed ||
							  server.cursor_mode == CurDesktopDrag);
	Monitor *m = monitor_at_point(server.cursor->x, server.cursor->y);
	if (m) {
		double z = m->zoom > 0.0 ? m->zoom : 1.0;
		cJSON_AddStringToObject(json, "monitor", m->wlr_output->name);
		cJSON_AddNumberToObject(json, "x",
								(server.cursor->x - m->m.x) / z + m->cam_x);
		cJSON_AddNumberToObject(json, "y",
								(server.cursor->y - m->m.y) / z + m->cam_y);
	}
	return json;
}

int32_t canvas_desktop_select(const Arg *arg) {
	cJSON *json = event_new("select");
	cJSON_AddStringToObject(
		json, "mode",
		canvas_desktop_select_modes[arg->ui % CANVAS_DESKTOP_SELECT_MODES]);
	ipc_desktop_event(json);
	return 0;
}

int32_t canvas_desktop_move(const Arg *arg) {
	cJSON *json = event_new("move");
	cJSON_AddNumberToObject(json, "dx", arg->i);
	cJSON_AddNumberToObject(json, "dy", arg->i2);
	ipc_desktop_event(json);
	return 0;
}

int32_t canvas_desktop_open(const Arg *arg) {
	(void)arg;
	ipc_desktop_event(event_new("open"));
	return 0;
}

int32_t canvas_desktop_spawn(const Arg *arg) {
	if (!arg->v)
		return 0;
	cJSON *json = event_new("spawn");
	cJSON_AddStringToObject(json, "command", arg->v);
	ipc_desktop_event(json);
	return 0;
}

cJSON *canvas_desktop_config_json(void) {
	cJSON *json = cJSON_CreateObject();
	cJSON_AddStringToObject(json, "action", "config");
	cJSON_AddNumberToObject(json, "icon_size", config.canvas_desktop_icon_size);
	cJSON_AddBoolToObject(json, "grid_snap", config.canvas_desktop_grid_snap);
	cJSON_AddNumberToObject(json, "grid_width",
							config.canvas_desktop_grid_width);
	cJSON_AddNumberToObject(json, "grid_height",
							config.canvas_desktop_grid_height);
	return json;
}

// a mouse drag of icons: a grab that hands the client the pointer at each
// motion, before the frame, so the icons can keep up with it
int32_t canvas_desktop_drag(const Arg *arg) {
	(void)arg;
	if (server.cursor_mode != CurPressed)
		return 0;
	ipc_desktop_event(event_new("drag_begin"));
	server.cursor_mode = CurDesktopDrag;
	return 0;
}

void canvas_desktop_drag_motion(void) {
	ipc_desktop_event(event_new("drag_motion"));
}

bool canvas_desktop_drag_release(void) {
	if (server.cursor_mode != CurDesktopDrag)
		return false;
	ipc_desktop_event(event_new("drag_end"));
	server.cursor_mode = CurNormal;
	return true;
}
