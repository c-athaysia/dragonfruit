// The "dragonfruit" module: the API that config.wren imports.
//
// The blocks marked "generated:" come from a generator script. Edit the
// generator for those, and this file for the rest. Methods that end in _ are the bridge to
// the compositor (src/script/wren.c). Scripts must not call them.

class Df {
  // keeps [fn] for a bind, returns its number
  foreign static closure_(fn)
  // parse_option(key, value). Returns false for a bad key or value, after the
  // compositor reported it with the script line.
  foreign static option_(key, value)
  // a dispatcher, the same names and arguments as a bind, on window [id]
  // (arg.tc) or on none (null)
  foreign static dispatch_(name, args, id)
  // runs a shell command (Spawn.run): the whole text, unsplit
  foreign static spawn_(command)
  // a window: a property, a window rule field (in onOpen), the focus
  foreign static client_(id, field)
  foreign static rule_(id, field, value)
  foreign static focus_(id)
  foreign static focused_
  // an output, by name: a property, a monitor_rule field (in onAdd)
  foreign static monitor_(name, field)
  foreign static mrule_(name, field, value)
  // keeps [fn] as a handler for [event]
  foreign static on_(event, fn)
  // reports [text] as an error at the script line; the script goes on
  foreign static warn_(text)

  // Mango option values are text: true -> 1, a list -> comma separated
  static text(value) {
    if (value is Bool) return value ? "1" : "0"
    if (value is List) return value.map {|v| text(v) }.join(",")
    return value.toString
  }

  static option(key, value) { option_(key, text(value)) }

  static dispatch(name, args) { dispatch(name, args, null) }
  static dispatch(name, args, id) { dispatch_(name, args.map {|v| text(v) }.join(","), id) }

  // camelCase -> snake_case: noBlur -> no_blur
  static snake_(name) {
    var out = ""
    for (b in name.bytes) {
      out = out + (b >= 65 && b <= 90 ? "_" + String.fromByte(b + 32) : String.fromByte(b))
    }
    return out
  }

  // every handler and bind closure is called here: a function that takes
  // one argument gets the window (null when there is none)
  static fire_(fn, id) {
    if (fn.arity == 0) return fn.call()
    return fn.call(id == null ? null : Window.new_(id))
  }
  // Canvas.onTag {|tag, monitor| ... }: either argument can be left out
  static fireTag_(fn, tag, monitor) {
    if (fn.arity == 0) return fn.call()
    if (fn.arity == 1) return fn.call(tag)
    return fn.call(tag, monitor)
  }
  // a bind or handler is called with 0 or 1 argument (fire_): a function
  // that takes more would fail only when it runs, so it fails at load
  static check_(fn) {
    if (fn is Fn && fn.arity > 1) Fiber.abort("A bind or handler takes 0 or 1 argument, not %(fn.arity).")
    return fn
  }
  // ASCII lower case: BTN_LEFT -> btn_left
  static lower_(text) {
    var out = ""
    for (b in text.bytes) {
      out = out + (b >= 65 && b <= 90 ? String.fromByte(b + 32) : String.fromByte(b))
    }
    return out
  }
  static fireMonitor_(fn, name) {
    if (fn.arity == 0) return fn.call()
    return fn.call(Monitor.new_(name))
  }
}

// A color for any color option. Mango reads 0xRRGGBBAA.
class Color {
  // "c6a0f6", "c6a0f680", "#c6a0f6" or "0xc6a0f6ff"
  construct hex(text) {
    if (text.startsWith("#")) text = text[1..-1]
    if (text.startsWith("0x")) text = text[2..-1]
    if (text.count == 6) text = text + "ff"
    if (text.count != 8) Fiber.abort("Color.hex wants 6 or 8 hex digits, not \"%(text)\".")
    _r = Color.byte_(text[0..1])
    _g = Color.byte_(text[2..3])
    _b = Color.byte_(text[4..5])
    _a = Color.byte_(text[6..7])
  }

  // channels 0-255, alpha 0-1
  construct rgba(r, g, b, a) {
    for (n in [r, g, b]) {
      if (n < 0 || n > 255 || n != n.floor) Fiber.abort("Color.rgba wants whole channels from 0 to 255, not %(n).")
    }
    if (a < 0 || a > 1) Fiber.abort("Color.rgba wants alpha from 0 to 1, not %(a).")
    _r = r
    _g = g
    _b = b
    _a = (a * 255).round
  }

  static byte_(text) {
    var n = Num.fromString("0x" + text)
    if (n == null) Fiber.abort("\"%(text)\" is not a hex byte.")
    return n
  }

  r { _r }
  g { _g }
  b { _b }
  a { _a / 255 }

  // the same color with another alpha (0-1)
  alpha(a) { Color.rgba(_r, _g, _b, a) }

  toString { "0x" + [_r, _g, _b, _a].map {|n| Color.hex2_(n) }.join() }

  static hex2_(n) {
    var digits = "0123456789abcdef"
    return digits[(n / 16).floor] + digits[n % 16]
  }
}

// Environment variables for the session and the programs it starts.
class Env {
  construct new_() { _values = {} }
  // the value this script set for [name], or null
  [name] { _values[name] }
  [name]=(value) {
    _values[name] = value
    Df.option("env", "%(name),%(Df.text(value))")
  }
}

// Starts programs.
class Spawn {
  // runs [command] with sh -c
  static run(command) { Df.spawn_(command) }
}

// window class: the loader keeps the lines up to "end window class" only
// for a script that names Window or has a function with a parameter ({|);
// other scripts get an empty class Window (about 35 KiB less).
// A window. Window.onOpen {|w| ... } runs once per window, before it is shown:
// its setters are window_rule fields (w.isFloating = true, w.width = 600) and
// mean what they mean there. onClose and onFocus get the window too, and so
// does a bind function that takes an argument.
class Window {
  construct new_(id) { _id = id }

  static onOpen(fn) { Df.on_("open", Df.check_(fn)) }
  static onClose(fn) { Df.on_("close", Df.check_(fn)) }
  static onFocus(fn) { Df.on_("focus", Df.check_(fn)) }

  // the focused window, or null
  static focused {
    var id = Df.focused_
    return id == null ? null : Window.new_(id)
  }

  id { _id }
  // null once the window is closed
  appId { Df.client_(_id, "appId") }
  title { Df.client_(_id, "title") }
  floating { Df.client_(_id, "floating") }
  fullscreen { Df.client_(_id, "fullscreen") }
  focused { Df.client_(_id, "focused") }
  tags { Df.client_(_id, "tags") }
  x { Df.client_(_id, "x") }
  y { Df.client_(_id, "y") }
  width { Df.client_(_id, "width") }
  height { Df.client_(_id, "height") }

