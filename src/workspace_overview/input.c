#include "mango/manage/drag_drop.h"
#include "mango/workspace_overview/workspace_overview_internal.h"

static bool wsov_handle_key_impl(uint32_t sym) {
	if (!workspace_overview_is_active_on(wsov.mon))
		return false;

	switch (sym) {
	/* Escape is the cancel key (canvas_cancel_key), which runs before this */
	case XKB_KEY_Return:
	case XKB_KEY_KP_Enter:
		if (!wsov.closing)
			wsov_close(wsov.target_tag, NULL);
		return true;
	case XKB_KEY_Left:
	case XKB_KEY_h:
		if (!wsov.closing)
			wsov_select_direction(-1, 0);
		return true;
	case XKB_KEY_Right:
	case XKB_KEY_l:
		if (!wsov.closing)
			wsov_select_direction(1, 0);
		return true;
	case XKB_KEY_Up:
	case XKB_KEY_k:
		if (!wsov.closing)
			wsov_select_direction(0, -1);
		return true;
	case XKB_KEY_Down:
	case XKB_KEY_j:
		if (!wsov.closing)
			wsov_select_direction(0, 1);
		return true;
	default:
		return false;
	}
}

bool workspace_overview_handle_key(uint32_t sym) {
	Monitor *m = server.selected_monitor;
	/* A bind in key_mode=workspace_overview replaces the built-in keys. */
	if (!workspace_overview_is_active_on(m) ||
		input_modal_has_binds(MODAL_BIND_KEY))
		return false;
	struct wsov_state *previous = wsov_enter_state(m);
	bool handled = wsov_handle_key_impl(sym);
	wsov_leave_state(previous);
	return handled;
}

static bool wsov_cell_uses_scroller(const struct wsov_cell *cell) {
	if (!cell || !wsov.mon || !wsov.mon->pertag)
		return false;
	const Layout *layout = wsov.mon->pertag->ltidxs[cell->tag];
	return layout &&
		   (layout->id == SCROLLER || layout->id == VERTICAL_SCROLLER);
}

static bool wsov_item_scroller_overflow(const struct wsov_cell *cell,
										const struct wsov_item *item) {
	if (!cell || !item || !item->client || item->is_snapshot ||
		wsov.layout != WORKSPACE_OVERVIEW_SCROLL ||
		!wsov_cell_uses_scroller(cell) || !ISSCROLLTILED(item->client))
		return false;

	struct wlr_box item_box = wsov_item_display_box(cell, item);
	struct wlr_box workspace = wsov_cell_layout_box(cell);
	if (wsov_scrolls_horizontally())
		workspace.x -= (int)lround(wsov.scroll_offset);
	else if (wsov_scrolls_vertically())
		workspace.y -= (int)lround(wsov.scroll_offset);
	return item_box.x < workspace.x || item_box.y < workspace.y ||
		   item_box.x + item_box.width > workspace.x + workspace.width ||
		   item_box.y + item_box.height > workspace.y + workspace.height;
}

void wsov_sloppy_focus_at(double x, double y) {
	if (!config.sloppyfocus || wsov.pressed || wsov.closing || !wsov.mon)
		return;

	struct wsov_cell *cell = wsov_hit_cell_at(x, y);
	struct wsov_item *item = wsov_item_at(cell, x, y);
	if (!item || item->is_snapshot || !wsov_client_eligible(item->client))
		return;

	Client *focus = item->client;
	Client *previous = wsov.mon->sel;
	bool scroller_overflow = wsov_item_scroller_overflow(cell, item);

	/*
	 * Mirror the regular scroller's edge focus lock inside workspace cells.
	 * Once an overflowing scroller client has focus, moving through other
	 * overflowing clients must not retarget focus. Returning to a contained
	 * client releases the lock so the next edge crossing can focus again.
	 */
	if (!scroller_overflow)
		wsov.scroller_focus_lock = false;
	if (wsov.scroller_focus_lock && scroller_overflow)
		return;

	/*
	 * edge_scroller_pointer_focus controls whether an edge scroller client
	 * can receive focus. The regular mode's speed threshold is intentionally
	 * not part of the workspace overview lock.
	 */
	bool allow_focus = !scroller_overflow || config.edge_scroller_pointer_focus;
	if (allow_focus && !(focus == previous && focus->isfocusing)) {
		client_focus(focus, 0);
		wsov_render_selection_clients(previous, focus);
		wsov_update_styles();
		wlr_output_schedule_frame(wsov.mon->wlr_output);
	}
	if (scroller_overflow && focus == wsov.mon->sel)
		wsov.scroller_focus_lock = true;
}

