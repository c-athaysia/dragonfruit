---
title: IPC
description: Talk to Dragonfruit from scripts with dfmsg.
---

# dfmsg(1) - User Manual

`dfmsg` is the command line client for Dragonfruit's IPC. Use it to ask the compositor about its state, or to subscribe to live events.

## SYNOPSIS
`dfmsg <command> [arguments...]`

## DESCRIPTION
`dfmsg` connects to the compositor over a Unix socket, set by the `DRAGONFRUIT_INSTANCE_SIGNATURE` environment variable. It has two modes:
1. **One-shot (`get`)**: Sends a query, gets one JSON reply, and exits.
2. **Stream (`watch`)**: Subscribes to some state and keeps printing JSON whenever it changes.

## ENVIRONMENT VARIABLES
* **`DRAGONFRUIT_INSTANCE_SIGNATURE`**: Path to the socket the running Dragonfruit created. It's already set if you run `dfmsg` from a terminal the compositor started.

## COMMANDS

### GET (One-Shot Queries)
| Command | Description |
| :--- | :--- |
| `get version` | Returns the current version of the compositor, and under `features` the build options a client can depend on (`canvas_desktop`). |
| `get cursorpos` | Returns the global pointer position (`x`, `y`), the monitor under it and the same point in canvas units (`canvas_x`, `canvas_y`). `dragspawn` is `waiting` while a dragspawn waits for its press, `drawing` while its box is drawn, and `null` otherwise. |
| `get keymode` | Returns the current active keyboard mode (e.g., normal, insert). |
| `get keyboardlayout` | Returns the active XKB layout (abbreviated). |
| `get monitor <name>` | Returns full JSON details for a specific monitor. |
| `get focusing-client` | Returns full JSON details for the client currently in focus. |
| `get client <id>` | Returns full JSON details for a client with the given ID. |
| `get tag <mon> <idx>` | Queries status of a specific tag on a monitor. |
| `get tags <mon>` | Returns a JSON object containing the status of all tags on a monitor. |
| `get all-clients` | Returns a JSON array of all active clients. |
| `get all-monitors` | Returns a JSON array of all connected monitors. |
| `get all-devices` | Returns a JSON array of all physical input devices, grouped by libinput device group (`name`, `types`, `identifier`, `vendor`, `product`, `interfaces`, `matched`). |
| `get all-layers` | Returns a JSON array of all open layer surfaces (`monitor`, `layer`, `name`, `x`, `y`, `width`, `height` on the output, and `exclusive_zone`). |
| `get all-tags` | Returns a JSON object containing the status of all tags. |
| `get canvas [<mon>]` | Returns the camera (position and zoom), the visible viewport, the box around every placed window (in canvas units) and the canvas settings. Clients also report `canvas_x`, `canvas_y`, `canvas_width` and `canvas_height`. |
| `get selection` | Returns `{"clients":[...]}` with the full object of each window in the canvas multi select. |
| `get last_open_surface [<mon>]` | Returns the last focused surface name for a monitor,if the mon not set, it will get current monitor. |

*Example:*
```bash
dfmsg get monitor eDP-1
dfmsg get all-clients
dfmsg get all-monitors
dfmsg get all-devices
dfmsg get all-layers
dfmsg get cursorpos
dfmsg get canvas
```

### WATCH (Event Subscription)
Subscribes the client to real-time updates. When the state changes, the server pushes a new JSON object to the output stream.

