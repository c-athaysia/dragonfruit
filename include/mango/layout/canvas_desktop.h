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

#ifdef DRAGONFRUIT_CANVAS_DESKTOP

// arrange_layer(): configure and place a desktop surface, true if it was one
bool canvas_desktop_arrange(LayerSurface *l);
// handle_layer_surface_commit() after the initial commit: true if it handled
// a desktop surface, the caller returns
bool canvas_desktop_commit(LayerSurface *l);
// canvas(): every desktop surface of the monitor through its camera
void canvas_desktop_place_all(Monitor *m);
// each output frame: a commit resets the buffer's dest_size, put the zoom back
void canvas_desktop_frame(LayerSurface *l);
// pointer focus: surface local coordinates are divided by this
double canvas_desktop_input_scale(struct wlr_surface *surface);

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
static inline void canvas_desktop_frame(LayerSurface *l) { (void)l; }
static inline double canvas_desktop_input_scale(struct wlr_surface *surface) {
	(void)surface;
	return 1.0;
}

#endif
#endif