/* The canvas selectbox over one workspace preview. */
static void wsov_redraw_selection(struct wsov_cell *cell) {
	wsov_render_cell(cell, wsov_output_scale());
	wsov_layout_live_projection();
	wlr_output_schedule_frame(wsov.mon->wlr_output);
}

static void wsov_selectbox_motion(double x, double y) {
	struct wsov_cell *cell = wsov_cell_for_tag(wsov.source_tag);
	if (!cell)
		return;
	if (fabs(x - wsov.drag_start_x) >= 2 || fabs(y - wsov.drag_start_y) >= 2)
		wsov.moved = true;
	if (!wsov.moved)
		return;
	struct wlr_box band = {
		.x = (int)lround(fmin(x, wsov.drag_start_x)) - wsov.mon->m.x,
		.y = (int)lround(fmin(y, wsov.drag_start_y)) - wsov.mon->m.y,
		.width = (int)lround(fabs(x - wsov.drag_start_x)),
		.height = (int)lround(fabs(y - wsov.drag_start_y)),
	};
	struct wlr_box global = band;
	global.x += wsov.mon->m.x;
	global.y += wsov.mon->m.y;
	if (band.width >= 2 && band.height >= 2)
		canvas_wsov_drop_show(0, server.layers[LyrSpecialOverlay], global,
							  cell->canvas_zoom);

	bool changed = false;
	for (int i = 0; i < cell->item_count; i++) {
		struct wsov_item *item = &cell->items[i];
		Client *c = item->client;
		if (item->is_snapshot || !c || !ISFAKETILED(c) || !c->canvas_placed)
			continue;
		struct wlr_box b = wsov_item_display_box(cell, item), common;
		bool hit = config.canvas_select_mode == CANVAS_SELECT_CONTAIN
					   ? b.x >= band.x && b.y >= band.y &&
							 b.x + b.width <= band.x + band.width &&
							 b.y + b.height <= band.y + band.height
					   : wlr_box_intersection(&common, &b, &band);
		if (hit != c->canvas_selected) {
			c->canvas_selected = hit;
			client_update_border_color(c);
			changed = true;
		}
	}
	if (changed)
		wsov_redraw_selection(cell);
}

static void wsov_selectbox_end(void) {
	canvas_drop_preview_hide();
	wsov.selecting = false;
	wsov.pressed = false;
	/* A click without a drag clears the selection, as on the canvas. */
	if (!wsov.moved) {
		canvas_select_clear();
		for (int i = 0; i < wsov.cell_count; i++)
			wsov_redraw_selection(&wsov.cells[i]);
	}
	wsov.moved = false;
}

static bool wsov_selectbox_start(uint32_t button) {
	struct wsov_cell *cell =
		wsov_hit_cell_at(server.cursor->x, server.cursor->y);
	if (!cell)
		return false;
	canvas_select_save();
	wsov.selecting = true;
	wsov.pressed = true;
	wsov.moved = false;
	wsov.has_drag_client = false;
	wsov.drag_client = NULL;
	wsov.press_button = button;
	wsov.source_tag = cell->tag;
	wsov.drag_start_x = (int)lround(server.cursor->x);
	wsov.drag_start_y = (int)lround(server.cursor->y);
	return true;
}

