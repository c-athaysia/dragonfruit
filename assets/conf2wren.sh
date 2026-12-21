#!/usr/bin/env bash
# conf2wren.sh - turns a Dragonfruit (or Mango) config.conf into config.wren,
# the only config Dragonfruit reads. Installed as dragonfruit-conf2wren:
# dragonfruit runs it once when it finds a config.conf and no config.wren.
#
#   dragonfruit-conf2wren [--current] [config.conf] > config.wren
#
# --current: the config is already current, skip the one time fixes.
# The double border keys (inner_border_px ...) need dragonfruit in PATH or
# DRAGONFRUIT=<binary>. A .toml config is not converted.

set -u

# generated: setters
declare -A SETTERS=(
	[animation_curve_close]=Animation.curveClose
	[animation_curve_focus]=Animation.curveFocus
	[animation_curve_move]=Animation.curveMove
	[animation_curve_opacity_fade_in]=Animation.curveOpacityFadeIn
	[animation_curve_opacity_fade_out]=Animation.curveOpacityFadeOut
	[animation_curve_open]=Animation.curveOpen
	[animation_curve_overview]=Animation.curveOverview
	[animation_curve_tag]=Animation.curveTag
	[animation_curve_workspace_overview_close]=Animation.curveWorkspaceOverviewClose
	[animation_curve_workspace_overview_move]=Animation.curveWorkspaceOverviewMove
	[animation_curve_workspace_overview_open]=Animation.curveWorkspaceOverviewOpen
	[animation_duration_close]=Animation.durationClose
	[animation_duration_focus]=Animation.durationFocus
	[animation_duration_move]=Animation.durationMove
	[animation_duration_open]=Animation.durationOpen
	[animation_duration_overview]=Animation.durationOverview
	[animation_duration_tag]=Animation.durationTag
	[animation_duration_workspace_overview_close]=Animation.durationWorkspaceOverviewClose
	[animation_duration_workspace_overview_move]=Animation.durationWorkspaceOverviewMove
	[animation_duration_workspace_overview_open]=Animation.durationWorkspaceOverviewOpen
	[animation_fade_in]=Animation.fadeIn
	[animation_fade_out]=Animation.fadeOut
	[animation_type_close]=Animation.typeClose
	[animation_type_open]=Animation.typeOpen
	[animations]=Animation.enabled
	[fade_in_begin_opacity]=Animation.fadeInBeginOpacity
	[fade_out_begin_opacity]=Animation.fadeOutBeginOpacity
	[zoom_end_ratio]=Animation.zoomEndRatio
	[zoom_initial_ratio]=Animation.zoomInitialRatio
	[axis_bind_apply_timeout]=Axis.bindApplyTimeout
	[axis_scroll_factor]=Axis.scrollFactor
	[blur]=Blur.enabled
	[blur_layer]=Blur.layer
	[blur_optimized]=Blur.optimized
	[blur_params_brightness]=Blur.paramsBrightness
	[blur_params_contrast]=Blur.paramsContrast
	[blur_params_noise]=Blur.paramsNoise
	[blur_params_num_passes]=Blur.paramsNumPasses
	[blur_params_radius]=Blur.paramsRadius
	[blur_params_saturation]=Blur.paramsSaturation
	[border_color]=Border.color
	[border_px]=Border.px
	[border_radius]=Border.radius
	[border_resize_size]=Border.resizeSize
	[focus_color]=Border.focusColor
	[inner_border_gap]=Border.gap
	[canvas_camera_fling]=Canvas.cameraFling
	[canvas_camera_fling_window]=Canvas.cameraFlingWindow
	[canvas_camera_fly_duration]=Canvas.cameraFlyDuration
	[canvas_camera_friction]=Canvas.cameraFriction
	[canvas_camera_pan_accel]=Canvas.cameraPanAccel
	[canvas_camera_rest_speed]=Canvas.cameraRestSpeed
	[canvas_cancel_key]=Canvas.cancelKey
	[canvas_cascade_anchor]=Canvas.cascadeAnchor
	[canvas_cascade_scope]=Canvas.cascadeScope
	[canvas_chord_timeout]=Canvas.chordTimeout
	[canvas_cluster_distance]=Canvas.clusterDistance
	[canvas_cluster_max_distance]=Canvas.clusterMaxDistance
	[canvas_cluster_min_size]=Canvas.clusterMinSize
	[canvas_drag_cancel_key]=Canvas.dragCancelKey
	[canvas_dragspawn_button]=Canvas.dragspawnButton
	[canvas_dragspawn_cancel_key]=Canvas.dragspawnCancelKey
	[canvas_dragspawn_cursor]=Canvas.dragspawnCursor
	[canvas_dragspawn_min_size]=Canvas.dragspawnMinSize
	[canvas_dragspawn_snap]=Canvas.dragspawnSnap
	[canvas_focus_dir_from]=Canvas.focusDirFrom
	[canvas_follow_focus]=Canvas.followFocus
	[canvas_follow_focus_delay]=Canvas.followFocusDelay
	[canvas_follow_new_windows]=Canvas.followNewWindows
	[canvas_jump_cancel_key]=Canvas.jumpCancelKey
	[canvas_move_cancel_key]=Canvas.moveCancelKey
	[canvas_overview_cancel_key]=Canvas.overviewCancelKey
	[canvas_overview_compression]=Canvas.overviewCompression
	[canvas_overview_margin]=Canvas.overviewMargin
	[canvas_overview_mode]=Canvas.overviewMode
	[canvas_overview_spacing]=Canvas.overviewSpacing
	[canvas_placement]=Canvas.placement
	[canvas_precompute]=Canvas.precompute
	[canvas_preview_blur]=Canvas.previewBlur
	[canvas_preview_border_color]=Canvas.previewBorderColor
	[canvas_preview_border_radius]=Canvas.previewBorderRadius
	[canvas_preview_border_width]=Canvas.previewBorderWidth
	[canvas_preview_color]=Canvas.previewColor
	[canvas_preview_shadow]=Canvas.previewShadow
	[canvas_preview_shadow_blur]=Canvas.previewShadowBlur
	[canvas_preview_shadow_color]=Canvas.previewShadowColor
	[canvas_preview_shadow_position_x]=Canvas.previewShadowPositionX
	[canvas_preview_shadow_position_y]=Canvas.previewShadowPositionY
	[canvas_preview_shadow_size]=Canvas.previewShadowSize
	[canvas_resize_cancel_key]=Canvas.resizeCancelKey
	[canvas_resize_snap]=Canvas.resizeSnap
	[canvas_select_cancel_key]=Canvas.selectCancelKey
	[canvas_select_clear_on_click]=Canvas.selectClearOnClick
	[canvas_select_enabled]=Canvas.selectEnabled
	[canvas_select_mode]=Canvas.selectMode
	[canvas_select_window_color]=Canvas.selectWindowColor
	[canvas_shader]=Canvas.shader
	[canvas_shader_async]=Canvas.shaderAsync
	[canvas_shader_copy]=Canvas.shaderCopy
	[canvas_shader_dir]=Canvas.shaderDir
	[canvas_snap_no_overlap]=Canvas.snapNoOverlap
	[canvas_spawn_height]=Canvas.spawnHeight
	[canvas_spawn_width]=Canvas.spawnWidth
	[canvas_switcher_cancel_key]=Canvas.switcherCancelKey
	[canvas_window_fling]=Canvas.windowFling
	[canvas_window_fling_window]=Canvas.windowFlingWindow
	[canvas_window_friction]=Canvas.windowFriction
	[canvas_window_rest_speed]=Canvas.windowRestSpeed
	[canvas_workspace_overview_cancel_key]=Canvas.workspaceOverviewCancelKey
	[canvas_zoom_step]=Canvas.zoomStep
	[cursor_hide_on_keypress]=Cursor.hideOnKeypress
	[cursor_hide_timeout]=Cursor.hideTimeout
	[cursor_size]=Cursor.size
	[cursor_theme]=Cursor.theme
	[canvas_desktop_animation_curve_enter]=Desktop.animationCurveEnter
	[canvas_desktop_animation_curve_exit]=Desktop.animationCurveExit
	[canvas_desktop_animation_curve_move]=Desktop.animationCurveMove
	[canvas_desktop_animation_duration_enter]=Desktop.animationDurationEnter
	[canvas_desktop_animation_duration_exit]=Desktop.animationDurationExit
	[canvas_desktop_animation_duration_move]=Desktop.animationDurationMove
	[canvas_desktop_css]=Desktop.css
	[canvas_desktop_grid_height]=Desktop.gridHeight
	[canvas_desktop_grid_snap]=Desktop.gridSnap
	[canvas_desktop_grid_width]=Desktop.gridWidth
	[canvas_desktop_icon_size]=Desktop.iconSize
	[canvas_desktop_icon_theme]=Desktop.iconTheme
	[canvas_desktop_select_unfocus]=Desktop.selectUnfocus
	[dim_enable]=Dim.enable
	[dim_focused_color]=Dim.focusedColor
	[dim_unfocused_color]=Dim.unfocusedColor
	[drag_corner]=Drag.corner
	[drag_tile_to_tile]=Drag.tileToTile
	[drag_warp_cursor]=Drag.warpCursor
	[allow_lock_transparent]=Dragonfruit.allowLockTransparent
	[allow_shortcuts_inhibit]=Dragonfruit.allowShortcutsInhibit
	[allow_tearing]=Dragonfruit.allowTearing
	[always_show_group_bar]=Dragonfruit.alwaysShowGroupBar
	[auto_reload_config]=Dragonfruit.autoReloadConfig
	[button_map]=Dragonfruit.buttonMap
	[center_master_overspread]=Dragonfruit.centerMasterOverspread
	[center_when_single_stack]=Dragonfruit.centerWhenSingleStack
	[circle_layout]=Dragonfruit.circleLayout
	[deck_tab_mode]=Dragonfruit.deckTabMode
	[default_master_count]=Dragonfruit.defaultMasterCount
	[default_master_factor]=Dragonfruit.defaultMasterFactor
	[disable_middle_paste]=Dragonfruit.disableMiddlePaste
	[drop_color]=Dragonfruit.dropColor
	[edge_scroller_focus_allow_speed]=Dragonfruit.edgeScrollerFocusAllowSpeed
	[edge_scroller_pointer_focus]=Dragonfruit.edgeScrollerPointerFocus
	[enable_border_resize]=Dragonfruit.enableBorderResize
	[enable_floating_snap]=Dragonfruit.enableFloatingSnap
	[exchange_cross_monitor]=Dragonfruit.exchangeCrossMonitor
	[float_full_to_top]=Dragonfruit.floatFullToTop
	[focused_opacity]=Dragonfruit.focusedOpacity
	[global_color]=Dragonfruit.globalColor
	[hdr_depth]=Dragonfruit.hdrDepth
	[maximized_screen_color]=Dragonfruit.maximizedScreenColor
	[new_is_master]=Dragonfruit.newIsMaster
	[no_border_when_single]=Dragonfruit.noBorderWhenSingle
	[no_radius_when_single]=Dragonfruit.noRadiusWhenSingle
	[overcircle_center_ratio]=Dragonfruit.overcircleCenterRatio
	[overlay_color]=Dragonfruit.overlayColor
	[root_color]=Dragonfruit.rootColor
	[send_events_mode]=Dragonfruit.sendEventsMode
	[single_scratchpad]=Dragonfruit.singleScratchpad
	[sloppy_focus]=Dragonfruit.sloppyFocus
	[smart_gaps]=Dragonfruit.smartGaps
	[snap_distance]=Dragonfruit.snapDistance
	[split_color]=Dragonfruit.splitColor
	[swipe_min_threshold]=Dragonfruit.swipeMinThreshold
	[sync_obj_enable]=Dragonfruit.syncObjEnable
	[unfocused_opacity]=Dragonfruit.unfocusedOpacity
	[urgent_color]=Dragonfruit.urgentColor
	[view_current_to_back]=Dragonfruit.viewCurrentToBack
	[warp_cursor]=Dragonfruit.warpCursor
	[dwindle_drop_simple_split]=Dwindle.dropSimpleSplit
	[dwindle_horizontal_split]=Dwindle.horizontalSplit
	[dwindle_manual_split]=Dwindle.manualSplit
	[dwindle_preserve_split]=Dwindle.preserveSplit
	[dwindle_smart_split]=Dwindle.smartSplit
	[dwindle_split_ratio]=Dwindle.splitRatio
	[dwindle_vertical_split]=Dwindle.verticalSplit
	[focus_cross_monitor]=Focus.crossMonitor
	[focus_cross_tag]=Focus.crossTag
	[focus_direction_only_zone_overlap]=Focus.directionOnlyZoneOverlap
	[focus_on_activate]=Focus.onActivate
	[gap_inner_horizontal]=Gap.innerHorizontal
	[gap_inner_vertical]=Gap.innerVertical
	[gap_outer_horizontal]=Gap.outerHorizontal
	[gap_outer_vertical]=Gap.outerVertical
	[gesture_live]=Gesture.live
	[gesture_swipe_cancel_ratio]=Gesture.swipeCancelRatio
	[gesture_swipe_distance]=Gesture.swipeDistance
	[gesture_swipe_min_speed_to_force]=Gesture.swipeMinSpeedToForce
	[group_bar_button_color]=GroupBar.buttonColor
	[group_bar_button_margin]=GroupBar.buttonMargin
	[group_bar_button_size]=GroupBar.buttonSize
	[group_bar_close_button_enable]=GroupBar.closeButtonEnable
	[group_bar_decorate_bg_color]=GroupBar.decorateBgColor
	[group_bar_decorate_border_color]=GroupBar.decorateBorderColor
	[group_bar_decorate_border_width]=GroupBar.decorateBorderWidth
	[group_bar_decorate_corner_radius]=GroupBar.decorateCornerRadius
	[group_bar_decorate_fg_color]=GroupBar.decorateFgColor
	[group_bar_decorate_focus_bg_color]=GroupBar.decorateFocusBgColor
	[group_bar_decorate_focus_fg_color]=GroupBar.decorateFocusFgColor
	[group_bar_decorate_font_desc]=GroupBar.decorateFontDesc
	[group_bar_decorate_padding_x]=GroupBar.decoratePaddingX
	[group_bar_decorate_padding_y]=GroupBar.decoratePaddingY
	[group_bar_height]=GroupBar.height
	[enable_hotarea]=Hotarea.enabled
	[hotarea_corner]=Hotarea.corner
	[hotarea_disable_on_fullscreen]=Hotarea.disableOnFullscreen
	[hotarea_size]=Hotarea.size
	[idle_inhibit_ignore_visible]=Idle.inhibitIgnoreVisible
	[idle_inhibit_when_fullscreen]=Idle.inhibitWhenFullscreen
	[jump_label_decorate_bg_color]=Jump.bgColor
	[jump_label_decorate_border_color]=Jump.borderColor
	[jump_label_decorate_border_width]=Jump.borderWidth
	[jump_label_decorate_corner_radius]=Jump.cornerRadius
	[jump_label_decorate_fg_color]=Jump.fgColor
	[jump_label_decorate_focus_bg_color]=Jump.focusBgColor
	[jump_label_decorate_focus_fg_color]=Jump.focusFgColor
	[jump_label_decorate_font_desc]=Jump.fontDesc
	[jump_label_decorate_padding_x]=Jump.paddingX
	[jump_label_decorate_padding_y]=Jump.paddingY
	[jump_labels]=Jump.labels
	[numlock_on]=Keyboard.numlockOn
	[repeat_delay]=Keyboard.repeatDelay
	[repeat_rate]=Keyboard.repeatRate
	[xkb_rules_layout]=Keyboard.layout
	[xkb_rules_model]=Keyboard.model
	[xkb_rules_options]=Keyboard.options
	[xkb_rules_rules]=Keyboard.rules
	[xkb_rules_variant]=Keyboard.variant
	[layer_animation_type_close]=Layer.animationTypeClose
	[layer_animation_type_open]=Layer.animationTypeOpen
	[layer_animations]=Layer.animations
	[layer_shadows]=Layer.shadows
	[monocle_no_border]=Monocle.noBorder
	[monocle_no_gap]=Monocle.noGap
	[monocle_no_radius]=Monocle.noRadius
	[monocle_right_button_close]=Monocle.rightButtonClose
	[monocle_tab_mode]=Monocle.tabMode
	[mouse_accel_profile]=Mouse.accelProfile
	[mouse_accel_speed]=Mouse.accelSpeed
	[mouse_click_method]=Mouse.clickMethod
	[mouse_left_handed]=Mouse.leftHanded
	[mouse_middle_button_emulation]=Mouse.middleButtonEmulation
	[mouse_natural_scrolling]=Mouse.naturalScrolling
	[mouse_scroll_button]=Mouse.scrollButton
	[mouse_scroll_method]=Mouse.scrollMethod
	[mouse_send_events_mode]=Mouse.sendEventsMode
	[overview_gap_inner]=Overview.gapInner
	[overview_gap_outer]=Overview.gapOuter
	[scratchpad_color]=Scratchpad.color
	[scratchpad_cross_monitor]=Scratchpad.crossMonitor
	[scratchpad_height_ratio]=Scratchpad.heightRatio
	[scratchpad_width_ratio]=Scratchpad.widthRatio
	[scroller_default_proportion]=Scroller.defaultProportion
	[scroller_default_proportion_single]=Scroller.defaultProportionSingle
	[scroller_focus_center]=Scroller.focusCenter
	[scroller_ignore_proportion_single]=Scroller.ignoreProportionSingle
	[scroller_prefer_center]=Scroller.preferCenter
	[scroller_prefer_overspread]=Scroller.preferOverspread
	[scroller_proportion_preset]=Scroller.proportionPreset
	[scroller_structs]=Scroller.structs
	[shadow_only_floating]=Shadows.onlyFloating
	[shadows]=Shadows.enabled
	[shadows_blur]=Shadows.blur
	[shadows_color]=Shadows.color
	[shadows_position_x]=Shadows.positionX
	[shadows_position_y]=Shadows.positionY
	[shadows_size]=Shadows.size
	[special_dim]=Special.dim
	[special_gap_inner_horizontal]=Special.gapInnerHorizontal
	[special_gap_inner_vertical]=Special.gapInnerVertical
	[special_gap_outer_horizontal]=Special.gapOuterHorizontal
	[special_gap_outer_vertical]=Special.gapOuterVertical
	[special_tag_cross_monitor]=Special.tagCrossMonitor
	[tab_bar_decorate_bg_color]=TabBar.decorateBgColor
	[tab_bar_decorate_border_color]=TabBar.decorateBorderColor
	[tab_bar_decorate_border_width]=TabBar.decorateBorderWidth
	[tab_bar_decorate_corner_radius]=TabBar.decorateCornerRadius
	[tab_bar_decorate_fg_color]=TabBar.decorateFgColor
	[tab_bar_decorate_focus_bg_color]=TabBar.decorateFocusBgColor
	[tab_bar_decorate_focus_fg_color]=TabBar.decorateFocusFgColor
	[tab_bar_decorate_font_desc]=TabBar.decorateFontDesc
	[tab_bar_decorate_padding_x]=TabBar.decoratePaddingX
	[tab_bar_decorate_padding_y]=TabBar.decoratePaddingY
	[tab_bar_height]=TabBar.height
	[tag_animation_direction]=Tag.animationDirection
	[tag_carousel]=Tag.carousel
	[tag_gather]=Tag.gather
	[tag_num]=Tag.num
	[title_message_bar_gap]=TitleBar.gap
	[title_message_bar_height]=TitleBar.height
	[touch_enable]=Touch.enable
	[touch_enable_mouse_emulation]=Touch.enableMouseEmulation
	[disable_trackpad]=Trackpad.disabled
	[drag_lock]=Trackpad.dragLock
	[tap_and_drag]=Trackpad.tapAndDrag
	[tap_to_click]=Trackpad.tapToClick
	[trackpad_accel_profile]=Trackpad.accelProfile
	[trackpad_accel_speed]=Trackpad.accelSpeed
	[trackpad_click_method]=Trackpad.clickMethod
	[trackpad_disable_while_typing]=Trackpad.disableWhileTyping
	[trackpad_left_handed]=Trackpad.leftHanded
	[trackpad_middle_button_emulation]=Trackpad.middleButtonEmulation
	[trackpad_natural_scrolling]=Trackpad.naturalScrolling
	[trackpad_scroll_button]=Trackpad.scrollButton
	[trackpad_scroll_factor]=Trackpad.scrollFactor
	[trackpad_scroll_method]=Trackpad.scrollMethod
	[trackpad_send_events_mode]=Trackpad.sendEventsMode
	[workspace_overview_border_width]=WorkspaceOverview.borderWidth
	[workspace_overview_drag_scroll_speed]=WorkspaceOverview.dragScrollSpeed
	[workspace_overview_drag_threshold]=WorkspaceOverview.dragThreshold
	[workspace_overview_focused_dim_opacity]=WorkspaceOverview.focusedDimOpacity
	[workspace_overview_gap]=WorkspaceOverview.gap
	[workspace_overview_occupied_keep_seen_tags]=WorkspaceOverview.occupiedKeepSeenTags
	[workspace_overview_scroll_decel_gain]=WorkspaceOverview.scrollDecelGain
	[workspace_overview_scroll_decel_start_interval]=WorkspaceOverview.scrollDecelStartInterval
	[workspace_overview_scroll_direction]=WorkspaceOverview.scrollDirection
	[workspace_overview_scroll_ratio]=WorkspaceOverview.scrollRatio
	[workspace_overview_unfocused_dim_opacity]=WorkspaceOverview.unfocusedDimOpacity
	[xwayland_ignore_scale]=Xwayland.ignoreScale
	[xwayland_persistence]=Xwayland.persistence
)
# end generated

