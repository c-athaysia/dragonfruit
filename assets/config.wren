import "dragonfruit" for Animation, Axis, Blur, Border, Canvas, Cursor, Dim, Drag, Dragonfruit, Dwindle, Focus, Gap, Gesture, Hotarea, Idle, Keyboard, Keys, Layer, Mouse, Scratchpad, Scroller, Shadows, Tag, TitleBar, Trackpad, WorkspaceOverview

// The stock Dragonfruit config. Copy it to ~/.config/dragonfruit/config.wren
// and change what you like. Each setting is a property of its group
// (Border.px = 2), and each bind names its dispatcher.
// The settings and dispatches are in docs/ and on the website.

// Window effects
Blur.enabled = 0
Blur.layer = 0
Blur.optimized = 1
Blur.paramsNumPasses = 2
Blur.paramsRadius = 5
Blur.paramsNoise = "0.02"
Blur.paramsBrightness = "0.9"
Blur.paramsContrast = "0.9"
Blur.paramsSaturation = "1.2"

Shadows.enabled = 0
Layer.shadows = 0
Shadows.onlyFloating = 1
Shadows.size = 10
Shadows.blur = 15
Shadows.positionX = 0
Shadows.positionY = 0
Shadows.color = "0x000000ff"

Border.radius = 6
Dragonfruit.noRadiusWhenSingle = 0
Dragonfruit.focusedOpacity = "1.0"
Dragonfruit.unfocusedOpacity = "1.0"

Dim.enable = 0
Dim.focusedColor = "0x00000000"
Dim.unfocusedColor = "0x00000055"

// Animations. The types are zoom and slide.
// tag_animation_direction is 1 for horizontal, 0 for vertical.
Animation.enabled = 1
Layer.animations = 1
Animation.typeOpen = "slide"
Animation.typeClose = "slide"
Animation.fadeIn = 1
Animation.fadeOut = 1
Tag.animationDirection = 1
Animation.zoomInitialRatio = "0.4"
Animation.zoomEndRatio = "0.8"
Animation.fadeInBeginOpacity = "0.5"
Animation.fadeOutBeginOpacity = "0.8"
Animation.durationMove = 500
Animation.durationOpen = 400
Animation.durationTag = 350
Animation.durationClose = 800
Animation.durationFocus = 0
Animation.curveOpen = "0.46,1.0,0.29,1"
Animation.curveMove = "0.46,1.0,0.29,1"
Animation.curveTag = "0.46,1.0,0.29,1"
Animation.curveClose = "0.08,0.92,0,1"
Animation.curveFocus = "0.46,1.0,0.29,1"
Animation.curveOpacityFadeOut = "0.5,0.5,0.5,0.5"
Animation.curveOpacityFadeIn = "0.46,1.0,0.29,1"

// Scroller layout
Scroller.structs = 20
Scroller.defaultProportion = "0.8"
Scroller.focusCenter = 0
Scroller.preferCenter = 0
Dragonfruit.edgeScrollerPointerFocus = 1
Dragonfruit.edgeScrollerFocusAllowSpeed = "0.0"
Scroller.defaultProportionSingle = "1.0"
Scroller.proportionPreset = "0.5,0.8,1.0"

// Master-stack layout
Dragonfruit.newIsMaster = 1
Dragonfruit.defaultMasterFactor = "0.55"
Dragonfruit.defaultMasterCount = 1
Tag.num = 9
Dragonfruit.smartGaps = 0

// Dwindle layout
Dwindle.smartSplit = 0
Dwindle.dropSimpleSplit = 1
Dwindle.manualSplit = 0
Dwindle.horizontalSplit = 1
Dwindle.verticalSplit = 1
Dwindle.preserveSplit = 0