static void wsov_handle_motion_impl(double x, double y) {
	if (!workspace_overview_is_active_on(wsov.mon) || wsov.closing)
		return;

	if (wsov.selecting && wsov.pressed) {
		wsov_selectbox_motion(x, y);
		return;
	}

	if (wsov_set_target_from_point(x, y)) {
		wsov_refresh_target_selection();
	}
	wsov_sloppy_focus_at(x, y);

	if (!wsov.pressed)
		return;
	client_drag_motion_wsov(x, y);
}

/* Scales and places the drag image under the pointer. */
void wsov_drag_follow(double x, double y) {
	wsov_drag_rescale(x, y);
	if (wsov.has_drag_client && wsov.drag_tree) {
		wsov.drag_preview_x = (int)lround(x - wsov.mon->m.x) - wsov.drag_grab_x;
		wsov.drag_preview_y = (int)lround(y - wsov.mon->m.y) - wsov.drag_grab_y;
		wsov_layout_live_projection();
	}
}

/* Close the window whose preview is under the pointer. */
static void wsov_kill_at_pointer(void) {
	struct wsov_cell *cell =
		wsov_hit_cell_at(server.cursor->x, server.cursor->y);
	struct wsov_item *item =
		wsov_item_at(cell, server.cursor->x, server.cursor->y);

	if (item && !item->is_snapshot && item->client)
		pending_kill_client(item->client);
}

/* Press on the workspace under the pointer: a release without motion
 * switches to it, a drag moves the window preview under the pointer. */
static void wsov_begin_press(uint32_t button,
							 WorkspaceOverviewDropMode drop_mode) {
	struct wsov_cell *cell =
		wsov_hit_cell_at(server.cursor->x, server.cursor->y);
	struct wsov_item *item =
		wsov_item_at(cell, server.cursor->x, server.cursor->y);

	wsov.selecting = false;
	wsov.press_button = button;
	wsov.drop_mode = drop_mode;
	wsov_hide_drop_indicator();
	wsov.pressed = true;
	wsov.moved = false;
	wsov.drag_scroll_direction = 0;
	wsov.drag_scroll_frame_valid = false;
	wsov.drag_start_x = (int)lround(server.cursor->x);
	wsov.drag_start_y = (int)lround(server.cursor->y);
	wsov.source_tag = cell ? cell->tag : 0;
	wsov.target_tag = cell ? cell->tag : 0;
	wsov.drag_return_tag = wsov.target_tag;

	Client *drag_client = item ? item->client : NULL;
	bool has_drag_client = item != NULL;

	/* The refresh can rebuild the cells, so look the item up again. */
	wsov_refresh_target_selection();
	if (!wsov_current || !workspace_overview_is_active_on(wsov.mon) ||
		wsov.closing)
		return;

	cell = wsov_cell_for_tag(wsov.source_tag);
	item = wsov_cell_item_for_client(cell, drag_client);

	wsov.has_drag_client = has_drag_client;
	wsov.drag_client = drag_client;
	if (item) {
		struct wlr_box item_box = wsov_item_display_box(cell, item);
		wsov.drag_grab_x =
			(int)lround(server.cursor->x - wsov.mon->m.x - item_box.x);
		wsov.drag_grab_y =
			(int)lround(server.cursor->y - wsov.mon->m.y - item_box.y);
	}
	wsov_update_styles();
}

void workspace_overview_handle_motion(double x, double y) {
	struct wsov_state *state = wsov_pointer_state(x, y);
	if (!state)
		return;
	struct wsov_state *previous = wsov_current;
	wsov_current = state;
	wsov_handle_motion_impl(x, y);
	wsov_leave_state(previous);
}

