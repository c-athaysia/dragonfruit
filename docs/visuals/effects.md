---
title: Window Effects
description: Add visual polish with blur, shadows, and opacity.
---

Blur, shadows and rounded corners come from scenefx. A build with
`-Dscenefx=disabled` has none of them: the keys on this page still parse and
do nothing, except opacity, which works on both builds.

## Blur

Blur creates a frosted glass effect for transparent windows.

| Setting | Default | Description |
| :--- | :--- | :--- |
| `Blur.enabled` (`blur`) | `0` | Enable blur for windows. |
| `Blur.layer` (`blur_layer`) | `0` | Enable blur for layer surfaces (like bars/docks). |
| `Blur.optimized` (`blur_optimized`) | `1` | Caches the wallpaper and blur background, significantly reducing GPU usage. Disabling it will significantly increase GPU consumption and may cause rendering lag. **Highly recommended.** |
| `Blur.paramsRadius` (`blur_params_radius`) | `5` | The strength (radius) of the blur. |
| `Blur.paramsNumPasses` (`blur_params_num_passes`) | `1` | Number of passes. Higher = smoother but more expensive. |
| `Blur.paramsNoise` (`blur_params_noise`) | `0.02` | Blur noise level. |
| `Blur.paramsBrightness` (`blur_params_brightness`) | `0.9` | Blur brightness adjustment. |
| `Blur.paramsContrast` (`blur_params_contrast`) | `0.9` | Blur contrast adjustment. |
| `Blur.paramsSaturation` (`blur_params_saturation`) | `1.2` | Blur saturation adjustment. |

> **Warning:** Blur has a relatively high impact on performance. If your hardware is limited, it is not recommended to enable it. If you experience lag with blur on, ensure `Blur.optimized = 1` — disabling it will significantly increase GPU consumption and may cause rendering lag. To disable blur entirely, set `Blur.enabled = 0`.

---

## Shadows

Drop shadows help distinguish floating windows from the background.

| Setting | Default | Description |
| :--- | :--- | :--- |
| `Shadows.enabled` (`shadows`) | `0` | Enable shadows. |
| `Layer.shadows` (`layer_shadows`) | `0` | Enable shadows for layer surfaces. |
| `Shadows.onlyFloating` (`shadow_only_floating`) | `1` | Only draw shadows for floating windows (saves performance). |
| `Shadows.size` (`shadows_size`) | `10` | Size of the shadow. |
| `Shadows.blur` (`shadows_blur`) | `15` | Shadow blur amount. |
| `Shadows.positionX` (`shadows_position_x`) | `0` | Shadow X offset. |
| `Shadows.positionY` (`shadows_position_y`) | `0` | Shadow Y offset. |
| `Shadows.color` (`shadows_color`) | `0x000000ff` | Color of the shadow. |

```wren
import "dragonfruit" for Layer, Shadows
// Example shadows configuration
Shadows.enabled = 1
Layer.shadows = 1
Shadows.onlyFloating = 1
Shadows.size = 12
Shadows.blur = 15
Shadows.positionX = 0
Shadows.positionY = 0
Shadows.color = "0x000000ff"
```

---

## Opacity & Corner Radius

Control the transparency and roundness of your windows.

| Setting | Default | Description |
| :--- | :--- | :--- |
| `Border.radius` (`border_radius`) | `0` | Window corner radius in pixels. |
| `Dragonfruit.noRadiusWhenSingle` (`no_radius_when_single`) | `0` | Disable radius if only one window is visible. |
| `Dragonfruit.focusedOpacity` (`focused_opacity`) | `1.0` | Opacity for the active window (0.0 - 1.0). |
| `Dragonfruit.unfocusedOpacity` (`unfocused_opacity`) | `1.0` | Opacity for inactive windows (0.0 - 1.0). |

```wren
import "dragonfruit" for Border, Dragonfruit
// Window corner radius in pixels
Border.radius = 0

// Disable radius if only one window is visible
Dragonfruit.noRadiusWhenSingle = 0

// Opacity for the active window (0.0 - 1.0)
Dragonfruit.focusedOpacity = "1.0"

// Opacity for inactive windows
Dragonfruit.unfocusedOpacity = "1.0"
```

---

## Dim Overlay

Draws a translucent layer over the content of a window, so it can be shaded
without changing the opacity of the application itself. The layer never takes
pointer input: clicks and drags always go to the window below it. Its corners
follow `Border.radius`, and it is resized together with the window, including
while windows are being animated.

Colors use the usual `0xRRGGBBAA` format, so the last two digits set the
transparency of the overlay.

| Setting | Default | Description |
| :--- | :--- | :--- |
| `Dim.enable` (`dim_enable`) | `0` | Enable the dim overlay on windows. |
| `Dim.focusedColor` (`dim_focused_color`) | `0x00000000` | Dim color of the focused window. |
| `Dim.unfocusedColor` (`dim_unfocused_color`) | `0x00000055` | Dim color of the unfocused windows. |

With just `Dim.enable = 1` the focused window stays untouched and the unfocused
windows are shaded with `0x55` (about a third) black.

```wren
import "dragonfruit" for Dim
Dim.enable = 1
Dim.focusedColor = "0x00000000"
Dim.unfocusedColor = "0x0000004d"
```