  close() { Df.dispatch_("killclient", "", _id) }
  focus() { Df.focus_(_id) }
  // a dispatcher with this window as its target
  dispatch(name) { Df.dispatch_(name, "", _id) }
  dispatch(name, args) { Df.dispatch(name, args is List ? args : [args], _id) }

  rule_(field, value) { Df.rule_(_id, field, Df.text(value)) }

  // generated: setters window
  activationBypass=(v) { rule_("activation_bypass", v) }
  allowCsd=(v) { rule_("allow_csd", v) }
  allowShortcutsInhibit=(v) { rule_("allow_shortcuts_inhibit", v) }
  animationTypeClose=(v) { rule_("animation_type_close", v) }
  animationTypeOpen=(v) { rule_("animation_type_open", v) }
  canvasDragspawn=(v) { rule_("canvas_dragspawn", v) }
  canvasHeight=(v) { rule_("canvas_height", v) }
  canvasWidth=(v) { rule_("canvas_width", v) }
  confinePointer=(v) { rule_("confine_pointer", v) }
  focusedOpacity=(v) { rule_("focused_opacity", v) }
  forceFakeMaximize=(v) { rule_("force_fake_maximize", v) }
  forceRender=(v) { rule_("force_render", v) }
  forceTearing=(v) { rule_("force_tearing", v) }
  forceTiledState=(v) { rule_("force_tiled_state", v) }
  globalKeyBinding=(v) { rule_("global_key_binding", v) }
  height=(v) { rule_("height", v) }
  idleInhibitWhenFocus=(v) { rule_("idle_inhibit_when_focus", v) }
  ignoreMaximize=(v) { rule_("ignore_maximize", v) }
  ignoreMinimize=(v) { rule_("ignore_minimize", v) }
  isFakeFullscreen=(v) { rule_("is_fake_fullscreen", v) }
  isFloating=(v) { rule_("is_floating", v) }
  isFullscreen=(v) { rule_("is_fullscreen", v) }
  isGlobal=(v) { rule_("is_global", v) }
  isMaximized=(v) { rule_("is_maximized", v) }
  isNamedScratchpad=(v) { rule_("is_named_scratchpad", v) }
  isOpenSilent=(v) { rule_("is_open_silent", v) }
  isOverlay=(v) { rule_("is_overlay", v) }
  isTagSilent=(v) { rule_("is_tag_silent", v) }
  isTerm=(v) { rule_("is_term", v) }
  isUnmanagedGlobal=(v) { rule_("is_unmanaged_global", v) }
  monitor=(v) { rule_("monitor", v) }
  noAnimation=(v) { rule_("no_animation", v) }
  noBlur=(v) { rule_("no_blur", v) }
  noBorder=(v) { rule_("no_border", v) }
  noFadeIn=(v) { rule_("no_fade_in", v) }
  noFadeOut=(v) { rule_("no_fade_out", v) }
  noFocus=(v) { rule_("no_focus", v) }
  noForceCenter=(v) { rule_("no_force_center", v) }
  noRadius=(v) { rule_("no_radius", v) }
  noShadow=(v) { rule_("no_shadow", v) }
  noSizeHint=(v) { rule_("no_size_hint", v) }
  noSwallow=(v) { rule_("no_swallow", v) }
  offsetX=(v) { rule_("offset_x", v) }
  offsetY=(v) { rule_("offset_y", v) }
  scrollerProportion=(v) { rule_("scroller_proportion", v) }
  scrollerProportionSingle=(v) { rule_("scroller_proportion_single", v) }
  shieldWhenCapture=(v) { rule_("shield_when_capture", v) }
  stayFocused=(v) { rule_("stay_focused", v) }
  tags=(v) { rule_("tags", v) }
  unfocusedOpacity=(v) { rule_("unfocused_opacity", v) }
  vrrOnlyFullscreen=(v) { rule_("vrr_only_fullscreen", v) }
  width=(v) { rule_("width", v) }
  // end generated

  toString { "Window %(_id) (%(appId))" }
}
// end window class

// monitor class: the loader keeps the lines up to "end monitor class" only
// for a script that names Monitor; other scripts get an empty class Monitor.
// An output. Monitor.onAdd {|m| ... } runs when an output appears, and again
// for every output after a reload. Its setters are monitor_rule fields
// (m.scale = 1.5, m.x = 1920, m.width/m.height/m.refresh together) and mean
// what they mean there. For that output they replace the config's
// monitor_rule: they do not merge with it.
class Monitor {
  construct new_(name) { _name = name }

  static onAdd(fn) { Df.on_("monitor", Df.check_(fn)) }

  name { _name }
  // null once the output is gone
  make { Df.monitor_(_name, "make") }
  model { Df.monitor_(_name, "model") }
  serial { Df.monitor_(_name, "serial") }
  width { Df.monitor_(_name, "width") }
  height { Df.monitor_(_name, "height") }
  scale { Df.monitor_(_name, "scale") }
  enabled { Df.monitor_(_name, "enabled") }
  tag { Df.monitor_(_name, "tag") }

  rule_(field, value) { Df.mrule_(_name, field, Df.text(value)) }

  // generated: setters monitor
  custom=(v) { rule_("custom", v) }
  disable=(v) { rule_("disable", v) }
  hdr=(v) { rule_("hdr", v) }
  hdrForce=(v) { rule_("hdr_force", v) }
  hdrMaxAvgLum=(v) { rule_("hdr_max_avg_lum", v) }
  hdrMaxLum=(v) { rule_("hdr_max_lum", v) }
  hdrMinLum=(v) { rule_("hdr_min_lum", v) }
  height=(v) { rule_("height", v) }
  icc=(v) { rule_("icc", v) }
  primary=(v) { rule_("primary", v) }
  refresh=(v) { rule_("refresh", v) }
  rr=(v) { rule_("rr", v) }
  scale=(v) { rule_("scale", v) }
  vrr=(v) { rule_("vrr", v) }
  width=(v) { rule_("width", v) }
  x=(v) { rule_("x", v) }
  y=(v) { rule_("y", v) }
  // end generated

  toString { "Monitor %(_name)" }
}
// end monitor class

// Settings: one object per group (Canvas, Border, Animation, ...), all of
// one class. A property becomes the Mango key prefix + its name in
// snake_case (Canvas.zoomStep -> canvas_zoom_step), or the key in the
// group's table of irregular keys.
//
// Memory: a wren class keeps a method table as long as the highest method
// number in the VM, and each method costs about 400 bytes. All 254 setters
// cost about 100 KiB, and 37 classes of them about 400 KiB
// (measured). So there is one class, and the loader
// (src/script/wren.c) keeps only the setter lines of the "generated: setters"
// block whose names the config uses: one line per setter, in this format.
class Settings {
  construct new_(name, prefix, irregular) {
    _name = name
    _prefix = prefix
    _irregular = irregular
  }

