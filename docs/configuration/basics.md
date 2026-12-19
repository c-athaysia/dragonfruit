---
title: Basic Configuration
description: Learn where the Dragonfruit config lives, how to check it, environment variables, and autostart.
---

## Configuration File

Dragonfruit reads one config file, `~/.config/dragonfruit/config.wren`. It is a script in Wren, a small programming language. See [Wren config](wren.md) for the language and the whole API.

1. **Locate the default config**

   The stock config is installed at `/etc/dragonfruit/config.wren`. Dragonfruit reads it when you have no config of your own.

2. **Create your config**

   Copy the stock config to your config directory and change what you like.

   ```bash
   mkdir -p ~/.config/dragonfruit
   cp /etc/dragonfruit/config.wren ~/.config/dragonfruit/config.wren
   ```

3. **Launch with another config (optional)**

   To keep your config elsewhere, start Dragonfruit with the `-c` flag. The file must be a `.wren` file.

   ```bash
   dragonfruit -c /path/to/config.wren
   ```

### Old Config Files

Dragonfruit no longer reads `config.conf` or `config.toml` files. When it finds a `config.conf` in `~/.config/dragonfruit` or `~/.config/mango` and no `config.wren`, it writes a `config.wren` from it on the first start. See [Converting a conf file](wren.md#converting-a-conf-file). A `config.toml` is not converted: write a `config.wren` in its place.

### Splitting the Config

To keep your configuration organized, put parts of it in other Wren files next to `config.wren` and import them. See [Wren config](wren.md).

### Validate Configuration

You can check your configuration for errors without starting Dragonfruit:

```bash
dragonfruit -c ~/.config/dragonfruit/config.wren -p
```

## Environment Variables

You can set environment variables in your config. Dragonfruit sets them before it starts any program.

> **Warning:** Environment variables set here are **reset** every time you reload the configuration.

```wren
import "dragonfruit" for Dragonfruit
Dragonfruit.env["QT_IM_MODULES"] = "wayland;fcitx"
Dragonfruit.env["XMODIFIERS"] = "@im=fcitx"
```

## Variables

Use Wren variables to reuse a value in many places:

```wren
import "dragonfruit" for Keys
var term = "kitty"
var editor = "nvim"
var shots = "~/Pictures/Screenshots"

Keys.bind("SUPER+Return", ["spawn", term])
Keys.bind("SUPER+E", ["spawn", "%(term) -e %(editor)"])
Keys.bind("SUPER+Print", ["spawn_shell", "grim %(shots)/$(date +\%Y\%m\%d\%H\%M\%S).png"])
```

> **Note:** In a Wren string, `%(...)` inserts a value. Write `\%` for a literal `%`. A `$` is not special, so shell commands receive `$HOME`, `$(date ...)` and `$1` as they are.

## Autostart

Dragonfruit can run commands when it starts. There are two events for this:

| Event | Behavior | Usage Case |
| :--- | :--- | :--- |
| `Dragonfruit.onStart` | Runs **only once** when Dragonfruit starts. | Status bars, Wallpapers, Notification daemons |
| `Dragonfruit.onReload` | Runs **every time** the config is reloaded. | Scripts that need to refresh settings |

### Example Setup

```wren
import "dragonfruit" for Dragonfruit, Spawn
Dragonfruit.onStart {
  // Start the status bar once
  Spawn.run("waybar")
  // Set wallpaper
  Spawn.run("swaybg -i ~/.config/dragonfruit/wallpaper/room.png")
}

Dragonfruit.onReload {
  // Run a custom script on each reload
  Spawn.run("bash ~/.config/dragonfruit/reload-settings.sh")
}
```