static bool
wsov_handle_button_impl(const struct wlr_pointer_button_event *event) {
	if (!workspace_overview_is_active_on(wsov.mon))
		return false;
	if (wsov.closing) {
		if (event->state == WL_POINTER_BUTTON_STATE_RELEASED)
			server.cursor_mode = CurNormal;
		return true;
	}

	if (event->state == WL_POINTER_BUTTON_STATE_PRESSED) {
		server.cursor_mode = CurPressed;
		/* A press started by a key ends on the next release. */
		if (wsov.pressed && !wsov.press_button)
			return true;

		/* Binds in key_mode=workspace_overview run first. Any mousebind
		 * there replaces the built-in buttons. */
		wsov.event_button = event->button;
		bool ran = pointer_run_mousebinds(event->button, true);
		if (wsov_current)
			wsov.event_button = 0;
		if (ran || input_modal_has_binds(MODAL_BIND_MOUSE))
			return true;

		/* The canvas selectbox bind draws it here too. */
		struct wsov_cell *cell =
			wsov_hit_cell_at(server.cursor->x, server.cursor->y);
		if (pointer_selectbox_bound(
				event->button,
				wsov_item_at(cell, server.cursor->x, server.cursor->y)) &&
			wsov_selectbox_start(event->button))
			return true;

		if (event->button == BTN_RIGHT)
			wsov_kill_at_pointer();
		else if (event->button == BTN_LEFT)
			wsov_begin_press(BTN_LEFT, WORKSPACE_OVERVIEW_DROP_AUTO);
		return true;
	}

	if (event->state == WL_POINTER_BUTTON_STATE_RELEASED) {
		if (wsov.selecting && wsov.pressed) {
			if (event->button == wsov.press_button)
				wsov_selectbox_end();
			server.cursor_mode = CurNormal;
			return true;
		}

		bool ends_press =
			wsov.pressed
				? !wsov.press_button || event->button == wsov.press_button
				: event->button == BTN_LEFT &&
					  !input_modal_has_binds(MODAL_BIND_MOUSE);

		if (!ends_press) {
			server.cursor_mode = CurNormal;
			return true;
		}
		if (wsov.moved && wsov.has_drag_client) {
			wsov_finish_drop(server.cursor->x, server.cursor->y);
		} else {
			struct wsov_cell *cell =
				wsov_hit_cell_at(server.cursor->x, server.cursor->y);
			uint32_t tag = cell ? cell->tag : wsov.source_tag;
			struct wsov_item *item =
				wsov_item_at(cell, server.cursor->x, server.cursor->y);
			Client *focus = item ? item->client : NULL;
			wsov_close(tag, focus);
		}
		server.cursor_mode = CurNormal;
		return true;
	}
	return true;
}

bool workspace_overview_handle_button(
	const struct wlr_pointer_button_event *event) {
	struct wsov_state *state =
		wsov_pointer_state(server.cursor->x, server.cursor->y);
	if (!state)
		return false;
	struct wsov_state *previous = wsov_current;
	wsov_current = state;
	bool handled = wsov_handle_button_impl(event);
	wsov_leave_state(previous);
	return handled;
}

static bool wsov_handle_axis_impl(const struct wlr_pointer_axis_event *event) {
	if (!workspace_overview_is_active_on(wsov.mon))
		return false;
	if (wsov.closing || !event)
		return true;
	/* An axisbind in key_mode=workspace_overview replaces the wheel. */
	if (wsov.layout != WORKSPACE_OVERVIEW_SCROLL ||
		input_modal_has_binds(MODAL_BIND_AXIS))
		return true;
	if (wsov.pressed && wsov.has_drag_client)
		return true;

	double notches = event->delta_discrete != 0 ? event->delta_discrete / 120.0
												: event->delta / 15.0;
	if (!isfinite(notches) || fabs(notches) < 0.001)
		return true;

	uint32_t now = event->time_msec;
	if (!now) {
		struct timespec ts;
		clock_gettime(CLOCK_MONOTONIC, &ts);
		now = (uint32_t)(ts.tv_sec * 1000ULL + ts.tv_nsec / 1000000ULL);
	}

	wsov_apply_scroll_wheel(notches, now);
	return true;
}

bool workspace_overview_handle_axis(
	const struct wlr_pointer_axis_event *event) {
	struct wsov_state *state =
		wsov_pointer_state(server.cursor->x, server.cursor->y);
	if (!state)
		return false;
	struct wsov_state *previous = wsov_current;
	wsov_current = state;
	bool handled = wsov_handle_axis_impl(event);
	wsov_leave_state(previous);
	return handled;
}

