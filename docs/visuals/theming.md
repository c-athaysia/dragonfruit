---
title: Theming
description: Customize the visual appearance of borders, colors, and the cursor.
---

## Dimensions

Control the sizing of window borders and gaps.

| Setting | Default | Description |
| :--- | :--- | :--- |
| `Border.px` (`border_px`) | `4` | Border width in pixels. Define it more than once for [multiple borders](#multiple-borders). |
| `Gap.innerHorizontal` (`gap_inner_horizontal`) | `5` | Horizontal inner gap (between windows). |
| `Gap.innerVertical` (`gap_inner_vertical`) | `5` | Vertical inner gap. |
| `Gap.outerHorizontal` (`gap_outer_horizontal`) | `10` | Horizontal outer gap (between windows and screen edges). |
| `Gap.outerVertical` (`gap_outer_vertical`) | `10` | Vertical outer gap. |

## Colors

Colors are defined in `0xRRGGBBAA` hex format.

```wren
import "dragonfruit" for Border, Dragonfruit
// Background color of the root window
Dragonfruit.rootColor = "0x323232ff"

// Inactive window border
Border.color = "0x444444ff"

Dragonfruit.dropColor = "0x8FBA7C55"


// Active window border
Border.focusColor = "0xc66b25ff"

// Urgent window border (alerts)
Dragonfruit.urgentColor = "0xad401fff"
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
| `Jump.fgColor` (`jump_label_decorate_fg_color`) | `0xc4939dff` | text color. |
| `Jump.bgColor` (`jump_label_decorate_bg_color`) | `0x323232ff` | background color.|
| `Jump.focusFgColor` (`jump_label_decorate_focus_fg_color`) | `0xeda6b4ff` |  text color for focus. |
| `Jump.focusBgColor` (`jump_label_decorate_focus_bg_color`) | `0x4e453cff` | background color for focus.|
| `Jump.borderColor` (`jump_label_decorate_border_color`) | `0x8BAA9Bff` | border color.|
| `Jump.borderWidth` (`jump_label_decorate_border_width`) | `4` | border width.|
| `Jump.cornerRadius` (`jump_label_decorate_corner_radius`) | `5` | corner radius.|
| `Jump.paddingX` (`jump_label_decorate_padding_x`) | `10` | horizontal padding.|
| `Jump.paddingY` (`jump_label_decorate_padding_y`) | `10` | vertical padding.|
| `Jump.fontDesc` (`jump_label_decorate_font_desc`) | `monospace Bold 16` | font set.|

### Title Message Bar

Shown below the switcher panel, using the highlighted window's title and app id
on two lines. The width follows the switcher panel.

| Setting | Default | Description |
| :--- | :--- | :--- |
| `TitleBar.height` (`title_message_bar_height`) | `52` | Title message bar height. Set to `0` to disable it. |
| `TitleBar.gap` (`title_message_bar_gap`) | `20` | Gap between the bar and the switcher panel. |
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

A window can have more than one border. Every extra definition of a border color or of `Border.px` adds one more border. The first definition is the innermost border, next to the window. Each later one sits outside the one before it.

| Setting | Default | Description |
| :--- | :--- | :--- |
| `Border.px` (`border_px`) | `4` | Width of a border in pixels. Define it again to give the next border its own width. |
| `Border.gap` (`inner_border_gap`) | `0` | Width of the transparent gap between borders, in pixels. |

```wren
import "dragonfruit" for Border
Border.px = 2
Border.px = 3
Border.gap = 2
Border.focusColor = "0x222222ff"
Border.focusColor = "0xc66b25ff"
Border.color = "0x444444ff"
```

This gives two borders: a dark 2 pixel one next to the window and an orange 3 pixel one outside it. A window without focus shows both in `0x444444ff`: a key with fewer definitions than there are borders repeats its last one, so the frame keeps the same width in every state.

Extra borders come from `Border.color`, `Border.focusColor`, `Dragonfruit.urgentColor`, `Dragonfruit.maximizedScreenColor`, `Scratchpad.color`, `Dragonfruit.globalColor`, `Dragonfruit.overlayColor` and `Canvas.selectWindowColor`. `Canvas.previewBorderWidth` and `Canvas.previewBorderColor` add borders to the preview boxes in the same way. A repeat in a file the config imports counts too. `setoption` replaces a value, it never adds a border.

On the canvas, the borders get thinner when you zoom out, as a single border does. When the border is too thin for all of them, it shows as one border. Floating windows do not change size when you zoom, so their borders also stay at full width.

**Upgrading.** Repeated settings replace the old double border keys (`inner_border_px`, `inner_border_color`, `inner_focus_color`, `canvas_select_window_inner_color`, `canvas_preview_inner_border_color`), and in old configs a repeated key meant that the last one won. When Dragonfruit converts an old `config.conf`, it keeps the look: it keeps only the last of each repeat and writes the double border as a repeat of the real setting. See [Converting a conf file](../configuration/wren.md#converting-a-conf-file).

## Cursor Theme

Set the size and theme of your mouse cursor.

```wren
import "dragonfruit" for Cursor
Cursor.size = 24
Cursor.theme = "Adwaita"
```
