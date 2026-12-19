---
title: Scratchpad
description: Manage hidden "scratchpad" windows for quick access.
---

Dragonfruit supports two types of scratchpads: the standard pool (Sway-like) and named scratchpads.

## Standard Scratchpad

Any window can be sent to the "scratchpad" pile, which hides it. You can then cycle through them.

**Keybindings:**

```wren
import "dragonfruit" for Keys
// Send current window to scratchpad
Keys.bind("SUPER+i", "minimized")

// Toggle (show/hide) the scratchpad
Keys.bind("ALT+z", "toggle_scratchpad")

// Retrieve window from scratchpad (restore)
Keys.bind("SUPER+SHIFT+i", "restore_minimized")
```

---

## Named Scratchpad

Named scratchpads are bound to specific keys and applications. When triggered, Dragonfruit will either launch the app (if not running) or toggle its visibility.

**1. Define the Window Rule**

You must identify the app using a unique `app_id` or `title` and mark it as a named scratchpad. The application must support setting a custom app_id or title at launch. Common examples:

- `st -c my-appid` — sets the app_id
- `kitty -T my-title` — sets the window title
- `foot --app-id my-appid` — sets the app_id

Use `none` as a placeholder when you only want to match by one field.

```wren
import "dragonfruit" for Dragonfruit
// Match by app_id
Dragonfruit.option("window_rule", "is_named_scratchpad:1,width:1280,height:800,app_id:st-yazi")

// Match by title
Dragonfruit.option("window_rule", "is_named_scratchpad:1,width:1000,height:700,title:kitty-scratch")
```

**2. Bind the Toggle Key**

Format: `Keys.bind("MOD+KEY", ["toggle_named_scratchpad", "app_id,title,command"])`

Use `none` for whichever field you are not matching on.

```wren
import "dragonfruit" for Keys
// Match by app_id: launch 'st' with class 'st-yazi' running 'yazi'
Keys.bind("alt+h", ["toggle_named_scratchpad", "st-yazi,none,st -c st-yazi -e yazi"])

// Match by title: launch 'kitty' with window title 'kitty-scratch'
Keys.bind("alt+k", ["toggle_named_scratchpad", "none,kitty-scratch,kitty -T kitty-scratch"])
```

---

## Appearance

You can customize the size of scratchpad windows relative to the screen.
When a named scratchpad rule does not specify `width` or `height`, its floating
window uses these ratios. An explicit `width` or `height` in the rule takes
precedence.

Setting either ratio to `0` disables forcing that dimension: the window keeps
whatever width or height the application requested (or the size it had before
being sent to the scratchpad). Setting both to `0` leaves the scratchpad size
entirely untouched.

```wren
import "dragonfruit" for Dragonfruit, Scratchpad
Scratchpad.widthRatio = "0.8"
Scratchpad.heightRatio = "0.9"
Scratchpad.color = "0x516c93ff"

// Uses the ratios above because no width or height is set
Dragonfruit.option("window_rule", "is_named_scratchpad:1,app_id:st-yazi")
```

---

## Special Workspace (Tag 0)

The special workspace (Tag 0) provides an overlay workspace of windows that can be summoned anywhere on the canvas. When Tag 0 is active, windows from the underlying workspace remain visible in the background, and all windows on the special workspace are displayed above them.

### Keybindings

```wren
import "dragonfruit" for Keys
// Toggle the special workspace overlay (Tag 0)
Keys.bind("SUPER+s", "toggle_special_tag")

// Move focused window to/from the special workspace
Keys.bind("SUPER+SHIFT+s", "tag_special_tag")

// Silently send active window to the special workspace without switching
Keys.bind("SUPER+CTRL+s", "tag_special_silent")
```

### Window Rules for Special Workspace

You can automatically assign applications to launch directly on the special workspace using `tags:0`:

```wren
import "dragonfruit" for Dragonfruit
// Automatically open Spotify and Discord in the special workspace
Dragonfruit.option("window_rule", "tags:0,app_id:spotify")
Dragonfruit.option("window_rule", "tags:0,app_id:discord")
```

### Configuration Options

You can configure background dimming and custom layout gaps for the special workspace:

```wren
import "dragonfruit" for Special
// Background dim level when special workspace is active (0.0 to 1.0, default 0.5)
Special.dim = "0.5"

// Inner and outer gaps for windows on the special workspace
Special.gapInnerHorizontal = 10
Special.gapInnerVertical = 10
Special.gapOuterHorizontal = 20
Special.gapOuterVertical = 20

// Gather special tag windows from all monitors on the active monitor
Special.tagCrossMonitor = 0
```

With `Special.tagCrossMonitor = 1`, opening the special workspace or moving a
window into it also migrates special-tag windows from other monitors and copies
their special-tag layout. Floating windows are rescaled and centered for the
target monitor.
