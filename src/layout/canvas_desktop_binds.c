// binds for dragonfruit-desktop's icons
// the icons, their files and which are selected live in the client, so these
// dispatchers only forward to it over `watch desktop`, with where the pointer
// is on the canvas. built in every build so a config parses the same, the
// canvas_bind_on=desktop scope needs -Dcanvas_desktop=true to ever match
#include "mango/script/wren.h"
#include "mango/animation/client.h"
#include "mango/common/server.h"
#include "mango/config/parse.h"
#include "mango/input/pointer.h"
#include "mango/input/seat.h"
#include "mango/ipc/ipc.h"
#include "mango/layout/canvas.h"
#include "mango/layout/canvas_desktop.h"
#include "mango/manage/client.h"
#include "mango/manage/monitor.h"
#include <cjson/cJSON.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_foreign_toplevel_management_v1.h>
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

// how many icons are selected, as the client last said
static int selected;

bool canvas_desktop_holds_focus(void) {
	return config.canvas_desktop_select_unfocus && selected > 0;
}

// the client says it at each change of the selection and each press on an
// icon. a launcher that takes focus on demand loses it too, and closes
int32_t canvas_desktop_selected(const Arg *arg) {
	selected = arg->i;
	if (!canvas_desktop_holds_focus() || server.exclusive_focus ||
		server.session_locked)
		return 0;
	Monitor *m = server.selected_monitor;
	Client *c = m ? m->sel : NULL;
	if (c) {
		c->isfocusing = false;
		client_set_unfocused_opacity_animation(c);
		if (c->foreign_toplevel)
			wlr_foreign_toplevel_handle_v1_set_activated(c->foreign_toplevel,
														 false);
	}
	client_focus(NULL, 0);
	if (m)
		m->sel = NULL;
	printstatus(IPC_WATCH_ARRANGGE);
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
	// canvas_desktop_css and _icon_theme, null for none. style_file false:
	// the config is config.wren, which is the whole config, so the client
	// drops ~/.config/dragonfruit-desktop/style.css
	if (config.canvas_desktop_css)
		cJSON_AddStringToObject(json, "css", config.canvas_desktop_css);
	else
		cJSON_AddNullToObject(json, "css");
	if (config.canvas_desktop_icon_theme)
		cJSON_AddStringToObject(json, "icon_theme",
								config.canvas_desktop_icon_theme);
	else
		cJSON_AddNullToObject(json, "icon_theme");
	cJSON_AddBoolToObject(json, "style_file", !script_live());
	return json;
}

// a drag of icons: the compositor shifts them by how far the pointer went,
// at each motion before the frame, the way it moves windows. the client says
// which icons (canvas_desktop_carry, by the id in their namespace) and sets
// their margins once, at the end. until an icon commits that, it keeps the
// shift, or it would jump back for a frame
static struct {
	bool active, ending;
	bool from_client; // its surface got the press, it can start a file drag
	bool want_press;  // a bind's drag left, the client may ask for the press
	uint32_t button;  // the one that is dragging
	double x0, y0, dx, dy; // canvas units
	uint32_t *ids;
	int n;
	const void **done; // surfaces that committed after the end, never read
	int ndone;
} carry;

static void pointer_canvas(double *x, double *y) {
	Monitor *m = monitor_at_point(server.cursor->x, server.cursor->y);
	double z = m && m->zoom > 0.0 ? m->zoom : 1.0;
	*x = m ? (server.cursor->x - m->m.x) / z + m->cam_x : server.cursor->x;
	*y = m ? (server.cursor->y - m->m.y) / z + m->cam_y : server.cursor->y;
}

static void place_carried(void) {
	Monitor *m;
	wl_list_for_each(m, &server.monitors, link) canvas_desktop_place_all(m);
}

bool canvas_desktop_carry_offset(uint32_t id, const void *surface, double *dx,
								 double *dy) {
	if (!id || !(carry.active || carry.ending))
		return false;
	bool in = false;
	for (int i = 0; i < carry.n && !in; i++)
		in = carry.ids[i] == id;
	for (int i = 0; in && carry.ending && i < carry.ndone; i++)
		if (carry.done[i] == surface)
			return false;
	if (in)
		*dx = carry.dx, *dy = carry.dy;
	return in;
}

void canvas_desktop_carry_committed(const void *surface) {
	if (!carry.ending)
		return;
	const void **grown =
		realloc(carry.done, (carry.ndone + 1) * sizeof(*carry.done));
	if (!grown)
		return;
	carry.done = grown;
	carry.done[carry.ndone++] = surface;
}

