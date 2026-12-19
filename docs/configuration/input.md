---
title: Input Devices
description: Configure keyboard layouts, mouse sensitivity, and trackpad gestures.
---

## Device Configuration

The global settings below apply to every device of the corresponding type.
Per-device overrides are covered in the [Device Rules](#device-rules-advanced)
section at the end of this page.

### Keyboard Settings

Control key repeat rates and layout rules.

| Setting | Type | Default | Description |
| :--- | :--- | :--- | :--- |
| `Keyboard.repeatRate` (`repeat_rate`) | `int` | `25` | How many times a key repeats per second. |
| `Keyboard.repeatDelay` (`repeat_delay`) | `int` | `600` | Delay (ms) before a held key starts repeating. |
| `Keyboard.numlockOn` (`numlock_on`) | `0` or `1` | `0` | Enable NumLock on startup. |
| `Keyboard.rules` (`xkb_rules_rules`) | `string` | - | XKB rules file (e.g., `evdev`, `base`). Usually auto-detected. |
| `Keyboard.model` (`xkb_rules_model`) | `string` | - | Keyboard model (e.g., `pc104`, `macbook`). |
| `Keyboard.layout` (`xkb_rules_layout`) | `string` | - | Keyboard layout code (e.g., `us`, `de`, `us,de`). |
| `Keyboard.variant` (`xkb_rules_variant`) | `string` | - | Layout variant (e.g., `dvorak`, `colemak`, `intl`). |
| `Keyboard.options` (`xkb_rules_options`) | `string` | - | XKB options (e.g., `caps:escape`, `ctrl:nocaps`). |

**Example:**

```wren
import "dragonfruit" for Keyboard
Keyboard.repeatRate = 40
Keyboard.repeatDelay = 300
Keyboard.numlockOn = 1
Keyboard.layout = "us,de"
Keyboard.variant = "dvorak"
Keyboard.options = "caps:escape,ctrl:nocaps"
```

---

### Mouse Settings

Configuration for external mice.

| Setting | Default | Description |
| :--- | :--- | :--- |
| `Mouse.naturalScrolling` (`mouse_natural_scrolling`) | `0` | Invert scrolling direction. |
| `Mouse.accelProfile` (`mouse_accel_profile`) | `2` | `0` (None), `1` (Flat), `2` (Adaptive). |
| `Mouse.accelSpeed` (`mouse_accel_speed`) | `0.0` | Speed adjustment (-1.0 to 1.0). |
| `Mouse.leftHanded` (`mouse_left_handed`) | `0` | Swap left and right buttons. |
| `Mouse.middleButtonEmulation` (`mouse_middle_button_emulation`) | `0` | Emulate middle button. |
| `Mouse.scrollMethod` (`mouse_scroll_method`) | `1` | `1` (Two-finger), `2` (Edge), `4` (Button). |
| `Mouse.scrollButton` (`mouse_scroll_button`) | `274` | The button used for button scrolling (272–279). |
| `Mouse.clickMethod` (`mouse_click_method`) | `1` | `1` (Button areas), `2` (Clickfinger). |
| `Mouse.sendEventsMode` (`mouse_send_events_mode`) | `0` | `0` (Enabled), `1` (Disabled), `2` (Disabled on external mouse). |
| `Axis.scrollFactor` (`axis_scroll_factor`) | `1.0` | Scroll factor for axis scroll speed (0.1–10.0). |
---

### Trackpad Settings

Specific settings for laptop trackpads. Some settings may require a relogin to take effect.

| Setting | Default | Description |
| :--- | :--- | :--- |
| `Trackpad.disabled` (`disable_trackpad`) | `0` | Set to `1` to disable the trackpad entirely. |
| `Trackpad.tapToClick` (`tap_to_click`) | `1` | Tap to trigger a left click. |
| `Trackpad.tapAndDrag` (`tap_and_drag`) | `1` | Tap and hold to drag items. |
| `Trackpad.naturalScrolling` (`trackpad_natural_scrolling`) | `0` | Invert scrolling direction (natural scrolling). |
| `Trackpad.accelProfile` (`trackpad_accel_profile`) | `2` | `0` (None), `1` (Flat), `2` (Adaptive). |
| `Trackpad.accelSpeed` (`trackpad_accel_speed`) | `0.0` | Speed adjustment (-1.0 to 1.0). |
| `Trackpad.scrollButton` (`trackpad_scroll_button`) | `274` | The button used for button scrolling (272–279). |
| `Trackpad.scrollMethod` (`trackpad_scroll_method`) | `1` | `1` (Two-finger), `2` (Edge), `4` (Button). |
| `Trackpad.clickMethod` (`trackpad_click_method`) | `1` | `1` (Button areas), `2` (Clickfinger). |
| `Trackpad.sendEventsMode` (`trackpad_send_events_mode`) | `0` | `0` (Enabled), `1` (Disabled), `2` (Disabled on external mouse). |
| `Trackpad.dragLock` (`drag_lock`) | `1` | Lock dragging after tapping. |
| `Trackpad.disableWhileTyping` (`trackpad_disable_while_typing`) | `1` | Disable trackpad while typing. |
| `Trackpad.leftHanded` (`trackpad_left_handed`) | `0` | Swap left/right buttons. |
| `Trackpad.middleButtonEmulation` (`trackpad_middle_button_emulation`) | `0` | Emulate middle button. |
| `Dragonfruit.swipeMinThreshold` (`swipe_min_threshold`) | `1` | Minimum swipe threshold when use gesture. |
| `Gesture.live` (`gesture_live`) | `1` | Drive tag/focus/overview transitions while the fingers are still moving (`1`), instead of only after release (`0`). |
| `Gesture.swipeDistance` (`gesture_swipe_distance`) | `300` | Finger travel (px) that corresponds to one full page transition. |
| `Gesture.swipeCancelRatio` (`gesture_swipe_cancel_ratio`) | `0.5` | Release after dragging or pinching past this fraction of a transition to commit it; below it, the transition animates back. |
| `Gesture.swipeMinSpeedToForce` (`gesture_swipe_min_speed_to_force`) | `10` | Average per-event speed (px) that forces a commit even below the cancel ratio (for quick flicks). |
| `Dragonfruit.buttonMap` (`button_map`) | `0` | `0` (Left/right/middle), `1` (Left/middle/right). |
| `Trackpad.scrollFactor` (`trackpad_scroll_factor`) | `1.0` | Scroll factor for trackpad scroll speed (0.1–10.0). |
---

### Workspace Overview Scroll Deceleration

| Setting | Default | Description |
| :--- | :--- | :--- |
| `WorkspaceOverview.scrollDecelStartInterval` (`workspace_overview_scroll_decel_start_interval`) | `50` | Scroll events faster than this interval are decelerated. Range: 1–1000 ms. |
| `WorkspaceOverview.scrollDecelGain` (`workspace_overview_scroll_decel_gain`) | `0.5` | Deceleration strength. Lower values are slower; `1.0` disables deceleration. Range: 0.0–1.0. |

```wren
import "dragonfruit" for WorkspaceOverview
WorkspaceOverview.scrollDecelStartInterval = 50
WorkspaceOverview.scrollDecelGain = "0.5"
```

Lower `WorkspaceOverview.scrollDecelGain` for stronger deceleration.
Increase `WorkspaceOverview.scrollDecelStartInterval` to start decelerating
at a slower scroll speed.

### Touchscreen Settings

Settings for touchscreen devices. Touch input is forwarded to clients
that support the `wl_touch` protocol; otherwise it falls back to mouse
emulation so the touchscreen keeps working with non-touch clients.

| Setting | Default | Description |
| :--- | :--- | :--- |
| `Touch.enable` (`touch_enable`) | `1` | Set to `0` to completely disable touchscreen support. |
| `Touch.enableMouseEmulation` (`touch_enable_mouse_emulation`) | `0` | When `1`, touch events landing on surfaces that do not accept touch are emulated as left mouse button clicks/moves. Set to `0` to disable emulation (such touches are ignored). |

By default a touchscreen is restricted to the current screen (the monitor that
currently has focus). To pin a specific touch device to a fixed output, use the
`monitor` [device rule](#device-rules-advanced) option.

---

**Detailed descriptions:**

- `scroll_button` values (use `Mouse.scrollButton` / `Trackpad.scrollButton`):
  - `272` — Left button.
  - `273` — Right button.
  - `274` — Middle button.
  - `275` — Side button.
  - `276` — Extra button.
  - `277` — Forward button.
  - `278` — Back button.
  - `279` — Task button.

- `scroll_method` values (use `Mouse.scrollMethod` / `Trackpad.scrollMethod`):
  - `0` — Never send scroll events (no scrolling).
  - `1` — Two-finger scrolling: send scroll events when two fingers are logically down on the device.
  - `2` — Edge scrolling: send scroll events when a finger moves along the bottom or right edge.
  - `4` — Button scrolling: send scroll events when a button is held and the device moves along a scroll axis.

- `click_method` values (use `Mouse.clickMethod` / `Trackpad.clickMethod`):
  - `0` — No software click emulation.
  - `1` — Button areas: use software-defined areas on the trackpad to generate button events.
  - `2` — Clickfinger: the number of fingers determines which button is pressed.

- `Mouse.accelProfile` or `trackpad_scroll_profile` values:
  - `0` — No acceleration.
  - `1` — Flat: no dynamic acceleration. Pointer speed = original input speed × (1 + `Mouse.accelSpeed`).
  - `2` — Adaptive: slow movement results in less acceleration, fast movement results in more.

- `Dragonfruit.buttonMap` values:
  - `0` — 1/2/3 finger tap maps to left / right / middle.
  - `1` — 1/2/3 finger tap maps to left / middle / right.

- `Dragonfruit.sendEventsMode` values (use `Mouse.sendEventsMode` / `Trackpad.sendEventsMode`):
  - `0` — Send events from this device normally.
  - `1` — Do not send events from this device.
  - `2` — Disable this device when an external pointer device is plugged in.

---
---

## Keyboard Layout Switching

To bind multiple layouts and toggle between them, define the layouts in `Keyboard.layout` and use `Keyboard.options` to set a toggle key combination. Then bind `switch_keyboard_layout` to trigger a switch.

```wren
import "dragonfruit" for Keyboard
// Define two layouts: US QWERTY and US Dvorak
Keyboard.layout = "us,us"
Keyboard.variant = ",dvorak"
Keyboard.options = "grp:lalt_lshift_toggle"
```

Or bind it manually to a key:

```wren
import "dragonfruit" for Keys
// Bind Alt+Shift_L to cycle keyboard layout
Keys.bind("alt+shift_l", "switch_keyboard_layout")
```

Use `dfmsg get keyboardlayout` to query the current layout.

---

## Input Method Editor (IME)

To use Fcitx5 or IBus, set these environment variables in your config file.

> **Info:** These settings require a restart of the window manager to take effect.

**For Fcitx5:**

```wren
import "dragonfruit" for Dragonfruit
Dragonfruit.env["GTK_IM_MODULE"] = "fcitx"
Dragonfruit.env["QT_IM_MODULE"] = "fcitx"
Dragonfruit.env["QT_IM_MODULES"] = "wayland;fcitx"
Dragonfruit.env["SDL_IM_MODULE"] = "fcitx"
Dragonfruit.env["XMODIFIERS"] = "@im=fcitx"
Dragonfruit.env["GLFW_IM_MODULE"] = "ibus"
```

**For IBus:**

```wren
import "dragonfruit" for Dragonfruit
Dragonfruit.env["GTK_IM_MODULE"] = "ibus"
Dragonfruit.env["QT_IM_MODULE"] = "ibus"
Dragonfruit.env["XMODIFIERS"] = "@im=ibus"
```

---

## Device Rules (Advanced)

The global settings above apply to every device of the corresponding type.
Use `device_rule` to override parameters for a specific device.

**Finding device names:**

The easiest way to get a device's name is to watch for it: run

```bash
dfmsg watch all-devices
```

then use the device (type on a keyboard, move a mouse, scroll a trackpad).
Each event prints the name of the device that triggered it, so you can match
every physical device to its name without guessing. `dfmsg get all-devices`
also lists all connected devices at once if you prefer.

**Syntax:**

```wren
import "dragonfruit" for Dragonfruit
Dragonfruit.option("device_rule", "name:<device-name>,option:value,option:value")
Dragonfruit.option("device_rule", "type:<device-type>,option:value")
```

Put the printed `name` after `name:` (the `identifier` field,
`vendor:product:name`, also works). Use `type:` to match all devices of a
type: `keyboard`, `pointer`, `trackpad`, `touch`, `switch`, `tablet`, `pad`.
The historical spelling `touchpad` is still accepted as a deprecated alias for
`trackpad`.

Exact `name:` matches take priority over `type:` matches; the first matching
rule wins. A rule with keyboard options (`kb_*`, `repeat_*`) turns that
keyboard into an independent keyboard with its own keymap and repeat settings;
unmatched devices stay in the shared, synchronized keyboard group.

**Examples:**

```wren
import "dragonfruit" for Dragonfruit
Dragonfruit.option("device_rule", "name:AT Translated Set 2 keyboard,kb_layout:ru")
Dragonfruit.option("device_rule", "name:A4Tech USB Mouse,natural_scrolling:1,accel_speed:0.1")
Dragonfruit.option("device_rule", "type:trackpad,tap_to_click:1")
Dragonfruit.option("device_rule", "name:ELAN Touchscreen,monitor:HDMI-A-1")
```

Apply changes with `dfmsg dispatch reload_config` or restart Dragonfruit.

### Rule Options

All options are optional; unset options fall back to the global settings.
Keyboard `kb_*` options are independent of the global `xkb_rules_*` settings:
a rule's keymap is compiled only from the options it sets (unset fields use
the XKB defaults), so a rule like `kb_layout:pt` is not affected by a global
`Keyboard.variant`.

| Category | Option | Description |
| :--- | :--- | :--- |
| Keyboard | `kb_layout` | Layout code, e.g. `us`, `ru`, `de` |
| Keyboard | `kb_variant` | Layout variant, e.g. `dvorak`, `colemak` |
| Keyboard | `kb_options` | XKB options, e.g. `caps:escape` |
| Keyboard | `kb_rules` / `kb_model` | XKB rules file / model |
| Keyboard | `repeat_rate` / `repeat_delay` | Key repeat rate / delay |
| Pointer | `accel_speed` | Pointer speed, `-1.0` to `1.0` |
| Pointer | `accel_profile` | `0` none, `1` flat, `2` adaptive |
| Pointer | `natural_scrolling` | `1` inverts scroll direction |
| Pointer | `left_handed` | `1` swaps left/right buttons |
| Trackpad | `tap_to_click` | `1` enables tap-to-click |
| Trackpad | `tap_and_drag` | `1` enables tap-and-drag |
| Trackpad | `scroll_method` | `1` two-finger, `2` edge, `4` button |
| Trackpad | `disable_while_typing` | `1` disables the trackpad while typing |
| Common | `middle_button_emulation` | `1` emulates the middle button |
| Common | `send_events_mode` | `0` enabled, `1` disabled, `2` disabled with external mouse |
| Common | `scroll_button` / `click_method` / `drag_lock` / `button_map` | libinput settings, see descriptions below |
| Touch / tablet | `monitor` | Pin the touch or tablet device to one output. Accepts a [monitor spec](monitors.md#monitor-spec-format); unset follows the current screen |
| Tablet | `map_focus_monitor` | `1` makes the tablet follow the currently focused monitor. Off by default, so a tablet stays unmapped unless `monitor` is also set |

> **Info:** If a rule's keyboard layout fails to compile (e.g. `kb_layout:ru`
> with `kb_variant:dvorak`), Dragonfruit logs an error and falls back to the global
> layout instead of crashing.
