#include "mango/ipc/ipc.h"
#include "mango/common/log.h"
#include "mango/common/server.h"
#include "mango/common/util.h"
#include "mango/ext-protocol/ext-workspace.h"
#include "mango/input/device.h"
#include "mango/input/keyboard.h"
#include "mango/layout/canvas_desktop.h"
#include "mango/layout/layout.h"
#include "mango/manage/client.h"
#include "mango/manage/layer.h"
#include "mango/manage/monitor.h"
#include <errno.h>
#include <fcntl.h>
#include <libinput.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <wayland-server-core.h>
#include <wlr/backend/libinput.h>
#include <wlr/types/wlr_compositor.h>
#include <wlr/types/wlr_cursor.h>
#include <wlr/types/wlr_data_device.h>
#include <wlr/types/wlr_ext_foreign_toplevel_list_v1.h>
#include <wlr/types/wlr_input_device.h>
#include <wlr/types/wlr_keyboard.h>
#include <wlr/types/wlr_layer_shell_v1.h>

static struct wl_list ipc_watch_clients;
static int dnd_active; // drags running, kept by ipc_dnd_start and ipc_dnd_end
static int ipc_device_watch_count;

const char *ipc_device_type_str(struct wlr_input_device *dev) {
	if (!dev)
		return "unknown";

	struct libinput_device *ld = NULL;
	if (wlr_input_device_is_libinput(dev))
		ld = wlr_libinput_get_device_handle(dev);

	switch (dev->type) {
	case WLR_INPUT_DEVICE_KEYBOARD:
		return "keyboard";
	case WLR_INPUT_DEVICE_POINTER:
		return ld && libinput_device_config_tap_get_finger_count(ld) > 0
				   ? "trackpad"
				   : "pointer";
	case WLR_INPUT_DEVICE_TOUCH:
		return "touch";
	case WLR_INPUT_DEVICE_SWITCH:
		return "switch";
	case WLR_INPUT_DEVICE_TABLET:
		return "tablet";
	case WLR_INPUT_DEVICE_TABLET_PAD:
		return "pad";
	default:
		return "unknown";
	}
}

/* ---------- Utils ---------- */
Monitor *monitor_by_name(const char *name) {
	Monitor *m;
	wl_list_for_each(m, &server.monitors, link) {
		if (strcmp(m->wlr_output->name, name) == 0)
			return m;
	}
	return NULL;
}

Client *client_by_id(uint32_t id) {
	Client *c;
	wl_list_for_each(c, &server.clients, link) {
		if (c->id == id)
			return c;
	}
	return NULL;
}

static Client *client_by_id_all(uint32_t id) {
	Client *c;
	wl_list_for_each(c, &server.clients, link) {
		if (c->id == id)
			return c;
		if (!client_is_group_member(c))
			continue;
		for (Client *it = client_group_head(c); it; it = it->group_next)
			if (it->id == id)
				return it;
	}
	return NULL;
}

const char *ipc_get_layout_str(void) {
	struct wlr_keyboard *keyboard =
		server.last_active_keyboard
			? server.last_active_keyboard
			: (server.keyboard_group ? server.keyboard_group->keyboard : NULL);
	if (!keyboard || !keyboard->keymap || !keyboard->xkb_state)
		return "";
	xkb_layout_index_t current = xkb_state_serialize_layout(
		keyboard->xkb_state, XKB_STATE_LAYOUT_EFFECTIVE);
	static char layout[64];
	const char *name = xkb_keymap_layout_get_name(keyboard->keymap, current);
	snprintf(layout, sizeof(layout), "%s", name ? name : "");
	return layout;
}
cJSON *build_tags_json(Monitor *m) {
	cJSON *tags_array = cJSON_CreateArray();
	Client *c = NULL;

	uint32_t active_tagset = get_monitor_active_tagset(m);
	for (int tag = 1; tag <= config.tag_num; tag++) {
		int numclients = 0;
		bool is_active = false, is_urgent = false;
		uint32_t tag_bit = 1 << (tag - 1);
		if (tag_bit & active_tagset)
			is_active = true;
		wl_list_for_each(c, &server.clients, link) {
			if (c->mon != m)
				continue;
			if (!(c->tags & tag_bit & TAGMASK))
				continue;
			if (c->isurgent)
				is_urgent = true;
			numclients++;
		}
		cJSON *tag_obj = cJSON_CreateObject();
		cJSON_AddNumberToObject(tag_obj, "index", tag);
		cJSON_AddBoolToObject(tag_obj, "is_active", is_active);
		cJSON_AddBoolToObject(tag_obj, "is_urgent", is_urgent);
		cJSON_AddStringToObject(tag_obj, "layout",
								m->pertag->ltidxs[tag]->symbol);
		cJSON_AddNumberToObject(tag_obj, "client_count", numclients);
		cJSON_AddItemToArray(tags_array, tag_obj);
	}
	return tags_array;
}

cJSON *monitor_active_client(Monitor *m) {
	cJSON *obj = cJSON_CreateObject();
	if (!m->sel) {
		cJSON_AddNullToObject(obj, "id");
		cJSON_AddNullToObject(obj, "title");
		cJSON_AddNullToObject(obj, "appid");
		return obj;
	}
	Client *c = m->sel;
	cJSON_AddNumberToObject(obj, "id", c->id);
	cJSON_AddStringToObject(obj, "title", client_get_title(c));
	cJSON_AddStringToObject(obj, "appid", client_get_appid(c));
	return obj;
}

cJSON *build_all_tags_entry(Monitor *m) {
	cJSON *entry = cJSON_CreateObject();
	cJSON_AddStringToObject(entry, "monitor", m->wlr_output->name);
	cJSON_AddItemToObject(entry, "tags", build_tags_json(m));
	return entry;
}

cJSON *build_all_tags_response(void) {
	cJSON *arr = cJSON_CreateArray();
	Monitor *m;
	wl_list_for_each(m, &server.monitors, link)
		cJSON_AddItemToArray(arr, build_all_tags_entry(m));
	cJSON *resp = cJSON_CreateObject();
	cJSON_AddItemToObject(resp, "all_tags", arr);
	return resp;
}

cJSON *build_monitor_tags_response(Monitor *m) {
	cJSON *resp = cJSON_CreateObject();
	cJSON_AddStringToObject(resp, "monitor", m->wlr_output->name);
	cJSON_AddItemToObject(resp, "tags", build_tags_json(m));
	cJSON_AddItemToObject(resp, "active_tags", monitor_active_tags(m));
	return resp;
}

cJSON *build_layouts_response(void) {
	cJSON *arr = cJSON_CreateArray();
	for (size_t i = 0; i < LENGTH(layouts); i++) {
		cJSON *entry = cJSON_CreateObject();
		cJSON_AddStringToObject(entry, "symbol", layouts[i].symbol);
		cJSON_AddStringToObject(entry, "name", layouts[i].name);
		cJSON_AddItemToArray(arr, entry);
	}
	cJSON *resp = cJSON_CreateObject();
	cJSON_AddItemToObject(resp, "layouts", arr);
	return resp;
}

static const char *layer_enum_str(uint32_t layer) {
	switch (layer) {
	case ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND:
		return "background";
	case ZWLR_LAYER_SHELL_V1_LAYER_BOTTOM:
		return "bottom";
	case ZWLR_LAYER_SHELL_V1_LAYER_TOP:
		return "top";
	case ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY:
		return "overlay";
	default:
		return "unknown";
	}
}

cJSON *build_layers_response(void) {
	cJSON *arr = cJSON_CreateArray();
	Monitor *m;
	wl_list_for_each(m, &server.monitors, link) {
		for (uint32_t layer = 0; layer < LENGTH(m->layers); layer++) {
			LayerSurface *l;
			wl_list_for_each(l, &m->layers[layer], link) {
				if (!l->mapped || l->being_unmapped)
					continue;
				cJSON *entry = cJSON_CreateObject();
				cJSON_AddStringToObject(entry, "monitor", m->wlr_output->name);
				cJSON_AddStringToObject(entry, "layer", layer_enum_str(layer));
				cJSON_AddStringToObject(entry, "name",
										l->layer_surface->namespace
											? l->layer_surface->namespace
											: "");
				// where it sits on the output, and what it reserves
				cJSON_AddNumberToObject(entry, "x", l->geom.x - m->m.x);
				cJSON_AddNumberToObject(entry, "y", l->geom.y - m->m.y);
				cJSON_AddNumberToObject(entry, "width", l->geom.width);
				cJSON_AddNumberToObject(entry, "height", l->geom.height);
				cJSON_AddNumberToObject(
					entry, "exclusive_zone",
					l->layer_surface->current.exclusive_zone);
				cJSON_AddItemToArray(arr, entry);
			}
		}
	}
	cJSON *resp = cJSON_CreateObject();
	cJSON_AddItemToObject(resp, "layers", arr);
	return resp;
}

void send_static_json(int fd, const char *json_str) {
	size_t len = strlen(json_str);
	send(fd, json_str, len, 0);
}

