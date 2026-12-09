#ifndef __LAYOUT_CANVAS_DESKTOP_H__
#define __LAYOUT_CANVAS_DESKTOP_H__ 1

#include "mango/common/types.h"
#include <stdbool.h>

// desktop icons on the canvas (meson -Dcanvas_desktop=true)
// a bottom layer surface in the dragonfruit-desktop namespace is placed on the
// plane like a window: its left and top margins are its canvas position, the
// camera moves and zooms it in the same frame as the windows
// dragonfruit-desktop maps one such surface per icon
#define CANVAS_DESKTOP_NAMESPACE "dragonfruit-desktop"
// an icon is CANVAS_DESKTOP_NAMESPACE or CANVAS_DESKTOP_NAMESPACE":<id>"

// binds for the icons, forwarded to the client (canvas_desktop_binds.c)
#include "mango/dispatch/bind.h"
#include <cjson/cJSON.h>
#define CANVAS_DESKTOP_SELECT_MODES 6
extern const char *const canvas_desktop_select_modes[];
int32_t canvas_desktop_select(const Arg *arg);
int32_t canvas_desktop_move(const Arg *arg);
int32_t canvas_desktop_open(const Arg *arg);
int32_t canvas_desktop_spawn(const Arg *arg);
int32_t canvas_desktop_drag(const Arg *arg);
int32_t canvas_desktop_carry(const Arg *arg);
int32_t canvas_desktop_press(const Arg *arg);
int32_t canvas_desktop_selected(const Arg *arg);
// canvas_desktop_select_unfocus: icons are selected, no window gets focus back
bool canvas_desktop_holds_focus(void);
void canvas_desktop_drag_motion(void);
// a drag moves its icons here, the client sets their margins only at the end:
// how far to shift the icon with this id and surface, false for none
bool canvas_desktop_carry_offset(uint32_t id, const void *surface, double *dx,
								 double *dy);
// that surface committed: after a drag its own margins have the move now
void canvas_desktop_carry_committed(const void *surface);
// the canvas_desktop_* settings as a watch desktop line
cJSON *canvas_desktop_config_json(void);
// the drag is over a window: true if it became a file drag in the client
bool canvas_desktop_drag_out(void);
// true if it ended a desktop drag
bool canvas_desktop_drag_release(void);

#ifdef DRAGONFRUIT_CANVAS_DESKTOP

// arrange_layer(): configure and place a desktop surface, true if it was one
bool canvas_desktop_arrange(LayerSurface *l);
// handle_layer_surface_commit() after the initial commit: true if it handled
// a desktop surface, the caller returns
bool canvas_desktop_commit(LayerSurface *l);
// canvas(): every desktop surface of the monitor through its camera
void canvas_desktop_place_all(Monitor *m);
// each output frame: a commit resets the buffer's dest_size, put the zoom back
bool canvas_desktop_frame(LayerSurface *l); // true: it animates
// pointer focus: surface local coordinates are divided by this
double canvas_desktop_input_scale(struct wlr_surface *surface);
// canvas_bind_on=desktop: is this layer surface an icon
bool canvas_desktop_is_icon(LayerSurface *l);
// a drag's carried icons on screen drawn as one buffer per monitor, one quad
// to draw a frame however many there are: made when the icons are named,
// gone at the release
void canvas_desktop_group_begin(void);
void canvas_desktop_group_end(void);

#else

static inline bool canvas_desktop_arrange(LayerSurface *l) {
	(void)l;
	return false;
}
static inline bool canvas_desktop_commit(LayerSurface *l) {
	(void)l;
	return false;
}
static inline void canvas_desktop_place_all(Monitor *m) { (void)m; }
static inline bool canvas_desktop_frame(LayerSurface *l) {
	(void)l;
	return false;
}
static inline double canvas_desktop_input_scale(struct wlr_surface *surface) {
	(void)surface;
	return 1.0;
}
static inline bool canvas_desktop_is_icon(LayerSurface *l) {
	(void)l;
	return false;
}
static inline void canvas_desktop_group_begin(void) {}
static inline void canvas_desktop_group_end(void) {}

#endif
#endif