static void carry_ids(const char *p);

// a mouse drag of icons: a grab that hands the client the pointer at each
// motion, before the frame, so the icons can keep up with it
int32_t canvas_desktop_drag(const Arg *arg) {
	if (server.cursor_mode != CurPressed)
		return 0;
	free(carry.ids), free(carry.done);
	memset(&carry, 0, sizeof(carry));
	carry.active = true;
	carry.from_client = arg && arg->v;
	carry.button = canvas_grab_button();
	// from the press point, given by a client that waited for a drag
	// threshold first, so the icon stays under the point that grabbed it
	double px, py;
	pointer_canvas(&px, &py);
	if (arg && arg->i)
		carry.x0 = arg->f, carry.y0 = arg->f2;
	else
		carry.x0 = px, carry.y0 = py;
	// past a drag threshold the pointer is away from the origin already: the
	// icons start there, not one motion later
	carry.dx = px - carry.x0, carry.dy = py - carry.y0;
	cJSON *json = event_new("drag_begin");
	cJSON_AddNumberToObject(json, "origin_x", carry.x0);
	cJSON_AddNumberToObject(json, "origin_y", carry.y0);
	ipc_desktop_event(json);
	server.cursor_mode = CurDesktopDrag;
	// a client that knows its icons names them here, so they move from the
	// first frame and not one round trip later
	if (arg && arg->v)
		carry_ids(arg->v);
	return 0;
}

// the drag carries these icons: their ids, separated by spaces or commas
static void carry_ids(const char *p) {
	while (p && *p) {
		char *end;
		unsigned long id = strtoul(p, &end, 10);
		if (end == p) {
			p++;
			continue;
		}
		uint32_t *grown =
			realloc(carry.ids, (carry.n + 1) * sizeof(*carry.ids));
		if (!grown)
			break;
		carry.ids = grown;
		carry.ids[carry.n++] = (uint32_t)id;
		p = end;
	}
	place_carried();
	canvas_desktop_group_begin();
}

int32_t canvas_desktop_carry(const Arg *arg) {
	if (carry.active && arg->v)
		carry_ids(arg->v);
	return 0;
}

// a pointer event: the frame hook places the icons with the latest shift, once
// a frame however many events came, so ask for a frame and nothing more
void canvas_desktop_drag_motion(void) {
	double x, y;
	pointer_canvas(&x, &y);
	carry.dx = x - carry.x0, carry.dy = y - carry.y0;
	if (!carry.n)
		return;
	Monitor *m;
	wl_list_for_each(m, &server.monitors, link) if (m->wlr_output->enabled)
		wlr_output_schedule_frame(m->wlr_output);
}

// the pointer reached a window: the icons go back, and the client starts a
// wayland drag of the files, with the button still held. that needs the serial
// of a press its surface got. a bind took the press, so the client asks for it
// (canvas_desktop_press) once it is ready to start the drag from it
bool canvas_desktop_drag_out(void) {
	if (server.cursor_mode != CurDesktopDrag || !carry.n)
		return false;
	canvas_desktop_group_end();
	carry.active = carry.ending = false;
	place_carried();
	carry.want_press = !carry.from_client;
	// the pointer focus stays on the icon, wlroots wants it there for the drag
	server.cursor_mode = CurPressed;
	cJSON *json = event_new("drag_out");
	cJSON_AddBoolToObject(json, "press", carry.want_press);
	ipc_desktop_event(json);
	return true;
}

int32_t canvas_desktop_press(const Arg *arg) {
	(void)arg;
	// not after the release: the client would hold a button that is up
	if (!carry.want_press || server.cursor_mode != CurPressed ||
		canvas_grab_button() != carry.button)
		return 0;
	carry.want_press = false;
	struct timespec now;
	clock_gettime(CLOCK_MONOTONIC, &now);
	mango_seat_pointer_notify_button(
		server.seat, now.tv_sec * 1000 + now.tv_nsec / 1000000, carry.button,
		WL_POINTER_BUTTON_STATE_PRESSED);
	return 0;
}

bool canvas_desktop_drag_release(void) {
	if (server.cursor_mode != CurDesktopDrag)
		return false;
	canvas_desktop_drag_motion();
	canvas_desktop_group_end(); // the icons themselves again, shifted
	place_carried();			// the final shift, without waiting for a frame
	carry.active = false;
	carry.ending = carry.n > 0; // until each icon commits its new margins
	ipc_desktop_event(event_new("drag_end"));
	server.cursor_mode = CurNormal;
	return true;
}