/* ---------- Watch mode support ---------- */
void ipc_notify_json_to_fd(int fd, cJSON *json) {
	char *str = cJSON_PrintUnformatted(json);
	if (!str)
		return;
	size_t len = strlen(str);
	char *msg = malloc(len + 2);
	if (!msg) {
		free(str);
		return;
	}
	snprintf(msg, len + 2, "%s\n", str);
	if (send(fd, msg, len + 1, 0) < 0) {
		struct ipc_watch_client *wc, *tmp;
		wl_list_for_each_safe(wc, tmp, &ipc_watch_clients, link) {
			if (wc->fd == fd) {
				ipc_remove_watch_client(wc);
				break;
			}
		}
	}
	free(msg);
	free(str);
}

/* Pushes the device that triggered the last event to watch all-devices clients.
 */
void ipc_notify_device_event(struct wlr_input_device *dev) {
	if (!dev || !ipc_device_watch_count)
		return;

	cJSON *json = cJSON_CreateObject();
	cJSON_AddStringToObject(json, "name", dev->name ? dev->name : "");
	cJSON_AddStringToObject(json, "type", ipc_device_type_str(dev));

	struct ipc_watch_client *wc, *tmp;
	wl_list_for_each_safe(wc, tmp, &ipc_watch_clients, link) {
		if (wc->type == IPC_WATCH_DEVICE)
			ipc_notify_json_to_fd(wc->fd, json);
	}
	cJSON_Delete(json);
}

void ipc_remove_watch_client(struct ipc_watch_client *wc) {
	if (wc->type == IPC_WATCH_DEVICE)
		ipc_device_watch_count--;
	wl_list_remove(&wc->link);
	wl_event_source_remove(wc->source);
	close(wc->fd);
	free(wc);
}

int ipc_watch_data_handler(int fd, uint32_t mask, void *data) {
	struct ipc_watch_client *wc = data;
	if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR)) {
		ipc_remove_watch_client(wc);
		return 0;
	}
	if (mask & WL_EVENT_READABLE) {
		char buf[64];
		ssize_t n = recv(fd, buf, sizeof(buf), 0);
		if (n == 0 || (n < 0 && errno != EAGAIN && errno != EWOULDBLOCK)) {
			ipc_remove_watch_client(wc);
		}
	}
	return 0;
}

/* ---------- Socket event handling ---------- */
int ipc_handle_client_data(int fd, uint32_t mask, void *data) {
	struct ipc_client_state *client = data;
	if (mask & (WL_EVENT_HANGUP | WL_EVENT_ERROR))
		goto cleanup;

	if (mask & WL_EVENT_READABLE) {
		size_t available = client->buf_cap - client->buf_len;
		if (available < 4096) {
			size_t new_cap = client->buf_cap ? client->buf_cap * 2 : 8192;
			char *new_buf = realloc(client->buf, new_cap);
			if (!new_buf) {
				mango_error(true, WLR_ERROR, "IPC: out of memory");
				goto cleanup;
			}
			client->buf = new_buf;
			client->buf_cap = new_cap;
			available = client->buf_cap - client->buf_len;
		}

		ssize_t n = recv(fd, client->buf + client->buf_len, available - 1, 0);
		if (n <= 0)
			goto cleanup;

		client->buf_len += n;
		client->buf[client->buf_len] = '\0';

		char *nl = memchr(client->buf, '\n', client->buf_len);
		if (!nl) {
			if (client->buf_len > 1024 * 1024)
				goto cleanup;
			return 0;
		}
		*nl = '\0';
		char *cmd = client->buf;

		bool is_watch = handle_watch_command(fd, cmd, client);
		if (is_watch)
			return 0;

		handle_command(fd, cmd);
		goto cleanup;
	}
	return 0;

cleanup:
	close(client->fd);
	wl_event_source_remove(client->source);
	free(client->buf);
	free(client);
	return 0;
}
int ipc_handle_connection(int fd, uint32_t mask, void *data) {
	struct wl_event_loop *loop = data;
	int client_fd = accept(fd, NULL, NULL);
	if (client_fd < 0)
		return 0;

	// Sets O_NONBLOCK
	int flags = fcntl(client_fd, F_GETFL, 0);
	if (flags == -1 || fcntl(client_fd, F_SETFL, flags | O_NONBLOCK) == -1) {
		mango_error(true, WLR_ERROR,
					"failed to set O_NONBLOCK on IPC client socket");
		close(client_fd);
		return 0;
	}
	// Sets FD_CLOEXEC
	flags = fcntl(client_fd, F_GETFD, 0);
	if (flags == -1 || fcntl(client_fd, F_SETFD, flags | FD_CLOEXEC) == -1) {
		mango_error(true, WLR_ERROR,
					"failed to set FD_CLOEXEC on IPC client socket");
		close(client_fd);
		return 0;
	}

	struct ipc_client_state *client = calloc(1, sizeof(*client));
	if (!client) {
		mango_error(true, WLR_ERROR, "failed to allocate IPC client");
		close(client_fd);
		return 0;
	}
	client->fd = client_fd;
	client->loop = loop;
	client->source = wl_event_loop_add_fd(
		loop, client_fd, WL_EVENT_READABLE | WL_EVENT_HANGUP | WL_EVENT_ERROR,
		ipc_handle_client_data, client);
	return 0;
}

void ipc_notify_client(Client *c) {
	char *json_str = NULL;
	size_t len = 0;
	struct ipc_watch_client *wc, *tmp;
	wl_list_for_each_safe(wc, tmp, &ipc_watch_clients, link) {
		if (wc->type == IPC_WATCH_CLIENT && c->id == wc->target.client.id) {
			if (!json_str) {
				cJSON *json = build_client_json(c);
				char *raw = cJSON_PrintUnformatted(json);
				cJSON_Delete(json);
				if (!raw)
					return;
				len = strlen(raw);
				json_str = malloc(len + 2);
				snprintf(json_str, len + 2, "%s\n", raw);
				free(raw);
			}
			if (send(wc->fd, json_str, len + 1, 0) < 0)
				ipc_remove_watch_client(wc);
		}
	}
	if (json_str)
		free(json_str);
}

void ipc_notify_tags(Monitor *m) {
	char *json_str = NULL;
	size_t len = 0;
	struct ipc_watch_client *wc, *tmp;
	wl_list_for_each_safe(wc, tmp, &ipc_watch_clients, link) {
		if (wc->type == IPC_WATCH_TAGS &&
			strcmp(m->wlr_output->name, wc->target.tags.mon_name) == 0) {
			if (!json_str) {
				cJSON *json = build_monitor_tags_response(m);
				char *raw = cJSON_PrintUnformatted(json);
				cJSON_Delete(json);
				if (!raw)
					return;
				len = strlen(raw);
				json_str = malloc(len + 2);
				snprintf(json_str, len + 2, "%s\n", raw);
				free(raw);
			}
			if (send(wc->fd, json_str, len + 1, 0) < 0)
				ipc_remove_watch_client(wc);
		}
	}
	if (json_str)
		free(json_str);
}

void ipc_notify_all_tags(void) {
	char *json_str = NULL;
	size_t len = 0;
	struct ipc_watch_client *wc, *tmp;
	wl_list_for_each_safe(wc, tmp, &ipc_watch_clients, link) {
		if (wc->type == IPC_WATCH_ALL_TAGS) {
			if (!json_str) {
				cJSON *json = build_all_tags_response();
				char *raw = cJSON_PrintUnformatted(json);
				cJSON_Delete(json);
				if (!raw)
					return;
				len = strlen(raw);
				json_str = malloc(len + 2);
				snprintf(json_str, len + 2, "%s\n", raw);
				free(raw);
			}
			if (send(wc->fd, json_str, len + 1, 0) < 0)
				ipc_remove_watch_client(wc);
		}
	}
	if (json_str)
		free(json_str);
}

void printstatus(enum ipc_watch_type type) {
	wl_signal_emit(&server.print_status_signal, &type);
}

void handle_print_status(struct wl_listener *listener, void *data) {

	enum ipc_watch_type type = *(enum ipc_watch_type *)data;

	if (type & IPC_WATCH_KEYMODE) {
		ipc_notify_keymode();
	}
	if (type & IPC_WATCH_KB_LAYOUT) {
		ipc_notify_kb_layout();
	}
	if (type & IPC_WATCH_FOCUSING_CLIENT) {
		ipc_notify_focusing_client();
	}
	if (type & IPC_WATCH_ALL_TAGS) {
		ipc_notify_all_tags();
	}
	if (type & IPC_WATCH_ALL_CLIENTS) {
		ipc_notify_all_clients();
	}
	if (type &
		(IPC_WATCH_ALL_MONITORS | IPC_WATCH_KEYMODE | IPC_WATCH_KB_LAYOUT |
		 IPC_WATCH_FOCUSING_CLIENT | IPC_WATCH_TAGS)) {
		ipc_notify_all_monitors();
	}

	if (type & IPC_WATCH_CLIENT) {
		Client *c = NULL;
		wl_list_for_each(c, &server.clients, link) {
			if (c->iskilling)
				continue;
			ipc_notify_client(c);
		}
	}

	Monitor *m = NULL;
	wl_list_for_each(m, &server.monitors, link) {
		if (!m->wlr_output->enabled) {
			continue;
		}

		if (type & IPC_WATCH_MONITOR) {
			ipc_notify_monitor(m);
		}
		if (type & IPC_WATCH_TAGS) {
			ipc_notify_tags(m);
		}

		if (type & IPC_WATCH_LAST_OPEN_SURFACE) {
			ipc_notify_last_surface_ws_name(m);
		}

		mango_ext_workspace_printstatus(m);
	}
}