// Overview
Hotarea.size = 10
Hotarea.enabled = 0
Hotarea.disableOnFullscreen = 1
TitleBar.height = 52
TitleBar.gap = 20
WorkspaceOverview.borderWidth = 2
WorkspaceOverview.gap = 5
WorkspaceOverview.dragThreshold = 5
WorkspaceOverview.occupiedKeepSeenTags = 1
WorkspaceOverview.scrollDirection = "vertical"
WorkspaceOverview.scrollRatio = "0.8"
WorkspaceOverview.dragScrollSpeed = "1.5"
WorkspaceOverview.scrollDecelStartInterval = 50
WorkspaceOverview.scrollDecelGain = "0.5"
WorkspaceOverview.focusedDimOpacity = "0.0"
WorkspaceOverview.unfocusedDimOpacity = "0.2"
// Unset, the workspace overview animates with animation_*_move like the canvas
// overview. Mango's own defaults were:
// animation_duration_workspace_overview_open=260
// animation_duration_workspace_overview_close=260
// animation_duration_workspace_overview_move=382
// animation_curve_workspace_overview_open=0.333333,1.0,0.666667,1.0
// animation_curve_workspace_overview_close=0.333333,1.0,0.666667,1.0
// animation_curve_workspace_overview_move=0.26,0.99,0.26,1.0

// Misc
Dragonfruit.noBorderWhenSingle = 0
// 0 means every scroll notch counts.
// Mango's default is 100, which made a fast wheel spin over the zoom binds below register as only about one notch.
Axis.bindApplyTimeout = 0
Focus.onActivate = 1
Axis.bindApplyTimeout = 100
Idle.inhibitIgnoreVisible = 0
Idle.inhibitWhenFullscreen = 0
Dragonfruit.sloppyFocus = 1
Dragonfruit.warpCursor = 1
Focus.crossMonitor = 0
Focus.directionOnlyZoneOverlap = 1
Focus.crossTag = 0
// Drag windows around freely.
// Let go within snap_distance (in canvas units) of another window and it slides next to it, leaving the tiling gap.
Dragonfruit.enableFloatingSnap = 1
Dragonfruit.snapDistance = 30
Dragonfruit.floatFullToTop = 0
Cursor.size = 24
Drag.tileToTile = 1

// Keyboard
Keyboard.repeatRate = 25
Keyboard.repeatDelay = 600
Keyboard.numlockOn = 0
Keyboard.layout = "us"

// Trackpad
// Needs a relogin to apply.
Trackpad.disabled = 0
Trackpad.tapToClick = 1
Trackpad.tapAndDrag = 1
Trackpad.dragLock = 1
Trackpad.naturalScrolling = 0
Trackpad.disableWhileTyping = 1
Trackpad.leftHanded = 0
Trackpad.middleButtonEmulation = 0
Dragonfruit.swipeMinThreshold = 1

// Mouse
// Needs a relogin to apply.
Mouse.naturalScrolling = 0

// Appearance
Gap.innerHorizontal = 5
Gap.innerVertical = 5
Gap.outerHorizontal = 10
Gap.outerVertical = 10
Scratchpad.widthRatio = "0.8"
Scratchpad.heightRatio = "0.9"
Border.px = 4
Dragonfruit.rootColor = "0x201b14ff"
Border.color = "0x444444ff"
Dragonfruit.dropColor = "0x8FBA7C55"
Dragonfruit.splitColor = "0xEB441EFF"
Border.focusColor = "0xc9b890ff"
Dragonfruit.maximizedScreenColor = "0x89aa61ff"
Dragonfruit.urgentColor = "0xad401fff"
Scratchpad.color = "0x516c93ff"
Dragonfruit.globalColor = "0xb153a7ff"
Dragonfruit.overlayColor = "0x14a57cff"

// The canvas is the only layout. Every tag is its own infinite plane.
// A tag_rule layout_name and the setlayout and switch_layout dispatches still parse, but do nothing.
// canvas_shader=grain        # Or dots, plus, or a path to your own .glsl.
Canvas.placement = "auto-compact"

// Keybinds
// Key names come from the output of xev or wev.
// Modifier names are super, ctrl, alt, shift and none.

// Reload the config
Keys.bind("SUPER+r", "reload_config")

// Menu and terminal
Keys.bind("Alt+space", ["spawn", "rofi -show drun"])
Keys.bind("Alt+Return", ["spawn", "foot"])

// Quit and kill
Keys.bind("SUPER+m", "quit")
Keys.bind("ALT+q", ["killclient", ""])

// Move focus
Keys.bind("SUPER+Tab", "canvas_overview")
// Binds in key_mode=workspace_overview run first while it is open.
// Each bind type replaces the built-in input of that type. Example:
// key_mode=workspace_overview
// mousebind=NONE,btn_left,workspace_overview_drag
// mousebind=SUPER,btn_right,workspace_overview_drag,move
// axisbind=NONE,DOWN,workspace_overview_select,down
// key_mode=default

