---
title: Animations
description: Configure smooth transitions for windows and layers.
---

## Enabling Animations

Dragonfruit supports animations for both standard windows and layer shell surfaces (like bars and notifications).

```wren
import "dragonfruit" for Animation, Layer
Animation.enabled = 1
Layer.animations = 1
```

## Animation Types

You can define different animation styles for opening and closing windows and layer surfaces.

Available types: `slide`, `zoom`, `fade`, `none`.

```wren
import "dragonfruit" for Animation, Layer
Animation.typeOpen = "zoom"
Animation.typeClose = "slide"
Layer.animationTypeOpen = "slide"
Layer.animationTypeClose = "slide"
```

## Fade Settings

Control the fade-in and fade-out effects for animations.

```wren
import "dragonfruit" for Animation
Animation.fadeIn = 1
Animation.fadeOut = 1
Animation.fadeInBeginOpacity = "0.5"
Animation.fadeOutBeginOpacity = "0.5"
```

- `Animation.fadeIn` — Enable fade-in effect (0: disable, 1: enable)
- `Animation.fadeOut` — Enable fade-out effect (0: disable, 1: enable)
- `Animation.fadeInBeginOpacity` — Starting opacity for fade-in animations (0.0–1.0)
- `Animation.fadeOutBeginOpacity` — Starting opacity for fade-out animations (0.0–1.0)

## Zoom Settings

Adjust the zoom ratios for zoom animations.

```wren
import "dragonfruit" for Animation
Animation.zoomInitialRatio = "0.4"
Animation.zoomEndRatio = "0.8"
```

- `Animation.zoomInitialRatio` — Initial zoom ratio
- `Animation.zoomEndRatio` — End zoom ratio

## Durations

Control the speed of animations (in milliseconds).

| Setting | Type | Default | Description |
| :--- | :--- | :--- | :--- |
| `Animation.durationMove` (`animation_duration_move`) | integer | `500` | Move animation duration (ms) |
| `Animation.durationOpen` (`animation_duration_open`) | integer | `400` | Open animation duration (ms) |
| `Animation.durationTag` (`animation_duration_tag`) | integer | `300` | Tag animation duration (ms) |
| `Animation.durationClose` (`animation_duration_close`) | integer | `300` | Close animation duration (ms) |
| `Animation.durationFocus` (`animation_duration_focus`) | integer | `0` | Focus change (opacity transition) animation duration (ms) |

```wren
import "dragonfruit" for Animation
Animation.durationMove = 500
Animation.durationOpen = 400
Animation.durationTag = 300
Animation.durationClose = 300
Animation.durationFocus = 0
```

## Animation Curves

Every curve accepts a named easing or a cubic Bézier `x1,y1,x2,y2`.

Named easings include `linear`, `easein`, `easeout`, `easeinout`,
`easeinsine`/`easeoutsine`/`easeinoutsine`,
`easeinquad`/`easeoutquad`/`easeinoutquad`,
`easeincubic`/`easeoutcubic`/`easeinoutcubic`,
`easeinquart`/`easeoutquart`/`easeinoutquart`,
`easeinquint`/`easeoutquint`/`easeinoutquint`,
`easeinexpo`/`easeoutexpo`/`easeinoutexpo`,
`easeincirc`/`easeoutcirc`/`easeinoutcirc`,
`easeinback`/`easeoutback`/`easeinoutback`,
`easeinelastic`/`easeoutelastic`/`easeinoutelastic`,
`easeinbounce`/`easeoutbounce`/`easeinoutbounce`, and `snappy`.

You can visualize and generate curve values using online tools like [cssportal.com](https://www.cssportal.com/css-cubic-bezier-generator/) or [easings.net](https://easings.net).

| Setting | Type | Default | Description |
| :--- | :--- | :--- | :--- |
| `Animation.curveOpen` (`animation_curve_open`) | string | `0.46,1.0,0.29,0.99` | Open animation curve |
| `Animation.curveMove` (`animation_curve_move`) | string | `0.46,1.0,0.29,0.99` | Move animation curve |
| `Animation.curveTag` (`animation_curve_tag`) | string | `0.46,1.0,0.29,0.99` | Tag animation curve |
| `Animation.curveClose` (`animation_curve_close`) | string | `0.46,1.0,0.29,0.99` | Close animation curve |
| `Animation.curveFocus` (`animation_curve_focus`) | string | `0.46,1.0,0.29,0.99` | Focus animation curve |
| `Animation.curveOpacityFadeIn` (`animation_curve_opacity_fade_in`) | string | `0.46,1.0,0.29,0.99` | Open opacity curve |
| `Animation.curveOpacityFadeOut` (`animation_curve_opacity_fade_out`) | string | `0.5,0.5,0.5,0.5` | Close opacity curve |
| `Animation.durationWorkspaceOverviewOpen` (`animation_duration_workspace_overview_open`) | integer | `animation_duration_move` | Workspace overview enter duration in milliseconds |
| `Animation.durationWorkspaceOverviewClose` (`animation_duration_workspace_overview_close`) | integer | `animation_duration_move` | Workspace overview exit duration in milliseconds |
| `Animation.durationWorkspaceOverviewMove` (`animation_duration_workspace_overview_move`) | integer | `animation_duration_move` | Workspace overview move animation duration in milliseconds |
| `Animation.curveWorkspaceOverviewOpen` (`animation_curve_workspace_overview_open`) | string | `animation_curve_move` | Workspace overview enter named easing or cubic-bezier value |
| `Animation.curveWorkspaceOverviewClose` (`animation_curve_workspace_overview_close`) | string | `animation_curve_move` | Workspace overview exit named easing or cubic-bezier value |
| `Animation.curveWorkspaceOverviewMove` (`animation_curve_workspace_overview_move`) | string | `animation_curve_move` | Workspace overview scrolling and layout-change named easing or cubic-bezier value |

```wren
import "dragonfruit" for Animation
Animation.curveOpen = "0.46,1.0,0.29,0.99"
Animation.curveMove = "0.46,1.0,0.29,0.99"
Animation.curveTag = "0.46,1.0,0.29,0.99"
Animation.curveClose = "0.46,1.0,0.29,0.99"
Animation.curveFocus = "0.46,1.0,0.29,0.99"
Animation.curveOpacityFadeIn = "0.46,1.0,0.29,0.99"
Animation.curveOpacityFadeOut = "0.5,0.5,0.5,0.5"
```

The workspace overview keys are optional. Left unset, the overview animates
with `Animation.durationMove` and `Animation.curveMove`, like the canvas
overview, so it follows your own move animation. Stock Mango's defaults were
260 ms open/close and 382 ms move on gentler curves; set the keys to get them
back.

## Tag Animation Direction

Control the direction of tag switch animations.

| Setting | Default | Description |
| :--- | :--- | :--- |
| `Tag.animationDirection` (`tag_animation_direction`) | `1` | Tag animation direction (1: horizontal, 0: vertical) |