/* ---------- Init & cleanup ---------- */
static int ipc_socket_fd = -1;
static struct wl_event_source *ipc_event_source = NULL;
static char ipc_socket_path[256];

void ipc_cleanup(void) {
	if (ipc_event_source)
		wl_event_source_remove(ipc_event_source);
	if (ipc_socket_fd >= 0)
		close(ipc_socket_fd);
	unlink(ipc_socket_path);
	unsetenv("DRAGONFRUIT_INSTANCE_SIGNATURE");

	struct ipc_watch_client *wc, *tmp;
	wl_list_for_each_safe(wc, tmp, &ipc_watch_clients, link)
		ipc_remove_watch_client(wc);
}
cJSON *tags_mask_to_array(uint32_t tag_mask) {
	cJSON *arr = cJSON_CreateArray();
	if (tag_mask & TAG0_MASK)
		cJSON_AddItemToArray(arr, cJSON_CreateNumber(0));
	for (int i = 0; i < config.tag_num; i++)
		if (tag_mask & (1 << i))
			cJSON_AddItemToArray(arr, cJSON_CreateNumber(i + 1));
	return arr;
}
cJSON *monitor_active_tags(Monitor *m) {
	cJSON *arr = cJSON_CreateArray();
	uint32_t tagset;
	tagset = get_monitor_active_tagset(m);
	for (int i = 0; i < config.tag_num; i++)
		if (tagset & (1 << i))
			cJSON_AddItemToArray(arr, cJSON_CreateNumber(i + 1));
	return arr;
}
// bounding box of every placed window on m, zeros when there is none
static void canvas_content(Monitor *m, int *count, double *minx, double *miny,
						   double *maxx, double *maxy) {
	int n = 0;
	*minx = *miny = *maxx = *maxy = 0;
	Client *c = NULL;
	wl_list_for_each(c, &server.clients, link) {
		if (!VISIBLEON(c, m) || !ISFAKETILED(c) || !c->canvas_placed)
			continue;
		double x0 = c->canvas_geom.x, y0 = c->canvas_geom.y;
		double x1 = x0 + c->canvas_geom.width, y1 = y0 + c->canvas_geom.height;
		if (!n || x0 < *minx)
			*minx = x0;
		if (!n || y0 < *miny)
			*miny = y0;
		if (!n || x1 > *maxx)
			*maxx = x1;
		if (!n || y1 > *maxy)
			*maxy = y1;
		n++;
	}
	*count = n;
}

// camera state and what its looking at
// viewport and content are in canvas units because thats what outside tools
// need content is the bounding box of every placed window on this monitor
// enough for a minimap or finding free space or how far off screen a window is
cJSON *build_canvas_json(Monitor *m) {
	cJSON *obj = cJSON_CreateObject();
	double z = m->zoom > 0.0 ? m->zoom : 1.0;

	cJSON_AddStringToObject(obj, "monitor", m->wlr_output->name);
	cJSON_AddBoolToObject(obj, "active", canvas_active(m));

	cJSON *cam = cJSON_CreateObject();
	cJSON_AddNumberToObject(cam, "x", m->cam_x);
	cJSON_AddNumberToObject(cam, "y", m->cam_y);
	cJSON_AddNumberToObject(cam, "zoom", z);
	cJSON_AddNumberToObject(cam, "zoom_percent", z * 100.0);
	cJSON_AddBoolToObject(cam, "animating", m->zoom_animating);
	cJSON_AddItemToObject(obj, "camera", cam);

	// what the screen shows in canvas units
	cJSON *vp = cJSON_CreateObject();
	double vx, vy, vw, vh;
	canvas_viewport(m, &vx, &vy, &vw, &vh);
	cJSON_AddNumberToObject(vp, "x", vx);
	cJSON_AddNumberToObject(vp, "y", vy);
	cJSON_AddNumberToObject(vp, "width", vw);
	cJSON_AddNumberToObject(vp, "height", vh);
	cJSON_AddItemToObject(obj, "viewport", vp);

	cJSON *ov = cJSON_CreateObject();
	cJSON_AddBoolToObject(ov, "active", m->canvas_overview);
	cJSON_AddNumberToObject(ov, "blend", m->ov_blend);
	cJSON_AddItemToObject(obj, "overview", ov);

	// bounding box of everything placed here and the count
	int n;
	double minx, miny, maxx, maxy;
	canvas_content(m, &n, &minx, &miny, &maxx, &maxy);
	cJSON_AddNumberToObject(obj, "placed_clients", n);
	cJSON *content = cJSON_CreateObject();
	cJSON_AddNumberToObject(content, "x", minx);
	cJSON_AddNumberToObject(content, "y", miny);
	cJSON_AddNumberToObject(content, "width", maxx - minx);
	cJSON_AddNumberToObject(content, "height", maxy - miny);
	cJSON_AddItemToObject(obj, "content", content);

	// settings that change canvas behaviour so tools dont parse the config
	cJSON *cfg = cJSON_CreateObject();
	static const char *placement[] = {
		"semiauto-center", "auto-focused", "auto-recent", "auto-compact",
		"semiauto-cursor", "center",	   "cursor"};
	cJSON_AddStringToObject(cfg, "placement",
							placement[config.canvas_placement]);
	cJSON_AddBoolToObject(cfg, "follow_focus", config.canvas_follow_focus != 0);
	cJSON_AddNumberToObject(cfg, "follow_focus_delay",
							config.canvas_follow_focus_delay);
	cJSON_AddNumberToObject(cfg, "zoom_step", config.canvas_zoom_step);
	cJSON_AddBoolToObject(cfg, "snap", config.enable_floating_snap != 0);
	cJSON_AddNumberToObject(cfg, "snap_distance", config.snap_distance);
	cJSON_AddItemToObject(obj, "config", cfg);

	return obj;
}

// camera only, for a watcher that wants every frame of a pan or zoom
// no content walk and no config so it stays a few hundred bytes
cJSON *build_camera_json(Monitor *m) {
	cJSON *obj = cJSON_CreateObject();
	double z = m->zoom > 0.0 ? m->zoom : 1.0;
	double vx, vy, vw, vh;
	canvas_viewport(m, &vx, &vy, &vw, &vh);

	cJSON_AddStringToObject(obj, "monitor", m->wlr_output->name);
	cJSON_AddBoolToObject(obj, "active", canvas_active(m));
	cJSON_AddNumberToObject(obj, "x", m->cam_x);
	cJSON_AddNumberToObject(obj, "y", m->cam_y);
	cJSON_AddNumberToObject(obj, "zoom", z);
	cJSON_AddBoolToObject(obj, "animating", m->zoom_animating);
	cJSON_AddBoolToObject(obj, "overview", m->canvas_overview);
	cJSON_AddNumberToObject(obj, "overview_blend", m->ov_blend);
	cJSON *vp = cJSON_CreateObject();
	cJSON_AddNumberToObject(vp, "x", vx);
	cJSON_AddNumberToObject(vp, "y", vy);
	cJSON_AddNumberToObject(vp, "width", vw);
	cJSON_AddNumberToObject(vp, "height", vh);
	cJSON_AddItemToObject(obj, "viewport", vp);
	return obj;
}

// what a canvas or camera watcher compares between frames
// full adds the content box and count, the camera watcher skips that walk
static int canvas_state(Monitor *m, double *v, bool full) {
	double vx, vy, vw, vh;
	canvas_viewport(m, &vx, &vy, &vw, &vh);
	int i = 0;
	v[i++] = m->cam_x, v[i++] = m->cam_y, v[i++] = m->zoom;
	v[i++] = vx, v[i++] = vy, v[i++] = vw, v[i++] = vh;
	v[i++] = m->canvas_overview, v[i++] = m->ov_blend;
	v[i++] = canvas_active(m), v[i++] = m->zoom_animating;
	if (full) {
		int n;
		canvas_content(m, &n, &v[i + 1], &v[i + 2], &v[i + 3], &v[i + 4]);
		v[i] = n;
		i += 5;
	}
	return i;
}

// the windows in the multi select, as full client objects
cJSON *build_selection_json(void) {
	cJSON *arr = cJSON_CreateArray();
	Client *c;
	wl_list_for_each(c, &server.clients, link) if (c->canvas_selected)
		cJSON_AddItemToArray(arr, build_client_json(c));
	cJSON *obj = cJSON_CreateObject();
	cJSON_AddItemToObject(obj, "clients", arr);
	return obj;
}

// same set, same value, whatever the list order
static uint64_t selection_sig(void) {
	uint64_t sum = 0, n = 0;
	Client *c;
	wl_list_for_each(c, &server.clients, link) if (c->canvas_selected) {
		sum += (uint64_t)c->id * 0x9E3779B97F4A7C15ull;
		n++;
	}
	return sum ^ n;
}