die() { printf 'conf2wren: %s\n' "$*" >&2; exit 1; }
warn() { printf 'conf2wren: %s\n' "$*" >&2; }

((BASH_VERSINFO[0] >= 4)) || die "needs bash 4 or newer"

current=0
if [[ ${1-} == --current ]]; then
	current=1
	shift
fi
input=${1:-$HOME/.config/dragonfruit/config.conf}
[[ -r $input ]] || die "cannot read $input"
[[ ${input,,} == *.toml ]] &&
	die "a .toml config is not converted: write a config.wren in its place"
main_dir=$(cd "$(dirname "$input")" && pwd)

# The one time fixes older releases made to a config they loaded, for a config
# that never had them: its <config>.<fix>-ok marker is missing, as for every
# Mango config.
pending() { ((!current)) && [[ ! -e $input.$1-ok ]]; }
fix_borders=0 fix_placement=0 fix_select=0
pending borders && fix_borders=1
pending placement && fix_placement=1
pending select && fix_select=1

# borders: the last definition of a key won, now each one adds a border
declare -A BORDER_KEYS=(
	[border_color]=1 [focus_color]=1 [urgent_color]=1
	[maximized_screen_color]=1 [scratchpad_color]=1 [global_color]=1
	[overlay_color]=1 [canvas_select_window_color]=1
	[canvas_preview_border_color]=1 [border_px]=1
	[canvas_preview_border_width]=1
)
declare -A border_at=()  # body index of the definition in effect
declare -A border_first=() # body index of the first definition still live
declare -A border_live=()  # how many definitions are live
# the double border keys: their borders are written as repeats of the keys
# above, with the lists dragonfruit ends with (BORDERS in its option trace)
declare -A OLD_KEYS=(
	[inner_border_px]=1 [inner_border_color]=1 [inner_focus_color]=1
	[canvas_select_window_inner_color]=1 [canvas_preview_inner_border_color]=1
)
old_px_at=''   # body index of the last inner_border_px, where keys with no
has_old=0      # definition of their own get their whole list
borders_line='' # the BORDERS line of the trace
# select: a move bind on empty canvas drew the select box, now canvas_select
# does. Unless the config binds canvas_select or turns selecting off, each
# such move bind gets one beside it (decided at the end, the config can do
# either later)
has_select=0 select_on=1
DEFER=$'\x01' # a body line that is one of two texts, picked at the end

