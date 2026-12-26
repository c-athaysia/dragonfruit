#ifndef __LAYOUT_CANVAS_H__
#define __LAYOUT_CANVAS_H__ 1

#include "mango/common/types.h"
#include "mango/layout/canvas_pack.h"
#include <stdbool.h>
#include <stdint.h>

// the canvas layout, windows sit at fixed spots on an infinite 2d plane instead
// of being packed into the monitor each monitor has a camera
// (Monitor.cam_x/cam_y) saying which canvas point is at its top left so
// layout_x = m->m.x + (canvas_x - cam_x)
// Monitor.zoom scales it all down from there and never goes past 1.0

// layout entry point
void canvas(Monitor *m);

// is this monitors current tag on the canvas layout
bool canvas_active(Monitor *m);

// size a new window gets, c is NULL for the usual size with no window_rule
void canvas_spawn_size(Client *c, Monitor *m, double *w, double *h);

// gives a client its first canvas spot, centred in the viewport
void canvas_seed_client(Client *c, Monitor *m);

// writes a layout space box back to the clients canvas coordinates
// call it after any move or resize by hand so the result survives re-arranges
// takes the box as an argument because resize() goes through the animation path
// and c->geom isnt always what was just applied
void canvas_commit_box(Client *c, struct wlr_box layout_geom);

// snaps a layout space box to neighbouring window edges
// give it the box that goes to resize() not just the stored canvas position
void canvas_snap_layout(Client *c, struct wlr_box *box);
void canvas_drop_preview(Client *c);
// snaps the dragged edges, held_only just where a move couldnt fit the window
bool canvas_resize_snap_apply(Client *c, bool held_only);
void canvas_drop_preview_hide(void);
int canvas_cluster(Monitor *m, Client *exclude, Client **ids, pack_rect *r);
void canvas_note_focus(Client *c);
int canvas_cluster_labels(Monitor *m, const pack_rect *r, int n, int *label);
double canvas_cluster_reach(Monitor *m);
bool canvas_select_begin(double x, double y);
// which windows canvas_move_window and canvas_resize_window act on
enum {
	CANVAS_TARGET_AUTO, // the selection, else the focused window
	CANVAS_TARGET_FOCUSED,
	CANVAS_TARGET_SELECTED,
};
// what canvas_select_window does to the window
enum {
	CANVAS_MARK_TOGGLE,
	CANVAS_MARK_ADD,
	CANVAS_MARK_REMOVE,
	CANVAS_MARK_ONLY,
	CANVAS_MARK_NONE, // clears the whole selection
};
int32_t canvas_move_window(const Arg *arg);
int32_t canvas_pan_window(const Arg *arg);
int32_t canvas_resize_window(const Arg *arg);
// canvas_resize_edge's sides, canvas_resize_drag's modes
enum { CANVAS_SIDE_LEFT, CANVAS_SIDE_RIGHT, CANVAS_SIDE_UP, CANVAS_SIDE_DOWN };
enum canvas_resize_mode {
	CANVAS_RESIZE_FREE,
	CANVAS_RESIZE_HORIZONTAL,
	CANVAS_RESIZE_VERTICAL,
	CANVAS_RESIZE_ASPECT,
};
int32_t canvas_resize_edge(const Arg *arg);
int32_t canvas_resize_aspect(const Arg *arg);
int32_t canvas_resize_drag(const Arg *arg);
// the mode of the resize grab starting now (canvas_resize_drag, a swipe bind
// to it), taken once; and the edges that mode may move
void canvas_resize_set_next_mode(int mode);
int canvas_resize_take_mode(void);
uint32_t canvas_resize_mode_edges(int mode);
// a resize drag of a canvas window, in canvas units so a camera move during
// it keeps the fixed edges on the canvas (pointer.c, CurResize)
bool canvas_resize_begin(Client *c, double x, double y, uint32_t edge,
						 int mode);