static const char *client_output_name(Client *c) {
	if (c->mon)
		return c->mon->wlr_output->name;
	Client *active = client_group_active(c);
	return active && active->mon ? active->mon->wlr_output->name : "";
}

cJSON *build_client_json(Client *c) {
	cJSON *obj = cJSON_CreateObject();

	cJSON_AddNumberToObject(obj, "id", c->id);
	cJSON_AddNumberToObject(obj, "pid", c->pid);
	cJSON_AddStringToObject(obj, "foreign_toplevel_id",
							c->ext_foreign_toplevel->identifier);
	cJSON_AddStringToObject(obj, "title", client_get_title(c));
	cJSON_AddStringToObject(obj, "appid", client_get_appid(c));
	cJSON_AddStringToObject(obj, "monitor", client_output_name(c));
	cJSON_AddItemToObject(obj, "tags", tags_mask_to_array(c->tags));
	cJSON_AddBoolToObject(obj, "is_xwayland", c->type == X11 ? true : false);
	cJSON_AddBoolToObject(obj, "is_swallowing", c->swallowing ? true : false);
	cJSON_AddBoolToObject(obj, "is_swallowedby", c->swallowdby ? true : false);
	cJSON_AddBoolToObject(obj, "is_group", client_is_group_member(c));
	cJSON_AddBoolToObject(obj, "is_group_focus",
						  client_is_group_member(c) && c->is_group_focus);
	cJSON_AddBoolToObject(obj, "is_visible", c->mon && VISIBLEON(c, c->mon));
	cJSON_AddBoolToObject(obj, "is_focused", c->isfocusing);
	cJSON_AddBoolToObject(obj, "is_fullscreen", c->isfullscreen);
	cJSON_AddBoolToObject(obj, "is_floating", c->isfloating);
	cJSON_AddBoolToObject(obj, "is_maximized", c->ismaximizescreen);
	cJSON_AddBoolToObject(obj, "is_global", c->isglobal);
	cJSON_AddBoolToObject(obj, "is_unglobal", c->isunglobal);
	cJSON_AddBoolToObject(obj, "is_overlay", c->isoverlay);
	cJSON_AddBoolToObject(obj, "is_fakefullscreen", c->isfakefullscreen);
	cJSON_AddBoolToObject(obj, "is_minimized", c->isminimized);
	cJSON_AddBoolToObject(obj, "is_urgent", c->isurgent);
	cJSON_AddBoolToObject(obj, "is_scratchpad", c->is_in_scratchpad);
	cJSON_AddBoolToObject(obj, "is_namedscratchpad", c->isnamedscratchpad);
	// canvas coords next to the layout ones
	// x y width height are on screen and move with the camera
	// canvas_* is where it sits on the plane and doesnt
	// session restore or minimap or switcher needs the second one
	cJSON_AddBoolToObject(obj, "canvas_placed", c->canvas_placed);
	cJSON_AddBoolToObject(obj, "canvas_selected", c->canvas_selected);
	cJSON_AddNumberToObject(obj, "canvas_x", c->canvas_geom.x);
	cJSON_AddNumberToObject(obj, "canvas_y", c->canvas_geom.y);
	cJSON_AddNumberToObject(obj, "canvas_width", c->canvas_geom.width);
	cJSON_AddNumberToObject(obj, "canvas_height", c->canvas_geom.height);
	cJSON_AddNumberToObject(obj, "x", c->geom.x);
	cJSON_AddNumberToObject(obj, "y", c->geom.y);
	cJSON_AddNumberToObject(obj, "width", c->geom.width);
	cJSON_AddNumberToObject(obj, "height", c->geom.height);
	cJSON_AddNumberToObject(obj, "scroller_proportion",
							(double)c->scroller_proportion);
	return obj;
}

static cJSON *build_all_clients_array(void) {
	cJSON *arr = cJSON_CreateArray();
	Client *c;
	wl_list_for_each(c, &server.clients, link) {
		cJSON_AddItemToArray(arr, build_client_json(c));
		if (!client_is_group_member(c))
			continue;
		for (Client *it = client_group_head(c); it; it = it->group_next)
			if (client_is_parked(it))
				cJSON_AddItemToArray(arr, build_client_json(it));
	}
	return arr;
}

static const char *transform_to_str(enum wl_output_transform t) {
	switch (t) {
	case WL_OUTPUT_TRANSFORM_NORMAL:
		return "normal";
	case WL_OUTPUT_TRANSFORM_90:
		return "90";
	case WL_OUTPUT_TRANSFORM_180:
		return "180";
	case WL_OUTPUT_TRANSFORM_270:
		return "270";
	case WL_OUTPUT_TRANSFORM_FLIPPED:
		return "flipped";
	case WL_OUTPUT_TRANSFORM_FLIPPED_90:
		return "flipped-90";
	case WL_OUTPUT_TRANSFORM_FLIPPED_180:
		return "flipped-180";
	case WL_OUTPUT_TRANSFORM_FLIPPED_270:
		return "flipped-270";
	default:
		return "unknown";
	}
}