/* The overview a dispatcher acts on: the one the running event selected (a
 * mousebind runs inside the button handler), else the overview of
 * fallback. They do nothing while that overview is closed. */
static bool wsov_dispatch_enter(Monitor *fallback,
								struct wsov_state **previous) {
	*previous = wsov_current;
	if (!wsov_current || !workspace_overview_is_active_on(wsov_current->mon))
		wsov_enter_state(fallback);
	return wsov_current && workspace_overview_is_active_on(wsov.mon) &&
		   !wsov.closing;
}

static Monitor *wsov_pointer_monitor(void) {
	struct wsov_state *state =
		wsov_pointer_state(server.cursor->x, server.cursor->y);
	return state ? state->mon : server.selected_monitor;
}

int32_t workspace_overview_close(const Arg *arg) {
	struct wsov_state *previous;
	if (wsov_dispatch_enter(server.selected_monitor, &previous))
		wsov_close(wsov.target_tag, NULL);
	wsov_leave_state(previous);
	return 0;
}

int32_t workspace_overview_select(const Arg *arg) {
	struct wsov_state *previous;
	if (wsov_dispatch_enter(server.selected_monitor, &previous)) {
		if (arg->i == LEFT)
			wsov_select_direction(-1, 0);
		else if (arg->i == RIGHT)
			wsov_select_direction(1, 0);
		else if (arg->i == UP)
			wsov_select_direction(0, -1);
		else if (arg->i == DOWN)
			wsov_select_direction(0, 1);
	}
	wsov_leave_state(previous);
	return 0;
}

int32_t workspace_overview_kill(const Arg *arg) {
	struct wsov_state *previous;
	if (wsov_dispatch_enter(wsov_pointer_monitor(), &previous))
		wsov_kill_at_pointer();
	wsov_leave_state(previous);
	return 0;
}

/* canvas_select from a key_mode=workspace_overview mousebind. */
void workspace_overview_selectbox_begin(void) {
	struct wsov_state *previous;
	if (wsov_dispatch_enter(
			monitor_at_point(server.cursor->x, server.cursor->y), &previous) &&
		wsov.event_button)
		wsov_selectbox_start(wsov.event_button);
	wsov_leave_state(previous);
}

/* From a mousebind, the release of that button ends the press. */
int32_t workspace_overview_drag(const Arg *arg) {
	struct wsov_state *previous;
	if (wsov_dispatch_enter(wsov_pointer_monitor(), &previous))
		wsov_begin_press(wsov.event_button, arg->i);
	wsov_leave_state(previous);
	return 0;
}

bool workspace_overview_press_selects(void) {
	struct wsov_state *state = wsov_pressed_state();
	return state && state->selecting;
}

/* A cancel during a press: a select box puts the selection back, a window
 * drag drops nothing and the window stays on its tag. */
uint32_t workspace_overview_cancel_press(void) {
	struct wsov_state *state = wsov_pressed_state();
	if (!state)
		return 0;
	struct wsov_state *previous = wsov_enter_state(state->mon);
	uint32_t button = wsov.press_button;
	if (wsov.selecting) {
		canvas_drop_preview_hide();
		wsov.selecting = false;
		wsov.pressed = false;
		wsov.moved = false;
		canvas_select_restore();
		for (int i = 0; i < wsov.cell_count; i++)
			wsov_redraw_selection(&wsov.cells[i]);
	} else {
		wsov_cancel_drag();
	}
	server.cursor_mode = CurNormal;
	wsov_leave_state(previous);
	return button;
}

bool workspace_overview_cancel(Monitor *m) {
	if (!workspace_overview_is_active_on(m))
		return false;
	struct wsov_state *previous = wsov_enter_state(m);
	if (!wsov.closing) {
		uint32_t tag = wsov.open_tag && wsov_cell_for_tag(wsov.open_tag)
						   ? wsov.open_tag
						   : wsov.target_tag;
		wsov_close(tag, tag == wsov.open_tag ? wsov.open_focus : NULL);
	}
	wsov_leave_state(previous);
	return true;
}