  // [owners]: the groups that have [property], from the generator
  set_(property, snake, value, owners) {
    if (!(" %(owners) ").contains(" %(_name) ")) {
      var use = owners.split(" ").map {|o| "%(o).%(property)" }.join(" or ")
      return Df.warn_("%(_name) has no setting %(property): use %(use).")
    }
    Df.option(_irregular[property] || _prefix + snake, value)
  }

  // Dragonfruit's own methods are here too: a subclass would copy the
  // whole method table.

  env { _env = _env || Env.new_() }

  // [fn] runs once, when the session starts
  onStart(fn) { Df.on_("start", Df.check_(fn)) }
  // [fn] runs after each reload of the config
  onReload(fn) { Df.on_("reload", Df.check_(fn)) }

  // runs a dispatcher: Dragonfruit.dispatch("canvas_zoom", [0, 100])
  dispatch(name) { Df.dispatch_(name, "", null) }
  dispatch(name, args) { Df.dispatch(name, args is List ? args : [args]) }

  // a Mango key that has no setter: Dragonfruit.option("bind", "SUPER,q,killclient")
  option(key, value) { Df.option(key, value) }

  // Binds, on Keys, Mouse, Axis, Gesture and Switch:
  //   Keys.bind("SUPER+Return") { Spawn.run("foot") }
  //   Keys.bind("SUPER+q", "killclient")
  //   Keys.bind("SUPER+1", ["view", 1])
  //   Keys.bind("SUPER+r", {"flags": "r"}) { ... }     flags of bind: slrpcn
  //   Mouse.bind("SUPER+left", Mouse.canvas, "canvas_select")
  //   Gesture.bind("SUPER+left", {"fingers": 3}) { ... }   motion and fingers
  //   Switch.bind("fold") { ... }
  // An action is a function, a dispatcher name, or [name, args...]. Grabs
  // (moveresize, canvas_drag, canvas_select) must be bound by name: the
  // compositor looks for those dispatchers in the bind itself.
  bind(combo, action) { bind(combo, {}, action) }
  bind(combo, options, action) {
    if (options is String) options = {"scope": options}
    if (options is Num) options = {"fingers": options}
    var kind = {"Keys": "bind", "Mouse": "mousebind", "Axis": "axisbind",
                "Gesture": "gesturebind", "Switch": "switchbind"}[_name]
    if (kind == null) Fiber.abort("%(_name) has no binds.")
    var text = combo
    if (_name != "Switch") {
      var parts = combo.split("+")
      var key = parts[-1]
      var mods = parts.count > 1 ? parts[0...-1].join("+") : "NONE"
      if (_name == "Mouse") key = button_(key)
      text = "%(mods),%(key)"
      if (_name == "Gesture") text = text + ",%(options["fingers"] || 3)"
    }
    if (_name == "Keys") kind = kind + (options["flags"] || "")
    Df.option("canvas_bind_on", options["scope"] || "everywhere")
    Df.option(kind, text + "," + action_(action))
    Df.option("canvas_bind_on", "everywhere")
  }

  // a button name as a mousebind takes it: left, BTN_LEFT -> btn_left; a
  // button code (code:273) as it is
  button_(name) {
    var key = Df.lower_(name)
    return key.startsWith("btn_") || key.startsWith("code:") ? key : "btn_" + key
  }

  // Mouse.chord("left+right", ["canvas_dragspawn", "foot"]): hold the first
  // button, press the second, as in hevel (canvas_chord). Modifiers come
  // first ("SUPER+left+right"), and a scope as for bind
  chord(combo, action) { chord(combo, {}, action) }
  chord(combo, options, action) {
    if (_name != "Mouse") return Df.warn_("%(_name) has no chords: use Mouse.chord.")
    if (options is String) options = {"scope": options}
    var parts = combo.split("+")
    if (parts.count < 2) return Df.warn_("A chord names two buttons, such as \"left+right\".")
    var mods = parts.count > 2 ? parts[0...-2].join("+") : "NONE"
    var text = "%(mods),%(button_(parts[-2])),%(button_(parts[-1]))"
    Df.option("canvas_bind_on", options["scope"] || "everywhere")
    Df.option("canvas_chord", text + "," + action_(action))
    Df.option("canvas_bind_on", "everywhere")
  }

  action_(action) {
    // a mouse bind's function gets the window under the pointer (,1)
    if (action is Fn) return "wren_call,%(Df.closure_(Df.check_(action))),%(_name == "Mouse" ? 1 : 0)"
    if (action is List) return action.map {|v| Df.text(v) }.join(",")
    return action
  }

  // Border.layers = [{"px": 2, "color": base, "focus": rose}, {"px": 1}]:
  // the borders of a window, innermost first. A layer is the n-th
  // definition of each repeated border key (docs: multiple borders). A
  // layer that leaves out a key a later layer sets keeps the layer before's
  // value, so the keys stay in step.
  layers=(list) {
    layers_(list, {"px": "border_px", "color": "border_color",
      "focus": "focus_color", "urgent": "urgent_color",
      "maximized": "maximized_screen_color", "scratchpad": "scratchpad_color",
      "global": "global_color", "overlay": "overlay_color",
      "select": "canvas_select_window_color"})
  }
  // the borders of the preview boxes (snap preview, select band, dragspawn)
  previewLayers=(list) {
    layers_(list, {"px": "canvas_preview_border_width", "color": "canvas_preview_border_color"})
  }
  layers_(list, keys) {
    if (_name != "Border") Fiber.abort("%(_name) has no border layers: use Border.")
    var used = []
    for (layer in list) {
      for (role in layer.keys) {
        if (keys[role] == null) Fiber.abort("\"%(role)\" is not a border layer key: use %(keys.keys.toList.join(", ")).")
        if (!used.contains(role)) used.add(role)
      }
    }
    var last = {}
    var n = 0
    for (layer in list) {
      n = n + 1
      for (role in used) {
        var value = layer.containsKey(role) ? layer[role] : last[role]
        if (value == null) Fiber.abort("Border layer %(n) needs %(role): a later layer sets it.")
        last[role] = value
        Df.option(keys[role], value)
      }
    }
  }

  // Layer.rule("waybar", {"noBlur": true, "animationTypeOpen": "fade"}):
  // a layer_rule for the layer surfaces whose namespace matches [name]
  rule(name, fields) {
    if (_name != "Layer") Fiber.abort("%(_name) has no rules: windows use Window.onOpen.")
    var text = "layer_name:%(name)"
    for (key in fields.keys) text = text + ",%(Df.snake_(key)):%(Df.text(fields[key]))"
    Df.option("layer_rule", text)
  }

  // Canvas.onTag {|tag, monitor| ... }: the viewed tag of a monitor changed
  // (also once at start, for the first tag)
  onTag(fn) {
    if (_name != "Canvas") Fiber.abort("%(_name) has no onTag: use Canvas.onTag.")
    Df.on_("tag", fn)
  }