cJSON *build_monitor_json(Monitor *m) {
	cJSON *resp = cJSON_CreateObject();
	cJSON_AddStringToObject(resp, "name", m->wlr_output->name);
	cJSON_AddBoolToObject(resp, "active", m == server.selected_monitor);
	cJSON_AddBoolToObject(resp, "is_hdr", m->is_hdr_enabling);
	cJSON_AddBoolToObject(resp, "is_vrr", m->is_vrr_enabling);
	cJSON_AddNumberToObject(resp, "x", m->m.x);
	cJSON_AddNumberToObject(resp, "y", m->m.y);
	cJSON_AddNumberToObject(resp, "width", m->m.width);
	cJSON_AddNumberToObject(resp, "height", m->m.height);
	cJSON_AddNumberToObject(resp, "scale", m->wlr_output->scale);
	cJSON_AddStringToObject(resp, "transform",
							transform_to_str(m->wlr_output->transform));
	cJSON_AddNumberToObject(resp, "layout_index",
							m->pertag->ltidxs[get_mon_curtag(m)] - layouts);
	cJSON_AddStringToObject(resp, "layout_symbol",
							m->pertag->ltidxs[get_mon_curtag(m)]->symbol);
	cJSON_AddStringToObject(resp, "last_open_surface", m->last_open_surface);
	cJSON_AddItemToObject(resp, "tag_num", cJSON_CreateNumber(config.tag_num));
	cJSON_AddItemToObject(resp, "hide_clients",
						  cJSON_CreateNumber(m->hide_clients));
	cJSON_AddItemToObject(resp, "tags", build_tags_json(m));
	cJSON_AddItemToObject(resp, "active_tags", monitor_active_tags(m));
	cJSON_AddItemToObject(resp, "active_client", monitor_active_client(m));
	cJSON_AddItemToObject(resp, "keymode",
						  cJSON_CreateString(server.key_mode.mode));
	cJSON_AddItemToObject(resp, "keyboardlayout",
						  cJSON_CreateString(ipc_get_layout_str()));
	return resp;
}
void handle_command(int client_fd, const char *cmd_raw) {
	cJSON *resp = NULL;
	char *json_str = NULL;
	char cmd[1024];

	strncpy(cmd, cmd_raw, sizeof(cmd) - 1);
	cmd[sizeof(cmd) - 1] = '\0';
	for (char *p = cmd; *p; p++)
		if (*p == ',')
			*p = ' ';

	if (strcmp(cmd, "get version") == 0) {
		resp = cJSON_CreateObject();
		cJSON_AddStringToObject(resp, "version", VERSION);
		// build options a client may depend on
		cJSON *features = cJSON_AddArrayToObject(resp, "features");
#ifdef DRAGONFRUIT_CANVAS_DESKTOP
		cJSON_AddItemToArray(features, cJSON_CreateString("canvas_desktop"));
#endif
		(void)features;
	} else if (strcmp(cmd, "get cursorpos") == 0) {
		resp = cJSON_CreateObject();
		cJSON_AddNumberToObject(resp, "x", server.cursor->x);
		cJSON_AddNumberToObject(resp, "y", server.cursor->y);
		// a dragspawn waiting for its press or drawing its box, for a bar
		const char *dsp_state = canvas_dragspawn_state();
		if (dsp_state)
			cJSON_AddStringToObject(resp, "dragspawn", dsp_state);
		else
			cJSON_AddNullToObject(resp, "dragspawn");
		Monitor *m = monitor_at_point(server.cursor->x, server.cursor->y);
		if (m) {
			cJSON_AddStringToObject(resp, "monitor", m->wlr_output->name);
			// the same point on the plane, so a script needs no camera
			double z = m->zoom > 0.0 ? m->zoom : 1.0;
			cJSON_AddNumberToObject(resp, "canvas_x",
									(server.cursor->x - m->m.x) / z + m->cam_x);
			cJSON_AddNumberToObject(resp, "canvas_y",
									(server.cursor->y - m->m.y) / z + m->cam_y);
		} else
			cJSON_AddNullToObject(resp, "monitor");
	} else if (strcmp(cmd, "get canvas") == 0 ||
			   strncmp(cmd, "get canvas ", 11) == 0) {
		Monitor *m = cmd[10] == '\0' ? server.selected_monitor
									 : monitor_by_name(cmd + 11);
		if (!m) {
			send_static_json(client_fd, "{\"error\":\"monitor not found\"}\n");
			return;
		}
		resp = build_canvas_json(m);
	} else if (strncmp(cmd, "watch canvas ", 13) == 0 ||
			   strncmp(cmd, "watch camera ", 13) == 0) {
		send_static_json(client_fd, "{\"error\":\"monitor not found\"}\n");
		return;
	} else if (strcmp(cmd, "get selection") == 0) {
		resp = build_selection_json();
	} else if (strcmp(cmd, "get keymode") == 0) {
		resp = cJSON_CreateObject();
		cJSON_AddStringToObject(resp, "keymode", server.key_mode.mode);
	} else if (strcmp(cmd, "get keyboardlayout") == 0) {
		resp = cJSON_CreateObject();
		cJSON_AddStringToObject(resp, "layout", ipc_get_layout_str());
	} else if (strcmp(cmd, "get last_open_surface") == 0 ||
			   strncmp(cmd, "get last_open_surface ", 22) == 0) {
		Monitor *m;
		if (cmd[21] == '\0') { // exactly "get last_open_surface"
			m = server.selected_monitor;
		} else {
			m = monitor_by_name(cmd + 22);
		}
		if (!m) {
			send_static_json(client_fd, "{\"error\":\"monitor not found\"}\n");
			return;
		}
		resp = cJSON_CreateObject();
		cJSON_AddStringToObject(resp, "monitor", m->wlr_output->name);
		cJSON_AddStringToObject(resp, "last_open_surface",
								m->last_open_surface);
	} else if (strncmp(cmd, "get monitor ", 12) == 0) {
		Monitor *m = monitor_by_name(cmd + 12);
		if (!m) {
			send_static_json(client_fd, "{\"error\":\"monitor not found\"}\n");
			return;
		}
		resp = build_monitor_json(m);
	} else if (strcmp(cmd, "get focusing-client") == 0) {
		if (server.selected_monitor && server.selected_monitor->sel) {
			resp = build_client_json(server.selected_monitor->sel);
		} else {
			send_static_json(client_fd, "{\"error\":\"no focused client\"}\n");
			return;
		}
	} else if (strncmp(cmd, "get client ", 11) == 0) {
		Client *c = client_by_id_all((uint32_t)atoi(cmd + 11));
		if (!c) {
			send_static_json(client_fd, "{\"error\":\"client not found\"}\n");
			return;
		}
		resp = build_client_json(c);
	} else if (strncmp(cmd, "get tag ", 8) == 0) {
		char mon_name[64];
		int ext_tag_idx;
		if (sscanf(cmd + 8, "%63s %d", mon_name, &ext_tag_idx) != 2) {
			send_static_json(
				client_fd,
				"{\"error\":\"usage: get tag <monitor> <index>\"}\n");
			return;
		}
		int tag_idx = ext_tag_idx - 1;
		Monitor *m = monitor_by_name(mon_name);
		if (!m || tag_idx < 0 || tag_idx >= config.tag_num) {
			send_static_json(client_fd,
							 "{\"error\":\"invalid monitor or tag index\"}\n");
			return;
		}
		uint32_t tag_bit = 1 << tag_idx;
		int numclients = 0, focused_client = 0;
		bool is_active = false, is_urgent = false;
		if (tag_bit & get_monitor_active_tagset(m))
			is_active = true;

		Client *c, *focused = client_focus_top(m);
		wl_list_for_each(c, &server.clients, link) {
			if (c->mon != m || !(c->tags & tag_bit))
				continue;
			if (c == focused)
				focused_client = 1;
			if (c->isurgent)
				is_urgent = true;
			numclients++;
		}
		resp = cJSON_CreateObject();
		cJSON_AddStringToObject(resp, "monitor", m->wlr_output->name);
		cJSON_AddNumberToObject(resp, "tag_index", ext_tag_idx);
		cJSON_AddBoolToObject(resp, "is_active", is_active);
		cJSON_AddBoolToObject(resp, "is_urgent", is_urgent);
		cJSON_AddNumberToObject(resp, "client_count", numclients);
		cJSON_AddBoolToObject(resp, "focused_client", focused_client);
	} else if (strcmp(cmd, "get all-clients") == 0) {
		resp = cJSON_CreateObject();
		cJSON_AddItemToObject(resp, "clients", build_all_clients_array());
	} else if (strcmp(cmd, "get all-monitors") == 0) {
		cJSON *arr = cJSON_CreateArray();
		Monitor *m;
		wl_list_for_each(m, &server.monitors, link)
			cJSON_AddItemToArray(arr, build_monitor_json(m));
		resp = cJSON_CreateObject();
		cJSON_AddItemToObject(resp, "monitors", arr);
	} else if (strcmp(cmd, "get all-devices") == 0) {
		/* Aggregates and lists entries by physical device (libinput device
		 * group). */
		struct ipc_dev_group {
			struct libinput_device_group *group;
			char name[256];
			char types[8][16];
			int type_count;
			int vendor, product;
			int count;
			ConfigDeviceRule *
				rule; /* Records a hit if any interface in the group matches. */
		} groups[64];
		int group_count = 0;

		InputDevice *id;
		wl_list_for_each(id, &server.input_devices, link) {
			struct wlr_input_device *dev = id->wlr_device;
			struct libinput_device *ld = NULL;
			struct libinput_device_group *grp = NULL;
			if (wlr_input_device_is_libinput(dev))
				ld = wlr_libinput_get_device_handle(dev);
			if (ld)
				grp = libinput_device_get_device_group(ld);
			/* Non-libinput devices are aggregated by the device itself. */
			if (!grp)
				grp = (struct libinput_device_group *)dev;

			int gi = -1;
			for (int i = 0; i < group_count; i++) {
				if (groups[i].group == grp) {
					gi = i;
					break;
				}
			}
			if (gi < 0) {
				gi = group_count++;
				groups[gi].group = grp;
				snprintf(groups[gi].name, sizeof(groups[gi].name), "%s",
						 dev->name ? dev->name : "");
				groups[gi].type_count = 0;
				groups[gi].vendor = ld ? libinput_device_get_id_vendor(ld) : 0;
				groups[gi].product =
					ld ? libinput_device_get_id_product(ld) : 0;
				groups[gi].count = 0;
				groups[gi].rule = NULL;
			}
			groups[gi].count++;
			if (!groups[gi].rule)
				groups[gi].rule = find_device_rule(dev);

			const char *type = ipc_device_type_str(dev);
			bool seen = false;
			for (int t = 0; t < groups[gi].type_count; t++) {
				if (strcmp(groups[gi].types[t], type) == 0) {
					seen = true;
					break;
				}
			}
			if (!seen && groups[gi].type_count < 8)
				snprintf(groups[gi].types[groups[gi].type_count++], 16, "%s",
						 type);
		}

		cJSON *arr = cJSON_CreateArray();
		for (int i = 0; i < group_count; i++) {
			cJSON *obj = cJSON_CreateObject();
			cJSON_AddStringToObject(obj, "name", groups[i].name);
			cJSON *types = cJSON_CreateArray();
			for (int t = 0; t < groups[i].type_count; t++)
				cJSON_AddItemToArray(types,
									 cJSON_CreateString(groups[i].types[t]));
			cJSON_AddItemToObject(obj, "types", types);
			cJSON_AddNumberToObject(obj, "vendor", groups[i].vendor);
			cJSON_AddNumberToObject(obj, "product", groups[i].product);

			char identifier[512];
			snprintf(identifier, sizeof(identifier), "%d:%d:%s",
					 groups[i].vendor, groups[i].product, groups[i].name);
			cJSON_AddStringToObject(obj, "identifier", identifier);
			cJSON_AddNumberToObject(obj, "interfaces", groups[i].count);

			ConfigDeviceRule *rule = groups[i].rule;
			cJSON_AddBoolToObject(obj, "matched", rule != NULL);
			if (rule)
				cJSON_AddStringToObject(obj, "matched_rule",
										rule->name ? rule->name : rule->type);
			cJSON_AddItemToArray(arr, obj);
		}

		resp = cJSON_CreateObject();
		cJSON_AddItemToObject(resp, "devices", arr);
	} else if (strcmp(cmd, "get all-layers") == 0) {
		resp = build_layers_response();
	} else if (strcmp(cmd, "get all-tags") == 0) {
		resp = build_all_tags_response();
	} else if (strncmp(cmd, "get tags ", 9) == 0) {
		Monitor *m = monitor_by_name(cmd + 9);
		if (!m) {
			send_static_json(client_fd, "{\"error\":\"monitor not found\"}\n");
			return;
		}
		resp = build_monitor_tags_response(m);
	} else if (strcmp(cmd, "get layouts") == 0) {
		resp = build_layouts_response();
	} else if (strncmp(cmd, "dispatch ", 9) == 0) {
		char *dispatch_copy = strdup(cmd_raw + 9);
		char *out = dispatch_copy, *ptr = dispatch_copy;
		int client_id = -1;
		bool field_start = true;

		while (*ptr) {
			while (*ptr == ' ' || *ptr == '\t') {
				*out++ = *ptr++;
				field_start = true;
			}
			if (*ptr == '\0')
				break;

			if (field_start && strncmp(ptr, "client,", 7) == 0) {
				char *end;
				long id = strtol(ptr + 7, &end, 10);
				if (id > 0 && end > ptr + 7 && (*end == '\0' || *end == ',')) {
					client_id = (int)id;
					ptr = end;
					if (*ptr == ',')
						ptr++;
					continue;
				}
			}
			field_start = *ptr == ',';
			*out++ = *ptr++;
		}
		*out = '\0';

		char *tokens[6] = {NULL};
		int token_count = 0;
		char *saveptr;
		char *token = strtok_r(dispatch_copy, ",", &saveptr);
		while (token && token_count < 6) {
			while (*token == ' ' || *token == '\t')
				token++;
			char *end = token + strlen(token) - 1;
			while (end >= token && (*end == ' ' || *end == '\t'))
				*end-- = '\0';
			tokens[token_count++] = token;
			if (token_count >= 5)
				token = saveptr;
			else
				token = strtok_r(NULL, ",", &saveptr);
		}

		Arg arg = {0};
		FuncType func = parse_func_name(
			token_count > 0 ? tokens[0] : "", &arg,
			token_count > 1 ? tokens[1] : "", token_count > 2 ? tokens[2] : "",
			token_count > 3 ? tokens[3] : "", token_count > 4 ? tokens[4] : "",
			token_count > 5 ? tokens[5] : "");

		if (client_id > 0) {
			arg.tc = client_by_id((uint32_t)client_id);
			if (!arg.tc && func == focus_by_id)
				arg.tc = client_by_id_all((uint32_t)client_id);
			if (arg.tc == NULL)
				return send_static_json(client_fd,
										"{\"error\":\"no client found\"}\n");
		}

		if (func) {
			func(&arg);
			send_static_json(client_fd, "{\"success\":true}\n");
		} else {
			send_static_json(client_fd, "{\"error\":\"unknown function\"}\n");
		}

		if (arg.v)
			free(arg.v);
		if (arg.v2)
			free(arg.v2);
		if (arg.v3)
			free(arg.v3);
		free(dispatch_copy);
		return; // Fast path exit
	} else {
		send_static_json(client_fd, "{\"error\":\"unknown command\"}\n");
		return;
	}

	if (resp) {
		json_str = cJSON_PrintUnformatted(resp);
		if (json_str) {
			size_t len = strlen(json_str);
			char *msg = malloc(len + 2);
			if (msg) {
				snprintf(msg, len + 2, "%s\n", json_str);
				send(client_fd, msg, len + 1, 0);
				free(msg);
			}
			free(json_str);
		}
		cJSON_Delete(resp);
	}
}