Keys.bind("ALT+Left", ["focusdir", "left"])
Keys.bind("ALT+Right", ["focusdir", "right"])
Keys.bind("ALT+Up", ["focusdir", "up"])
Keys.bind("ALT+Down", ["focusdir", "down"])

// Window states
Keys.bind("SUPER+g", ["toggleglobal", ""])
Keys.bind("ALT+Tab", "canvas_jump")
Keys.bind("ALT+backslash", ["togglefloating", ""])
Keys.bind("ALT+a", ["togglemaximizescreen", ""])
Keys.bind("ALT+f", ["togglefullscreen", ""])
Keys.bind("ALT+SHIFT+f", ["togglefakefullscreen", ""])
Keys.bind("SUPER+i", ["minimized", ""])
Keys.bind("SUPER+o", ["toggleoverlay", ""])
Keys.bind("SUPER+SHIFT+I", "restore_minimized")
Keys.bind("ALT+z", "toggle_scratchpad")

// Camera. Hold the arrows to pan. The number is the speed, and 5 is normal.
Keys.bind("SUPER+Left", ["canvas_pan", "-5,0"])
Keys.bind("SUPER+Right", ["canvas_pan", "5,0"])
Keys.bind("SUPER+Up", ["canvas_pan", "0,-5"])
Keys.bind("SUPER+Down", ["canvas_pan", "0,5"])
Keys.bind("SUPER+c", "canvas_center_window")
Keys.bind("SUPER+Home", "canvas_reset_camera")
Keys.bind("SUPER+t", "canvas_cascade")
// Zoom only goes out. 100 is the maximum.
Keys.bind("SUPER+minus", "canvas_zoom_out")
Keys.bind("SUPER+equal", "canvas_zoom_in")
Keys.bind("SUPER+0", ["canvas_zoom", "0,100"])

// Switch tags
Keys.bind("CTRL+Left", ["viewtoleft_have_client", "0"])
Keys.bind("CTRL+Right", ["viewtoright_have_client", "0"])
Keys.bind("CTRL+SUPER+Left", ["tagtoleft", "0"])
Keys.bind("CTRL+SUPER+Right", ["tagtoright", "0"])

Keys.bind("Ctrl+1", ["view", "1,0"])
Keys.bind("Ctrl+2", ["view", "2,0"])
Keys.bind("Ctrl+3", ["view", "3,0"])
Keys.bind("Ctrl+4", ["view", "4,0"])
Keys.bind("Ctrl+5", ["view", "5,0"])
Keys.bind("Ctrl+6", ["view", "6,0"])
Keys.bind("Ctrl+7", ["view", "7,0"])
Keys.bind("Ctrl+8", ["view", "8,0"])
Keys.bind("Ctrl+9", ["view", "9,0"])

// tag moves the window to the tag and focuses it.
// tagsilent moves it without focusing it.
Keys.bind("Alt+1", ["tag", "1,0"])
Keys.bind("Alt+2", ["tag", "2,0"])
Keys.bind("Alt+3", ["tag", "3,0"])
Keys.bind("Alt+4", ["tag", "4,0"])
Keys.bind("Alt+5", ["tag", "5,0"])
Keys.bind("Alt+6", ["tag", "6,0"])
Keys.bind("Alt+7", ["tag", "7,0"])
Keys.bind("Alt+8", ["tag", "8,0"])
Keys.bind("Alt+9", ["tag", "9,0"])

// Monitors
Keys.bind("alt+shift+Left", ["focusmon", "left"])
Keys.bind("alt+shift+Right", ["focusmon", "right"])
Keys.bind("SUPER+Alt+Left", ["tagmon", "left"])
Keys.bind("SUPER+Alt+Right", ["tagmon", "right"])

// Gaps
Keys.bind("ALT+SHIFT+X", ["incgaps", "1"])
Keys.bind("ALT+SHIFT+Z", ["incgaps", "-1"])
Keys.bind("ALT+SHIFT+R", "togglegaps")

// There are no exchange_client, movewin or resizewin binds.
// exchange_client and resizewin act on tiling state that the canvas ignores,
// and movewin floats the window, which pulls it off the plane. Use
// canvas_move_window and canvas_resize_window below.

