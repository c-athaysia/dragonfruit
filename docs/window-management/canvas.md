---
title: Canvas
description: The infinite canvas, its camera, options and dispatches.
---

## Config file

Dragonfruit reads `~/.config/dragonfruit/config.wren`, else the stock
`/etc/dragonfruit/config.wren`. See [Wren config](../configuration/wren.md).

## Mango compatibility

A Mango `config.conf` is converted to a `config.wren` the first time
Dragonfruit starts without one (see
[Converting a conf file](../configuration/wren.md#converting-a-conf-file)).
Every Mango setting keeps its meaning, and the canvas only adds settings of its
own. If a converted Mango config does not work here, that is a bug, so please
report it.

One Mango setting takes a new value: `Drag.corner = 5` (`drag_corner=5`). Mango
reads it as `4`, the nearest corner.

## Canvas options

| Setting | Default | What it does |
|---|---|---|
| `Canvas.shader` (`canvas_shader`) | *(none)* | `grain`, `dots`, `plus`, or a path to your own `.glsl`. On NVIDIA's proprietary driver it is drawn through a private context and a CPU copy, which avoids a driver leak. The CPU copy is read back asynchronously (one frame late, shifted to stay lined up while panning) |
| `Canvas.shaderDir` (`canvas_shader_dir`) | *(none)* | A directory that is searched first for a shader name such as `grain` (`<dir>/grain.glsl`), before the installed shaders |
| `Canvas.shaderCopy` (`canvas_shader_copy`) | `auto` | `1` draws the shader through the CPU copy, `0` directly, `auto` uses the copy on NVIDIA's proprietary driver only. Read when the first shader frame is drawn, so a change needs a restart |
| `Canvas.shaderAsync` (`canvas_shader_async`) | `1` | `0` uses the older synchronous readback for the CPU copy. Read like `Canvas.shaderCopy` |
| `Canvas.placement` (`canvas_placement`) | `semiauto-center` | Where a new window lands. `semiauto-center` (the middle of the view, or the nearest free spot around it; before the rename it was called `center`, and an older config is renamed when it is converted), `semiauto-cursor` (the same around the pointer instead of the middle of the view), `center` and `cursor` (exactly in the middle of the view or at the pointer, even on top of other windows), or one of the `auto` modes, which grow the window cluster's perimeter as little as possible: `auto-focused` (beside the focused window; `auto` is the same), `auto-recent` (beside the window you were working in, so a burst of new windows gathers around it), `auto-compact` (anywhere on the cluster, looking one window ahead) |
| `Canvas.followFocus` (`canvas_follow_focus`) | `0` | Pan the camera to whatever takes focus |
| `Canvas.followFocusDelay` (`canvas_follow_focus_delay`) | `0` | Debounce for the above, in ms |
| `Canvas.followNewWindows` (`canvas_follow_new_windows`) | `0` | Pan the camera to a newly opened window, even with `canvas_follow_focus` off. A window that waits for its dragspawn box is followed when it opens, not before |
| `Canvas.focusDirFrom` (`canvas_focus_dir_from`) | `focused` | Where `canvas_focus_dir` steps from: `focused` (the focused window) or `center` (the window nearest the middle of the view, so after panning away the keys move from what you're looking at; it centres the camera on each window it moves to, so the next press starts there) |
| `Canvas.spawnWidth` (`canvas_spawn_width`) | *(half the view)* | Width of a new window. Above `1`: canvas units, which are pixels at 100% zoom, borders included. `1` or below: a share of the usable screen at 100%, so `0.5` is half. Unset or `0` is half of what is in view, so zoomed out windows open larger |
| `Canvas.spawnHeight` (`canvas_spawn_height`) | *(half the view)* | The same for height |
| `Canvas.zoomStep` (`canvas_zoom_step`) | `112` | Percent per zoom notch |
| `Canvas.cameraFriction` (`canvas_camera_friction`) | `6` | How fast the camera slows down after a fling or a pan key, as a decay per second. A fling of speed v coasts v / friction further, so `12` stops twice as soon |
| `Canvas.cameraFling` (`canvas_camera_fling`) | `1` | How much of the release speed a drag or swipe of the canvas keeps, as a factor. `2` flings twice as far, `0` stops where you let go |
| `Canvas.cameraFlingWindow` (`canvas_camera_fling_window`) | `50` | Milliseconds: a release later than this after the last motion does not fling, so holding still before you let go stops the canvas |
| `Canvas.cameraPanAccel` (`canvas_camera_pan_accel`) | `6000` | Acceleration of a held `canvas_pan` key, in pixels per second squared. The top speed is this over `canvas_camera_friction`, so 1000 px/s by default |
| `Canvas.cameraRestSpeed` (`canvas_camera_rest_speed`) | `8` | Pixels per second under which a coasting camera stops |
| `Canvas.cameraFlyDuration` (`canvas_camera_fly_duration`) | `0` | Milliseconds of a camera flight (`canvas_center_window`, follow focus, a jump). `0` uses `animation_duration_move` |
| `Canvas.windowFling` (`canvas_window_fling`) | `0` | Window physics: a move drag of a canvas window released while the pointer still moves flings the window on with this share of its speed. The spot where it would stop is snapped at the release, as a drop there would be (see `enable_floating_snap`), and the window eases straight to that spot, so it does not jump at the end. `1` keeps the full speed, `0` (the default) drops it where you let go. The selected windows go along |
| `Canvas.windowFriction` (`canvas_window_friction`) | `6` | How fast a flung window slows down, as a decay per second. A window flung at speed v coasts v / friction further, before the snap. A `canvas_move_window` coasts with it too |
| `Canvas.windowFlingWindow` (`canvas_window_fling_window`) | `50` | Milliseconds: a release later than this after the last drag motion does not fling the window |
| `Canvas.windowRestSpeed` (`canvas_window_rest_speed`) | `8` | Pixels per second: a release slower than this does not fling the window |
| `Canvas.snapNoOverlap` (`canvas_snap_no_overlap`) | `0` | Refuse a snap that would land on top of another window |
| `Canvas.resizeSnap` (`canvas_resize_snap`) | `move` | What releasing a resize near a neighbour does: `move` the window to rest beside it (a window with a neighbour on the other side too, or between two neighbours, is not moved: the dragged edges snap), snap only the dragged `edge`s, or `off`. The highlight box previews it |
| `Drag.corner` (`drag_corner`) | `3` | Which edges a resize drag from inside a window moves (`moveresize,curresize`, `canvas_resize_drag`, a swipe resize). As in Mango, `0` to `3` is a fixed corner (top left, top right, bottom left, bottom right) and `4` the nearest corner. Dragonfruit adds `5`: the nearest of 8 handles. The window is cut in thirds each way. A corner part moves two edges, a side part only that edge, and the middle the nearest side. A press on the border itself always moves the edge under the pointer |
| `Canvas.chordTimeout` (`canvas_chord_timeout`) | `250` | How long, in milliseconds, a press of the first button of a [mouse chord](#mouse-chords) waits for the second button before it goes to the app. `0` turns chords off. Only buttons that start a `canvas_chord` wait |
| `Canvas.precompute` (`canvas_precompute`) | `1` | Keep the finished cascade positions and the auto-placement spots computed in the background, so `canvas_cascade` and new windows apply them instantly |
| `Canvas.clusterMaxDistance` (`canvas_cluster_max_distance`) | `128` | Largest empty gap (canvas units) that still connects two windows into one cluster. `snap` means only windows resting at the tiling gap |
| `Canvas.clusterMinSize` (`canvas_cluster_min_size`) | `3` | Fewest windows that make a cluster (minimum 1). Smaller groups are loose |
| `Canvas.cascadeScope` (`canvas_cascade_scope`) | `cluster` | `canvas_cascade` packs the focused window's cluster (`cluster`) or everything (`all`). It packs everything anyway with one cluster or none, when every window is its own cluster, or when the focused window is loose. A repacked cluster is shifted just enough to stay clear of the others |
| `Canvas.cascadeAnchor` (`canvas_cascade_anchor`) | `cluster` | Keep the packed cluster where it was (`cluster`) or centre it on screen (`viewport`). With `cluster` the camera goes with the focused window, so that window keeps its place on screen |
| `Canvas.overviewMode` (`canvas_overview_mode`) | `clusters` | `clusters`: each cluster keeps its layout and the space between clusters is compressed. `windows`: every window is compressed on its own |
| `Canvas.overviewCompression` (`canvas_overview_compression`) | `1200` | Canvas distance below which the overview's log compression is ~1:1 (bigger = gentler) |
| `Canvas.overviewSpacing` (`canvas_overview_spacing`) | `24` | Minimum space between clusters (or windows) in the overview |
| `Canvas.overviewMargin` (`canvas_overview_margin`) | `12` | Overview fit margin, percent |
| `Canvas.selectEnabled` (`canvas_select_enabled`) | `1` | Read once, by the [select box migration](#the-select-box-and-the-move-bind). `0` means the move bind drew no box, so the migration adds none |
| `Canvas.selectMode` (`canvas_select_mode`) | `intersect` | Select windows the band touches (`intersect`) or wholly contains (`contain`) |
| `Canvas.selectClearOnClick` (`canvas_select_clear_on_click`) | `1` | A plain click (no drag) on empty canvas clears the selection |
| `Canvas.selectWindowColor` (`canvas_select_window_color`) | `canvas_preview_border_color`, else `urgent_color` | Border colour of selected windows. Define it again for [more borders](../visuals/theming.md#multiple-borders) |
| `Canvas.previewColor` (`canvas_preview_color`) | `drop_color` | Fill of every preview box |
| `Canvas.previewBorderWidth` (`canvas_preview_border_width`) | `0` | Border around the boxes (follows zoom). Define it or the colour again for [more borders](../visuals/theming.md#multiple-borders) |
| `Canvas.previewBorderColor` (`canvas_preview_border_color`) | `focus_color` | Its colour |
| `Canvas.previewBorderRadius` (`canvas_preview_border_radius`) | `border_radius` | Corner radius (follows zoom) |
| `Canvas.previewShadow` (`canvas_preview_shadow`) | `0` | Shadow under the boxes |
| `canvas_preview_shadow_size` / `_blur` / `_color` / `_position_x` / `_position_y` | the `shadows_*` values | Shadow details, same as for windows |
| `Canvas.previewBlur` (`canvas_preview_blur`) | `0` | Blur what is behind the boxes (global `blur_params_*`) |
| `Desktop.iconSize` (`canvas_desktop_icon_size`) | `48` | Size of [desktop icons](#desktop-icons) in canvas units (16 to 512). The cell around each is twice as wide (at least 96) and 48 taller, for the name |
| `Desktop.css` (`canvas_desktop_css`) | *(none)* | GTK CSS for the [desktop icons](#desktop-icons), above `~/.config/dragonfruit-desktop/style.css` |
| `Desktop.iconTheme` (`canvas_desktop_icon_theme`) | *(none)* | Icon theme of the desktop icons. It wins over dragonfruit-desktop's `--icon-theme` |
| `Desktop.gridSnap` (`canvas_desktop_grid_snap`) | `0` | A desktop icon that comes to rest (a drag, a key move, a drop, a new file) goes to the nearest free point of a grid from the canvas origin. A key move goes at least one grid step, past taken points |
| `Desktop.selectUnfocus` (`canvas_desktop_select_unfocus`) | `0` | While desktop icons are selected (a click, the select band, a bind), no window has keyboard focus, and a launcher in on-demand focus mode closes. A click on a window, or `sloppyfocus` as the pointer enters one, focuses it again |
| `Desktop.gridWidth` (`canvas_desktop_grid_width`) | `0` | Grid step across, canvas units. `0` makes the grid square, the icon cell's longer side |
| `Desktop.gridHeight` (`canvas_desktop_grid_height`) | `0` | Grid step down. `0` is the same square side |
| `canvas_desktop_animation_duration_exit` / `_curve_exit` | `animation_*_move` | How desktop icons leave while the canvas or workspace overview opens: they shrink and fade. A curve is a cubic bezier like `animation_curve_move`. An overshoot dips them past the end, where they are already gone |
| `canvas_desktop_animation_duration_enter` / `_curve_enter` | `animation_*_move` | How they come back as it closes. An overshoot grows them past their size and back |
| `canvas_desktop_animation_duration_move` / `_curve_move` | `animation_*_move` | How an icon glides to a new spot: a grid snap at the end of a drag, a key move. During a drag it follows the pointer exactly. `Animation.enabled = 0` turns all three off |
| `Canvas.dragspawnSnap` (`canvas_dragspawn_snap`) | `1` | Each edge of the `canvas_dragspawn` box snaps to a nearby window: a tiling gap outside it, or in line with its edge on the same side. The reach is `snap_distance` canvas units. This key alone turns it on or off; `enable_floating_snap` does not affect it |
| `Canvas.dragspawnCursor` (`canvas_dragspawn_cursor`) | `crosshair` | The cursor while a dragspawn waits for its press and while it draws its box: an xcursor name from your cursor theme, such as `crosshair` or `cell`. It shows over windows too, for `canvas_dragspawn`, `canvas_dragspawn_on` and the [window rule](#dragspawn-by-window-rule). `none` leaves the cursor of the app or canvas under the pointer while a dragspawn waits. `dfmsg get cursorpos` reports the dragspawn as `waiting` or `drawing` |
| `Canvas.dragspawnButton` (`canvas_dragspawn_button`) | `btn_left` | The button a waiting dragspawn (the `canvas_dragspawn` window rule, `canvas_dragspawn_on`) draws its box with by itself. `none` leaves it to a `canvas_dragspawn_box` bind with the `dragspawn` [scope](#where-a-bind-works) |
| `Canvas.dragspawnMinSize` (`canvas_dragspawn_min_size`) | `20` | A drag smaller than this many screen pixels either way, a click too, cancels the dragspawn: nothing opens, and a window that waited is closed. `0` turns it off, and then a click opens a waiting window where placement puts it |
| `Canvas.cancelKey` (`canvas_cancel_key`) | `Escape` | The key that [cancels](#cancel) what is open or held. A key with modifiers (`SUPER+Escape`), a keycode (`code:9`), or `none` |
| `Canvas.<kind>CancelKey` (`canvas_<kind>_cancel_key`) | unset | The [cancel](#cancel) key of one kind only, in place of `Canvas.cancelKey`. `none` turns it off for that kind |

## Preview boxes

The snap preview, the select band and the `canvas_dragspawn` box share one
style, the `canvas_preview_*` keys above. Style one and all three change. An
unset key falls back to the matching window option, and an unset
`Canvas.previewColor` falls back to `Dragonfruit.dropColor`. Configs from before this
change used `canvas_drop_*`, `canvas_select_*` and `canvas_dragspawn_*` style
keys. Those keys are gone. `tools/migrate-preview.sed` in the notes repo
renames them.

## New window size

To open windows at one size at every zoom level:

```wren
import "dragonfruit" for Canvas
Canvas.spawnWidth = "0.5"
Canvas.spawnHeight = "0.5"
```

A `window_rule` can set it per app with `canvas_width` and `canvas_height`,
which take the same values and beat the global keys:

```wren
import "dragonfruit" for Dragonfruit
Dragonfruit.option("window_rule", "canvas_width:900,canvas_height:600,app_id:foot")
```

An app's own minimum and maximum size still apply. `canvas_dragspawn` boxes
and floating windows are not affected; Mango's rule `width` and `height` still
size floating windows.

## Snapping

Snapping uses Mango's own `Dragonfruit.enableFloatingSnap` and `Dragonfruit.snapDistance`, and it
feels like Mango's too. Drag freely, release, and the window glides into place.
Snapped windows rest the tiling gap apart (`Gap.innerHorizontal` side by side, `Gap.innerVertical`
stacked) instead of flush, and `Canvas.placement = "auto"` places new windows at that
same gap. While you drag, a box in `Dragonfruit.dropColor` shows where the window will snap.
A window dropped slightly into a neighbour gets pushed back out to the gap.

## Actions

Bind these like any other dispatch.

| Dispatch | Arguments | |
|---|---|---|
| `canvas_pan` | `<dx>,<dy>` | Pan while held. **The magnitude is the speed**, so `-9,0` is faster than `-5,0`, and 5 is normal. Only the ratio sets the direction and it's normalised, so a diagonal never outruns an axis. From anything but a held key (`dfmsg`, a mouse, axis or gesture bind) it's one push that coasts to rest |
| `canvas_dragspawn_on` | `<button>,<command>` | Like `canvas_dragspawn`, but it waits for a press of `<button>` (`btn_left`, `btn_right`, `btn_middle`, ...) and leaves all other input alone, so you can pan, zoom, switch tags and click first. A click with `<button>` that draws nothing cancels. A second call replaces the pending command. For launchers and `dfmsg`. To make an app always wait for a box without `dfmsg`, see [Dragspawn by window rule](#dragspawn-by-window-rule) |
| `canvas_move_window` | `<dx>,<dy>[,focused\|selected][,follow]` | Move by canvas units. With no target it moves the selected windows, or the focused one when none is selected. The window coasts there like a flung window, slowed by `canvas_window_friction`, and a second press while it moves adds to the distance. `follow` moves the camera with it, so the window keeps its place on screen. `client,<id>` over `dfmsg` names one window |
| `canvas_pan_window` | `<dx>,<dy>[,focused\|selected][,follow]` | Push the window like `canvas_pan` pushes the camera: while the key is held it speeds up (`canvas_camera_pan_accel`), after the release it coasts and slows down (`canvas_window_friction`). Two held keys add up to a diagonal. When you let go, the spot where the coast would stop is snapped as for a flung window, and the window heads straight there. `dx,dy` is the direction, its length the speed (5 is normal). The targets and `follow` work as for `canvas_move_window`. Without a held key (`dfmsg`, a mouse bind) it is one push. `0,0` on a swipe follows the fingers, see [Trackpad gestures](#trackpad-gestures) |
| `canvas_resize_window` | `<dw>,<dh>[,focused\|selected]` | Grow or shrink the right and bottom edges, within the app's own size limits. Same targets |
| `canvas_resize_edge` | `left\|right\|up\|down,<px>[,focused\|selected]` | Move one side out by `<px>` canvas units (in, for a negative number). The side across from it stays where it is, and the other direction does not change. Same targets |
| `canvas_resize_aspect` | `<percent>[,focused\|selected]` | Scale by `<percent>` about the middle of the window, so its shape stays: `110` grows by a tenth, `90` shrinks. The app's size limits hold both sides to the same factor. Same targets |
| `canvas_resize_drag` | `[free\|horizontal\|vertical\|aspect]` | From a `Mouse.bind`: resize the window under the pointer while the button is held, like `moveresize,curresize`. `horizontal` changes only the width, `vertical` only the height, `aspect` keeps the window's shape and follows whichever direction the pointer moved more. Which edge moves follows `drag_corner` (`5` picks one of 8 handles), and `drag_warp_cursor` puts the pointer on it. `horizontal` and `vertical` keep to their axis. When the handle has no edge on that axis, they move the nearest edge on it. When the window is selected, the other selected windows resize with it, as from `canvas_resize_window` and `canvas_resize_aspect`: each keeps its own matching edge, and in `aspect` mode its own shape. This is also true for `moveresize,curresize` |
| `canvas_select_window` | `[toggle\|add\|remove\|only\|none]` | Change the selection with the focused window (or `client,<id>`). Default `toggle`. `none` clears it. On a `Mouse.bind`, the clicked window is the focused one |
| `canvas_select` | — | The selectbox, from a `Mouse.bind`. It starts at the pointer, even over a window. It is the only bind that draws the box |
| `canvas_desktop_select` | `only\|toggle\|add\|remove\|all\|none` | Change which [desktop icons](#desktop-icons) are selected. `only`, `toggle`, `add` and `remove` act on the icon under the pointer, so bind them with the `Mouse.desktop` scope. Default `only` |
| `canvas_desktop_move` | `<dx>,<dy>` | Move the [desktop icons](#desktop-icons) by canvas units |
| `canvas_desktop_drag` | `[<x>,<y>]` | From a `Mouse.bind`: the [desktop icons](#desktop-icons) follow the pointer until the button is released. The compositor moves them, in the same frame as the pointer. `<x>,<y>` is the canvas point to move them from, default the pointer |
| `canvas_desktop_open` | — | Open the [desktop icons](#desktop-icons) with their default app |
| `canvas_desktop_spawn` | `<command>` | Run a shell command on the [desktop icons](#desktop-icons)' files, which it gets as `"$@"`, in the desktop folder |
| `canvas_drag` | — | Grab the plane with the pointer, release to fling |
| `canvas_dragspawn` | `<command>` | Drag a box, and the command opens its window in that box. From a `Mouse.bind` the press starts the box. From a key bind the next left click starts it. A right click or the same bind again cancels, and a click with no drag opens nothing. The window is matched by process: the command, or a child of it, must open the window within 30 s. A command that hands the window to a running server (`footclient`, a second `firefox`) opens it where `canvas_placement` puts it |
| `canvas_dragspawn_box` | — | From a mouse bind: draw the box of the dragspawn that waits, as its own button would. Give the bind the `dragspawn` scope |
| `canvas_dragspawn_cancel` | — | Cancel the dragspawn that waits or draws: nothing opens, and a window that waited is closed |
| `canvas_cancel` | `[<kind>]` | [Cancel](#cancel) the innermost thing that is open or held, or only one `<kind>` |
| `canvas_pinch_zoom` | — | For a `Gesture.bind` on a pinch with direction `alldir`: zoom follows the fingers, and moving them while pinching pans |
| `canvas_zoom` | `<relative>,<percent>` | `0,50` for an absolute 50%, `1,80` for 80% of current |
| `canvas_zoom_in` / `canvas_zoom_out` | — | One notch, for an `Axis.bind` on the scroll wheel |
| `canvas_center_window` | — | Bring the focused window to the middle |
| `canvas_reset_camera` | — | Glide back to the canvas origin |
| `canvas_focus_dir` | `<dx>,<dy>` | Focus the nearest window in that direction, flying to it if it's off-screen |
| `canvas_overview` | — | Toggle the compressed overview, then click a window to go to it |
| `canvas_jump` | — | The same overview with a letter on each window. Press a letter or click a window to go to it, the [cancel key](#cancel) (`Escape`) to leave. `togglejump` does the same on the canvas |
| `canvas_cascade` | — | Tidy everything on the current tag into a grid. Windows of the same size trade places so that, together, they travel the shortest distance. The packed shape may also be mirrored, left to right or top to bottom, if that means less travel |

## Moving, resizing and selecting by bind

```wren
import "dragonfruit" for Keys, Mouse
Keys.bind("SUPER+CTRL+Left", ["canvas_move_window", "-50,0"])
Keys.bind("SUPER+CTRL+Right", ["canvas_move_window", "50,0"])
Keys.bind("SUPER+CTRL+SHIFT+Right", ["canvas_move_window", "200,0,follow"])
Keys.bind("SUPER+ALT+CTRL+Right", ["canvas_pan_window", "5,0"])
Keys.bind("SUPER+ALT+CTRL+Down", ["canvas_pan_window", "0,5"])
Keys.bind("SUPER+ALT+Left", ["canvas_resize_window", "-50,0"])
Keys.bind("SUPER+ALT+Right", ["canvas_resize_window", "50,0"])
Keys.bind("SUPER+ALT+SHIFT+Left", ["canvas_resize_edge", "left,50"])
Mouse.bind("SUPER+ALT+btn_right", ["canvas_resize_drag", "horizontal"])
Keys.bind("SUPER+ALT+equal", ["canvas_resize_aspect", "110"])
Keys.bind("SUPER+ALT+minus", ["canvas_resize_aspect", "90"])
Keys.bind("SUPER+v", "canvas_select_window")
Keys.bind("SUPER+SHIFT+v", ["canvas_select_window", "none"])
```

These keep a window on the canvas, where Mango's `movewin` makes it float. A
floating window takes the same numbers as screen pixels and moves at once.
Nothing happens while an overview is open.

`canvas_move_window` does not jump: the window coasts to its new place and
slows down, as a flung window does (`canvas_window_friction`), and it lands
exactly the given distance away, with no snap. Press again while it moves and
the distance adds up. With `follow` the camera pans with the window, so the
window stays where it is on screen and the canvas moves under it. Write
`follow` after the target (`200,0,focused,follow`) or in its place
(`200,0,follow`), never after an empty field.

`canvas_move_window` moves by a distance, one step for each press or key
repeat, so holding two keys does not give a diagonal: the keyboard repeats only
the last one. To steer a window with held keys, bind `canvas_pan_window`. It
works like `canvas_pan` for the camera: each held key pushes, the held
directions add up, and the window coasts on after you let go. As with a fling,
the spot where that coast would stop is snapped (`enable_floating_snap`,
`snap_distance`) at the release, so the window heads for its snapped spot from
the start and lands without a jump. A key pressed while it still coasts goes
on from the speed it has. A floating window does not pan.

## The select box and the move bind

Only `canvas_select` draws the select box. The move bind (`moveresize,curmove`)
on empty canvas used to draw it too, so a config with its own `canvas_select`
bind got a second box. The first time Dragonfruit reads an older config, it
rewrites the move binds that drew the box: a `canvas_select` on the same button
goes above each one, limited to empty canvas, and the move bind is limited to
windows (two binds of one button that both run on empty canvas are a
conflict):

```wren
import "dragonfruit" for Mouse
Mouse.bind("SUPER+btn_right", {"scope": "canvas"}, "canvas_select")
Mouse.bind("SUPER+btn_right", {"scope": "window"}, ["moveresize", "curmove"])
```

A config that binds `canvas_select` itself, or sets
`Canvas.selectEnabled = 0`, is not changed. The old file is kept as
`<config>.bak-select`, and `<config>.select-ok` records that it ran. `-p`
never rewrites a config.

## Selections across tags

The selectbox bind (`canvas_select`) also works
in the workspace overview, on the preview it starts in. A click without a drag
clears the selection. A `canvas_select` in `Keys.mode("workspace_overview")` starts
even on top of a window.

When a selected window changes tag, by `tag`, `tagsilent`, a drag in the
workspace overview or a tag switch during a drag, the other selected windows of
its tag go with it and keep their places relative to it. In the workspace
overview they also lift and follow the pointer with the dragged window, and
each one shows its snap preview, as on the canvas.

## Cancel

One key cancels what is open or held: `Escape` by default
(`Canvas.cancelKey`). It ends the innermost of these, and puts back what that
changed:

| Kind | Key setting | A cancel |
|---|---|---|
| `dragspawn` | `Canvas.dragspawnCancelKey` | A box that you draw opens nothing. A window that waits for its box closes |
| `select` | `Canvas.selectCancelKey` | The select box goes, and the selection is what it was before the box. Also in the workspace overview |
| `drag` | `Canvas.dragCancelKey` | A `canvas_drag` pan: the camera flies back to where the drag began |
| `move` | `Canvas.moveCancelKey` | A window drag: the window, and the selected windows that moved with it, go back. No snap, no fling. In the workspace overview the drag drops nothing |
| `resize` | `Canvas.resizeCancelKey` | A resize drag: the size goes back, also on selected windows that resized with it |
| `switcher` | `Canvas.switcherCancelKey` | The switcher closes and the focus stays, as `switcher_close` does. A key without modifiers works with the switcher's modifier down |
| `jump` | `Canvas.jumpCancelKey` | `canvas_jump` closes and the focus stays |
| `overview` | `Canvas.overviewCancelKey` | `canvas_overview` closes, back to the camera it opened from |
| `workspace_overview` | `Canvas.workspaceOverviewCancelKey` | The workspace overview closes onto the workspace and window it opened from. Enter keeps the one you moved to |

A kind's key setting replaces `Canvas.cancelKey` for that kind, and `none`
turns the key off for it. The key of a grab works while its button is down,
and the release of that button then does nothing.

The cancel key runs after the binds of an open view's key mode, such as
`Keys.mode("workspace_overview")`, and before all other binds. While nothing
that it cancels is open or held, the key goes to binds and apps as usual. A
held key cancels one thing: it does not repeat.

`canvas_cancel` cancels from any bind, and `canvas_cancel,<kind>` only that
kind. During a window drag no mouse bind runs, and a second button already
ends a select box or a pan. Thus, give those a key.

```wren
import "dragonfruit" for Canvas, Keys
Canvas.cancelKey = "Escape"
Canvas.overviewCancelKey = "q"
Canvas.switcherCancelKey = "none"
Keys.bind("SUPER+BackSpace", ["canvas_cancel", "dragspawn"])
```

## Where a bind works

The `scope` option of a bind limits where it works. A mouse bind can also
take `Mouse.canvas`, `Mouse.window` or `Mouse.desktop` as its scope:

| Value | The bind runs when the pointer is over |
|---|---|
| `everywhere` (default) | anything |
| `canvas` | empty canvas (the wallpaper counts) |
| `window` | a window |
| `desktop` | a [desktop icon](#desktop-icons) (`-Dcanvas_desktop=true` builds; on other builds it never matches) |
| `dragspawn` | anything, while a dragspawn waits for its box or draws it |

Join them with `and`, `or` and `not` (also `&&`, `||` and `!`) and
parentheses: `"dragspawn and canvas"` works only on empty canvas while a
dragspawn waits, `"canvas and not dragspawn"` only on empty canvas the rest of
the time, `"(window or desktop) and not dragspawn"` works over a window or an
icon. A scope that can never be true, such as `"canvas and window"`, is an
error. With `canvas_bind_on` in a key mode file the same text goes after the
`=`.

It covers `Keys.bind`, `Mouse.bind`, `Mouse.chord`, `Axis.bind` and `Gesture.bind`. A bar or panel is
neither canvas nor window, and a desktop icon is neither either. A bind that does not match is skipped, so the input
goes on to the next bind or to the app. Two binds on the same input conflict
only when there is a moment in which both scopes are true, so the same input
can have one `canvas` bind and one `window` bind:

```wren
import "dragonfruit" for Mouse
Mouse.bind("SUPER+btn_left", Mouse.canvas, "canvas_select")
Mouse.bind("SUPER+btn_left", Mouse.window, ["moveresize", "curmove"])
```

The right button can draw the select box, and draw the box of a window that
waits for its [dragspawn box](#dragspawn-by-window-rule). The
[cancel key](#cancel) closes the waiting window:

```wren
import "dragonfruit" for Canvas, Mouse
Canvas.dragspawnButton = "none"
Mouse.bind("btn_right", {"scope": "canvas and not dragspawn"}, "canvas_select")
Mouse.bind("btn_right", {"scope": "dragspawn and canvas"}, "canvas_dragspawn_box")
```

`"canvas"` alone for the select box would conflict with the second bind: both
would be true on empty canvas while a window waits.

## Mouse chords

A mouse chord is two buttons pressed in turn: hold the first button, then
press the second. The idea comes from the window manager hevel. A chord runs a
dispatcher, as a `Mouse.bind` does:

```wren
import "dragonfruit" for Mouse
Mouse.chord("MODIFIERS+first+second", "dispatcher")
Mouse.chord("MODIFIERS+first+second", ["dispatcher", "arguments"])
```

These chords give hevel's commands:

```wren
import "dragonfruit" for Mouse
// left, then right, drag: draw a box, and foot opens in it
Mouse.chord("btn_left+btn_right", ["canvas_dragspawn", "foot"])
// right, then left: close the window under the pointer
Mouse.chord("btn_right+btn_left", "killclient")
// middle, then left, drag: move the window
Mouse.chord("btn_middle+btn_left", ["moveresize", "curmove"])
// middle, then right, drag: resize the window
Mouse.chord("btn_middle+btn_right", "canvas_resize_drag")
// right, then middle, drag: move the canvas
Mouse.chord("btn_right+btn_middle", "canvas_drag")
```

A press of a button that starts a chord does not go to the app at once. It
waits up to `Canvas.chordTimeout` milliseconds (250 by default) for the second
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
and where the pointer is (the bind's scope), wait. All other presses go to the
app at once. The modifiers count at each press.

## Desktop icons

With dragonfruit-desktop running on a `-Dcanvas_desktop=true` build, the
`canvas_desktop_*` dispatches act on its icons. From a `Mouse.bind`, an action is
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

```wren
import "dragonfruit" for Keys, Mouse
Mouse.bind("btn_middle", {"scope": "desktop"}, ["canvas_desktop_select", "toggle"])
Mouse.bind("SUPER+btn_left", {"scope": "desktop"}, "canvas_desktop_drag")
Mouse.bind("SUPER+btn_right", {"scope": "desktop"}, "canvas_desktop_open")
Keys.bind("SUPER+CTRL+a", ["canvas_desktop_select", "all"])
Keys.bind("SUPER+CTRL+Left", ["canvas_desktop_move", "-50,0"])
Keys.bind("SUPER+CTRL+Right", ["canvas_desktop_move", "50,0"])
Keys.bind("SUPER+Delete", ["canvas_desktop_spawn", "gio trash -- \"$@\""])
Keys.bind("SUPER+c", ["canvas_desktop_spawn", "wl-copy -- \"$*\""])
```

`canvas_desktop_spawn` runs `sh -c <command> sh <files>`, so `"$@"` is the files
whatever their names, and `$1` the first. It runs in the desktop folder, also
with no file selected. Commas in the command are kept.

## Dragspawn by window rule

`canvas_dragspawn:1` in a `window_rule` makes every window of that app wait for
a box, however the app was started: from a launcher, a terminal, a script or a
server such as `footclient`. No launcher script and no `dfmsg` call are needed:

```wren
import "dragonfruit" for Dragonfruit
Dragonfruit.option("window_rule", "canvas_dragspawn:1,app_id:^foot$")
```

The window opens hidden and without keyboard focus. The next press of
`btn_left` on the canvas draws its box, as `canvas_dragspawn_on` does, and the
window opens in that box with focus, with its normal open animation. Until
that press you can pan, zoom, switch tags and use other windows. Other windows
do not see the waiting window: new windows, snapping and the select box ignore
it. When you draw on another tag or monitor, the window
goes there.

- A box smaller than `Canvas.dragspawnMinSize` (a click too), a second
  button during the drag, the [cancel key](#cancel) or `canvas_dragspawn_cancel`
  closes the window.
  With `Canvas.dragspawnMinSize = 0`, a click shows the window where
  `Canvas.placement` puts it.
- A `canvas_dragspawn` bind shows the window where `Canvas.placement` puts it.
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

```wren
import "dragonfruit" for Gesture
Gesture.bind("alldir", {"fingers": 3}, "canvas_drag")
Gesture.bind("SUPER+alldir", {"fingers": 3}, ["moveresize", "curmove"])
Gesture.bind("SUPER+SHIFT+alldir", {"fingers": 3}, ["moveresize", "curresize"])
Gesture.bind("SUPER+alldir", {"fingers": 2}, "canvas_pinch_zoom")
Gesture.bind("alldir", {"fingers": 4}, ["canvas_pan_window", "0,0,focused,follow"])
// two fingers: on empty canvas only, and anywhere with SUPER
Gesture.bind("alldir", {"fingers": 2, "scope": "canvas or desktop"}, "canvas_drag")
Gesture.bind("SUPER+alldir", {"fingers": 2}, "canvas_drag")
```

`canvas_drag` on a swipe grabs the plane like the mouse bind, and lifting
mid-swipe flings it. `moveresize` on a swipe acts on the window under the
pointer and follows the fingers 1:1, so `Gesture.swipeDistance` does not
affect it on the canvas. A bound pinch is not passed to apps while its
modifiers are held.

`canvas_drag` with two fingers takes the trackpad's scroll and moves the plane
with the fingers, whatever `Trackpad.naturalScrolling` is.
`Trackpad.scrollFactor` scales it. The place where the scroll starts decides:
a scroll that starts on a window goes to the app until the fingers lift, and a
pan goes on when a window comes under the pointer. Give the plain bind a scope,
or apps get no scroll at all. It can share its fingers and modifiers with
`canvas_pinch_zoom`.

`canvas_pan_window` with the direction `0,0`, on a swipe of three or more
fingers, moves the window 1:1 with the fingers, wherever the pointer is. The
targets and `follow` work as for a key. When the fingers lift, the window snaps
like a dropped one, and with `Canvas.windowFling` it coasts first.

Layout switching is disabled. The canvas is the only layout and every tag starts
on it. `setlayout`, `switch_layout` and a `tag_rule`'s `layout_name` still parse so
a converted Mango config keeps loading, but they do nothing.