bool handle_watch_command(int fd, const char *cmd,
						  struct ipc_client_state *client) {
	enum ipc_watch_type type = IPC_WATCH_NONE;
	const char *arg = NULL;
	uint32_t client_id = 0;

	if (strncmp(cmd, "watch monitor ", 14) == 0) {
		type = IPC_WATCH_MONITOR;
		arg = cmd + 14;
	} else if (strcmp(cmd, "watch focusing-client") == 0) {
		type = IPC_WATCH_FOCUSING_CLIENT;
	} else if (strncmp(cmd, "watch client ", 13) == 0) {
		type = IPC_WATCH_CLIENT;
		client_id = (uint32_t)atoi(cmd + 13);
	} else if (strncmp(cmd, "watch tags ", 11) == 0) {
		type = IPC_WATCH_TAGS;
		arg = cmd + 11;
	} else if (strcmp(cmd, "watch all-monitors") == 0) {
		type = IPC_WATCH_ALL_MONITORS;
	} else if (strcmp(cmd, "watch all-tags") == 0) {
		type = IPC_WATCH_ALL_TAGS;
	} else if (strcmp(cmd, "watch all-clients") == 0) {
		type = IPC_WATCH_ALL_CLIENTS;
	} else if (strcmp(cmd, "watch all-devices") == 0) {
		type = IPC_WATCH_DEVICE;
	} else if (strcmp(cmd, "watch keymode") == 0) {
		type = IPC_WATCH_KEYMODE;
	} else if (strcmp(cmd, "watch keyboardlayout") == 0) {
		type = IPC_WATCH_KB_LAYOUT;
	} else if (strcmp(cmd, "watch canvas") == 0 ||
			   strncmp(cmd, "watch canvas ", 13) == 0 ||
			   strcmp(cmd, "watch camera") == 0 ||
			   strncmp(cmd, "watch camera ", 13) == 0) {
		type = cmd[8] == 'n' ? IPC_WATCH_CANVAS : IPC_WATCH_CAMERA;
		arg = cmd[12] == '\0' ? NULL : cmd + 13;
		// no monitor means the selected one now, kept by name
		Monitor *m = arg ? monitor_by_name(arg) : server.selected_monitor;
		if (!m)
			return false;
		arg = m->wlr_output->name;
	} else if (strcmp(cmd, "watch canvas-select") == 0) {
		type = IPC_WATCH_CANVAS_SELECT;
	} else if (strcmp(cmd, "watch selection") == 0) {
		type = IPC_WATCH_SELECTION;
	} else if (strcmp(cmd, "watch dnd") == 0) {
		type = IPC_WATCH_DND;
	} else if (strcmp(cmd, "watch desktop") == 0) {
		type = IPC_WATCH_DESKTOP;
	} else if (strcmp(cmd, "watch last_open_surface") == 0 ||
			   strncmp(cmd, "watch last_open_surface ", 24) == 0) {
		type = IPC_WATCH_LAST_OPEN_SURFACE;
		if (cmd[24] != '\0') { // has argument after the space
			arg = cmd + 24;
		} else {
			arg = NULL; // default to selected_monitor
		}
	}

	if (type == IPC_WATCH_NONE)
		return false;

	struct ipc_watch_client *wc = calloc(1, sizeof(*wc));
	wc->fd = fd;
	wc->type = type;

	if ((type == IPC_WATCH_MONITOR || type == IPC_WATCH_LAST_OPEN_SURFACE) &&
		arg)
		snprintf(wc->target.monitor.name, sizeof(wc->target.monitor.name), "%s",
				 arg);
	else if (type == IPC_WATCH_CANVAS || type == IPC_WATCH_CAMERA)
		snprintf(wc->target.canvas.name, sizeof(wc->target.canvas.name), "%s",
				 arg);
	else if (type == IPC_WATCH_TAGS && arg)
		snprintf(wc->target.tags.mon_name, sizeof(wc->target.tags.mon_name),
				 "%s", arg);
	else if (type == IPC_WATCH_CLIENT)
		wc->target.client.id = client_id;

	wl_event_source_remove(client->source);
	wc->source = wl_event_loop_add_fd(
		client->loop, fd, WL_EVENT_READABLE | WL_EVENT_HANGUP | WL_EVENT_ERROR,
		ipc_watch_data_handler, wc);
	wl_list_insert(&ipc_watch_clients, &wc->link);
	if (type == IPC_WATCH_DEVICE)
		ipc_device_watch_count++;

	/* Pushes the initial state. */
	cJSON *json = NULL;
	switch (type) {
	case IPC_WATCH_MONITOR: {
		Monitor *m = monitor_by_name(arg);
		if (m)
			json = build_monitor_json(m);
		break;
	}
	case IPC_WATCH_LAST_OPEN_SURFACE: {
		Monitor *m = NULL;
		if (arg) {
			m = monitor_by_name(arg);
		} else {
			m = server.selected_monitor;
		}
		if (m) {
			json = cJSON_CreateObject();
			cJSON_AddStringToObject(json, "monitor", m->wlr_output->name);
			cJSON_AddStringToObject(json, "last_open_surface",
									m->last_open_surface);
		}
		break;
	}
	case IPC_WATCH_FOCUSING_CLIENT: {
		if (server.selected_monitor && server.selected_monitor->sel) {
			json = build_client_json(server.selected_monitor->sel);
		} else {
			json = cJSON_CreateObject();
			cJSON_AddNullToObject(json, "id");
			cJSON_AddNullToObject(json, "title");
			cJSON_AddNullToObject(json, "appid");
		}
		break;
	}
	case IPC_WATCH_CLIENT: {
		Client *c = client_by_id_all(client_id);
		if (c)
			json = build_client_json(c);
		break;
	}
	case IPC_WATCH_TAGS: {
		Monitor *m = monitor_by_name(arg);
		if (m)
			json = build_monitor_tags_response(m);
		break;
	}
	case IPC_WATCH_ALL_MONITORS: {
		cJSON *arr = cJSON_CreateArray();
		Monitor *m;
		wl_list_for_each(m, &server.monitors, link)
			cJSON_AddItemToArray(arr, build_monitor_json(m));
		json = cJSON_CreateObject();
		cJSON_AddItemToObject(json, "monitors", arr);
		break;
	}
	case IPC_WATCH_ALL_TAGS: {
		json = build_all_tags_response();
		break;
	}
	case IPC_WATCH_ALL_CLIENTS: {
		cJSON *arr = cJSON_CreateArray();
		Client *c;
		wl_list_for_each(c, &server.clients, link)
			cJSON_AddItemToArray(arr, build_client_json(c));
		json = cJSON_CreateObject();
		cJSON_AddItemToObject(json, "clients", arr);
		break;
	}
	case IPC_WATCH_CANVAS:
	case IPC_WATCH_CAMERA: {
		Monitor *m = monitor_by_name(arg);
		if (!m)
			break;
		json = type == IPC_WATCH_CANVAS ? build_canvas_json(m)
										: build_camera_json(m);
		canvas_state(m, wc->target.canvas.v, type == IPC_WATCH_CANVAS);
		wc->target.canvas.sent = true;
		break;
	}
	case IPC_WATCH_SELECTION:
		wc->target.selection.sig = selection_sig();
		json = build_selection_json();
		break;
	case IPC_WATCH_CANVAS_SELECT: // events only, nothing to say on connect
		break;
	case IPC_WATCH_DESKTOP: // the settings, the binds come as events
		json = canvas_desktop_config_json();
		break;
	case IPC_WATCH_DND:
		json = cJSON_CreateObject();
		cJSON_AddStringToObject(json, "event", "state");
		cJSON_AddBoolToObject(json, "active", dnd_active > 0);
		break;
	case IPC_WATCH_DEVICE: {
		json = cJSON_CreateObject();
		cJSON_AddNullToObject(json, "name");
		cJSON_AddNullToObject(json, "type");
		break;
	}
	case IPC_WATCH_KEYMODE: {
		json = cJSON_CreateObject();
		cJSON_AddStringToObject(json, "keymode", server.key_mode.mode);
		break;
	}
	case IPC_WATCH_KB_LAYOUT: {
		json = cJSON_CreateObject();
		cJSON_AddStringToObject(json, "layout", ipc_get_layout_str());
		break;
	}
	default:
		break;
	}

	if (json) {
		ipc_notify_json_to_fd(fd, json);
		cJSON_Delete(json);
	}

	free(client->buf);
	free(client);
	return true;
}
/* ---------- External notification API ---------- */
void ipc_notify_monitor(Monitor *m) {
	char *json_str = NULL;
	size_t len = 0;
	struct ipc_watch_client *wc, *tmp;
	wl_list_for_each_safe(wc, tmp, &ipc_watch_clients, link) {
		if (wc->type == IPC_WATCH_MONITOR &&
			strcmp(m->wlr_output->name, wc->target.monitor.name) == 0) {
			if (!json_str) {
				cJSON *json = build_monitor_json(m);
				char *raw = cJSON_PrintUnformatted(json);
				cJSON_Delete(json);
				if (!raw)
					return;
				len = strlen(raw);
				json_str = malloc(len + 2);
				snprintf(json_str, len + 2, "%s\n", raw);
				free(raw);
			}
			if (send(wc->fd, json_str, len + 1, 0) < 0)
				ipc_remove_watch_client(wc);
		}
	}
	if (json_str)
		free(json_str);
}

