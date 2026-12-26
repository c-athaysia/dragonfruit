---
title: Mouse & Gestures
description: Configure mouse buttons, scrolling, gestures, and lid switches.
---

## Mouse Bindings

Assign actions to mouse button presses with optional modifier keys.

> **Info:** All of the bindings in this page (`Mouse.bind`, `Axis.bind`, `Gesture.bind`, `Switch.bind`) work in key modes: put them in a `Keys.mode("<name>") { ... }` block, as for key binds. See [Keys: Key Modes](keys.md).

### Syntax

```wren
import "dragonfruit" for Mouse
Mouse.bind("MODIFIERS+BUTTON", "dispatcher")
Mouse.bind("MODIFIERS+BUTTON", ["dispatcher", "arguments"])
Mouse.bind("MODIFIERS+BUTTON", Mouse.canvas, "dispatcher")
```

- **Modifiers**: `SUPER`, `CTRL`, `ALT`, `SHIFT`. Combine with `+` (e.g., `SUPER+CTRL`). Leave them out for a plain click.
- **Scope** (optional): `Mouse.canvas`, `Mouse.window` or `Mouse.desktop` limits the bind to where the pointer is. See [Wren config](../configuration/wren.md).
- **Buttons**: Can be specified in one of the following ways:
  - **Standard Names**: `btn_left`, `btn_right`, `btn_middle`, `btn_side`, `btn_extra`, `btn_forward`, `btn_back`, `btn_task`
  - **Hardware Codes**: `code:NUMBER` (e.g., `code:272`, `code:273`, useful for binding non-standard or extra mouse buttons)

### Examples

```wren
import "dragonfruit" for Mouse
// Window manipulation
Mouse.bind("SUPER+btn_left", ["moveresize", "curmove"])
Mouse.bind("SUPER+btn_right", ["moveresize", "curresize"])
Mouse.bind("SUPER+CTRL+btn_right", "killclient")

Mouse.bind("code:273", ["togglemaximizescreen", "0"])
```

---

## Axis Bindings

Map scroll wheel movements to actions for workspace and window navigation.

### Syntax

```wren
import "dragonfruit" for Axis
Axis.bind("MODIFIERS+DIRECTION", ["dispatcher", "arguments"])
```

- **Direction**: `UP`, `DOWN`, `LEFT`, `RIGHT`

Matched wheel actions use `Axis.bindApplyTimeout`. Lower values apply the
binding more often; higher values apply it less often.

### Examples

```wren
import "dragonfruit" for Axis
Axis.bind("SUPER+UP", "viewtoleft_have_client")
Axis.bind("SUPER+DOWN", "viewtoright_have_client")
```

---

## Gesture Bindings

Enable trackpad swipe and pinch gestures for navigation and window management.

### Syntax

```wren
import "dragonfruit" for Gesture
Gesture.bind("MODIFIERS+DIRECTION", {"fingers": 3}, ["dispatcher", "arguments"])
```

- **Direction**: `up`, `down`, `left`, `right`, `inward`, `outward`, or `alldir` for any
- **Fingers**: `2`, `3` or `4` for swipes, `2` or more for pinches. A
  two-finger swipe is the trackpad's scroll: it runs a `Gesture.bind` when one
  matches and scrolls the client otherwise. `canvas_drag` follows it
  continuously, see
  [Trackpad gestures](../window-management/canvas.md#trackpad-gestures)

> **Info:** Use `Gesture.bind` for all finger gestures. Do not use `Axis.bind`
> for trackpad gestures.

> **Info:** Gestures require proper trackpad configuration. See [Input Devices](../configuration/input.md) for trackpad settings like `Trackpad.tapToClick` and `Trackpad.disableWhileTyping`.

### Pinch bindings

```wren
import "dragonfruit" for Gesture
Gesture.live = 1

// Pinch inward -> open workspace overview
Gesture.bind("inward", {"fingers": 2}, ["enterworkspaceoverview", "all"])

// Pinch outward -> close workspace overview
Gesture.bind("outward", {"fingers": 2}, "leaveworkspaceoverview")
```

### Drag previews for bound gestures

`Gesture.live = 1` shows the transition while dragging for these gesture
binds:

```wren
import "dragonfruit" for Gesture
// right drag -> previous tag
Gesture.bind("right", {"fingers": 4}, "viewprev_have_client")
// left drag -> next tag
Gesture.bind("left", {"fingers": 4}, "viewnext_have_client")

// swipe up -> overview
Gesture.bind("up", {"fingers": 4}, "toggleoverview")
// swipe down -> close overview
Gesture.bind("down", {"fingers": 4}, "toggleoverview")

// swipe up -> workspace overview, needs Animation.enabled = 1
Gesture.bind("up", {"fingers": 4}, "enterworkspaceoverview")
// swipe down -> close workspace overview
Gesture.bind("down", {"fingers": 4}, "leaveworkspaceoverview")
```

Set `Gesture.live = 0` to disable previews and act only on release.

### Examples

```wren
import "dragonfruit" for Gesture
// 2-finger: Window focus while holding the modifier
Gesture.bind("SUPER+left", {"fingers": 2}, ["focusdir", "left"])
Gesture.bind("SUPER+right", {"fingers": 2}, ["focusdir", "right"])

// 3-finger: Window focus
Gesture.bind("left", {"fingers": 3}, ["focusdir", "left"])
Gesture.bind("right", {"fingers": 3}, ["focusdir", "right"])
Gesture.bind("up", {"fingers": 3}, ["focusdir", "up"])
Gesture.bind("down", {"fingers": 3}, ["focusdir", "down"])

// 4-finger: Workspace navigation (right drag -> previous tag, left drag -> next)
Gesture.bind("right", {"fingers": 4}, "viewprev_have_client")
Gesture.bind("left", {"fingers": 4}, "viewnext_have_client")
Gesture.bind("up", {"fingers": 4}, "toggleoverview")
Gesture.bind("down", {"fingers": 4}, "toggleoverview")
```

---

## Switch Bindings

Trigger actions on hardware switch events such as lid open/close, tablet mode,
and keypad slide.

### Syntax

```wren
import "dragonfruit" for Switch
Switch.bind("SWITCH_STATE", "dispatcher")
Switch.bind("SWITCH_STATE", ["dispatcher", "arguments"])
```

Give the arguments only for a dispatcher that needs them.

| Switch state | Meaning |
| :--- | :--- |
| `lid_on` | Lid closed |
| `lid_off` | Lid opened |
| `tablet_on` | Convertible switched to tablet mode |
| `tablet_off` | Convertible left tablet mode |
| `keypad_slide_on` | Sliding keypad exposed |
| `keypad_slide_off` | Sliding keypad hidden |

The Sway-style spellings `lid:on`, `lid:off`, `tablet:on`, `tablet:off`,
`keypad_slide:on`, and `keypad_slide:off` are also accepted.

Each binding matches both the switch type and its state. In particular, a
`lid_on` action is not run when a convertible enters tablet mode.

> **Warning:** Disable system lid handling in `/etc/systemd/logind.conf`:
>
> ```ini
> HandleLidSwitch=ignore
> HandleLidSwitchExternalPower=ignore
> HandleLidSwitchDocked=ignore
> ```

### Examples

```wren
import "dragonfruit" for Switch
Switch.bind("lid_on", ["spawn", "swaylock -f -c 000000"])
Switch.bind("lid_off", ["spawn", "wlr-dpms on"])
Switch.bind("tablet_on", ["spawn", "on-screen-keyboard"])
Switch.bind("tablet_off", ["spawn", "killall on-screen-keyboard"])
```
