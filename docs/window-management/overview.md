---
title: Overview
description: The canvas overview, the Mango overview names, hot area, and the window switcher.
---

Dragonfruit has one overview: the canvas overview. It shows the whole canvas,
with distances compressed logarithmically, so every window is on the screen.
See [Canvas](canvas.md) for how it looks and moves. The cancel key (`Escape`,
see [Cancel](canvas.md#cancel)) closes it, the workspace overview, the
switcher and jump hints, each with its own key if you set one.

| Mode | Command |
| :--- | :--- |
| Canvas overview | `canvas_overview` |
| Canvas overview with jump hints | `canvas_jump` |
| Workspace overview | `toggleworkspaceoverview` |
| Switcher | `switcher` |

There is also a separate workspace overview. It renders each tag to an offscreen
workspace texture and lets windows be dragged between the visible workspace
previews.

The keybindings below are examples; replace the shortcuts with ones that are
free in your configuration. For the complete dispatcher reference, see
[Keybindings](../bindings/keys.md).

## Mango overview commands

Mango's grid overview, jump mode and overcircle are removed. Their commands
still work, so a converted Mango configuration needs no change:

| Command | Does |
| :--- | :--- |
| `toggleoverview` | Same as `canvas_overview`. The argument is ignored. |
| `enteroverview` | Open the canvas overview. Does nothing when it is open. |
| `leaveoverview` | Close the canvas overview. Does nothing when it is closed. |
| `togglejump` | Same as `canvas_jump`. |
| `overcircle` | Open the canvas overview. When it is open, focus the next (`next`, `current_next`) or previous (`prev`, `current_prev`) window. |

Mango's settings for its grid overview also still parse and do nothing here:
`overview_gap_inner`, `overview_gap_outer`, `animation_duration_overview` and
`animation_curve_overview`.

The default configuration has four-finger swipe gestures for the overview:

```wren
import "dragonfruit" for Gesture
Gesture.bind("up", {"fingers": 4}, "enteroverview")
Gesture.bind("down", {"fingers": 4}, "leaveoverview")
```

`Overview.gapInner`, `Overview.gapOuter` and `Dragonfruit.overcircleCenterRatio` are
still accepted, but they have no effect.

### Jump hints

`canvas_jump` puts a one-key hint on each visible window. Press a hint to focus
that window and close the overview. Press `Escape`, the
[cancel key](canvas.md#cancel), to close it without a change. The hint characters come from `Jump.labels`:

```wren
import "dragonfruit" for Jump
Jump.labels = "asdfghjkl"
```

### Hot area

When the pointer goes into the configured corner, the canvas overview opens or
closes.

| Setting | Type | Default | Description |
| :--- | :--- | :--- | :--- |
| `Hotarea.enabled` (`enable_hotarea`) | integer | `0` | Toggle the canvas overview when the pointer enters the configured corner (`0`: disabled, `1`: enabled). |
| `Hotarea.size` (`hotarea_size`) | integer | `10` | Width and height of the hot-area trigger in pixels. Range: 1–1000. |
| `Hotarea.corner` (`hotarea_corner`) | integer | `2` | Trigger corner: `0` top-left, `1` top-right, `2` bottom-left, `3` bottom-right. |
| `Hotarea.disableOnFullscreen` (`hotarea_disable_on_fullscreen`) | integer | `1` | Do not trigger the hot area while a fullscreen window is focused (`0`: disabled, `1`: enabled). |

```wren
import "dragonfruit" for Hotarea
Hotarea.enabled = 1
Hotarea.size = 10
Hotarea.corner = 2
Hotarea.disableOnFullscreen = 1
```

## Workspace Overview

The workspace overview is independent from the canvas overview. Its scope is
selected when opening it: `all` creates one preview for every tag up to
`Tag.num`, including empty workspaces, while `occupied` shows only tags that
contain windows. In `occupied` mode, tags seen at open or selected later with a
`view_*` dispatch remain as previews even after their workspaces become empty.
The default `all` and `occupied` modes use a fitted preview grid. The
`scroll_all` and `scroll_occupied` modes arrange workspaces as a scrolling strip,
similar to the scroller layout with workspaces as its items.
The strip can scroll horizontally or vertically according to
`WorkspaceOverview.scrollDirection`; the selected workspace is centered when
possible. Scrolling and workspace-selection movement use
`Animation.durationWorkspaceOverviewMove` and
`Animation.curveWorkspaceOverviewMove`. The same move animation is used for
workspace layout changes; there is no separate layout animation.

Wheel scrolling uses the
[workspace overview scroll deceleration options](../configuration/input.md#workspace-overview-scroll-deceleration).

Each tag preview mirrors its workspace, including the background wallpaper and
layer-shell surfaces on the `background` and `bottom` layers, such as status
panels. Layer-shell surfaces on the `top` and `overlay` layers stay at their
normal on-screen position, render directly above the workspace overview, and
continue to receive pointer input. Windows use their workspace geometry, so
partially visible windows in scrolling layouts remain partially visible in the
preview. A window that belongs to multiple tags appears in every matching
preview. Window and layer-surface commits refresh the affected previews, and
mapping or closing a window rebuilds the workspace previews automatically.

```wren
import "dragonfruit" for Keys
// All workspaces
Keys.bind("SUPER+Tab", ["toggleworkspaceoverview", "all"])
// Optional binding: occupied workspaces only
Keys.bind("SUPER+SHIFT+Tab", ["toggleworkspaceoverview", "occupied"])
// Optional binding: all workspaces in a scrolling strip
Keys.bind("SUPER+ALT+Tab", ["toggleworkspaceoverview", "scroll_all"])
Keys.bind("SUPER+ALT+Escape", ["leaveworkspaceoverview", ""])
```

| Command | Description |
| :--- | :--- |
| `toggleworkspaceoverview` | Toggle the workspace overview. `all` includes empty tags, `occupied` shows occupied tags only, and `scroll_all` / `scroll_occupied` use the corresponding scrolling layout. |
| `enterworkspaceoverview` | Enter the workspace overview with `all`, `occupied`, `scroll_all`, or `scroll_occupied`. |
| `leaveworkspaceoverview` | Leave the workspace overview without selecting a workspace. |

`toggleworkspaceoverview` and `enterworkspaceoverview` can reverse an in-progress
exit directly from its current zoom position. Toggling during the enter
animation similarly reverses back toward the selected workspace.

Pointer interaction:

| Action | Result |
| :--- | :--- |
| Left click a workspace | Switch to that workspace and leave the overview. |
| Left click a window preview | Switch to its workspace, focus the window, and leave the overview. |
| Drag a window within a workspace | Change its tiling order or floating position. |
| Drag a window to another workspace | Move its tag membership to the drop workspace. |
| Right click a window preview | Close the window. |
| Mouse wheel or horizontal scroll | Move to the previous or next workspace and center it in the scrolling strip. |

The drag source and drop destination may be on different outputs. A drop on a
workspace overview uses the workspace drop rules above; a drop on a normal
output uses the regular window drag-and-drop rules.

When a dragged window is over a tiled target, the preview shows the same
mouse-position-based insert zone used by ordinary drag-to-tile. Dropping uses
that zone's layout-specific insertion rule. The borderless indicator uses the
same `Dragonfruit.dropColor` style as normal layouts.

While dragging a window in scrolling mode, entering the edge in the configured
scroll direction starts a slow automatic scroll. Horizontal mode uses the left
and right edges; vertical mode uses the top and bottom edges.

When a window drag starts, the source workspace immediately lays out again
without that window, so the remaining windows fill the released space before
the drop is committed.

Keyboard interaction:

| Key | Result |
| :--- | :--- |
| Arrow keys or `h`/`j`/`k`/`l` | Select the adjacent workspace preview. |
| Enter | Switch to the selected workspace and leave the overview. |
| Escape | Leave and go back to the workspace and window the overview opened from. This is the [cancel key](canvas.md#cancel). |

While dragging, holding Shift adds the destination tag without removing the
source tag. Holding Ctrl replaces all of the window's tags with the destination
tag. A plain drag removes only the tag represented by the preview that the drag
started from.

### Workspace Overview Bindings

You can change the input of the workspace overview with binds in
`Keys.mode("workspace_overview")`. These binds run before all other binds while
the workspace overview is open. They can be `Keys.bind`, `Mouse.bind`,
`Axis.bind` or `Gesture.bind` binds.

A bind in this key mode replaces the built-in input of the same type. One
`Keys.bind` turns off the built-in keys. One `Mouse.bind` turns off the
built-in buttons. One `Axis.bind` turns off the built-in wheel. The built-in input of the
other types stays on. Input that no bind uses does nothing in the workspace
overview.

| Command | Description |
| :--- | :--- |
| `workspace_overview_close` | Switch to the selected workspace and leave the overview. |
| `workspace_overview_select,<left\|right\|up\|down>` | Select the adjacent workspace preview. |
| `workspace_overview_kill` | Close the window whose preview is under the pointer. |
| `workspace_overview_drag[,replace\|move\|add]` | Start a press at the pointer. A release without motion switches to the workspace under the pointer. A drag moves the window preview under the pointer. |

`workspace_overview_drag` sets what a drop to another workspace does to the tags
of the window:

- `replace`: remove the source tag and add the destination tag.
- `move`: set the destination tag as the only tag.
- `add`: add the destination tag and keep all other tags.
- No argument: Ctrl at the drop does `move`, Shift does `add`, and other drops
  do `replace`.

The release of the button that started the press ends it. If a key, a wheel
or a gesture started the press, the next button release ends it.

These binds do the same as the built-in input. The built-in buttons also
accept modifiers, but a `Mouse.bind` needs the exact modifiers. In the scrolling
layout, the built-in wheel scrolls the strip smoothly.

Your canvas binds do not run in the workspace overview, and its built-in right
click closes the window under the pointer. To use the overview like the
canvas, give it the same buttons. With these binds, `SUPER` and a right drag
move windows, and a right drag draws the select box:

```wren
import "dragonfruit" for Keys, Mouse
Keys.mode("workspace_overview") {
  Mouse.bind("btn_left", "workspace_overview_drag")
  Mouse.bind("SUPER+btn_right", "workspace_overview_drag")
  Mouse.bind("btn_right", "canvas_select")
}
```

A drag of a selected window carries the whole selection: the other selected
windows lift and follow the pointer, each shows its snap preview, and all of
them move to the workspace where you let go.

```wren
import "dragonfruit" for Keys, Mouse
Keys.mode("workspace_overview") {
  Keys.bind("Escape", "workspace_overview_close")
  Keys.bind("Return", "workspace_overview_close")
  Keys.bind("KP_Enter", "workspace_overview_close")
  Keys.bind("Left", ["workspace_overview_select", "left"])
  Keys.bind("Right", ["workspace_overview_select", "right"])
  Keys.bind("Up", ["workspace_overview_select", "up"])
  Keys.bind("Down", ["workspace_overview_select", "down"])
  Keys.bind("h", ["workspace_overview_select", "left"])
  Keys.bind("l", ["workspace_overview_select", "right"])
  Keys.bind("k", ["workspace_overview_select", "up"])
  Keys.bind("j", ["workspace_overview_select", "down"])
  Mouse.bind("btn_left", "workspace_overview_drag")
  Mouse.bind("btn_right", "workspace_overview_kill")
}
```

This example moves windows only with SUPER and the right button. A plain right
click does not close windows. The wheel selects workspaces and the middle
button leaves the overview:

```wren
import "dragonfruit" for Axis, Keys, Mouse
Keys.mode("workspace_overview") {
  Mouse.bind("btn_left", "workspace_overview_drag")
  Mouse.bind("SUPER+btn_right", ["workspace_overview_drag", "move"])
  Mouse.bind("btn_middle", "workspace_overview_close")
  Axis.bind("UP", ["workspace_overview_select", "up"])
  Axis.bind("DOWN", ["workspace_overview_select", "down"])
}
```

With `occupied` scope, kept previews remain empty; otherwise the overview closes
when every workspace becomes empty. `all` scope keeps all previews.

### Configuration

| Setting | Type | Default | Description |
| :--- | :--- | :--- | :--- |
| `WorkspaceOverview.borderWidth` (`workspace_overview_border_width`) | integer | `2` | Width of each workspace preview border and its inset around the preview texture. Range: 0–100. |
| `WorkspaceOverview.gap` (`workspace_overview_gap`) | integer | `5` | Gap between workspace preview cards. Range: 0–1000. |
| `WorkspaceOverview.dragThreshold` (`workspace_overview_drag_threshold`) | integer | `5` | Pointer distance required before a click becomes a window drag. Range: 0–1000. |
| `WorkspaceOverview.occupiedKeepSeenTags` (`workspace_overview_occupied_keep_seen_tags`) | integer | `1` | Keep tags seen at open or through `view_*` while the overview is open. Kept previews remain even if empty. Range: 0–1. |
| `WorkspaceOverview.scrollDirection` (`workspace_overview_scroll_direction`) | string | `vertical` | Scrolling workspace strip direction: `horizontal` or `vertical`. |
| `WorkspaceOverview.scrollRatio` (`workspace_overview_scroll_ratio`) | float | `0.8` | Maximum workspace preview size relative to the monitor in scrolling mode. Range: 0.1–1.0. |
| `WorkspaceOverview.dragScrollSpeed` (`workspace_overview_drag_scroll_speed`) | float | `1.5` | Automatic edge-scroll speed while dragging a window, in workspace strides per second. Range: 0.1–10.0. |
| `WorkspaceOverview.focusedDimOpacity` (`workspace_overview_focused_dim_opacity`) | float | `0.0` | Black overlay opacity on the selected workspace preview. Range: 0–1. |
| `WorkspaceOverview.unfocusedDimOpacity` (`workspace_overview_unfocused_dim_opacity`) | float | `0.2` | Black overlay opacity on unselected workspace previews. Range: 0–1. |
| `Animation.durationWorkspaceOverviewOpen` (`animation_duration_workspace_overview_open`) | integer | `260` | Enter animation duration in milliseconds. Range: 1–50000. |
| `Animation.durationWorkspaceOverviewClose` (`animation_duration_workspace_overview_close`) | integer | `260` | Exit animation duration in milliseconds. Range: 1–50000. |
| `Animation.durationWorkspaceOverviewMove` (`animation_duration_workspace_overview_move`) | integer | `382` | Workspace move animation duration in milliseconds. Range: 1–50000. |
| `Animation.curveWorkspaceOverviewOpen` (`animation_curve_workspace_overview_open`) | string | `0.333333,1.0,0.666667,1.0` | Enter animation. Accepts a named easing or cubic-bezier value. |
| `Animation.curveWorkspaceOverviewClose` (`animation_curve_workspace_overview_close`) | string | `0.333333,1.0,0.666667,1.0` | Exit animation. Accepts a named easing or cubic-bezier value. |
| `Animation.curveWorkspaceOverviewMove` (`animation_curve_workspace_overview_move`) | string | `0.26,0.99,0.26,1.0` | Workspace scrolling and layout-change curve. Accepts a named easing or cubic-bezier value. |

```wren
import "dragonfruit" for Animation, WorkspaceOverview
WorkspaceOverview.borderWidth = 2
WorkspaceOverview.gap = 5
WorkspaceOverview.dragThreshold = 5
WorkspaceOverview.occupiedKeepSeenTags = 1
WorkspaceOverview.scrollDirection = "vertical"
WorkspaceOverview.scrollRatio = "0.8"
WorkspaceOverview.dragScrollSpeed = "1.5"

// Keep the selected workspace clear and dim the other previews
WorkspaceOverview.focusedDimOpacity = "0.0"
WorkspaceOverview.unfocusedDimOpacity = "0.2"
Animation.durationWorkspaceOverviewOpen = 260
Animation.durationWorkspaceOverviewClose = 260
Animation.durationWorkspaceOverviewMove = 382
Animation.curveWorkspaceOverviewOpen = "0.333333,1.0,0.666667,1.0"
Animation.curveWorkspaceOverviewClose = "0.333333,1.0,0.666667,1.0"
Animation.curveWorkspaceOverviewMove = "0.26,0.99,0.26,1.0"
```
## Switcher

The switcher opens a centered panel of live window thumbnails. Use it to cycle
through the current tag, all tags on the current monitor, or all windows on all
monitors. Releasing any modifier key commits the highlighted window.


### Keybindings

```wren
import "dragonfruit" for Keys
// Current tag
Keys.bind("ALT+grave", ["switcher", "next"])
Keys.bind("ALT+SHIFT+grave", ["switcher", "prev"])

// All tags on the current monitor
Keys.bind("SUPER+ALT+grave", ["switcher", "all_tag_next"])
Keys.bind("SUPER+ALT+SHIFT+grave", ["switcher", "all_tag_prev"])

// All monitors and tags
Keys.bind("SUPER+CTRL+ALT+grave", ["switcher", "all_next"])
Keys.bind("SUPER+CTRL+ALT+SHIFT+grave", ["switcher", "all_prev"])
```

| Command | Parameter | Description |
| :--- | :--- | :--- |
| `switcher` | `next` / `prev` | Open or cycle through windows on the current tag. |
| `switcher` | `all_tag_next` / `all_tag_prev` | Open or cycle through every window on the current monitor. |
| `switcher` | `all_next` / `all_prev` | Open or cycle through every window on every monitor. |

### Switcher Bindings

While the switcher is open, the key, mouse, axis and gesture binds in
`Keys.mode("switcher")` run before all other binds.

| Command | Parameter | Description |
| :--- | :--- | :--- |
| `switcher_pick` | `[pointer]` | Focus the highlighted window and close the switcher. |
| `switcher_kill` | `[pointer]` | Close the highlighted window. The switcher stays open. |
| `switcher_close` | - | Close the switcher and keep the current focus. |

With `pointer`, `switcher_pick` and `switcher_kill` use the thumbnail under the
pointer. If no thumbnail is under the pointer, the switcher closes.

One `Mouse.bind` in `Keys.mode("switcher")` turns off the built-in left and right
clicks. Other clicks on the switcher do nothing. Releasing the modifier keys
still commits the highlighted window. These binds do the same as the built-in
clicks:

```wren
import "dragonfruit" for Keys, Mouse
Keys.mode("switcher") {
  Mouse.bind("btn_left", ["switcher_pick", "pointer"])
  Mouse.bind("btn_right", ["switcher_kill", "pointer"])
}
```

The switcher is open while you hold its modifier key. Thus a bind in
`Keys.mode("switcher")` usually includes that modifier:

```wren
import "dragonfruit" for Axis, Keys, Mouse
Keys.mode("switcher") {
  // Close the switcher with Escape
  Keys.bind("ALT+Escape", "switcher_close")
  // Close the highlighted window with q
  Keys.bind("ALT+q", "switcher_kill")
  // Pick with the middle button, close the window with the side button
  Mouse.bind("ALT+btn_middle", ["switcher_pick", "pointer"])
  Mouse.bind("ALT+btn_side", ["switcher_kill", "pointer"])
  // Cycle with the wheel
  Axis.bind("ALT+DOWN", ["switcher", "next"])
  Axis.bind("ALT+UP", ["switcher", "prev"])
}
```

### Configuration

The switcher has no dedicated size or layout options. Its focused thumbnail
frame uses `Border.focusColor`, other thumbnail frames use `Border.color`, and it
shares the title message bar with overcircle.

| Setting | Type | Default | Description |
| :--- | :--- | :--- | :--- |
| `TitleBar.height` (`title_message_bar_height`) | integer | `52` | Height of the highlighted window's title message bar. Set to `0` to disable it. |
| `TitleBar.gap` (`title_message_bar_gap`) | integer | `20` | Gap between the switcher panel and its title message bar. |
| `Border.focusColor` (`focus_color`) | color | `0xc66b25ff` | Frame color of the highlighted thumbnail. |
| `Border.color` (`border_color`) | color | `0x444444ff` | Frame color of the other thumbnails. |

```wren
import "dragonfruit" for Border, TitleBar
TitleBar.height = 52
TitleBar.gap = 20
Border.focusColor = "0xc66b25ff"
Border.color = "0x444444ff"
```

## Mouse Interaction

The canvas overview and the switcher accept direct pointer input:

| Mode | Left click | Right click |
| :--- | :--- | :--- |
| Canvas overview | Focus the clicked window and close the overview. | - |
| Switcher | Commit the clicked thumbnail. | Close the clicked window. |
| Switcher panel background | Close the switcher. | Close the switcher. |

To change the switcher clicks, see [Switcher Bindings](#switcher-bindings).