void ipc_notify_last_surface_ws_name(Monitor *m) {
	char *json_str = NULL;
	size_t len = 0;
	struct ipc_watch_client *wc, *tmp;
	wl_list_for_each_safe(wc, tmp, &ipc_watch_clients, link) {
		if (wc->type != IPC_WATCH_LAST_OPEN_SURFACE)
			continue;

		bool match = false;
		if (wc->target.monitor.name[0] == '\0') {
			if (m == server.selected_monitor)
				match = true;
		} else {
			if (strcmp(m->wlr_output->name, wc->target.monitor.name) == 0)
				match = true;
		}

		if (!match)
			continue;

		if (!json_str) {
			cJSON *json = cJSON_CreateObject();
			cJSON_AddStringToObject(json, "monitor", m->wlr_output->name);
			cJSON_AddStringToObject(json, "last_open_surface",
									m->last_open_surface);
			char *raw = cJSON_PrintUnformatted(json);
			cJSON_Delete(json);
			if (!raw)
				return;
			len = strlen(raw);
			json_str = malloc(len + 2);
			snprintf(json_str, len + 2, "%s\n", raw);
			free(raw);
		}
		if (send(wc->fd, json_str, len + 1, 0) < 0)
			ipc_remove_watch_client(wc);
	}
	free(json_str);
}

void ipc_notify_focusing_client(void) {
	char *json_str = NULL;
	size_t len = 0;
	struct ipc_watch_client *wc, *tmp;
	wl_list_for_each_safe(wc, tmp, &ipc_watch_clients, link) {
		if (wc->type == IPC_WATCH_FOCUSING_CLIENT) {
			if (!json_str) {
				cJSON *json = NULL;
				if (server.selected_monitor && server.selected_monitor->sel) {
					json = build_client_json(server.selected_monitor->sel);
				} else {
					json = cJSON_CreateObject();
					cJSON_AddNullToObject(json, "id");
					cJSON_AddNullToObject(json, "title");
					cJSON_AddNullToObject(json, "appid");
				}
				char *raw = cJSON_PrintUnformatted(json);
				cJSON_Delete(json);
				if (!raw)
					return;
				len = strlen(raw);
				json_str = malloc(len + 2);
				snprintf(json_str, len + 2, "%s\n", raw);
				free(raw);
			}
			if (send(wc->fd, json_str, len + 1, 0) < 0)
				ipc_remove_watch_client(wc);
		}
	}
	free(json_str);
}

void ipc_notify_all_monitors(void) {
	char *json_str = NULL;
	size_t len = 0;
	struct ipc_watch_client *wc, *tmp;
	wl_list_for_each_safe(wc, tmp, &ipc_watch_clients, link) {
		if (wc->type == IPC_WATCH_ALL_MONITORS) {
			if (!json_str) {
				cJSON *arr = cJSON_CreateArray();
				Monitor *m;
				wl_list_for_each(m, &server.monitors, link)
					cJSON_AddItemToArray(arr, build_monitor_json(m));
				cJSON *json = cJSON_CreateObject();
				cJSON_AddItemToObject(json, "monitors", arr);
				char *raw = cJSON_PrintUnformatted(json);
				cJSON_Delete(json);
				if (!raw)
					return;
				len = strlen(raw);
				json_str = malloc(len + 2);
				snprintf(json_str, len + 2, "%s\n", raw);
				free(raw);
			}
			if (send(wc->fd, json_str, len + 1, 0) < 0)
				ipc_remove_watch_client(wc);
		}
	}
	if (json_str)
		free(json_str);
}

void ipc_notify_all_clients(void) {
	char *json_str = NULL;
	size_t len = 0;
	struct ipc_watch_client *wc, *tmp;
	wl_list_for_each_safe(wc, tmp, &ipc_watch_clients, link) {
		if (wc->type == IPC_WATCH_ALL_CLIENTS) {
			if (!json_str) {
				cJSON *json = cJSON_CreateObject();
				cJSON_AddItemToObject(json, "clients",
									  build_all_clients_array());
				char *raw = cJSON_PrintUnformatted(json);
				cJSON_Delete(json);
				if (!raw)
					return;
				len = strlen(raw);
				json_str = malloc(len + 2);
				snprintf(json_str, len + 2, "%s\n", raw);
				free(raw);
			}
			if (send(wc->fd, json_str, len + 1, 0) < 0)
				ipc_remove_watch_client(wc);
		}
	}
	if (json_str)
		free(json_str);
}

void ipc_notify_keymode(void) {
	char *json_str = NULL;
	size_t len = 0;
	struct ipc_watch_client *wc, *tmp;
	wl_list_for_each_safe(wc, tmp, &ipc_watch_clients, link) {
		if (wc->type == IPC_WATCH_KEYMODE) {
			if (!json_str) {
				cJSON *json = cJSON_CreateObject();
				cJSON_AddStringToObject(json, "keymode", server.key_mode.mode);
				char *raw = cJSON_PrintUnformatted(json);
				cJSON_Delete(json);
				if (!raw)
					return;
				len = strlen(raw);
				json_str = malloc(len + 2);
				snprintf(json_str, len + 2, "%s\n", raw);
				free(raw);
			}
			if (send(wc->fd, json_str, len + 1, 0) < 0)
				ipc_remove_watch_client(wc);
		}
	}
	if (json_str)
		free(json_str);
}

void ipc_notify_kb_layout(void) {
	char *json_str = NULL;
	size_t len = 0;
	struct ipc_watch_client *wc, *tmp;
	wl_list_for_each_safe(wc, tmp, &ipc_watch_clients, link) {
		if (wc->type == IPC_WATCH_KB_LAYOUT) {
			if (!json_str) {
				cJSON *json = cJSON_CreateObject();
				cJSON_AddStringToObject(json, "layout", ipc_get_layout_str());
				char *raw = cJSON_PrintUnformatted(json);
				cJSON_Delete(json);
				if (!raw)
					return;
				len = strlen(raw);
				json_str = malloc(len + 2);
				snprintf(json_str, len + 2, "%s\n", raw);
				free(raw);
			}
			if (send(wc->fd, json_str, len + 1, 0) < 0)
				ipc_remove_watch_client(wc);
		}
	}
	if (json_str)
		free(json_str);
}