bool canvas_resize_active(void);
void canvas_resize_motion(Client *c, double x, double y);
void canvas_resize_end(void);
int32_t canvas_select_window(const Arg *arg);
// canvas_select dispatch, the selectbox on any mousebind
int32_t canvas_select(const Arg *arg);
// is the pointer where a canvas_bind_on restricted bind wants it
bool canvas_bind_on_matches(uint8_t on);
bool canvas_dragspawn_active(void);
uint8_t canvas_bind_state_at(int place);
void canvas_select_motion(double x, double y);
void canvas_select_end(void);
void canvas_select_clear(void);
void canvas_select_press(bool on_empty_canvas, double x, double y);
void canvas_select_release(double x, double y);
void canvas_group_follow(Client *c, double dx, double dy, bool glide);
void canvas_window_drag_sample(Client *c);
bool canvas_window_fling_begin(Client *c);
bool canvas_window_coasting(Client *c);
// the other selected windows follow c to its new tags and by dx dy
void canvas_group_retag(Client *c, uint32_t old_tags, double dx, double dy);

// pans the camera by a canvas space delta
void canvas_pan(Monitor *m, double dx, double dy);

// upstream's overview input barrier, on the canvas overview and the
// workspace overview: clients get no pointer input while one is open or
// while an overview is being set up (overview_input_blocked)
bool mango_overview_blocks_client_input_on(const Monitor *m);
void mango_overview_input_barrier_begin(Monitor *m);
void mango_overview_input_barrier_end(Monitor *m);

// dispatch actions you can bind in config
int32_t canvas_pan_action(const Arg *arg);
int32_t canvas_center_window(const Arg *arg);
int32_t canvas_reset_camera(const Arg *arg);
int32_t canvas_drag(const Arg *arg);
// drag a box and the command opens its window there
int32_t canvas_dragspawn(const Arg *arg);
// pointer hooks for it, press and release return true when they took the event
bool canvas_dragspawn_press(uint32_t button);
void canvas_dragspawn_motion(double x, double y);
bool canvas_dragspawn_release(void);
bool canvas_dragspawn_waits_for(uint32_t button);
int32_t canvas_dragspawn_box(const Arg *arg);
int32_t canvas_dragspawn_cancel(const Arg *arg);
// cancel keys and canvas_cancel (the end of canvas.c)
int32_t canvas_cancel(const Arg *arg);
bool canvas_cancel_key(uint32_t mods, uint32_t sym, uint32_t keycode);
bool canvas_cancel_take_release(uint32_t button);
void canvas_select_save(void);
void canvas_select_restore(void);
void canvas_grab_save(Client *gc);
double canvas_client_input_scale(Client *c);
const char *canvas_dragspawn_cursor(void);
const char *canvas_dragspawn_state(void);
void canvas_dragspawn_forget(Client *c);
// pointer hooks for every canvas grab (select band, pan, dragspawn box)
// the press one runs before each press, the release one is true for a release
// that belongs to no grab and is eaten
void canvas_grab_press(uint32_t button);
// the button of the last press
uint32_t canvas_grab_button(void);
bool canvas_grab_release_other(uint32_t button);

// pan by hand, driven from pointer_process_motion
// anchors stay double and re-entry is guarded, see canvas.c
void canvas_pan_begin(double cx, double cy);
void canvas_pan_motion(double cx, double cy);
void canvas_pan_end(void);
// true while a swipe holds the plane
void canvas_gesture_pan(bool held);
// canvas_pan_window,0,0 on a swipe: the window follows the fingers
bool canvas_window_swipe_begin(const Arg *arg);
void canvas_window_swipe_motion(double dx, double dy);
void canvas_window_swipe_end(void);
// one pinch step, zoom by factor and pan by dx dy screen pixels
void canvas_pinch(Monitor *m, double factor, double dx, double dy);
int32_t canvas_pinch_zoom(const Arg *arg);
bool canvas_camera_moving(Monitor *m);
// on the canvas and not floating, drawn at its canvas_geom
bool canvas_on_plane(Client *c);

