---
title: Canvas
description: The infinite canvas, its camera, options and dispatches.
---

## Config file

Dragonfruit looks for its config in this order:

```
~/.config/dragonfruit/config.conf
~/.config/mango/config.conf
/etc/dragonfruit/config.conf
/etc/mango/config.conf
```

## Mango compatibility

**A stock Mango config drops in unchanged.** Every existing key means what it
always did, and the canvas only adds keys of its own. If your Mango config
doesn't work here as it stands, that's a bug, so please report it.

One Mango key takes a new value: `drag_corner=5`. Mango reads it as `4`, the
nearest corner.

## Canvas options

| Key | Default | What it does |
|---|---|---|
| `canvas_shader` | *(none)* | `grain`, `dots`, `plus`, or a path to your own `.glsl`. On NVIDIA's proprietary driver it is drawn through a private context and a CPU copy, which avoids a driver leak. The CPU copy is read back asynchronously (one frame late, shifted to stay lined up while panning) |
| `canvas_shader_dir` | *(none)* | A directory that is searched first for a shader name such as `grain` (`<dir>/grain.glsl`), before the installed shaders. With a `.conf` config, `DRAGONFRUIT_SHADER_DIR` in the environment is searched before it |
| `canvas_shader_copy` | `auto` | `1` draws the shader through the CPU copy, `0` directly, `auto` uses the copy on NVIDIA's proprietary driver only. Read when the first shader frame is drawn, so a change needs a restart. With a `.conf` config, `DRAGONFRUIT_SHADER_COPY=0` or `1` in the environment wins over it |
| `canvas_shader_async` | `1` | `0` uses the older synchronous readback for the CPU copy. Read like `canvas_shader_copy`; `DRAGONFRUIT_SHADER_ASYNC` wins over it the same way |
| `canvas_placement` | `semiauto-center` | Where a new window lands. `semiauto-center` (the middle of the view, or the nearest free spot around it; before the rename it was called `center`, and an older config is renamed for you), `semiauto-cursor` (the same around the pointer instead of the middle of the view), `center` and `cursor` (exactly in the middle of the view or at the pointer, even on top of other windows), or one of the `auto` modes, which grow the window cluster's perimeter as little as possible: `auto-focused` (beside the focused window; `auto` is the same), `auto-recent` (beside the window you were working in, so a burst of new windows gathers around it), `auto-compact` (anywhere on the cluster, looking one window ahead) |
| `canvas_follow_focus` | `0` | Pan the camera to whatever takes focus |
| `canvas_follow_focus_delay` | `0` | Debounce for the above, in ms |
| `canvas_follow_new_windows` | `0` | Pan the camera to a newly opened window, even with `canvas_follow_focus` off |
| `canvas_focus_dir_from` | `focused` | Where `canvas_focus_dir` steps from: `focused` (the focused window) or `center` (the window nearest the middle of the view, so after panning away the keys move from what you're looking at; it centres the camera on each window it moves to, so the next press starts there) |
| `canvas_spawn_width` | *(half the view)* | Width of a new window. Above `1`: canvas units, which are pixels at 100% zoom, borders included. `1` or below: a share of the usable screen at 100%, so `0.5` is half. Unset or `0` is half of what is in view, so zoomed out windows open larger |
| `canvas_spawn_height` | *(half the view)* | The same for height |
| `canvas_zoom_step` | `112` | Percent per zoom notch |
| `canvas_camera_friction` | `6` | How fast the camera slows down after a fling or a pan key, as a decay per second. A fling of speed v coasts v / friction further, so `12` stops twice as soon |
| `canvas_camera_fling` | `1` | How much of the release speed a drag or swipe of the canvas keeps, as a factor. `2` flings twice as far, `0` stops where you let go |
| `canvas_camera_fling_window` | `50` | Milliseconds: a release later than this after the last motion does not fling, so holding still before you let go stops the canvas |
| `canvas_camera_pan_accel` | `6000` | Acceleration of a held `canvas_pan` key, in pixels per second squared. The top speed is this over `canvas_camera_friction`, so 1000 px/s by default |
| `canvas_camera_rest_speed` | `8` | Pixels per second under which a coasting camera stops |
| `canvas_camera_fly_duration` | `0` | Milliseconds of a camera flight (`canvas_center_window`, follow focus, a jump). `0` uses `animation_duration_move` |
| `canvas_window_fling` | `0` | Window physics: a move drag of a canvas window released while the pointer still moves flings the window on with this share of its speed. The spot where it would stop is snapped at the release, as a drop there would be (see `enable_floating_snap`), and the window eases straight to that spot, so it does not jump at the end. `1` keeps the full speed, `0` (the default) drops it where you let go. The selected windows go along |
| `canvas_window_friction` | `6` | How fast a flung window slows down, as a decay per second. A window flung at speed v coasts v / friction further, before the snap |
| `canvas_window_fling_window` | `50` | Milliseconds: a release later than this after the last drag motion does not fling the window |
| `canvas_window_rest_speed` | `8` | Pixels per second: a release slower than this does not fling the window |
| `canvas_snap_no_overlap` | `0` | Refuse a snap that would land on top of another window |
| `canvas_resize_snap` | `move` | What releasing a resize near a neighbour does: `move` the window to rest beside it (a window with a neighbour on the other side too, or between two neighbours, is not moved: the dragged edges snap), snap only the dragged `edge`s, or `off`. The highlight box previews it |
| `drag_corner` | `3` | Which edges a resize drag from inside a window moves (`moveresize,curresize`, `canvas_resize_drag`, a swipe resize). As in Mango, `0` to `3` is a fixed corner (top left, top right, bottom left, bottom right) and `4` the nearest corner. Dragonfruit adds `5`: the nearest of 8 handles. The window is cut in thirds each way. A corner part moves two edges, a side part only that edge, and the middle the nearest side. A press on the border itself always moves the edge under the pointer |
| `canvas_chord_timeout` | `250` | How long, in milliseconds, a press of the first button of a [mouse chord](#mouse-chords) waits for the second button before it goes to the app. `0` turns chords off. Only buttons that start a `canvas_chord` wait |
| `canvas_precompute` | `1` | Keep the finished cascade positions and the auto-placement spots computed in the background, so `canvas_cascade` and new windows apply them instantly |
| `canvas_cluster_max_distance` | `128` | Largest empty gap (canvas units) that still connects two windows into one cluster. `snap` means only windows resting at the tiling gap |
| `canvas_cluster_min_size` | `3` | Fewest windows that make a cluster (minimum 1). Smaller groups are loose |
| `canvas_cascade_scope` | `cluster` | `canvas_cascade` packs the focused window's cluster (`cluster`) or everything (`all`). It packs everything anyway with one cluster or none, when every window is its own cluster, or when the focused window is loose. A repacked cluster is shifted just enough to stay clear of the others |
| `canvas_cascade_anchor` | `cluster` | Keep the packed cluster where it was (`cluster`) or centre it on screen (`viewport`) |
| `canvas_overview_mode` | `clusters` | `clusters`: each cluster keeps its layout and the space between clusters is compressed. `windows`: every window is compressed on its own |
| `canvas_overview_compression` | `1200` | Canvas distance below which the overview's log compression is ~1:1 (bigger = gentler) |
| `canvas_overview_spacing` | `24` | Minimum space between clusters (or windows) in the overview |
| `canvas_overview_margin` | `12` | Overview fit margin, percent |
| `canvas_select_enabled` | `1` | Read once, by the [select box migration](#the-select-box-and-the-move-bind). `0` means the move bind drew no box, so the migration adds none |
| `canvas_select_mode` | `intersect` | Select windows the band touches (`intersect`) or wholly contains (`contain`) |
| `canvas_select_clear_on_click` | `1` | A plain click (no drag) on empty canvas clears the selection |
| `canvas_select_window_color` | `canvas_preview_border_color`, else `urgent_color` | Border colour of selected windows. Define it again for [more borders](../visuals/theming.md#multiple-borders) |
| `canvas_preview_color` | `drop_color` | Fill of every preview box |
| `canvas_preview_border_width` | `0` | Border around the boxes (follows zoom). Define it or the colour again for [more borders](../visuals/theming.md#multiple-borders) |
| `canvas_preview_border_color` | `focus_color` | Its colour |
| `canvas_preview_border_radius` | `border_radius` | Corner radius (follows zoom) |
| `canvas_preview_shadow` | `0` | Shadow under the boxes |
| `canvas_preview_shadow_size` / `_blur` / `_color` / `_position_x` / `_position_y` | the `shadows_*` values | Shadow details, same as for windows |
| `canvas_preview_blur` | `0` | Blur what is behind the boxes (global `blur_params_*`) |
| `canvas_desktop_icon_size` | `48` | Size of [desktop icons](#desktop-icons) in canvas units (16 to 512). The cell around each is twice as wide (at least 96) and 48 taller, for the name |
| `canvas_desktop_css` | *(none)* | GTK CSS for the [desktop icons](#desktop-icons), above `~/.config/dragonfruit-desktop/style.css` |
| `canvas_desktop_icon_theme` | *(none)* | Icon theme of the desktop icons. It wins over dragonfruit-desktop's `--icon-theme` |
| `canvas_desktop_grid_snap` | `0` | A desktop icon that comes to rest (a drag, a key move, a drop, a new file) goes to the nearest free point of a grid from the canvas origin. A key move goes at least one grid step, past taken points |
| `canvas_desktop_select_unfocus` | `0` | While desktop icons are selected (a click, the select band, a bind), no window has keyboard focus, and a launcher in on-demand focus mode closes. A click on a window, or `sloppyfocus` as the pointer enters one, focuses it again |
| `canvas_desktop_grid_width` | `0` | Grid step across, canvas units. `0` makes the grid square, the icon cell's longer side |
| `canvas_desktop_grid_height` | `0` | Grid step down. `0` is the same square side |
| `canvas_desktop_animation_duration_exit` / `_curve_exit` | `animation_*_move` | How desktop icons leave while the canvas or workspace overview opens: they shrink and fade. A curve is a cubic bezier like `animation_curve_move`. An overshoot dips them past the end, where they are already gone |
| `canvas_desktop_animation_duration_enter` / `_curve_enter` | `animation_*_move` | How they come back as it closes. An overshoot grows them past their size and back |
| `canvas_desktop_animation_duration_move` / `_curve_move` | `animation_*_move` | How an icon glides to a new spot: a grid snap at the end of a drag, a key move. During a drag it follows the pointer exactly. `animations=0` turns all three off |
| `canvas_dragspawn_snap` | `1` | Each edge of the `canvas_dragspawn` box snaps to a nearby window: a tiling gap outside it, or in line with its edge on the same side. The reach is `snap_distance` canvas units. This key alone turns it on or off; `enable_floating_snap` does not affect it |
| `canvas_dragspawn_cursor` | `crosshair` | The cursor while a dragspawn waits for its press and while it draws its box: an xcursor name from your cursor theme, such as `crosshair` or `cell`. It shows over windows too, for `canvas_dragspawn`, `canvas_dragspawn_on` and the [window rule](#dragspawn-by-window-rule). `none` leaves the cursor of the app or canvas under the pointer while a dragspawn waits. `dfmsg get cursorpos` reports the dragspawn as `waiting` or `drawing` |

## Preview boxes

The snap preview, the select band and the `canvas_dragspawn` box share one
style, the `canvas_preview_*` keys above. Style one and all three change. An
unset key falls back to the matching window option, and an unset
`canvas_preview_color` falls back to `drop_color`. Configs from before this
change used `canvas_drop_*`, `canvas_select_*` and `canvas_dragspawn_*` style
keys. Those keys are gone. `tools/migrate-preview.sed` in the notes repo
renames them.

## New window size

To open windows at one size at every zoom level:

```ini
canvas_spawn_width=0.5
canvas_spawn_height=0.5
```

A `window_rule` can set it per app with `canvas_width` and `canvas_height`,
which take the same values and beat the global keys:

```ini
window_rule=canvas_width:900,canvas_height:600,app_id:foot
```

An app's own minimum and maximum size still apply. `canvas_dragspawn` boxes
and floating windows are not affected; Mango's rule `width` and `height` still
size floating windows.

## Snapping

Snapping uses Mango's own `enable_floating_snap` and `snap_distance`, and it
feels like Mango's too. Drag freely, release, and the window glides into place.
Snapped windows rest the tiling gap apart (`gap_inner_horizontal` side by side, `gap_inner_vertical`
stacked) instead of flush, and `canvas_placement=auto` places new windows at that
same gap. While you drag, a box in `drop_color` shows where the window will snap.
A window dropped slightly into a neighbour gets pushed back out to the gap.

## Actions

Bind these like any other dispatch.

| Dispatch | Arguments | |
|---|---|---|
| `canvas_pan` | `<dx>,<dy>` | Pan while held. **The magnitude is the speed**, so `-9,0` is faster than `-5,0`, and 5 is normal. Only the ratio sets the direction and it's normalised, so a diagonal never outruns an axis. From anything but a held key (`dfmsg`, a mouse, axis or gesture bind) it's one push that coasts to rest |
| `canvas_dragspawn_on` | `<button>,<command>` | Like `canvas_dragspawn`, but it waits for a press of `<button>` (`btn_left`, `btn_right`, `btn_middle`, ...) and leaves all other input alone, so you can pan, zoom, switch tags and click first. A click with `<button>` that draws nothing cancels. A second call replaces the pending command. For launchers and `dfmsg`. To make an app always wait for a box without `dfmsg`, see [Dragspawn by window rule](#dragspawn-by-window-rule) |
| `canvas_move_window` | `<dx>,<dy>[,focused\|selected]` | Move by canvas units. With no third argument it moves the selected windows, or the focused one when none is selected. `client,<id>` over `dfmsg` names one window |
| `canvas_resize_window` | `<dw>,<dh>[,focused\|selected]` | Grow or shrink the right and bottom edges, within the app's own size limits. Same targets |
| `canvas_resize_edge` | `left\|right\|up\|down,<px>[,focused\|selected]` | Move one side out by `<px>` canvas units (in, for a negative number). The side across from it stays where it is, and the other direction does not change. Same targets |
| `canvas_resize_aspect` | `<percent>[,focused\|selected]` | Scale by `<percent>` about the middle of the window, so its shape stays: `110` grows by a tenth, `90` shrinks. The app's size limits hold both sides to the same factor. Same targets |
| `canvas_resize_drag` | `[free\|horizontal\|vertical\|aspect]` | From a `mousebind`: resize the window under the pointer while the button is held, like `moveresize,curresize`. `horizontal` changes only the width, `vertical` only the height, `aspect` keeps the window's shape and follows whichever direction the pointer moved more. Which edge moves follows `drag_corner` (`5` picks one of 8 handles), and `drag_warp_cursor` puts the pointer on it. `horizontal` and `vertical` keep to their axis. When the handle has no edge on that axis, they move the nearest edge on it. When the window is selected, the other selected windows resize with it, as from `canvas_resize_window` and `canvas_resize_aspect`: each keeps its own matching edge, and in `aspect` mode its own shape. This is also true for `moveresize,curresize` |
| `canvas_select_window` | `[toggle\|add\|remove\|only\|none]` | Change the selection with the focused window (or `client,<id>`). Default `toggle`. `none` clears it. On a `mousebind`, the clicked window is the focused one |
| `canvas_select` | — | The selectbox, from a `mousebind`. It starts at the pointer, even over a window. It is the only bind that draws the box |
| `canvas_desktop_select` | `only\|toggle\|add\|remove\|all\|none` | Change which [desktop icons](#desktop-icons) are selected. `only`, `toggle`, `add` and `remove` act on the icon under the pointer, so bind them with `canvas_bind_on=desktop`. Default `only` |
| `canvas_desktop_move` | `<dx>,<dy>` | Move the [desktop icons](#desktop-icons) by canvas units |
| `canvas_desktop_drag` | `[<x>,<y>]` | From a `mousebind`: the [desktop icons](#desktop-icons) follow the pointer until the button is released. The compositor moves them, in the same frame as the pointer. `<x>,<y>` is the canvas point to move them from, default the pointer |
| `canvas_desktop_open` | — | Open the [desktop icons](#desktop-icons) with their default app |
| `canvas_desktop_spawn` | `<command>` | Run a shell command on the [desktop icons](#desktop-icons)' files, which it gets as `"$@"`, in the desktop folder |
| `canvas_drag` | — | Grab the plane with the pointer, release to fling |
| `canvas_dragspawn` | `<command>` | Drag a box, and the command opens its window in that box. From a `mousebind` the press starts the box. From a key bind the next left click starts it. A right click or the same bind again cancels, and a click with no drag opens nothing. The window is matched by process: the command, or a child of it, must open the window within 30 s. A command that hands the window to a running server (`footclient`, a second `firefox`) opens it where `canvas_placement` puts it |
| `canvas_pinch_zoom` | — | For a `gesturebind` on a pinch with direction `alldir`: zoom follows the fingers, and moving them while pinching pans |
| `canvas_zoom` | `<relative>,<percent>` | `0,50` for an absolute 50%, `1,80` for 80% of current |
| `canvas_zoom_in` / `canvas_zoom_out` | — | One notch, for an `axisbind` on the scroll wheel |
| `canvas_center_window` | — | Bring the focused window to the middle |
| `canvas_reset_camera` | — | Glide back to the canvas origin |
| `canvas_focus_dir` | `<dx>,<dy>` | Focus the nearest window in that direction, flying to it if it's off-screen |
| `canvas_overview` | — | Toggle the compressed overview, then click a window to go to it |
| `canvas_jump` | — | The same overview with a letter on each window. Press a letter or click a window to go to it, `Escape` to leave. `togglejump` does the same on the canvas |
| `canvas_cascade` | — | Tidy everything on the current tag into a grid. Windows of the same size trade places so that, together, they travel the shortest distance. The packed shape may also be mirrored, left to right or top to bottom, if that means less travel |

## Moving, resizing and selecting by bind

```ini
bind=SUPER+CTRL,Left,canvas_move_window,-50,0
bind=SUPER+CTRL,Right,canvas_move_window,50,0
bind=SUPER+ALT,Left,canvas_resize_window,-50,0
bind=SUPER+ALT,Right,canvas_resize_window,50,0
bind=SUPER+ALT+SHIFT,Left,canvas_resize_edge,left,50
mousebind=SUPER+ALT,btn_right,canvas_resize_drag,horizontal
bind=SUPER+ALT,equal,canvas_resize_aspect,110
bind=SUPER+ALT,minus,canvas_resize_aspect,90
bind=SUPER,v,canvas_select_window
bind=SUPER+SHIFT,v,canvas_select_window,none
```

These keep a window on the canvas, where Mango's `movewin` makes it float. A
floating window takes the same numbers as screen pixels. Nothing happens while
an overview is open.

## The select box and the move bind

Only `canvas_select` draws the select box. The move bind (`moveresize,curmove`)
on empty canvas used to draw it too, so a config with its own `canvas_select`
bind got a second box. The first time Dragonfruit reads an older config, it
rewrites the move binds that drew the box: a `canvas_select` on the same button
goes above each one, limited to empty canvas, and the move bind is limited to
windows (two binds of one button that both run on empty canvas are a
conflict):

```ini
canvas_bind_on=canvas
mousebind=SUPER,btn_right,canvas_select
canvas_bind_on=window
mousebind=SUPER,btn_right,moveresize,curmove
canvas_bind_on=everywhere
```

A config that binds `canvas_select` itself, or sets
`canvas_select_enabled=0`, is not changed. The old file is kept as
`<config>.bak-select`, and `<config>.select-ok` records that it ran. `-p`
never rewrites a config.

## Selections across tags

The selectbox bind (`canvas_select`) also works
in the workspace overview, on the preview it starts in. A click without a drag
clears the selection. A `canvas_select` in `key_mode=workspace_overview` starts
even on top of a window.

When a selected window changes tag, by `tag`, `tagsilent`, a drag in the
workspace overview or a tag switch during a drag, the other selected windows of
its tag go with it and keep their places relative to it. In the workspace
overview they also lift and follow the pointer with the dragged window, and
each one shows its snap preview, as on the canvas.

## Where a bind works

`canvas_bind_on` limits the binds after it, until the next `canvas_bind_on`:

| Value | The bind runs when the pointer is over |
|---|---|
| `everywhere` (default) | anything |
| `canvas` | empty canvas (the wallpaper counts) |
| `window` | a window |
| `desktop` | a [desktop icon](#desktop-icons) (`-Dcanvas_desktop=true` builds) |

It covers `bind`, `mousebind`, `canvas_chord`, `axisbind` and `gesturebind`. A bar or panel is
neither canvas nor window, and a desktop icon is neither either. A bind that does not match is skipped, so the input
goes on to the next bind or to the app. The same input can have one `canvas`
bind and one `window` bind:

```ini
canvas_bind_on=canvas
mousebind=SUPER,btn_left,canvas_select
canvas_bind_on=window
mousebind=SUPER,btn_left,moveresize,curmove
canvas_bind_on=everywhere
```

As with `key_mode`, set it back to `everywhere` after the group, also before a
`source` line.

## Mouse chords

A mouse chord is two buttons pressed in turn: hold the first button, then
press the second. The idea comes from the window manager hevel. A chord runs a
dispatcher, as a `mousebind` does:

```ini
canvas_chord=MODS,first,second,dispatcher[,args]
```

These chords give hevel's commands:

```ini
# left, then right, drag: draw a box, and foot opens in it
canvas_chord=NONE,btn_left,btn_right,canvas_dragspawn,foot
# right, then left: close the window under the pointer
canvas_chord=NONE,btn_right,btn_left,killclient
# middle, then left, drag: move the window
canvas_chord=NONE,btn_middle,btn_left,moveresize,curmove
# middle, then right, drag: resize the window
canvas_chord=NONE,btn_middle,btn_right,canvas_resize_drag
# right, then middle, drag: move the canvas
canvas_chord=NONE,btn_right,btn_middle,canvas_drag
```

A press of a button that starts a chord does not go to the app at once. It
waits up to `canvas_chord_timeout` milliseconds (250 by default) for the second
button:

- When the second button comes in time, the chord runs, and the app gets
  neither press.
- When you release the first button in time, the app gets the press and the
  release, as a normal click.
- When the pointer moves more than 4 pixels first, the press goes on at once,
  so a drag starts where you pressed.
- When the time runs out, the app gets the press. A drag that holds still until
  then starts late, by that time.

A move, resize, select or dragspawn that a chord starts ends when you release
the second button. A press that a waiting dragspawn takes (`canvas_dragspawn_on`
or the [window rule](#dragspawn-by-window-rule)) does not wait. Only buttons that start a chord, with the modifiers you hold
and where the pointer is (`canvas_bind_on`), wait. All other presses go to the
app at once. The modifiers count at each press.

## Desktop icons

With dragonfruit-desktop running on a `-Dcanvas_desktop=true` build, the
`canvas_desktop_*` dispatches act on its icons. From a `mousebind`, an action is
for the icon under the pointer if that icon is not selected, else for every
selected icon, as in a file manager. From a key bind it is for the selected
icons. A click on an icon that no bind takes keeps the built-in behaviour:
select it, Ctrl+click to add or remove, double-click to open, drag to move the
selected icons themselves. When that drag reaches a window or a panel, the icons
go back and it becomes a drag and drop of the files, to drop on the app.
Shift+drag is a drag and drop from the start. A drag from a
`canvas_desktop_drag` bind, on any button, reaches apps the same way. Dragged icons are drawn over
windows. A drag is
run by the compositor, so the icons follow the pointer in the same frame, and
the dragged icons on screen are drawn as one buffer, so dragging many costs
about as much as dragging one.
While the canvas overview or the workspace overview opens, the icons shrink
and fade out, and they come back as it closes. Both, and an icon gliding to
its spot, are timed by the `canvas_desktop_animation_*` keys.

```ini
canvas_bind_on=desktop
mousebind=NONE,btn_middle,canvas_desktop_select,toggle
mousebind=SUPER,btn_left,canvas_desktop_drag
mousebind=SUPER,btn_right,canvas_desktop_open
canvas_bind_on=everywhere
bind=SUPER+CTRL,a,canvas_desktop_select,all
bind=SUPER+CTRL,Left,canvas_desktop_move,-50,0
bind=SUPER+CTRL,Right,canvas_desktop_move,50,0
bind=SUPER,Delete,canvas_desktop_spawn,gio trash -- "$@"
bind=SUPER,c,canvas_desktop_spawn,wl-copy -- "$*"
```

`canvas_desktop_spawn` runs `sh -c <command> sh <files>`, so `"$@"` is the files
whatever their names, and `$1` the first. It runs in the desktop folder, also
with no file selected. Commas in the command are kept.

## Dragspawn by window rule

`canvas_dragspawn:1` in a `window_rule` makes every window of that app wait for
a box, however the app was started: from a launcher, a terminal, a script or a
server such as `footclient`. No launcher script and no `dfmsg` call are needed:

```ini
window_rule=canvas_dragspawn:1,app_id:^foot$
```

The window opens hidden and without keyboard focus. The next press of
`btn_left` on the canvas draws its box, as `canvas_dragspawn_on` does, and the
window opens in that box with focus, with its normal open animation. Until
that press you can pan, zoom, switch tags and use other windows. Other windows
do not see the waiting window: new windows, snapping and the select box ignore
it. When you draw on another tag or monitor, the window
goes there.

- A click that draws nothing, a second button during the drag, or a
  `canvas_dragspawn` bind shows the window where `canvas_placement` puts it.
- A window that closes before you draw ends the wait.
- While a dragspawn waits, a new window with the rule opens as usual.
- A window that a `canvas_dragspawn` command opened keeps the box you drew
  first, and does not wait again.

## Dragspawn from a launcher

`fuzzel` can hand the app you pick to `canvas_dragspawn_on`, so you then draw
where it opens. Save this as `~/.config/fuzzel/dragspawn-launch` and make it
executable:

```sh
#!/bin/sh
# quote every argument for the compositor's word splitting
cmd=
for a; do
	cmd="$cmd '$(printf %s "$a" | sed "s/'/'\\\\''/g")'"
done
exec dfmsg dispatch "canvas_dragspawn_on,${DRAGSPAWN_BUTTON:-btn_left},$cmd"
```

Then point a fuzzel config at it, and bind `fuzzel --config` with that file:

```ini
include=~/.config/fuzzel/fuzzel.ini
[main]
launch-prefix=/home/you/.config/fuzzel/dragspawn-launch
```

## Trackpad gestures

```ini
gesturebind=none,alldir,3,canvas_drag
gesturebind=SUPER,alldir,3,moveresize,curmove
gesturebind=SUPER+SHIFT,alldir,3,moveresize,curresize
gesturebind=SUPER,alldir,2,canvas_pinch_zoom
```

`canvas_drag` on a swipe grabs the plane like the mouse bind, and lifting
mid-swipe flings it. `moveresize` on a swipe acts on the window under the
pointer and follows the fingers 1:1, so `gesture_swipe_distance` does not
affect it on the canvas. A bound pinch is not passed to apps while its
modifiers are held.

Layout switching is disabled. The canvas is the only layout and every tag starts
on it. `setlayout`, `switch_layout` and a `tag_rule`'s `layout_name` still parse so
a Mango config keeps loading, but they do nothing.