// once per output frame, after the camera stepped
// pushes a canvas or camera watcher of this monitor when its state differs
// from the last push, so a resting camera costs one compare and no message
// selection watchers ride the same hook, a selection change redraws borders
void ipc_canvas_frame(Monitor *m) {
	cJSON *json[2] = {NULL, NULL};
	struct ipc_watch_client *wc, *tmp;
	wl_list_for_each_safe(wc, tmp, &ipc_watch_clients, link) {
		if ((wc->type != IPC_WATCH_CANVAS && wc->type != IPC_WATCH_CAMERA) ||
			strcmp(wc->target.canvas.name, m->wlr_output->name) != 0)
			continue;
		bool full = wc->type == IPC_WATCH_CANVAS;
		double v[16] = {0};
		int n = canvas_state(m, v, full);
		if (wc->target.canvas.sent &&
			!memcmp(v, wc->target.canvas.v, n * sizeof(double)))
			continue;
		memcpy(wc->target.canvas.v, v, n * sizeof(double));
		wc->target.canvas.sent = true;
		if (!json[full])
			json[full] = full ? build_canvas_json(m) : build_camera_json(m);
		ipc_notify_json_to_fd(wc->fd, json[full]);
	}

	// the selection is global, so any frame will do and a watcher that has
	// seen this set sends nothing
	cJSON *sel = NULL;
	uint64_t sig = 0;
	bool have_sig = false;
	wl_list_for_each_safe(wc, tmp, &ipc_watch_clients, link) {
		if (wc->type != IPC_WATCH_SELECTION)
			continue;
		if (!have_sig)
			sig = selection_sig(), have_sig = true;
		if (sig == wc->target.selection.sig)
			continue;
		wc->target.selection.sig = sig;
		if (!sel)
			sel = build_selection_json();
		ipc_notify_json_to_fd(wc->fd, sel);
	}
	cJSON_Delete(sel);
	cJSON_Delete(json[0]);
	cJSON_Delete(json[1]);
}

// drag and drop of the seat, for a client that has to widen its input region
// while a drag runs so files can land on empty canvas
// start and end are the wlroots signals so nothing polls
struct ipc_dnd {
	struct wl_listener destroy;
	struct wlr_drag *drag;
};

void ipc_desktop_event(cJSON *json) {
	struct ipc_watch_client *wc, *tmp;
	wl_list_for_each_safe(wc, tmp, &ipc_watch_clients,
						  link) if (wc->type == IPC_WATCH_DESKTOP)
		ipc_notify_json_to_fd(wc->fd, json);
	cJSON_Delete(json);
}

static void ipc_dnd_push(cJSON *json) {
	struct ipc_watch_client *wc, *tmp;
	wl_list_for_each_safe(wc, tmp, &ipc_watch_clients,
						  link) if (wc->type == IPC_WATCH_DND)
		ipc_notify_json_to_fd(wc->fd, json);
	cJSON_Delete(json);
}

static void ipc_dnd_end(struct wl_listener *listener, void *data) {
	struct ipc_dnd *d = wl_container_of(listener, d, destroy);
	dnd_active--;
	cJSON *json = cJSON_CreateObject();
	cJSON_AddStringToObject(json, "event", "end");
	cJSON_AddBoolToObject(json, "active", dnd_active > 0);
	cJSON_AddBoolToObject(json, "dropped", d->drag->dropped);
	ipc_dnd_push(json);
	wl_list_remove(&listener->link);
	free(d);
}

void ipc_dnd_start(struct wlr_drag *drag) {
	struct ipc_dnd *d = calloc(1, sizeof(*d));
	if (!d)
		return;
	d->drag = drag;
	d->destroy.notify = ipc_dnd_end;
	wl_signal_add(&drag->events.destroy, &d->destroy);
	dnd_active++;

	cJSON *json = cJSON_CreateObject();
	cJSON_AddStringToObject(json, "event", "start");
	cJSON_AddBoolToObject(json, "active", true);
	cJSON_AddStringToObject(
		json, "grab",
		drag->grab_type == WLR_DRAG_GRAB_KEYBOARD_POINTER ? "pointer"
		: drag->grab_type == WLR_DRAG_GRAB_KEYBOARD_TOUCH ? "touch"
														  : "keyboard");
	// the source client, found by pid among the windows when it has one
	pid_t pid = 0;
	if (drag->seat_client)
		wl_client_get_credentials(drag->seat_client->client, &pid, NULL, NULL);
	cJSON_AddNumberToObject(json, "pid", pid);
	Client *c = NULL, *src = NULL;
	wl_list_for_each(c, &server.clients, link) if (pid > 0 && c->pid == pid) {
		src = c;
		break;
	}
	cJSON_AddItemToObject(
		json, "client", src ? cJSON_CreateNumber(src->id) : cJSON_CreateNull());
	cJSON_AddStringToObject(json, "appid", src ? client_get_appid(src) : "");
	ipc_dnd_push(json);
}

// the select band, in canvas units
// begin has the press point in rect[0] and rect[1], the others have the band
// as left top right bottom, clear has neither. the pointer fires motion much
// faster than the band changes so a repeat of the last rect is dropped
void ipc_canvas_select(const char *event, Monitor *m, const double *rect,
					   bool click) {
	static double last[4];
	bool motion = !strcmp(event, "motion");
	bool any = false;
	struct ipc_watch_client *wc, *tmp;
	wl_list_for_each(wc, &ipc_watch_clients,
					 link) if (wc->type == IPC_WATCH_CANVAS_SELECT) any = true;
	if (!any)
		return;
	if (motion && !memcmp(last, rect, sizeof(last)))
		return;
	if (rect && !strcmp(event, "begin"))
		memset(last, 0, sizeof(last));
	if (motion)
		memcpy(last, rect, sizeof(last));

	cJSON *json = cJSON_CreateObject();
	cJSON_AddStringToObject(json, "event", event);
	if (m)
		cJSON_AddStringToObject(json, "monitor", m->wlr_output->name);
	if (rect && !strcmp(event, "begin")) {
		cJSON_AddNumberToObject(json, "x", rect[0]);
		cJSON_AddNumberToObject(json, "y", rect[1]);
	} else if (rect) {
		cJSON_AddNumberToObject(json, "left", rect[0]);
		cJSON_AddNumberToObject(json, "top", rect[1]);
		cJSON_AddNumberToObject(json, "right", rect[2]);
		cJSON_AddNumberToObject(json, "bottom", rect[3]);
	}
	if (rect)
		cJSON_AddStringToObject(
			json, "mode",
			config.canvas_select_mode == CANVAS_SELECT_CONTAIN ? "contain"
															   : "intersect");
	if (!strcmp(event, "end"))
		cJSON_AddBoolToObject(json, "click", click);
	wl_list_for_each_safe(wc, tmp, &ipc_watch_clients,
						  link) if (wc->type == IPC_WATCH_CANVAS_SELECT)
		ipc_notify_json_to_fd(wc->fd, json);
	cJSON_Delete(json);
}

/* ---------- Init & cleanup ---------- */

void ipc_init(struct wl_event_loop *loop) {
	wl_list_init(&ipc_watch_clients);

	const char *xdg_runtime = getenv("XDG_RUNTIME_DIR");
	if (!xdg_runtime)
		return;

	snprintf(ipc_socket_path, sizeof(ipc_socket_path), "%s/dragonfruit-%d.sock",
			 xdg_runtime, getpid());

	ipc_socket_fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (ipc_socket_fd < 0)
		return;

	int flags = fcntl(ipc_socket_fd, F_GETFD, 0);
	if (flags == -1 ||
		fcntl(ipc_socket_fd, F_SETFD, flags | FD_CLOEXEC) == -1) {
		mango_error(true, WLR_ERROR, "failed to set FD_CLOEXEC on IPC socket");
		close(ipc_socket_fd);
		return;
	}
	// Sets O_NONBLOCK
	flags = fcntl(ipc_socket_fd, F_GETFL, 0);
	if (flags == -1 ||
		fcntl(ipc_socket_fd, F_SETFL, flags | O_NONBLOCK) == -1) {
		mango_error(true, WLR_ERROR, "failed to set O_NONBLOCK on IPC socket");
		close(ipc_socket_fd);
		return;
	}

	struct sockaddr_un addr = {.sun_family = AF_UNIX};
	int len =
		snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", ipc_socket_path);
	if (len < 0 || (size_t)len >= sizeof(addr.sun_path)) {
		wlr_log(WLR_ERROR, "IPC socket path too long for sun_path");
		close(ipc_socket_fd);
		return;
	}

	unlink(ipc_socket_path);
	if (bind(ipc_socket_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		close(ipc_socket_fd);
		return;
	}
	listen(ipc_socket_fd, 16);

	setenv("DRAGONFRUIT_INSTANCE_SIGNATURE", ipc_socket_path, 1);

	ipc_event_source = wl_event_loop_add_fd(
		loop, ipc_socket_fd, WL_EVENT_READABLE, ipc_handle_connection, loop);
}