  // the binds made in [fn] work in key mode [name]
  mode(name, fn) {
    var outer = _mode || "default"
    _mode = name
    Df.option("key_mode", name)
    fn.call()
    _mode = outer
    Df.option("key_mode", outer)
  }

  // bind scopes: where the pointer must be
  canvas { "canvas" }
  window { "window" }
  desktop { "desktop" }
  everywhere { "everywhere" }

  // generated: setters
  accelProfile=(v) { set_("accelProfile", "accel_profile", v, "Mouse Trackpad") }
  accelSpeed=(v) { set_("accelSpeed", "accel_speed", v, "Mouse Trackpad") }
  allowLockTransparent=(v) { set_("allowLockTransparent", "allow_lock_transparent", v, "Dragonfruit") }
  allowShortcutsInhibit=(v) { set_("allowShortcutsInhibit", "allow_shortcuts_inhibit", v, "Dragonfruit") }
  allowTearing=(v) { set_("allowTearing", "allow_tearing", v, "Dragonfruit") }
  alwaysShowGroupBar=(v) { set_("alwaysShowGroupBar", "always_show_group_bar", v, "Dragonfruit") }
  animationCurveEnter=(v) { set_("animationCurveEnter", "animation_curve_enter", v, "Desktop") }
  animationCurveExit=(v) { set_("animationCurveExit", "animation_curve_exit", v, "Desktop") }
  animationCurveMove=(v) { set_("animationCurveMove", "animation_curve_move", v, "Desktop") }
  animationDirection=(v) { set_("animationDirection", "animation_direction", v, "Tag") }
  animationDurationEnter=(v) { set_("animationDurationEnter", "animation_duration_enter", v, "Desktop") }
  animationDurationExit=(v) { set_("animationDurationExit", "animation_duration_exit", v, "Desktop") }
  animationDurationMove=(v) { set_("animationDurationMove", "animation_duration_move", v, "Desktop") }
  animationTypeClose=(v) { set_("animationTypeClose", "animation_type_close", v, "Layer") }
  animationTypeOpen=(v) { set_("animationTypeOpen", "animation_type_open", v, "Layer") }
  animations=(v) { set_("animations", "animations", v, "Layer") }
  autoReloadConfig=(v) { set_("autoReloadConfig", "auto_reload_config", v, "Dragonfruit") }
  bgColor=(v) { set_("bgColor", "bg_color", v, "Jump") }
  bindApplyTimeout=(v) { set_("bindApplyTimeout", "bind_apply_timeout", v, "Axis") }
  blur=(v) { set_("blur", "blur", v, "Shadows") }
  borderColor=(v) { set_("borderColor", "border_color", v, "Jump") }
  borderWidth=(v) { set_("borderWidth", "border_width", v, "Jump WorkspaceOverview") }
  buttonColor=(v) { set_("buttonColor", "button_color", v, "GroupBar") }
  buttonMap=(v) { set_("buttonMap", "button_map", v, "Dragonfruit") }
  buttonMargin=(v) { set_("buttonMargin", "button_margin", v, "GroupBar") }
  buttonSize=(v) { set_("buttonSize", "button_size", v, "GroupBar") }
  cameraFling=(v) { set_("cameraFling", "camera_fling", v, "Canvas") }
  cameraFlingWindow=(v) { set_("cameraFlingWindow", "camera_fling_window", v, "Canvas") }
  cameraFlyDuration=(v) { set_("cameraFlyDuration", "camera_fly_duration", v, "Canvas") }
  cameraFriction=(v) { set_("cameraFriction", "camera_friction", v, "Canvas") }
  cameraPanAccel=(v) { set_("cameraPanAccel", "camera_pan_accel", v, "Canvas") }
  cameraRestSpeed=(v) { set_("cameraRestSpeed", "camera_rest_speed", v, "Canvas") }
  cancelKey=(v) { set_("cancelKey", "cancel_key", v, "Canvas") }
  carousel=(v) { set_("carousel", "carousel", v, "Tag") }
  cascadeAnchor=(v) { set_("cascadeAnchor", "cascade_anchor", v, "Canvas") }
  cascadeScope=(v) { set_("cascadeScope", "cascade_scope", v, "Canvas") }
  centerMasterOverspread=(v) { set_("centerMasterOverspread", "center_master_overspread", v, "Dragonfruit") }
  centerWhenSingleStack=(v) { set_("centerWhenSingleStack", "center_when_single_stack", v, "Dragonfruit") }
  chordTimeout=(v) { set_("chordTimeout", "chord_timeout", v, "Canvas") }
  circleLayout=(v) { set_("circleLayout", "circle_layout", v, "Dragonfruit") }
  clickMethod=(v) { set_("clickMethod", "click_method", v, "Mouse Trackpad") }
  closeButtonEnable=(v) { set_("closeButtonEnable", "close_button_enable", v, "GroupBar") }
  clusterDistance=(v) { set_("clusterDistance", "cluster_distance", v, "Canvas") }
  clusterMaxDistance=(v) { set_("clusterMaxDistance", "cluster_max_distance", v, "Canvas") }
  clusterMinSize=(v) { set_("clusterMinSize", "cluster_min_size", v, "Canvas") }
  color=(v) { set_("color", "color", v, "Border Scratchpad Shadows") }
  corner=(v) { set_("corner", "corner", v, "Drag Hotarea") }
  cornerRadius=(v) { set_("cornerRadius", "corner_radius", v, "Jump") }
  crossMonitor=(v) { set_("crossMonitor", "cross_monitor", v, "Focus Scratchpad") }
  crossTag=(v) { set_("crossTag", "cross_tag", v, "Focus") }
  css=(v) { set_("css", "css", v, "Desktop") }
  curveClose=(v) { set_("curveClose", "curve_close", v, "Animation") }
  curveFocus=(v) { set_("curveFocus", "curve_focus", v, "Animation") }
  curveMove=(v) { set_("curveMove", "curve_move", v, "Animation") }
  curveOpacityFadeIn=(v) { set_("curveOpacityFadeIn", "curve_opacity_fade_in", v, "Animation") }
  curveOpacityFadeOut=(v) { set_("curveOpacityFadeOut", "curve_opacity_fade_out", v, "Animation") }
  curveOpen=(v) { set_("curveOpen", "curve_open", v, "Animation") }
  curveOverview=(v) { set_("curveOverview", "curve_overview", v, "Animation") }
  curveTag=(v) { set_("curveTag", "curve_tag", v, "Animation") }
  curveWorkspaceOverviewClose=(v) { set_("curveWorkspaceOverviewClose", "curve_workspace_overview_close", v, "Animation") }
  curveWorkspaceOverviewMove=(v) { set_("curveWorkspaceOverviewMove", "curve_workspace_overview_move", v, "Animation") }
  curveWorkspaceOverviewOpen=(v) { set_("curveWorkspaceOverviewOpen", "curve_workspace_overview_open", v, "Animation") }
  deckTabMode=(v) { set_("deckTabMode", "deck_tab_mode", v, "Dragonfruit") }
  decorateBgColor=(v) { set_("decorateBgColor", "decorate_bg_color", v, "GroupBar TabBar") }
  decorateBorderColor=(v) { set_("decorateBorderColor", "decorate_border_color", v, "GroupBar TabBar") }
  decorateBorderWidth=(v) { set_("decorateBorderWidth", "decorate_border_width", v, "GroupBar TabBar") }
  decorateCornerRadius=(v) { set_("decorateCornerRadius", "decorate_corner_radius", v, "GroupBar TabBar") }
  decorateFgColor=(v) { set_("decorateFgColor", "decorate_fg_color", v, "GroupBar TabBar") }
  decorateFocusBgColor=(v) { set_("decorateFocusBgColor", "decorate_focus_bg_color", v, "GroupBar TabBar") }
  decorateFocusFgColor=(v) { set_("decorateFocusFgColor", "decorate_focus_fg_color", v, "GroupBar TabBar") }
  decorateFontDesc=(v) { set_("decorateFontDesc", "decorate_font_desc", v, "GroupBar TabBar") }
  decoratePaddingX=(v) { set_("decoratePaddingX", "decorate_padding_x", v, "GroupBar TabBar") }
  decoratePaddingY=(v) { set_("decoratePaddingY", "decorate_padding_y", v, "GroupBar TabBar") }
  defaultMasterCount=(v) { set_("defaultMasterCount", "default_master_count", v, "Dragonfruit") }
  defaultMasterFactor=(v) { set_("defaultMasterFactor", "default_master_factor", v, "Dragonfruit") }
  defaultProportion=(v) { set_("defaultProportion", "default_proportion", v, "Scroller") }
  defaultProportionSingle=(v) { set_("defaultProportionSingle", "default_proportion_single", v, "Scroller") }
  dim=(v) { set_("dim", "dim", v, "Special") }
  directionOnlyZoneOverlap=(v) { set_("directionOnlyZoneOverlap", "direction_only_zone_overlap", v, "Focus") }
  disableMiddlePaste=(v) { set_("disableMiddlePaste", "disable_middle_paste", v, "Dragonfruit") }
  disableOnFullscreen=(v) { set_("disableOnFullscreen", "disable_on_fullscreen", v, "Hotarea") }
  disableWhileTyping=(v) { set_("disableWhileTyping", "disable_while_typing", v, "Trackpad") }
  disabled=(v) { set_("disabled", "disabled", v, "Trackpad") }
  dragCancelKey=(v) { set_("dragCancelKey", "drag_cancel_key", v, "Canvas") }
  dragLock=(v) { set_("dragLock", "drag_lock", v, "Trackpad") }
  dragScrollSpeed=(v) { set_("dragScrollSpeed", "drag_scroll_speed", v, "WorkspaceOverview") }
  dragThreshold=(v) { set_("dragThreshold", "drag_threshold", v, "WorkspaceOverview") }
  dragspawnButton=(v) { set_("dragspawnButton", "dragspawn_button", v, "Canvas") }
  dragspawnCancelKey=(v) { set_("dragspawnCancelKey", "dragspawn_cancel_key", v, "Canvas") }
  dragspawnCursor=(v) { set_("dragspawnCursor", "dragspawn_cursor", v, "Canvas") }
  dragspawnMinSize=(v) { set_("dragspawnMinSize", "dragspawn_min_size", v, "Canvas") }
  dragspawnSnap=(v) { set_("dragspawnSnap", "dragspawn_snap", v, "Canvas") }
  dropColor=(v) { set_("dropColor", "drop_color", v, "Dragonfruit") }
  dropSimpleSplit=(v) { set_("dropSimpleSplit", "drop_simple_split", v, "Dwindle") }
  durationClose=(v) { set_("durationClose", "duration_close", v, "Animation") }
  durationFocus=(v) { set_("durationFocus", "duration_focus", v, "Animation") }
  durationMove=(v) { set_("durationMove", "duration_move", v, "Animation") }
  durationOpen=(v) { set_("durationOpen", "duration_open", v, "Animation") }
  durationOverview=(v) { set_("durationOverview", "duration_overview", v, "Animation") }
  durationTag=(v) { set_("durationTag", "duration_tag", v, "Animation") }
  durationWorkspaceOverviewClose=(v) { set_("durationWorkspaceOverviewClose", "duration_workspace_overview_close", v, "Animation") }
  durationWorkspaceOverviewMove=(v) { set_("durationWorkspaceOverviewMove", "duration_workspace_overview_move", v, "Animation") }
  durationWorkspaceOverviewOpen=(v) { set_("durationWorkspaceOverviewOpen", "duration_workspace_overview_open", v, "Animation") }
  edgeScrollerFocusAllowSpeed=(v) { set_("edgeScrollerFocusAllowSpeed", "edge_scroller_focus_allow_speed", v, "Dragonfruit") }
  edgeScrollerPointerFocus=(v) { set_("edgeScrollerPointerFocus", "edge_scroller_pointer_focus", v, "Dragonfruit") }
  enable=(v) { set_("enable", "enable", v, "Dim Touch") }
  enableBorderResize=(v) { set_("enableBorderResize", "enable_border_resize", v, "Dragonfruit") }
  enableFloatingSnap=(v) { set_("enableFloatingSnap", "enable_floating_snap", v, "Dragonfruit") }
  enableMouseEmulation=(v) { set_("enableMouseEmulation", "enable_mouse_emulation", v, "Touch") }
  enabled=(v) { set_("enabled", "enabled", v, "Animation Blur Hotarea Shadows") }
  exchangeCrossMonitor=(v) { set_("exchangeCrossMonitor", "exchange_cross_monitor", v, "Dragonfruit") }
  fadeIn=(v) { set_("fadeIn", "fade_in", v, "Animation") }
  fadeInBeginOpacity=(v) { set_("fadeInBeginOpacity", "fade_in_begin_opacity", v, "Animation") }
  fadeOut=(v) { set_("fadeOut", "fade_out", v, "Animation") }
  fadeOutBeginOpacity=(v) { set_("fadeOutBeginOpacity", "fade_out_begin_opacity", v, "Animation") }
  fgColor=(v) { set_("fgColor", "fg_color", v, "Jump") }
  floatFullToTop=(v) { set_("floatFullToTop", "float_full_to_top", v, "Dragonfruit") }
  focusBgColor=(v) { set_("focusBgColor", "focus_bg_color", v, "Jump") }
  focusCenter=(v) { set_("focusCenter", "focus_center", v, "Scroller") }
  focusColor=(v) { set_("focusColor", "focus_color", v, "Border") }
  focusDirFrom=(v) { set_("focusDirFrom", "focus_dir_from", v, "Canvas") }
  focusFgColor=(v) { set_("focusFgColor", "focus_fg_color", v, "Jump") }
  focusedColor=(v) { set_("focusedColor", "focused_color", v, "Dim") }
  focusedDimOpacity=(v) { set_("focusedDimOpacity", "focused_dim_opacity", v, "WorkspaceOverview") }
  focusedOpacity=(v) { set_("focusedOpacity", "focused_opacity", v, "Dragonfruit") }
  followFocus=(v) { set_("followFocus", "follow_focus", v, "Canvas") }
  followFocusDelay=(v) { set_("followFocusDelay", "follow_focus_delay", v, "Canvas") }
  followNewWindows=(v) { set_("followNewWindows", "follow_new_windows", v, "Canvas") }
  fontDesc=(v) { set_("fontDesc", "font_desc", v, "Jump") }
  gap=(v) { set_("gap", "gap", v, "Border TitleBar WorkspaceOverview") }
  gapInner=(v) { set_("gapInner", "gap_inner", v, "Overview") }
  gapInnerHorizontal=(v) { set_("gapInnerHorizontal", "gap_inner_horizontal", v, "Special") }
  gapInnerVertical=(v) { set_("gapInnerVertical", "gap_inner_vertical", v, "Special") }
  gapOuter=(v) { set_("gapOuter", "gap_outer", v, "Overview") }
  gapOuterHorizontal=(v) { set_("gapOuterHorizontal", "gap_outer_horizontal", v, "Special") }
  gapOuterVertical=(v) { set_("gapOuterVertical", "gap_outer_vertical", v, "Special") }
  gather=(v) { set_("gather", "gather", v, "Tag") }
  globalColor=(v) { set_("globalColor", "global_color", v, "Dragonfruit") }
  gridHeight=(v) { set_("gridHeight", "grid_height", v, "Desktop") }
  gridSnap=(v) { set_("gridSnap", "grid_snap", v, "Desktop") }
  gridWidth=(v) { set_("gridWidth", "grid_width", v, "Desktop") }
  hdrDepth=(v) { set_("hdrDepth", "hdr_depth", v, "Dragonfruit") }
  height=(v) { set_("height", "height", v, "GroupBar TabBar TitleBar") }
  heightRatio=(v) { set_("heightRatio", "height_ratio", v, "Scratchpad") }
  hideOnKeypress=(v) { set_("hideOnKeypress", "hide_on_keypress", v, "Cursor") }
  hideTimeout=(v) { set_("hideTimeout", "hide_timeout", v, "Cursor") }
  horizontalSplit=(v) { set_("horizontalSplit", "horizontal_split", v, "Dwindle") }
  iconSize=(v) { set_("iconSize", "icon_size", v, "Desktop") }
  iconTheme=(v) { set_("iconTheme", "icon_theme", v, "Desktop") }
  ignoreProportionSingle=(v) { set_("ignoreProportionSingle", "ignore_proportion_single", v, "Scroller") }
  ignoreScale=(v) { set_("ignoreScale", "ignore_scale", v, "Xwayland") }
  inhibitIgnoreVisible=(v) { set_("inhibitIgnoreVisible", "inhibit_ignore_visible", v, "Idle") }
  inhibitWhenFullscreen=(v) { set_("inhibitWhenFullscreen", "inhibit_when_fullscreen", v, "Idle") }
  innerHorizontal=(v) { set_("innerHorizontal", "inner_horizontal", v, "Gap") }
  innerVertical=(v) { set_("innerVertical", "inner_vertical", v, "Gap") }
  jumpCancelKey=(v) { set_("jumpCancelKey", "jump_cancel_key", v, "Canvas") }
  labels=(v) { set_("labels", "labels", v, "Jump") }
  layer=(v) { set_("layer", "layer", v, "Blur") }
  layout=(v) { set_("layout", "layout", v, "Keyboard") }
  leftHanded=(v) { set_("leftHanded", "left_handed", v, "Mouse Trackpad") }
  live=(v) { set_("live", "live", v, "Gesture") }
  manualSplit=(v) { set_("manualSplit", "manual_split", v, "Dwindle") }
  maximizedScreenColor=(v) { set_("maximizedScreenColor", "maximized_screen_color", v, "Dragonfruit") }
  middleButtonEmulation=(v) { set_("middleButtonEmulation", "middle_button_emulation", v, "Mouse Trackpad") }
  model=(v) { set_("model", "model", v, "Keyboard") }
  moveCancelKey=(v) { set_("moveCancelKey", "move_cancel_key", v, "Canvas") }
  naturalScrolling=(v) { set_("naturalScrolling", "natural_scrolling", v, "Mouse Trackpad") }
  newIsMaster=(v) { set_("newIsMaster", "new_is_master", v, "Dragonfruit") }
  noBorder=(v) { set_("noBorder", "no_border", v, "Monocle") }
  noBorderWhenSingle=(v) { set_("noBorderWhenSingle", "no_border_when_single", v, "Dragonfruit") }
  noGap=(v) { set_("noGap", "no_gap", v, "Monocle") }
  noRadius=(v) { set_("noRadius", "no_radius", v, "Monocle") }
  noRadiusWhenSingle=(v) { set_("noRadiusWhenSingle", "no_radius_when_single", v, "Dragonfruit") }
  num=(v) { set_("num", "num", v, "Tag") }
  numlockOn=(v) { set_("numlockOn", "numlock_on", v, "Keyboard") }
  occupiedKeepSeenTags=(v) { set_("occupiedKeepSeenTags", "occupied_keep_seen_tags", v, "WorkspaceOverview") }
  onActivate=(v) { set_("onActivate", "on_activate", v, "Focus") }
  onlyFloating=(v) { set_("onlyFloating", "only_floating", v, "Shadows") }
  optimized=(v) { set_("optimized", "optimized", v, "Blur") }
  options=(v) { set_("options", "options", v, "Keyboard") }
  outerHorizontal=(v) { set_("outerHorizontal", "outer_horizontal", v, "Gap") }
  outerVertical=(v) { set_("outerVertical", "outer_vertical", v, "Gap") }
  overcircleCenterRatio=(v) { set_("overcircleCenterRatio", "overcircle_center_ratio", v, "Dragonfruit") }
  overlayColor=(v) { set_("overlayColor", "overlay_color", v, "Dragonfruit") }
  overviewCancelKey=(v) { set_("overviewCancelKey", "overview_cancel_key", v, "Canvas") }
  overviewCompression=(v) { set_("overviewCompression", "overview_compression", v, "Canvas") }
  overviewMargin=(v) { set_("overviewMargin", "overview_margin", v, "Canvas") }
  overviewMode=(v) { set_("overviewMode", "overview_mode", v, "Canvas") }
  overviewSpacing=(v) { set_("overviewSpacing", "overview_spacing", v, "Canvas") }
  paddingX=(v) { set_("paddingX", "padding_x", v, "Jump") }
  paddingY=(v) { set_("paddingY", "padding_y", v, "Jump") }
  paramsBrightness=(v) { set_("paramsBrightness", "params_brightness", v, "Blur") }
  paramsContrast=(v) { set_("paramsContrast", "params_contrast", v, "Blur") }
  paramsNoise=(v) { set_("paramsNoise", "params_noise", v, "Blur") }
  paramsNumPasses=(v) { set_("paramsNumPasses", "params_num_passes", v, "Blur") }
  paramsRadius=(v) { set_("paramsRadius", "params_radius", v, "Blur") }
  paramsSaturation=(v) { set_("paramsSaturation", "params_saturation", v, "Blur") }
  persistence=(v) { set_("persistence", "persistence", v, "Xwayland") }
  placement=(v) { set_("placement", "placement", v, "Canvas") }
  positionX=(v) { set_("positionX", "position_x", v, "Shadows") }
  positionY=(v) { set_("positionY", "position_y", v, "Shadows") }
  precompute=(v) { set_("precompute", "precompute", v, "Canvas") }
  preferCenter=(v) { set_("preferCenter", "prefer_center", v, "Scroller") }
  preferOverspread=(v) { set_("preferOverspread", "prefer_overspread", v, "Scroller") }
  preserveSplit=(v) { set_("preserveSplit", "preserve_split", v, "Dwindle") }
  previewBlur=(v) { set_("previewBlur", "preview_blur", v, "Canvas") }
  previewBorderColor=(v) { set_("previewBorderColor", "preview_border_color", v, "Canvas") }
  previewBorderRadius=(v) { set_("previewBorderRadius", "preview_border_radius", v, "Canvas") }
  previewBorderWidth=(v) { set_("previewBorderWidth", "preview_border_width", v, "Canvas") }
  previewColor=(v) { set_("previewColor", "preview_color", v, "Canvas") }
  previewShadow=(v) { set_("previewShadow", "preview_shadow", v, "Canvas") }
  previewShadowBlur=(v) { set_("previewShadowBlur", "preview_shadow_blur", v, "Canvas") }
  previewShadowColor=(v) { set_("previewShadowColor", "preview_shadow_color", v, "Canvas") }
  previewShadowPositionX=(v) { set_("previewShadowPositionX", "preview_shadow_position_x", v, "Canvas") }
  previewShadowPositionY=(v) { set_("previewShadowPositionY", "preview_shadow_position_y", v, "Canvas") }
  previewShadowSize=(v) { set_("previewShadowSize", "preview_shadow_size", v, "Canvas") }
  proportionPreset=(v) { set_("proportionPreset", "proportion_preset", v, "Scroller") }
  px=(v) { set_("px", "px", v, "Border") }
  radius=(v) { set_("radius", "radius", v, "Border") }
  repeatDelay=(v) { set_("repeatDelay", "repeat_delay", v, "Keyboard") }
  repeatRate=(v) { set_("repeatRate", "repeat_rate", v, "Keyboard") }
  resizeCancelKey=(v) { set_("resizeCancelKey", "resize_cancel_key", v, "Canvas") }
  resizeSize=(v) { set_("resizeSize", "resize_size", v, "Border") }
  resizeSnap=(v) { set_("resizeSnap", "resize_snap", v, "Canvas") }
  rightButtonClose=(v) { set_("rightButtonClose", "right_button_close", v, "Monocle") }
  rootColor=(v) { set_("rootColor", "root_color", v, "Dragonfruit") }
  rules=(v) { set_("rules", "rules", v, "Keyboard") }
  scrollButton=(v) { set_("scrollButton", "scroll_button", v, "Mouse Trackpad") }
  scrollDecelGain=(v) { set_("scrollDecelGain", "scroll_decel_gain", v, "WorkspaceOverview") }
  scrollDecelStartInterval=(v) { set_("scrollDecelStartInterval", "scroll_decel_start_interval", v, "WorkspaceOverview") }
  scrollDirection=(v) { set_("scrollDirection", "scroll_direction", v, "WorkspaceOverview") }
  scrollFactor=(v) { set_("scrollFactor", "scroll_factor", v, "Axis Trackpad") }
  scrollMethod=(v) { set_("scrollMethod", "scroll_method", v, "Mouse Trackpad") }
  scrollRatio=(v) { set_("scrollRatio", "scroll_ratio", v, "WorkspaceOverview") }
  selectCancelKey=(v) { set_("selectCancelKey", "select_cancel_key", v, "Canvas") }
  selectClearOnClick=(v) { set_("selectClearOnClick", "select_clear_on_click", v, "Canvas") }
  selectEnabled=(v) { set_("selectEnabled", "select_enabled", v, "Canvas") }
  selectMode=(v) { set_("selectMode", "select_mode", v, "Canvas") }
  selectUnfocus=(v) { set_("selectUnfocus", "select_unfocus", v, "Desktop") }
  selectWindowColor=(v) { set_("selectWindowColor", "select_window_color", v, "Canvas") }
  sendEventsMode=(v) { set_("sendEventsMode", "send_events_mode", v, "Dragonfruit Mouse Trackpad") }
  shader=(v) { set_("shader", "shader", v, "Canvas") }
  shaderAsync=(v) { set_("shaderAsync", "shader_async", v, "Canvas") }
  shaderCopy=(v) { set_("shaderCopy", "shader_copy", v, "Canvas") }
  shaderDir=(v) { set_("shaderDir", "shader_dir", v, "Canvas") }
  shadows=(v) { set_("shadows", "shadows", v, "Layer") }
  singleScratchpad=(v) { set_("singleScratchpad", "single_scratchpad", v, "Dragonfruit") }
  size=(v) { set_("size", "size", v, "Cursor Hotarea Shadows") }
  sloppyFocus=(v) { set_("sloppyFocus", "sloppy_focus", v, "Dragonfruit") }
  smartGaps=(v) { set_("smartGaps", "smart_gaps", v, "Dragonfruit") }
  smartSplit=(v) { set_("smartSplit", "smart_split", v, "Dwindle") }
  snapDistance=(v) { set_("snapDistance", "snap_distance", v, "Dragonfruit") }
  snapNoOverlap=(v) { set_("snapNoOverlap", "snap_no_overlap", v, "Canvas") }
  spawnHeight=(v) { set_("spawnHeight", "spawn_height", v, "Canvas") }
  spawnWidth=(v) { set_("spawnWidth", "spawn_width", v, "Canvas") }
  splitColor=(v) { set_("splitColor", "split_color", v, "Dragonfruit") }
  splitRatio=(v) { set_("splitRatio", "split_ratio", v, "Dwindle") }
  structs=(v) { set_("structs", "structs", v, "Scroller") }
  swipeCancelRatio=(v) { set_("swipeCancelRatio", "swipe_cancel_ratio", v, "Gesture") }
  swipeDistance=(v) { set_("swipeDistance", "swipe_distance", v, "Gesture") }
  swipeMinSpeedToForce=(v) { set_("swipeMinSpeedToForce", "swipe_min_speed_to_force", v, "Gesture") }
  swipeMinThreshold=(v) { set_("swipeMinThreshold", "swipe_min_threshold", v, "Dragonfruit") }
  switcherCancelKey=(v) { set_("switcherCancelKey", "switcher_cancel_key", v, "Canvas") }
  syncObjEnable=(v) { set_("syncObjEnable", "sync_obj_enable", v, "Dragonfruit") }
  tabMode=(v) { set_("tabMode", "tab_mode", v, "Monocle") }
  tagCrossMonitor=(v) { set_("tagCrossMonitor", "tag_cross_monitor", v, "Special") }
  tapAndDrag=(v) { set_("tapAndDrag", "tap_and_drag", v, "Trackpad") }
  tapToClick=(v) { set_("tapToClick", "tap_to_click", v, "Trackpad") }
  theme=(v) { set_("theme", "theme", v, "Cursor") }
  tileToTile=(v) { set_("tileToTile", "tile_to_tile", v, "Drag") }
  typeClose=(v) { set_("typeClose", "type_close", v, "Animation") }
  typeOpen=(v) { set_("typeOpen", "type_open", v, "Animation") }
  unfocusedColor=(v) { set_("unfocusedColor", "unfocused_color", v, "Dim") }
  unfocusedDimOpacity=(v) { set_("unfocusedDimOpacity", "unfocused_dim_opacity", v, "WorkspaceOverview") }
  unfocusedOpacity=(v) { set_("unfocusedOpacity", "unfocused_opacity", v, "Dragonfruit") }
  urgentColor=(v) { set_("urgentColor", "urgent_color", v, "Dragonfruit") }
  variant=(v) { set_("variant", "variant", v, "Keyboard") }
  verticalSplit=(v) { set_("verticalSplit", "vertical_split", v, "Dwindle") }
  viewCurrentToBack=(v) { set_("viewCurrentToBack", "view_current_to_back", v, "Dragonfruit") }
  warpCursor=(v) { set_("warpCursor", "warp_cursor", v, "Drag Dragonfruit") }
  widthRatio=(v) { set_("widthRatio", "width_ratio", v, "Scratchpad") }
  windowFling=(v) { set_("windowFling", "window_fling", v, "Canvas") }
  windowFlingWindow=(v) { set_("windowFlingWindow", "window_fling_window", v, "Canvas") }
  windowFriction=(v) { set_("windowFriction", "window_friction", v, "Canvas") }
  windowRestSpeed=(v) { set_("windowRestSpeed", "window_rest_speed", v, "Canvas") }
  workspaceOverviewCancelKey=(v) { set_("workspaceOverviewCancelKey", "workspace_overview_cancel_key", v, "Canvas") }
  zoomEndRatio=(v) { set_("zoomEndRatio", "zoom_end_ratio", v, "Animation") }
  zoomInitialRatio=(v) { set_("zoomInitialRatio", "zoom_initial_ratio", v, "Animation") }
  zoomStep=(v) { set_("zoomStep", "zoom_step", v, "Canvas") }
  // end generated
}