declare -A vars=()       # var= definitions so far
declare -A used=()       # classes the output imports
body=()                  # lines of the output, in order
start=()                 # Spawn.run lines for onStart
reload=()                # Spawn.run lines for onReload
scope=everywhere         # canvas_bind_on so far

# a Wren string literal: \ " and % (interpolation) are escaped
wstr() {
	local s=$1
	s=${s//\\/\\\\}
	s=${s//\"/\\\"}
	s=${s//%/\\%}
	printf '"%s"' "$s"
}

trim() {
	local s=$1
	s=${s#"${s%%[![:space:]]*}"}
	s=${s%"${s##*[![:space:]]}"}
	printf '%s' "$s"
}

# remove_comment() of value_parse.c: # after whitespace, outside quotes
strip_comment() {
	local s=$1 q='' i c prev=''
	for ((i = 0; i < ${#s}; i++)); do
		c=${s:i:1}
		if [[ -z $q ]]; then
			if [[ $c == "'" || $c == '"' ]]; then
				q=$c
			elif [[ $c == '#' && $i -gt 0 && $prev =~ [[:space:]] ]]; then
				printf '%s' "${s:0:i}"
				return
			fi
		elif [[ $c == "$q" ]]; then
			q=''
		fi
		prev=$c
	done
	printf '%s' "$s"
}

# strip_quotes() of value_parse.c: one pair around the whole value
strip_quotes() {
	local s=$1
	if ((${#s} >= 2)) && { [[ ${s:0:1} == '"' && ${s: -1} == '"' ]] ||
		[[ ${s:0:1} == "'" && ${s: -1} == "'" ]]; }; then
		s=${s:1:${#s}-2}
		s=$(trim "$s")
	fi
	printf '%s' "$s"
}

# expand_config_variables() of variable_expand.c
expand() {
	local s=$1 out='' name rest
	while [[ $s == *'$'* ]]; do
		out+=${s%%'$'*}
		rest=${s#*'$'}
		if [[ $rest == '{'*'}'* ]]; then
			name=${rest:1}
			name=${name%%'}'*}
			if [[ -n $name && ${#name} -lt 128 && -n ${vars[$name]+x} ]]; then
				out+=${vars[$name]}
			else
				out+="\${$name}"
			fi
			s=${rest#*'}'}
		elif [[ $rest =~ ^([A-Za-z_][A-Za-z0-9_]*) ]]; then
			name=${BASH_REMATCH[1]}
			if ((${#name} < 128)) && [[ -n ${vars[$name]+x} ]]; then
				out+=${vars[$name]}
			else
				out+="\$$name"
			fi
			s=${rest:${#name}}
		else
			out+='$'
			s=$rest
		fi
	done
	printf '%s' "$out$s"
}

# a value as Wren: a canonical number bare (it reads back the same), else text
wval() {
	if [[ $1 =~ ^-?(0|[1-9][0-9]*)$ ]]; then
		printf '%s' "$1"
	else
		wstr "$1"
	fi
}

# "MODS,KEY" -> "MODS+KEY", or "KEY" for NONE
combo() {
	local mods=$1 key=$2
	if [[ ${mods^^} == NONE ]]; then
		printf '%s' "$key"
	else
		printf '%s+%s' "$mods" "$key"
	fi
}

# the action of a bind: "func", or ["func", "the rest, unsplit"]
action() {
	local rest=$1 func
	func=$(trim "${rest%%,*}")
	if [[ $rest == *,* ]]; then
		printf '[%s, %s]' "$(wstr "$func")" "$(wstr "$(trim "${rest#*,}")")"
	else
		wstr "$func"
	fi
}

# the options map of a bind, or nothing when there are none
opts() {
	local parts=()
	[[ -n $1 ]] && parts+=("\"flags\": $(wstr "$1")")
	[[ -n $2 ]] && parts+=("\"fingers\": $2")
	[[ $scope != everywhere ]] && parts+=("\"scope\": $(wstr "$scope")")
	((${#parts[@]})) || return
	local joined=${parts[0]} p
	for p in "${parts[@]:1}"; do
		joined+=", $p"
	done
	printf '{%s}, ' "$joined"
}

# the first field of "a,b,c" and the rest, as the parser's sscanf splits it
# (bash's read would drop a trailing comma)
first() { printf '%s' "${1%%,*}"; }
after() { [[ $1 == *,* ]] && printf '%s' "${1#*,}"; }

convert_line() {
	local key=$1 value=$2 a b c rest
	case $key in
	var)
		[[ $value == *,* ]] || { warn "var without a value: $value"; return; }
		vars[$(trim "${value%%,*}")]=$(trim "${value#*,}")
		;;
	source | source_optional)
		local path=$value
		if [[ $path == ./* ]]; then
			path=$main_dir/${path#./}
		elif [[ $path == '~' || $path == '~/'* ]]; then
			path=$HOME${path#\~}
		fi
		if [[ -r $path ]]; then
			body+=("// from $value")
			convert_file "$path"
		elif [[ $key == source ]]; then
			warn "cannot read source=$value"
			body+=("// source=$value was missing")
		fi
		;;
	canvas_bind_on) scope=$value ;;
	env)
		used[Dragonfruit]=1
		body+=("Dragonfruit.env[$(wstr "$(trim "${value%%,*}")")] = $(wstr "$(trim "${value#*,}")")")
		;;
	exec_once)
		used[Dragonfruit]=1 used[Spawn]=1
		start+=("  Spawn.run($(wstr "$value"))")
		;;
	exec)
		used[Dragonfruit]=1 used[Spawn]=1
		start+=("  Spawn.run($(wstr "$value"))")
		reload+=("  Spawn.run($(wstr "$value"))")
		;;
	bind*)
		if [[ $key =~ ^bind([slrpcn]*)$ ]]; then
			local flags=${BASH_REMATCH[1]}
			a=$(first "$value") rest=$(after "$value")
			b=$(first "$rest") rest=$(after "$rest")
			used[Keys]=1
			body+=("Keys.bind($(wstr "$(combo "$(trim "$a")" "$(trim "$b")")"), $(opts "$flags" "")$(action "$rest"))")
		else
			used[Dragonfruit]=1
			body+=("Dragonfruit.option($(wstr "$key"), $(wstr "$value"))")
		fi
		;;
	mousebind* | axisbind*)
		local cls=Mouse
		[[ $key == axisbind* ]] && cls=Axis
		a=$(first "$value") rest=$(after "$value")
		b=$(first "$rest") rest=$(after "$rest")
		used[$cls]=1
		local line="$cls.bind($(wstr "$(combo "$(trim "$a")" "$(trim "$b")")"), $(opts "" "")$(action "$rest"))"
		local func=$(trim "$(first "$rest")") arg=$(trim "$(after "$rest")")
		[[ $cls == Mouse && $func == canvas_select ]] && has_select=1
		if ((fix_select)) && [[ $cls == Mouse && $func == moveresize &&
			$arg == curmove && $scope != window ]]; then
			local saved=$scope c=$(wstr "$(combo "$(trim "$a")" "$(trim "$b")")")
			scope=canvas
			local sel="Mouse.bind($c, $(opts "" "")\"canvas_select\")"
			scope=window
			local win="Mouse.bind($c, $(opts "" "")$(action "$rest"))"
			scope=$saved
			line="$DEFER$sel$DEFER$win$DEFER$line"
		fi
		body+=("$line")
		;;
	canvas_chord)
		# MODS,first,second,action: Mouse.chord("first+second") with the mods
		a=$(first "$value") rest=$(after "$value")
		b=$(first "$rest") rest=$(after "$rest")
		c=$(first "$rest") rest=$(after "$rest")
		used[Mouse]=1
		[[ $(trim "$(first "$rest")") == canvas_select ]] && has_select=1
		body+=("Mouse.chord($(wstr "$(combo "$(trim "$a")" "$(trim "$b")+$(trim "$c")")"), $(opts "" "")$(action "$rest"))")
		;;
	gesturebind*)
		a=$(first "$value") rest=$(after "$value")
		b=$(first "$rest") rest=$(after "$rest")
		c=$(first "$rest") rest=$(after "$rest")
		used[Gesture]=1
		body+=("Gesture.bind($(wstr "$(combo "$(trim "$a")" "$(trim "$b")")"), $(opts "" "$(trim "$c")")$(action "$rest"))")
		;;
	switchbind*)
		a=$(first "$value") rest=$(after "$value")
		used[Switch]=1
		body+=("Switch.bind($(wstr "$(trim "$a")"), $(opts "" "")$(action "$rest"))")
		;;
	*)
		if ((fix_placement)) && [[ $key == canvas_placement && $value == center ]]; then
			value=semiauto-center # what it was called before the rename
		fi
		if [[ $key == canvas_select_enabled ]]; then
			a=${value%%[!0-9]*}
			[[ -z $a || $((10#$a)) == 0 ]] && select_on=0 || select_on=1
		fi
		if [[ -n ${OLD_KEYS[$key]-} ]]; then
			has_old=1
			[[ $key == inner_border_px ]] && old_px_at=${#body[@]}
			body+=("${DEFER}O$DEFER// replaced by repeated borders: $key=$value$DEFER"'Dragonfruit.option('"$(wstr "$key"), $(wstr "$value"))")
			return
		fi
		if [[ -n ${BORDER_KEYS[$key]-} ]]; then
			b=${border_at[$key]-}
			if ((fix_borders)) && [[ -n $b ]]; then
				body[b]="// replaced by repeated borders: ${body[b]}"
				border_live[$key]=$((${border_live[$key]} - 1))
				border_first[$key]=${#body[@]}
			fi
			[[ -n ${border_first[$key]-} ]] || border_first[$key]=${#body[@]}
			border_live[$key]=$((${border_live[$key]-0} + 1))
			border_at[$key]=${#body[@]}
		fi
		local setter=${SETTERS[$key]-}
		if [[ -n $setter ]]; then
			used[${setter%%.*}]=1
			body+=("$setter = $(wval "$value")")
		else
			used[Dragonfruit]=1
			body+=("Dragonfruit.option($(wstr "$key"), $(wstr "$value"))")
		fi
		;;
	esac
}

convert_file() {
	local file=$1 line raw key value
	while IFS= read -r raw || [[ -n $raw ]]; do
		if [[ -z $raw ]]; then
			body+=("")
			continue
		fi
		if [[ ${raw:0:1} == '#' ]]; then
			body+=("//${raw:1}")
			continue
		fi
		line=$(strip_comment "${raw:0:511}")
		if [[ $line != *=* ]]; then
			warn "$file: not key=value, kept as a comment: $raw"
			body+=("// $raw")
			continue
		fi
		key=$(trim "${line%%=*}")
		value=$(strip_quotes "$(trim "${line#*=}")")
		value=$(expand "$value")
		convert_line "$key" "$value"
	done <"$file"
}

convert_file "$input"

# the double border keys as repeats: what each list has beyond the config's
# own definitions came from them, and goes in front (it is the inner border).
# dragonfruit still reads the keys, so the lists come from a -p of the config
# with them kept as options
declare -A before=() after=()
old_done=0

# the output, with the deferred lines picked: the select box binds or the
# move bind as it was; an old border key as a comment with its borders
# written as repeats (old_done), or as an option
emit() {
	local add_select=$((fix_select && select_on && !has_select)) i line
	local lines=() extra_lines comment option sel win orig names
	for i in "${!body[@]}"; do
		line=${body[i]}
		if [[ -n ${before[$i]-} ]]; then
			mapfile -t extra_lines <<<"${before[$i]%$'\n'}"
			lines+=("${extra_lines[@]}")
		fi
		if [[ $line == "${DEFER}O$DEFER"* ]]; then
			IFS=$DEFER read -r _ _ comment option <<<"$line"
			((old_done)) && lines+=("$comment") || lines+=("$option")
		elif [[ $line == "$DEFER"* ]]; then
			IFS=$DEFER read -r _ sel win orig <<<"$line"
			if ((add_select)); then
				lines+=("// a move bind no longer draws the select box, canvas_select does:" "$sel" "$win")
			else
				lines+=("$orig")
			fi
		else
			lines+=("$line")
		fi
		if [[ -n ${after[$i]-} ]]; then
			mapfile -t extra_lines <<<"${after[$i]%$'\n'}"
			lines+=("${extra_lines[@]}")
		fi
	done

	local -A imports=()
	for i in "${!used[@]}"; do imports[$i]=1; done
	((has_old && !old_done)) && imports[Dragonfruit]=1
	printf '// config.wren, made by conf2wren.sh from %s\n' "$input"
	if ((${#imports[@]})); then
		names=$(printf '%s\n' "${!imports[@]}" | sort | paste -sd, - | sed 's/,/, /g')
		printf 'import "dragonfruit" for %s\n' "$names"
	fi
	printf '\n'
	printf '%s\n' "${lines[@]}"
	if ((${#start[@]})); then
		printf '\nDragonfruit.onStart {\n'
		printf '%s\n' "${start[@]}"
		printf '}\n'
	fi
	if ((${#reload[@]})); then
		printf '\nDragonfruit.onReload {\n'
		printf '%s\n' "${reload[@]}"
		printf '}\n'
	fi
}

borders_line=''
if ((has_old)); then
	bin=${DRAGONFRUIT:-dragonfruit}
	if command -v "$bin" >/dev/null; then
		tmp=$(mktemp -d) && {
			emit >"$tmp/config.wren"
			borders_line=$(DRAGONFRUIT_TRACE_OPTIONS=1 "$bin" -p -c "$tmp/config.wren" 2>&1 >/dev/null |
				grep -m1 '^BORDERS')
			rm -rf "$tmp"
		}
	fi
fi
if ((has_old)) && [[ -n $borders_line ]]; then
	for kv in ${borders_line#BORDERS}; do
		key=${kv%%=*}
		IFS=, read -r -a list <<<"${kv#*=}"
		live=${border_live[$key]-0}
		extra=$((${#list[@]} - live))
		((extra > 0)) || continue
		setter=${SETTERS[$key]}
		used[${setter%%.*}]=1
		text=''
		for ((i = 0; i < extra; i++)); do
			text+="$setter = $(wval "${list[i]}")"$'\n'
		done
		if ((live > 0)); then
			before[${border_first[$key]}]+=$text
		elif [[ -n $old_px_at ]]; then
			after[$old_px_at]+=$text
		fi
	done
	old_done=1
elif ((has_old)); then
	warn "could not run dragonfruit for the double border keys" \
		"(inner_border_px ...): kept as Dragonfruit.option lines"
fi

emit
