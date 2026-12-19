---
title: Theming
description: Customize the visual appearance of borders, colors, and the cursor.
---

## Dimensions

Control the sizing of window borders and gaps.

| Setting | Default | Description |
| :--- | :--- | :--- |
| `border_px` | `4` | Border width in pixels. Define it more than once for [multiple borders](#multiple-borders). |
| `gap_inner_horizontal` | `5` | Horizontal inner gap (between windows). |
| `gap_inner_vertical` | `5` | Vertical inner gap. |
| `gap_outer_horizontal` | `10` | Horizontal outer gap (between windows and screen edges). |
| `gap_outer_vertical` | `10` | Vertical outer gap. |

## Colors

Colors are defined in `0xRRGGBBAA` hex format.

```ini
# Background color of the root window
root_color=0x323232ff

# Inactive window border
border_color=0x444444ff

drop_color=0x8FBA7C55


# Active window border
focus_color=0xc66b25ff

# Urgent window border (alerts)
urgent_color=0xad401fff
```

### State-Specific Colors

You can also color-code windows based on their state:

| State | Config Key | Default Color |
| :--- | :--- | :--- |
| Maximized | `maximized_screen_color` | `0x89aa61ff` |
| Scratchpad | `scratchpad_color` | `0x516c93ff` |
| Global | `global_color` | `0xb153a7ff` |
| Overlay | `overlay_color` | `0x14a57cff` |

> **Tip:** For scratchpad window sizing, see [Scratchpad](../window-management/scratchpad.md) configuration.

### Overview Jump Mode
| Setting | Default | Description |
| :--- | :--- | :--- |
| `jump_label_decorate_fg_color` | `0xc4939dff` | text color. |
| `jump_label_decorate_bg_color` | `0x323232ff` | background color.|
| `jump_label_decorate_focus_fg_color` | `0xeda6b4ff` |  text color for focus. |
| `jump_label_decorate_focus_bg_color` | `0x4e453cff` | background color for focus.|
| `jump_label_decorate_border_color` | `0x8BAA9Bff` | border color.|
| `jump_label_decorate_border_width` | `4` | border width.|
| `jump_label_decorate_corner_radius` | `5` | corner radius.|
| `jump_label_decorate_padding_x` | `10` | horizontal padding.|
| `jump_label_decorate_padding_y` | `10` | vertical padding.|
| `jump_label_decorate_font_desc` | `monospace Bold 16` | font set.|

### Title Message Bar

Shown below the switcher panel, using the highlighted window's title and app id
on two lines. The width follows the switcher panel.

| Setting | Default | Description |
| :--- | :--- | :--- |
| `title_message_bar_height` | `52` | Title message bar height. Set to `0` to disable it. |
| `title_message_bar_gap` | `20` | Gap between the bar and the switcher panel. |
| `title_message_bar_decorate_fg_color` | `0xc0caf5ff` | Text color. |
| `title_message_bar_decorate_bg_color` | `0x1d2021ff` | Background color. |
| `title_message_bar_decorate_focus_fg_color` | `0x9ece6aff` | Text color while focused. |
| `title_message_bar_decorate_focus_bg_color` | `0x3c3836ff` | Background color while focused. |
| `title_message_bar_decorate_border_color` | `0x3b4261ff` | Border color. |
| `title_message_bar_decorate_border_width` | `0` | Border width. |
| `title_message_bar_decorate_corner_radius` | `15` | Corner radius. |
| `title_message_bar_decorate_padding_x` | `0` | Horizontal padding. |
| `title_message_bar_decorate_padding_y` | `0` | Vertical padding. |
| `title_message_bar_decorate_font_desc` | `monospace Bold 13` | Font description. |

## Borders

Control the appearance of window borders.

### Multiple borders

A window can have more than one border. Every extra definition of a border color or of `border_px` adds one more border. The first definition is the innermost border, next to the window. Each later one sits outside the one before it.

| Setting | Default | Description |
| :--- | :--- | :--- |
| `border_px` | `4` | Width of a border in pixels. Define it again to give the next border its own width. |
| `inner_border_gap` | `0` | Width of the transparent gap between borders, in pixels. In a Wren config: `Border.gap`. |

```ini
border_px=2
border_px=3
inner_border_gap=2
focus_color=0x222222ff
focus_color=0xc66b25ff
border_color=0x444444ff
```

This gives two borders: a dark 2 pixel one next to the window and an orange 3 pixel one outside it. A window without focus shows both in `0x444444ff`: a key with fewer definitions than there are borders repeats its last one, so the frame keeps the same width in every state.

Extra borders come from `border_color`, `focus_color`, `urgent_color`, `maximized_screen_color`, `scratchpad_color`, `global_color`, `overlay_color` and `canvas_select_window_color`. `canvas_preview_border_width` and `canvas_preview_border_color` add borders to the preview boxes in the same way. A repeat in a file added with `source=` counts too. TOML files cannot repeat a key. `setoption` replaces a value, it never adds a border.

On the canvas, the borders get thinner when you zoom out, as a single border does. When the border is too thin for all of them, it shows as one border. Floating windows do not change size when you zoom, so their borders also stay at full width.

**Upgrading.** Repeated keys replace the double border keys (`inner_border_px`, `inner_border_color`, `inner_focus_color`, `canvas_select_window_inner_color`, `canvas_preview_inner_border_color`), and a repeated key used to mean that the last one won. The first time Dragonfruit reads a config, it rewrites it so that it looks as before: it comments out earlier repeats and the double border keys, and writes the second border as a repeat of the real key. It saves each changed file as `<file>.bak-borders` and writes `<config>.borders-ok` so that this happens only once. The double border keys still work if you write them again.

## Cursor Theme

Set the size and theme of your mouse cursor.

```ini
cursor_size=24
cursor_theme=Adwaita
```