// Move, resize and select the focused or selected windows, in canvas units.
// bind=SUPER+CTRL,Left,canvas_move_window,-50,0
// bind=SUPER+ALT,Right,canvas_resize_window,50,0
// bind=SUPER,v,canvas_select_window

// New window size. Unset is half of what is in view, so zoomed out windows open
// larger. 0.5 is half the screen at every zoom, above 1 is pixels at 100%.
// canvas_spawn_width=0.5
// canvas_spawn_height=0.5

// Mouse buttons
// btn_left and btn_right can't be bound without a modifier key.
// Super+left-drag grabs the plane, and letting go flings it.
// Super+right-drag moves a window, or draws a selection band on empty canvas.
Mouse.bind("SUPER+btn_left", "canvas_drag")
Mouse.bind("btn_middle", ["togglemaximizescreen", "0"])
Mouse.bind("SUPER+btn_right", {"scope": "canvas"}, "canvas_select")
Mouse.bind("SUPER+btn_right", {"scope": "window"}, ["moveresize", "curmove"])
// A resize drag moves the edges of the nearest of 8 handles: near a corner
// both edges, near the middle of a side only that edge.
Drag.corner = 5
// A quick move drag flings the window on; it slows down into the spot a drop
// there would snap to. 0 turns it off. canvas_window_friction sets how fast.
Canvas.windowFling = 1
Mouse.bind("SUPER+SHIFT+btn_right", ["moveresize", "curresize"])
// Mouse chords, as in hevel: hold the first button, then press the second.
// A press of a first button waits canvas_chord_timeout ms (250) for the
// second, then goes to the app. See canvas.md.
// canvas_chord=NONE,btn_left,btn_right,canvas_dragspawn,foot
// canvas_chord=NONE,btn_right,btn_left,killclient
// canvas_chord=NONE,btn_middle,btn_left,moveresize,curmove
// canvas_chord=NONE,btn_middle,btn_right,canvas_resize_drag
// Every foot window waits for a box drawn with btn_left, however foot started:
// window_rule=canvas_dragspawn:1,app_id:^foot$
// canvas_bind_on=canvas|window|desktop|everywhere limits the binds after it by what is
// under the pointer. Example, a selectbox on a plain drag of empty canvas:
// canvas_bind_on=canvas
// mousebind=NONE,btn_left,canvas_select
// canvas_bind_on=everywhere
// dragonfruit-desktop's icons (-Dcanvas_desktop=true), see canvas.md:
// canvas_bind_on=desktop
// mousebind=SUPER,btn_left,canvas_desktop_drag
// canvas_bind_on=everywhere
// bind=SUPER,Delete,canvas_desktop_spawn,gio trash -- "$@"
// Binds in key_mode=switcher run first while the switcher is open.
// One mousebind there replaces the built-in switcher clicks. Example:
// key_mode=switcher
// mousebind=ALT,btn_middle,switcher_pick,pointer
// bind=ALT,Escape,switcher_close
// key_mode=default


// Scroll wheel
Axis.bind("SUPER+UP", "canvas_zoom_in")
Axis.bind("SUPER+DOWN", "canvas_zoom_out")

// Gestures
// Three-finger swipe grabs the plane. With Super it moves the window under the
// pointer, with Super+Shift it resizes it. Super+pinch zooms.
Gesture.bind("alldir", {"fingers": 3}, "canvas_drag")
Gesture.bind("SUPER+alldir", {"fingers": 3}, ["moveresize", "curmove"])
Gesture.bind("SUPER+SHIFT+alldir", {"fingers": 3}, ["moveresize", "curresize"])
Gesture.bind("SUPER+alldir", {"fingers": 2}, "canvas_pinch_zoom")
Gesture.bind("right", {"fingers": 4}, "viewprev_have_client")
Gesture.bind("left", {"fingers": 4}, "viewnext_have_client")
Gesture.bind("up", {"fingers": 4}, "enteroverview")
Gesture.bind("down", {"fingers": 4}, "leaveoverview")


// Layer rules
Dragonfruit.option("layer_rule", "animation_type_open:zoom,layer_name:rofi")
Dragonfruit.option("layer_rule", "animation_type_close:zoom,layer_name:rofi")
