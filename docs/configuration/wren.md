---
title: Wren Config
description: Write your configuration as a Wren script in config.wren.
---

Dragonfruit reads its configuration as a script in Wren, a small programming language. One `config.wren` file holds your settings, your binds, your window rules, and the functions that run when something happens. It is the only config format: an old `config.conf` is converted on the first start (see [Converting a conf file](#converting-a-conf-file)).

## Example

This file sets a few options, binds keys, adds a window rule, and sets two borders.

```wren
import "dragonfruit" for Dragonfruit, Canvas, Keys, Mouse, Window, Border, Color, Spawn, Desktop

var mod = "SUPER"
var term = "foot"
var rose = Color.hex("c6a0f6")
var base = Color.hex("1e1e2e")

Dragonfruit.env["MOZ_ENABLE_WAYLAND"] = "1"

Dragonfruit.onStart {
  Spawn.run("swaybg -i ~/Pictures/wall.png -m fill")
}

Canvas.placement = "semiauto-center"
Canvas.zoomStep = 120

Border.layers = [
  {"px": 2, "color": base, "focus": rose},
  {"px": 1, "color": Color.hex("00000080"), "focus": Color.hex("00000080")},
]

Keys.bind("%(mod)+Return") { Spawn.run(term) }
Keys.bind("%(mod)+q", "killclient")
Keys.bind("%(mod)+Tab", "canvas_overview")
for (i in 1..9) {
  Keys.bind("%(mod)+%(i)", ["view", i])
}
Mouse.bind("%(mod)+left", Mouse.canvas, "canvas_select")
Mouse.bind("%(mod)+left", Mouse.window, ["moveresize", "curmove"])

var floaters = ["pavucontrol", "nm-connection-editor"]
Window.onOpen {|w|
  if (floaters.contains(w.appId)) {
    w.isFloating = true
    w.width = 600
    w.height = 400
  }
}

Desktop.iconSize = 64
Desktop.css = ".icon:selected { background: #c6a0f6; }"
```

The first line imports the names the file uses from the `dragonfruit` module. Each name is a class or object that controls one part of the compositor.

## Where the file goes

Put the file at `~/.config/dragonfruit/config.wren`. Without it, Dragonfruit reads the stock config at `/etc/dragonfruit/config.wren`. Dragonfruit reads only this file and the files it imports. It does not read the `style.css` of dragonfruit-desktop or the `DRAGONFRUIT_SHADER_*` environment variables. Put those settings in the script instead.

To use a different file, pass it with `-c`. Dragonfruit picks the format from the extension.

```bash
dragonfruit -c /home/you/wren/laptop.wren
```

## Settings

Every setting is a property of a group object. The group name comes from the start of the Mango key. The rest of the key becomes camelCase.

| Mango key | Wren property |
| :--- | :--- |
| `Canvas.zoomStep` (`canvas_zoom_step`) | `Canvas.zoomStep` |
| `Animation.durationMove` (`animation_duration_move`) | `Animation.durationMove` |
| `Animation.enabled` (`animations`) | `Animation.enabled` |
| `Dragonfruit.sloppyFocus` (`sloppy_focus`) | `Dragonfruit.sloppyFocus` |
| `Drag.corner` (`drag_corner`) | `Drag.corner` |
| `Border.focusColor` (`focus_color`) | `Border.focusColor` |

A key with no group prefix belongs to `Dragonfruit`. A few keys do not follow the pattern, such as `Animation.enabled` and `Border.focusColor`, so the table in the source has their exact names. Setting a property on the wrong group is an error that names the right group, and the rest of the script still runs. For example, `Canvas.durationMove = 300` reports `Canvas has no setting durationMove: use Animation.durationMove.`

```wren
import "dragonfruit" for Canvas, Animation, Dragonfruit

Canvas.zoomStep = 120
Canvas.placement = "semiauto-center"
Animation.durationMove = 300
Animation.enabled = 1
Dragonfruit.sloppyFocus = 0
```

Numbers, strings, and booleans all work. A list becomes a comma separated value, and `true` or `false` becomes `1` or `0`.

Settings change only while the config loads. Put them at the top level of the script, not inside a bind or an event handler.

Programs and dispatchers run the other way. `Spawn.run` and `Dragonfruit.dispatch` work in a bind or a handler, such as `Dragonfruit.onStart`. A top level call stops the load with an error.

For a key that has no property, call `Dragonfruit.option` with the key and the value as text. This works for any key. Rule lines use it, as the next sections show.

```wren
import "dragonfruit" for Dragonfruit

Dragonfruit.option("window_rule", "app_id:pavucontrol,is_floating:1")
```

## Binds

Five classes make binds: `Keys`, `Mouse`, `Axis`, `Gesture`, and `Switch`. The first argument is the key combination. Join modifiers and the key with `+`, as in `"SUPER+q"`.

An action is one of three things:

- A function block. It runs when the bind fires.
- A dispatcher name as a string, such as `"killclient"`.
- A list with a dispatcher name and its arguments, such as `["view", 1]`.

```wren
import "dragonfruit" for Keys, Spawn

var mod = "SUPER"
Keys.bind("%(mod)+Return") { Spawn.run("foot") }
Keys.bind("%(mod)+q", "killclient")
Keys.bind("%(mod)+1", ["view", 1])
```

A third argument is a map of options. The `flags` key takes the same letters as the bind line: `l` for a bind that works while locked, `r` for a release bind, and so on. A gesture takes its finger count with `fingers`.

```wren
import "dragonfruit" for Keys, Gesture, Dragonfruit

Keys.bind("SUPER+r", {"flags": "l"}) { Dragonfruit.dispatch("reload_config") }
Gesture.bind("left", {"fingers": 3}) { Dragonfruit.dispatch("viewtoleft") }
```

A reload that a script asks for, with `reload_config` or `load_config_file`, runs when the bind or handler has returned. When one call asks for more than one reload, only one runs.

Mouse binds, axis binds, and switch binds take the same forms. A mouse bind can also name a scope as its third argument: `Mouse.canvas`, `Mouse.window`, or `Mouse.desktop`. The scope says where the pointer must be for the bind to work. In the options map, `{"scope": "dragspawn and canvas"}` takes a whole [scope expression](../window-management/canvas.md#where-a-bind-works), for any kind of bind.

```wren
import "dragonfruit" for Mouse, Switch, Spawn

Mouse.bind("SUPER+left", Mouse.canvas, "canvas_select")
Switch.bind("lid_on") { Spawn.run("loginctl lock-session") }
```

`Mouse.chord` binds a [mouse chord](../window-management/canvas.md#mouse-chords): hold the first button, then press the second. The combo names both buttons, after any modifiers. It takes a scope and an action as `Mouse.bind` does, and `Canvas.chordTimeout` sets how long the first press waits:

```wren
import "dragonfruit" for Mouse, Canvas

Canvas.chordTimeout = 250
Mouse.chord("left+right", ["canvas_dragspawn", "foot"])
Mouse.chord("middle+left", Mouse.window, ["moveresize", "curmove"])
Mouse.chord("right+left") {|w| w.close() }
```

Some actions grab the pointer or the keyboard for a while, such as `moveresize`, `canvas_drag`, and `canvas_select`. Bind these by name, as a string or a list. A function block does not work for them.

A bind function can take one parameter. Key binds receive the focused window, and mouse binds receive the window under the pointer. Call a method on it:

```wren
import "dragonfruit" for Mouse

Mouse.bind("middle", Mouse.window) {|w| w.dispatch("togglefloating") }
```

To make binds for a key mode, wrap them in `mode`. Each key mode is a name you pick:

```wren
import "dragonfruit" for Keys

Keys.mode("resize") {
  Keys.bind("SUPER+Left", ["resizewin", -10, 0])
  Keys.bind("Escape", ["setkeymode", "default"])
}
```

## Events and rules

A handler is a function that Dragonfruit calls when something happens.

- `Dragonfruit.onStart` runs once when the session starts.
- `Dragonfruit.onReload` runs after each reload. It cannot start a reload itself, because that would reload without end.
- `Window.onOpen` runs once for each new window, before the window shows.
- `Window.onClose` runs when a window closes. The window is already closing, so it can only start programs.
- `Window.onFocus` runs when a window takes focus.
- `Canvas.onTag` runs when the viewed tag of a monitor changes, and once at start.
- `Monitor.onAdd` runs when an output appears, and again after each reload.

Inside `Window.onOpen` and `Monitor.onAdd`, you can only set properties, read properties, and start programs.

The window setters use the same names and values as `window_rule` fields. `w.isFloating = true` sets `is_floating:1`, and `w.canvasDragspawn = true` makes the window wait for a [drawn box](../window-management/canvas.md#dragspawn-by-window-rule). The monitor setters work the same way for `monitor_rule` fields. A `Monitor.onAdd` setter does not merge with the config's `monitor_rule` for that output. The script's rule replaces that rule for the output.

```wren
import "dragonfruit" for Dragonfruit, Window, Monitor, Layer, Canvas, Spawn

var floaters = ["pavucontrol", "nm-connection-editor"]
Window.onOpen {|w|
  if (floaters.contains(w.appId)) {
    w.isFloating = true
    w.width = 600
    w.height = 400
  }
}

Monitor.onAdd {|m|
  if (m.name == "eDP-1") {
    m.scale = 1.5
  }
}

Layer.rule("waybar", {"noBlur": true})
Canvas.onTag {|tag, monitor| Spawn.run("notify-send \"Tag %(tag)\"") }
Dragonfruit.onStart { Spawn.run("waybar") }
```

`Layer.rule` writes a `layer_rule` for the layer surfaces with that namespace.

## Borders, desktop, and shaders

Each entry in `Border.layers` is one border, innermost first. A layer uses the same roles as the repeated keys in [Multiple borders](../visuals/theming.md#multiple-borders): `px`, `color`, `focus`, `urgent`, `maximized`, `scratchpad`, `global`, `overlay`, and `select`. `Border.previewLayers` takes `px` and `color` for the preview boxes.

A layer that leaves out a role keeps the value of the layer before it. The first layer must set each role that a later layer uses.

A color is a `Color` or a string such as `"0xc6a0f6ff"`. `Color.hex("c6a0f6")` reads 6 or 8 hex digits, with or without `#` or `0x`. `Color.rgba(198, 160, 246, 0.5)` takes whole channels from 0 to 255 and an alpha from 0 to 1. `color.alpha(0.5)` gives the same color with another alpha, and `r`, `g`, `b` and `a` read the channels.

```wren
import "dragonfruit" for Border, Color

var rose = Color.hex("c6a0f6")
var base = Color.hex("1e1e2e")
Border.layers = [
  {"px": 2, "color": base, "focus": rose},
  {"px": 3, "focus": Color.hex("cc6622")},
]
Border.previewLayers = [{"px": 1, "color": rose}]
```

Desktop icons and the canvas shader have their own properties. A Wren config does not read `~/.config/dragonfruit-desktop/style.css`, so put that CSS in `Desktop.css`.

```wren
import "dragonfruit" for Canvas, Desktop

Canvas.shader = "grain"
Canvas.shaderDir = "/home/you/shaders"
Canvas.shaderCopy = "auto"
Canvas.shaderAsync = 1
Desktop.iconSize = 64
Desktop.iconTheme = "Papirus"
```

## Imports

`import "name"` loads `name.wren` from the same folder as the config. Use it to split a large config or to share values between files.

`~/.config/dragonfruit/colors.wren`:

```wren
var rose = "c6a0f6"
var base = "1e1e2e"
```

`~/.config/dragonfruit/config.wren`:

```wren
import "dragonfruit" for Border, Color
import "colors" for rose, base

Border.layers = [{"px": 2, "color": Color.hex(base), "focus": Color.hex(rose)}]
```

A change to an imported file reloads the config, as a change to `config.wren` does.

## Errors and reloads

Dragonfruit shows each error on the error bar with the file and line number where it happened.

A bad value or an unknown key reports its line, and the rest of the script still runs. A misspelled setting, such as `Canvas.zoomStepp = 120`, counts as an unknown key. Two other mistakes stop the script at their line: an unknown name such as `Canvass`, which does not compile, and a call to a method that does not exist. A reload that does not compile keeps the config that is running. A runtime error in a bind or a handler shows its line, and the compositor keeps running.

A script that does not compile applies none of its lines. At the first start there is no running config to keep, so only the default VT switch binds work. Check a new or edited file with `-p` before you log in with it.

A name that is missing from the `import "dragonfruit" for ...` line gives `Variable is used but not defined`. When the name comes from the `dragonfruit` module, the error says so. Add the name to the import line.

To check a file without starting the compositor, run:

```bash
dragonfruit -p -c ~/.config/dragonfruit/config.wren
```

The command runs the top level of the script and prints any errors. It exits with status 0 when the file is valid.

Each run has a step limit. A step is one loop iteration or one method call. The limit does not measure seconds. A loop that never ends stops with `Script ran too long.`. A function that calls itself without end stops with `Call stack too deep.`.

## Converting a conf file

Dragonfruit no longer reads `config.conf` or `config.toml` files, and it converts an old `config.conf` for you. When it starts and finds a `config.conf` in `~/.config/dragonfruit` or `~/.config/mango`, and no `config.wren`, it writes `~/.config/dragonfruit/config.wren` from that file and reads the new file from then on. The old file stays as it was. The message bar tells you that the conversion happened. Dragonfruit does not convert a file given with `-c`, or anything during `dragonfruit -p`. Then it only tells you that the old file is not read.

If the new file does not parse, the message bar shows its errors. Fix them in `config.wren`. To convert again, delete `config.wren`.

A `config.toml` is not converted. Write a `config.wren` in its place.

The converter is installed as `dragonfruit-conf2wren`. You can also run it yourself. It needs bash 4 or newer:

```bash
dragonfruit-conf2wren ~/.config/dragonfruit/config.conf > ~/.config/dragonfruit/config.wren
dragonfruit -p -c ~/.config/dragonfruit/config.wren
```

The script writes each setting as a property. It writes each bind by its dispatcher name, `env` lines as `Dragonfruit.env`, and `exec_once` lines in `Dragonfruit.onStart`. It keeps rule lines such as `window_rule` as `Dragonfruit.option` calls, because their `app_id` and `title` values are regular expressions and Wren has no regex.

For the double border keys below, the script runs `dragonfruit -p`, so it must find `dragonfruit` in `PATH` or in the `DRAGONFRUIT` environment variable.

The script also makes the one-time changes that older releases made to a `.conf` file when they read it:

- A repeated border key, where the last definition used to win, keeps only its last definition.
- The double border keys, such as `inner_border_px` and `inner_focus_color`, become repeats of the border keys. A Wren config lists its borders in order, innermost first: `Border.px`, `Border.color`, `Border.focusColor`, and `Border.gap` for the gap between them.
- A move bind that used to draw the select box gets a `canvas_select` bind on empty canvas.
- `Canvas.placement = "center"` becomes `semiauto-center`.

A file that an older release already changed has marker files next to it (`config.conf.borders-ok` and others), and the script then skips that change. Give `--current` to skip all of them.

## Syntax notes

Wren has a few rules that are easy to miss.

A block on one line must hold one expression. Put an `if`, `while`, or `for` on its own lines inside the braces:

```wren
import "dragonfruit" for Window

Window.onOpen {|w|
  if (w.appId == "mpv") {
    w.isFloating = true
  }
}
```

In a string, `%` starts an interpolation. To write a percent sign, use `\%`:

```wren
import "dragonfruit" for Dragonfruit

Dragonfruit.onStart {
  Dragonfruit.dispatch("spawn_shell", "echo 100\%")
}
```

`%(x)` does not work inside a `"""raw"""` string. Use a normal string.

## Memory and build

A Wren config used about 0.3 MiB more memory than a `.conf` with the same settings, when both formats were read. This is a measurement on one config. A function block costs more memory than a dispatcher name, so write `Keys.bind("SUPER+q", "killclient")` instead of a block that only calls the same dispatcher.

Wren is built into Dragonfruit from the source in `subprojects/packagecache`, so the build needs no network. It is always built: `config.wren` is the only config.