// generated: groups
var Animation = Settings.new_("Animation", "animation_", {"enabled": "animations", "fadeInBeginOpacity": "fade_in_begin_opacity", "fadeOutBeginOpacity": "fade_out_begin_opacity", "zoomEndRatio": "zoom_end_ratio", "zoomInitialRatio": "zoom_initial_ratio"})
var Axis = Settings.new_("Axis", "axis_", {})
var Blur = Settings.new_("Blur", "blur_", {"enabled": "blur"})
var Border = Settings.new_("Border", "border_", {"focusColor": "focus_color", "gap": "inner_border_gap"})
var Canvas = Settings.new_("Canvas", "canvas_", {})
var Cursor = Settings.new_("Cursor", "cursor_", {})
var Desktop = Settings.new_("Desktop", "canvas_desktop_", {})
var Dim = Settings.new_("Dim", "dim_", {})
var Drag = Settings.new_("Drag", "drag_", {})
var Dragonfruit = Settings.new_("Dragonfruit", "", {})
var Dwindle = Settings.new_("Dwindle", "dwindle_", {})
var Focus = Settings.new_("Focus", "focus_", {})
var Gap = Settings.new_("Gap", "gap_", {})
var Gesture = Settings.new_("Gesture", "gesture_", {})
var GroupBar = Settings.new_("GroupBar", "group_bar_", {})
var Hotarea = Settings.new_("Hotarea", "hotarea_", {"enabled": "enable_hotarea"})
var Idle = Settings.new_("Idle", "idle_", {})
var Jump = Settings.new_("Jump", "jump_label_decorate_", {"labels": "jump_labels"})
var Keyboard = Settings.new_("Keyboard", "xkb_rules_", {"numlockOn": "numlock_on", "repeatDelay": "repeat_delay", "repeatRate": "repeat_rate"})
var Layer = Settings.new_("Layer", "layer_", {})
var Monocle = Settings.new_("Monocle", "monocle_", {})
var Mouse = Settings.new_("Mouse", "mouse_", {})
var Overview = Settings.new_("Overview", "overview_", {})
var Scratchpad = Settings.new_("Scratchpad", "scratchpad_", {})
var Scroller = Settings.new_("Scroller", "scroller_", {})
var Shadows = Settings.new_("Shadows", "shadows_", {"enabled": "shadows", "onlyFloating": "shadow_only_floating"})
var Special = Settings.new_("Special", "special_", {})
var TabBar = Settings.new_("TabBar", "tab_bar_", {})
var Tag = Settings.new_("Tag", "tag_", {})
var TitleBar = Settings.new_("TitleBar", "title_message_bar_", {})
var Touch = Settings.new_("Touch", "touch_", {})
var Trackpad = Settings.new_("Trackpad", "trackpad_", {"disabled": "disable_trackpad", "dragLock": "drag_lock", "tapAndDrag": "tap_and_drag", "tapToClick": "tap_to_click"})
var WorkspaceOverview = Settings.new_("WorkspaceOverview", "workspace_overview_", {})
var Xwayland = Settings.new_("Xwayland", "xwayland_", {})
// end generated

// binds without settings of their own
var Keys = Settings.new_("Keys", "keys_", {})
var Switch = Settings.new_("Switch", "switch_", {})