* `watch monitor <name>`
* `watch focusing-client`
* `watch client <id>`
* `watch tags <mon_name>`
* `watch all-monitors`
* `watch all-tags`
* `watch all-clients`
* `watch all-devices` — streams the last input device (`name`, `type`) that triggered an event
* `watch keymode`
* `watch keyboardlayout`
* `watch last_open_surface [<mon_name>]`
* `watch canvas [<mon_name>]` — the `get canvas` object, pushed when the camera, viewport, overview, content box or window count changes
* `watch camera [<mon_name>]` — the same triggers, with a short object (see [The canvas](#the-canvas))
* `watch selection` — the `get selection` object when the set of selected windows changes
* `watch canvas-select` — the select band: begin, motion, end and clear, in canvas units (see [The select band](#the-select-band))
* `watch dnd` — Wayland drag and drop starting and ending (see [Drag and drop](#drag-and-drop))
* `watch desktop` — the `canvas_desktop_*` binds, for dragonfruit-desktop (see [Desktop icons](#desktop-icons))

*Example:*
```bash
# watch all monitors
dfmsg watch all-monitors
# watch all tags
dfmsg watch all-tags
```

### DISPATCH
Allows sending commands to the compositor to alter its state.
* `dispatch <func_name>,[args...] [client,<id>]`

*Example:* 
```bash   
# operate specific client by id
dfmsg dispatch exchange_client,left client,375
# operate current client
dfmsg dispatch exchange_client,left
```

## The canvas

```console
$ dfmsg get canvas
{
  "monitor": "DP-1", "active": true,
  "camera":   { "x": -640, "y": -360, "zoom": 0.5, "zoom_percent": 50, "animating": false },
  "viewport": { "x": -640, "y": -360, "width": 2560, "height": 1440 },
  "overview": { "active": false, "blend": 0 },
  "placed_clients": 3,
  "content":  { "x": 320, "y": 180, "width": 1952, "height": 360 },
  "config":   { "placement": "auto", "follow_focus": true, ... }
}
```

The viewport is the rectangle of the plane you can currently see, and `content`
is the bounding box of every window placed on it. Between the two you've got
enough to draw a minimap, find free space, or work out how far off-screen
something is.

Every client also reports `canvas_selected` (in the multi select), `canvas_x`, `canvas_y`, `canvas_width` and
`canvas_height` next to the usual `x`/`y`/`width`/`height`. The usual ones are
where a window sits **on screen**, which depends on where the camera happens to
be. The `canvas_` ones are where it lives **on the plane**, which doesn't. Session
restore, or anything else that wants to remember a position, needs the second.

### Following the camera

`watch canvas [<mon>]` sends the `get canvas` object on connect and then
whenever the camera (`x`, `y`, `zoom`), the viewport, the overview state, the
content box or the placed window count of that monitor changes. A pan, a zoom
animation and a fling each send once per output frame until the view rests, and
then nothing: there is no timer behind it, so a resting canvas costs no wakeups.
Without a monitor name it follows the monitor that was focused when you
connected. A name that does not exist gets `{"error":"monitor not found"}`.

`watch camera [<mon>]` has the same triggers minus the content box, and sends
only what a client needs to place things each frame:

```json
{"monitor":"DP-1","active":true,"x":-640,"y":-360,"zoom":0.5,"animating":false,
 "overview":false,"overview_blend":0,
 "viewport":{"x":-640,"y":-360,"width":2560,"height":1440}}
```

Prefer `watch camera` for anything that redraws every frame: it is about 220
bytes, where `watch canvas` carries the content box and the settings and walks
every window each frame. Use `watch canvas` when you also want to know that the
set of windows changed.

Screen position of a canvas point on a monitor, in monitor-local pixels:
`(canvas_x - x) * zoom`, and back: `screen / zoom + x`.

### Drag and drop

`watch dnd` reports drags of the seat (`wl_data_device` `start_drag`). A client
that keeps a layer surface with a small input region can widen it on `start`
and shrink it on `end`, so a file can land on empty canvas. It sends a line on
connect, then one when a drag starts and one when it ends, and nothing else.

```json
{"event":"state","active":false}
{"event":"start","active":true,"grab":"pointer","pid":4242,"client":7,"appid":"foot"}
{"event":"end","active":false,"dropped":false}
```

* `grab` is `pointer`, `touch` or `keyboard` (a drag with no button held).
* `pid` is the process that owns the source. `client` and `appid` are the window
  with that pid, or `null` and `""` when there is none (a file manager helper,
  a sandboxed app).
* On `end`, `dropped` is true when the pointer let go over a surface that took
  the drag, false when it was cancelled. `active` stays true if another drag
  still runs.

### Desktop icons

`watch desktop` gets the `canvas_desktop_*` dispatches, for dragonfruit-desktop
to carry out. On connect, and again after each `reload_config`, it sends the
`canvas_desktop_*` settings:

```json
{"action":"config","icon_size":48,"grid_snap":false,"grid_width":0,"grid_height":0}
```

Each other line has the `action`, whether a mouse press ran it (`pointer`), and
the pointer's monitor and canvas point:

```json
{"action":"select","pointer":true,"monitor":"DP-1","x":420,"y":260,"mode":"toggle"}
{"action":"move","pointer":false,"monitor":"DP-1","x":900,"y":500,"dx":50,"dy":0}
{"action":"spawn","pointer":false,"monitor":"DP-1","x":900,"y":500,"command":"gio trash -- \"$@\""}
{"action":"drag_begin","pointer":true,"monitor":"DP-1","x":420,"y":260,"origin_x":420,"origin_y":260}
```

`open` has no more fields. A `canvas_desktop_drag` sends `drag_begin` and, on
release, `drag_end` with the pointer's last point. The compositor moves the
icons in between: the client answers `drag_begin` with
`dispatch canvas_desktop_carry,<ids>`, the ids of the icons to move (from
their namespace, `dragonfruit-desktop:<id>`). Each one is shifted by how far
the pointer went from `origin_x`, `origin_y`, once a frame, until it commits
its new margins after `drag_end`. A client that starts a drag after a drag
threshold passes its press point and the ids,
`dispatch canvas_desktop_drag,<x>,<y>,<ids>`, so the icons stay under the
point that grabbed them and move from the first frame. While a drag carries
two or more icons on a monitor, the ones on screen are drawn once into one
buffer that moves in their place, so a frame draws one quad however many
there are. `DRAGONFRUIT_DEBUG_GROUP=1` logs each such group.

### The select band

`watch canvas-select` sends a line for each step of the compositor's own select
band (`canvas_select`). Nothing is sent on
connect. Rects are in canvas units, so they stay right when the camera pans or
zooms during the drag.

```json
{"event":"begin","monitor":"DP-1","x":1000,"y":560,"mode":"intersect"}
{"event":"motion","monitor":"DP-1","left":1000,"top":560,"right":1048,"bottom":574,"mode":"intersect"}
{"event":"end","monitor":"DP-1","left":1000,"top":560,"right":1260,"bottom":700,"mode":"intersect","click":false}
{"event":"clear"}
```

* `begin` has the press point. `mode` is `canvas_select_mode`, `intersect` or `contain`.
* `motion` is sent when the rect changes, not for every pointer event.
* `end` has the final rect. `click` is true when the pointer did not move (a
  press and release), which also clears the selection, so a `clear` follows.
* `clear` is sent whenever the selection is cleared (a click, `canvas_select_window,none`).
  It does not say whether anything was selected.

The band of the workspace overview is in screen pixels over several previews,
not in canvas units, so it sends no band events.