// moves the camera one frame, true while its still moving
// so the frame handler keeps going and stops when it settles
bool canvas_camera_tick(Monitor *m);

// true while the camera drives the layout, windows follow it rigidly with no
// per window animation
bool canvas_camera_is_rigid(void);

// true when this monitors zoom isnt 1.0
bool canvas_zoomed(Monitor *m);

// canvas_zoom,<relative>,<percent> - phase 3b spike, no animation
int32_t canvas_zoom_action(const Arg *arg);
int32_t canvas_zoom_in(const Arg *arg);
int32_t canvas_zoom_out(const Arg *arg);

// retiles every visible window into a grid around the viewport centre, each
// window keeps its size
int32_t canvas_cascade(const Arg *arg);

// overview, toggles a view where distances are squashed logarithmically and
// frames it canvas_geom isnt touched so leaving restores the real layout
int32_t canvas_overview(const Arg *arg);
void canvas_overview_point(Monitor *m, double x, double y, double *outx,
						   double *outy);
void canvas_overview_layout(Monitor *m);

// leaves overview and goes to one window
void canvas_overview_pick(Client *c);
void canvas_tag_camera_sync(Monitor *m);
bool canvas_bg_camera(Monitor *m, double *cam_x, double *cam_y, double *zoom);
void canvas_wsov_begin(Monitor *m);
void canvas_wsov_frame(Monitor *m);
void canvas_wsov_end(Monitor *m);
bool canvas_snap_on_tags(Client *c, uint32_t tags, double z, double *nx,
						 double *ny);
void canvas_wsov_drop_show(size_t i, struct wlr_scene_tree *parent,
						   struct wlr_box b, double z);
void canvas_drops_hide_from(size_t i);
bool canvas_in_group(Client *c, Client *o);
int32_t canvas_preview_bw(Client *c, double z);
struct wlr_box canvas_preview_box(Client *c, double ov_x, double ov_y,
								  double cam_x, double cam_y, double z,
								  double e);
void canvas_tag_camera(Monitor *m, uint32_t t, double *cx, double *cy,
					   double *zoom);
void canvas_cam_at(Monitor *m, double cx, double cy, double zoom, double *cam_x,
				   double *cam_y);
void canvas_tag_camera_focus(Monitor *m, uint32_t t, Client *c);
void canvas_client_tags_changed(Client *c, uint32_t old_tags);

// canvas_overview with jump letters on the windows
int32_t canvas_jump(const Arg *arg);

// eases the camera to a canvas point at the current zoom
void canvas_fly_to(Monitor *m, double cx, double cy, bool animate_layout);

// focuses the nearest window in a direction, canvas_focus_dir,<dx>,<dy>
int32_t canvas_focus_dir(const Arg *arg);

// pans to a window the pointer just focused when canvas_follow_focus is on
void canvas_follow_focus(Client *c);

// border width a canvas client should have at this monitors zoom
// one place for it, layout and resize_apply() both use it
// canvas point at the centre of the usable area (monitor minus bars)
void canvas_view_centre(Monitor *m, double *cx, double *cy);
// usable area as a canvas space rect
void canvas_viewport(Monitor *m, double *x, double *y, double *w, double *h);

uint32_t canvas_border_width(Monitor *m);
uint32_t canvas_client_border_width(Client *c);
// border a client is drawn with, the one above or 0 if borderless
uint32_t canvas_frame_bw(Client *c);

// corner radius for a canvas client, scaled by the camera
uint32_t canvas_corner_radius(Monitor *m);

// scales a wayland clients surfaces to the zoom instead of cropping them
// has to be redone every frame because a surface commit resets dest_size
void canvas_apply_zoom_scale(Client *c);

// clears a held pan direction, called from the keyboard handler on release
// pan keys push for as long as theyre held
void canvas_pan_key_released(uint32_t keycode);

void begin_jump_mode(Monitor *m);
void finish_jump_mode(Monitor *m);
#endif
