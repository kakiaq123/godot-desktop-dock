@tool
@icon("res://addons/desktop_dock/icon.svg")
class_name DesktopDock
extends Node
## Turns the game window into a dock: a strip along a screen edge, like the Windows taskbar, or a small floating window.
##
## Add one DesktopDock node to your main scene, choose an [member edge] and a [member thickness], and run the project.
## Every property can also be changed while the game runs.
## [br][br]
## Reserving space, the global hotkey, hiding for fullscreen apps and the taskbar button need Windows (64-bit).
## Everything else uses Godot's own window functions.
## [br][br]
## All sizes and positions are in real screen pixels.

## The dock got a new place or size on the screen.
signal layout_changed(rect: Rect2i)
## The dock is visible again.
signal dock_shown
## The dock was hidden. [param reason] is a [enum HideReason] value.
signal dock_hidden(reason: int)
## The global [member hotkey] was pressed.
signal hotkey_pressed
## A screen was added, removed or changed. The dock has already moved to fit.
signal screens_changed

enum Edge { BOTTOM, TOP, LEFT, RIGHT, FLOATING }
enum HideReason { NONE, USER, FULLSCREEN_APP, MINIMIZED }

const _Layout := preload("res://addons/desktop_dock/dock_layout.gd")
const _Watch := preload("res://addons/desktop_dock/dock_watch.gd")
const _NATIVE_CLASS := &"DesktopDockNative"
const _GROUP := &"_desktop_dock_nodes"
const _NATIVE_EDGE := { Edge.BOTTOM: 1, Edge.LEFT: 2, Edge.RIGHT: 3, Edge.TOP: 4 }

## Which screen edge the window sits on.
@export var edge: Edge = Edge.BOTTOM:
	set(v):
		edge = v
		notify_property_list_changed()
		_changed()
## Height of a top or bottom dock, width of a left or right dock.
@export_range(1, 2000, 1, "or_greater", "suffix:px") var thickness: int = 200:
	set(v):
		thickness = maxi(1, v)
		_changed()
## How much of the edge the dock covers. Shorter docks are centred.
@export_range(1.0, 100.0, 0.5, "suffix:%") var length_percent: float = 100.0:
	set(v):
		length_percent = clampf(v, 1.0, 100.0)
		_changed()
## Size of a floating dock.
@export var floating_size: Vector2i = Vector2i(480, 300):
	set(v):
		floating_size = v.max(Vector2i.ONE)
		_changed()
## Where a floating dock starts. (-1, -1) means the middle of the screen. Follows the window when it is dragged.
@export var floating_position: Vector2i = Vector2i(-1, -1):
	set(v):
		floating_position = v
		_changed()
## Which screen to use, counted from 0. -1 is the main screen. If the screen gets unplugged the dock waits on the main one.
@export_range(-1, 8, 1, "or_greater") var screen: int = -1:
	set(v):
		screen = maxi(-1, v)
		_screen_id = ""
		_changed()
## Keep other windows out of the dock's space, like the taskbar does. Not used by a floating dock. Windows only.
@export var reserve_space: bool = false:
	set(v):
		reserve_space = v
		_changed()

@export_group("Window")
@export var always_on_top: bool = true:
	set(v):
		always_on_top = v
		_changed()
## See the desktop wherever the game draws nothing. Needs the project setting
## [member ProjectSettings.display/window/per_pixel_transparency/allowed] (Project > Tools > Set up Desktop Dock).
@export var transparent: bool = false:
	set(v):
		transparent = v
		_changed()
## Show a button in the taskbar and in Alt+Tab. Windows only.
@export var show_in_taskbar: bool = true:
	set(v):
		show_in_taskbar = v
		_changed()

@export_group("Behavior")
## Hide while another app is fullscreen on the same screen. Windows only.
@export var hide_for_fullscreen_apps: bool = true:
	set(v):
		hide_for_fullscreen_apps = v
		_changed()
## A shortcut that works in every program, such as "Ctrl+Alt+H". Leave empty for none. Windows only.
@export var hotkey: String = "Ctrl+Alt+H":
	set(v):
		hotkey = v
		_changed()
## The [member hotkey] hides and shows the dock. Turn off to only get the [signal hotkey_pressed] signal.
@export var hotkey_toggles_dock: bool = true
## A dragged dock snaps to a screen edge when it is dropped this close to it. 0 turns snapping off.
@export_range(0, 200, 1, "suffix:px") var snap_distance: int = 48
## Dock when the scene starts, and update whenever a property changes. When off, call [method apply] yourself.
@export var auto_apply: bool = true

var _native: RefCounted = null
var _hwnd := 0
var _running := false      # this node is the one controlling a real window
var _queued := false
var _rect := Rect2i()      # what the last layout asked for
var _flags := []           # window flags already set
var _band := Rect2i()      # screen space Windows keeps free for us
var _band_key := ""
var _screen_id := ""       # the chosen screen, so it is found again after a replug
var _layout_id := ""       # the screens as the last layout saw them
var _screen_watch := _Watch.new()
var _window_watch := _Watch.new()
var _hidden_by_user := false
var _fullscreen_hwnd := 0
var _minimized := false
var _reason := HideReason.NONE
var _window_shown := true
var _hotkey_wanted := ""
var _hotkey_ok := false
var _hotkey_warned := false
var _click_through := false
var _drag_from := Vector2i.ZERO
var _drag_window := Vector2i.ZERO
var _dragging := false
var _drag_moved := false
var _drag_edge := Edge.FLOATING
var _poll := 0.0
var _slow_poll := 0.0
var _settling := 0.0       # seconds left in which the window is put back at once if Windows moves it


#region Things to call from your game

## Place the window now. Only needed when [member auto_apply] is off.
func apply() -> void:
	_queued = false
	if not _running:
		return
	_apply_flags()
	_apply_hotkey()
	if not hide_for_fullscreen_apps:
		_fullscreen_hwnd = 0
	_update_hidden()
	if _reason != HideReason.NONE or _dragging:
		return
	if DisplayServer.window_get_mode() != DisplayServer.WINDOW_MODE_WINDOWED:
		DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_WINDOWED)

	var before := _rect
	if edge == Edge.FLOATING:
		_release_band()
		var work := get_work_rect()
		var size := floating_size.min(work.size)
		var pos := floating_position if floating_position != Vector2i(-1, -1) else work.position + (work.size - size) / 2
		_rect = Rect2i(_Layout.clamp_floating(pos, size, work), size)
	elif reserve_space and _native != null:
		_rect = _Layout.strip_rect(edge, _reserve_band(), thickness, length_percent)
	else:
		_release_band()
		_rect = _Layout.strip_rect(edge, get_work_rect(), thickness, length_percent)
	_layout_id = _live_layout_id()
	if _rect != before:
		_place_window()
		layout_changed.emit(_rect)


func show_dock() -> void:
	_hidden_by_user = false
	if _minimized and _running:
		_minimized = false
		DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_WINDOWED)
	_update_hidden()


## Hide the window until [method show_dock] or the hotkey brings it back. The game keeps running.
func hide_dock() -> void:
	_hidden_by_user = true
	_update_hidden()


func toggle_dock() -> void:
	if _hidden_by_user or _minimized:
		show_dock()
	else:
		hide_dock()


## False while the dock is hidden by you, by a fullscreen app or because it is minimised.
func is_dock_visible() -> bool:
	return _reason == HideReason.NONE


## Let every mouse click go through the window to whatever is behind it. Windows only: elsewhere it uses Godot's own flag,
## which may not reach other programs.
func set_click_through(enabled: bool) -> void:
	_click_through = enabled
	if _native != null:
		_native.set_click_through(_hwnd, enabled)
	elif _running:
		DisplayServer.window_set_flag(DisplayServer.WINDOW_FLAG_MOUSE_PASSTHROUGH, enabled)


## Start dragging the window with the mouse, for example when a handle is pressed. It ends by itself when the left mouse
## button is let go, and then snaps to a close screen edge or stays floating.
func begin_drag() -> void:
	if not _running or _dragging:
		return
	_dragging = true
	_drag_moved = false
	_drag_edge = edge
	_drag_from = DisplayServer.mouse_get_position()
	_drag_window = DisplayServer.window_get_position()


func end_drag() -> void:
	if not _dragging:
		return
	_dragging = false
	if not _drag_moved:
		return  # only a click
	var window := _window_rect()
	var travel := DisplayServer.mouse_get_position() - _drag_from
	var from := _drag_edge
	for i in DisplayServer.get_screen_count():
		if _screen_rect(i).has_point(DisplayServer.mouse_get_position()):
			if i != get_current_screen():
				screen = i
			break
	var work := get_work_rect()
	edge = _Layout.snap_edge(window, work, snap_distance, from, travel) as Edge
	if edge == Edge.FLOATING:
		floating_position = window.position
		if from != Edge.FLOATING:  # pulled off an edge: keep all of it on the screen
			floating_position = window.position.clamp(work.position, (work.end - window.size).max(work.position))
	_rect = Rect2i()
	apply()


## Follows the mouse. A docked window lets go of its edge once the mouse has moved a little, and becomes the floating size.
func _drag() -> void:
	var mouse := DisplayServer.mouse_get_position()
	if not _drag_moved:
		if (mouse - _drag_from).length() < _Layout.DRAG_START:
			return
		_drag_moved = true
		if _drag_edge != Edge.FLOATING:
			_release_band()
			var before := _window_rect()
			var size := floating_size.min(get_work_rect().size)
			var grip := Vector2(_drag_from - before.position) / Vector2(before.size)
			_drag_window = _drag_from - Vector2i(grip.clampf(0.0, 1.0) * Vector2(size))
			DisplayServer.window_set_size(size)
	DisplayServer.window_set_position(_drag_window + mouse - _drag_from)


func is_dragging() -> bool:
	return _dragging


## The screen the dock is on right now, counted from 0.
func get_current_screen() -> int:
	var count := maxi(1, DisplayServer.get_screen_count())
	var main := clampi(DisplayServer.get_primary_screen(), 0, count - 1)
	if screen < 0:
		return main
	if _screen_id != "":
		for i in count:
			if _Layout.screen_id(_screen_rect(i), _main_pos()) == _screen_id:
				return i
		return main  # unplugged for now
	return screen if screen < count else main


## The part of the dock's screen that is not taken by the taskbar or other docks (this one is not counted).
func get_work_rect() -> Rect2i:
	var i := get_current_screen()
	var full := _screen_rect(i)
	var work: Rect2i = _Layout.sane_work(DisplayServer.screen_get_usable_rect(i), full)
	if _band.has_area() and full.intersects(_band):
		work = _Layout.add_back_band(work, _band_edge(), _band, full)
	return work


## Where the dock is on the screen.
func get_dock_rect() -> Rect2i:
	return _rect


## True when the Windows helper is loaded. Without it the dock still works, minus the features marked "Windows only".
func is_native_available() -> bool:
	return ClassDB.class_exists(_NATIVE_CLASS)

#endregion


func _enter_tree() -> void:
	add_to_group(_GROUP)


func _ready() -> void:
	set_process(false)
	if Engine.is_editor_hint():
		update_configuration_warnings()
		return
	if DisplayServer.get_name() == "headless":
		return
	if get_tree().get_first_node_in_group(_GROUP) != self:
		push_error("Desktop Dock: there is already a DesktopDock node, so %s does nothing." % get_path())
		return
	if Engine.is_embedded_in_editor():
		push_warning("Desktop Dock: the game is running inside the editor's Game tab, so it cannot dock. In the Game tab, open the menu with three dots at the far right of its toolbar, turn off \"Embed Game on Next Play\" and run again.")
		return
	process_mode = Node.PROCESS_MODE_ALWAYS
	_hwnd = DisplayServer.window_get_native_handle(DisplayServer.WINDOW_HANDLE) if OS.get_name() == "Windows" else 0
	if is_native_available():
		_native = ClassDB.instantiate(_NATIVE_CLASS)
	elif OS.get_name() == "Windows":
		push_warning("Desktop Dock: the Windows helper did not load, so reserving space, the hotkey and hiding for fullscreen apps are off.")
	_running = true
	set_process(true)
	if auto_apply:
		apply()


func _process(delta: float) -> void:
	if _dragging:
		if DisplayServer.mouse_get_button_state() & MOUSE_BUTTON_MASK_LEFT:
			_drag()
		else:
			end_drag()
	_poll += delta
	if _poll < 0.1:
		return
	_slow_poll += _poll
	if _settling > 0.0:
		_settling -= _poll
		if _reason == HideReason.NONE and not _dragging and _window_rect() != _rect:
			_place_window()
	_poll = 0.0

	if _window_shown:
		_minimized = DisplayServer.window_get_mode() == DisplayServer.WINDOW_MODE_MINIMIZED
	if _native != null:
		if _hotkey_wanted != "" and _native.poll_hotkey_pressed():
			hotkey_pressed.emit()
			if hotkey_toggles_dock:
				toggle_dock()
		if hide_for_fullscreen_apps and _rect.has_area():
			_fullscreen_hwnd = _find_fullscreen_app()
		if _native.poll_taskbar_restarted() and _band.has_area():
			_release_band()  # Explorer restarted and forgot our space: ask again
			apply()
	_update_hidden()

	if _slow_poll >= 1.0:
		_slow_poll = 0.0
		_apply_hotkey()
		_watch_screens()


func _exit_tree() -> void:
	if not _running:
		return
	_running = false
	set_process(false)
	_release_band()
	if _native != null:
		_native.set_click_through(_hwnd, false)
		_native.unregister_hotkey()
		if not _window_shown:
			_native.set_window_visible(_hwnd, true)  # never leave a hidden window behind that nobody can bring back
		_native = null


func _changed() -> void:
	if Engine.is_editor_hint():
		update_configuration_warnings()
	elif _running and auto_apply and not _queued:
		_queued = true
		_apply_queued.call_deferred()


func _apply_queued() -> void:
	if _queued:
		apply()


func _apply_flags() -> void:
	var wanted := [always_on_top, transparent, show_in_taskbar]
	if wanted == _flags:
		return
	_flags = wanted
	DisplayServer.window_set_flag(DisplayServer.WINDOW_FLAG_BORDERLESS, true)
	DisplayServer.window_set_flag(DisplayServer.WINDOW_FLAG_ALWAYS_ON_TOP, always_on_top)
	DisplayServer.window_set_flag(DisplayServer.WINDOW_FLAG_TRANSPARENT, transparent)
	get_window().transparent_bg = transparent
	if transparent and not ProjectSettings.get_setting("display/window/per_pixel_transparency/allowed", false):
		push_warning("Desktop Dock: a transparent window needs a project setting. Run Project > Tools > Set up Desktop Dock.")
	if _native != null:
		_native.set_window_tool_style(_hwnd, not show_in_taskbar)
		_native.set_click_through(_hwnd, _click_through)  # setting the flags above can reset it
		if not _window_shown:
			_native.set_window_visible(_hwnd, false)


func _apply_hotkey() -> void:
	if _native == null:
		return
	var text := hotkey.strip_edges()
	if text != _hotkey_wanted:
		_native.unregister_hotkey()
		_hotkey_wanted = text
		_hotkey_ok = false
		_hotkey_warned = false
	if text == "" or _hotkey_ok:
		return
	var parsed: Dictionary = _Layout.parse_hotkey(text)
	if parsed.error == "":
		# Tried again every second while another program holds it.
		_hotkey_ok = _native.register_hotkey(parsed.modifiers, parsed.key)
	if not _hotkey_ok and not _hotkey_warned:
		_hotkey_warned = true
		push_warning("Desktop Dock: hotkey \"%s\": %s" % [text, parsed.error if parsed.error != "" else "another program is using it."])


func _update_hidden() -> void:
	if not _running:
		return
	var reason := HideReason.NONE
	if _hidden_by_user:
		reason = HideReason.USER
	elif _fullscreen_hwnd != 0:
		reason = HideReason.FULLSCREEN_APP
	elif _minimized:
		reason = HideReason.MINIMIZED
	if reason == _reason:
		return
	var was := _reason
	_reason = reason
	if reason != HideReason.NONE:
		_release_band()
	_show_window(reason == HideReason.NONE or reason == HideReason.MINIMIZED)
	if reason == HideReason.NONE:
		apply()
		dock_shown.emit()
	elif was == HideReason.NONE:
		dock_hidden.emit(reason)


## Godot cannot hide its own main window, so the helper does it. Without the helper the window is minimised.
func _show_window(shown: bool) -> void:
	if shown == _window_shown:
		return
	_window_shown = shown
	if _native != null:
		_native.set_window_visible(_hwnd, shown)
	else:
		DisplayServer.window_set_mode(DisplayServer.WINDOW_MODE_WINDOWED if shown else DisplayServer.WINDOW_MODE_MINIMIZED)


## The fullscreen app to stay hidden for, or 0. The app that hid the dock keeps it hidden while it still covers the screen,
## even when you click something on another screen.
func _find_fullscreen_app() -> int:
	var i := _native_screen()
	var now: int = _native.get_fullscreen_window(i, _hwnd)
	if now != 0:
		return now
	if _fullscreen_hwnd != 0 and _native.window_covers_monitor(_fullscreen_hwnd, i) and not _native.foreground_app_on_monitor(i, _hwnd):
		return _fullscreen_hwnd
	return 0


## Asks Windows to keep the strip free and returns it. Windows is only asked again when something changed, because every
## new request makes maximised windows jump.
func _reserve_band() -> Rect2i:
	var full := _screen_rect(get_current_screen())
	var work := get_work_rect()
	var key := "%d|%d|%s|%s" % [edge, thickness, full, work]
	if _band.has_area() and key == _band_key:
		return _band
	_release_band()
	var raw: Rect2i = _native.set_appbar_edge(_NATIVE_EDGE[edge], thickness, _native_screen())
	var band: Rect2i = _Layout.native_to_godot(raw, _main_pos())
	if not _native.is_appbar_registered() or not band.has_area() or not full.encloses(band):
		_native.unregister_appbar()
		return _Layout.strip_rect(edge, work, thickness, 100.0)
	_band = band
	_band_key = key
	_settling = 2.0  # Windows now pushes every window out of the reserved strip, this one too
	return band


func _release_band() -> void:
	if _native != null and _band.has_area():
		_native.unregister_appbar()
	_band = Rect2i()
	_band_key = ""


## The edge the current band was asked for (`edge` may already have a new value).
func _band_edge() -> int:
	return int(_band_key.get_slice("|", 0))


func _place_window() -> void:
	DisplayServer.window_set_position(_rect.position)
	DisplayServer.window_set_size(_rect.size)
	DisplayServer.window_set_position(_rect.position)  # again: a screen with another scale can shift it while resizing


## Follows resolution, scaling, taskbar and monitor changes, and puts the window back when Windows moved it.
func _watch_screens() -> void:
	if _reason != HideReason.NONE or _dragging or not _rect.has_area():
		return
	if screen >= 0 and _screen_id == "" and screen < DisplayServer.get_screen_count():
		_screen_id = _Layout.screen_id(_screen_rect(screen), _main_pos())
	if _screen_watch.changed(_live_layout_id(), _layout_id):
		_release_band()
		_rect = Rect2i()
		apply()
		screens_changed.emit()
		return
	if _window_watch.changed(str(_window_rect()), str(_rect)):
		_place_window()


func _live_layout_id() -> String:
	var parts := [DisplayServer.get_primary_screen(), get_work_rect()]
	for i in DisplayServer.get_screen_count():
		parts.append([_screen_rect(i), DisplayServer.screen_get_dpi(i)])
	return str(parts)


func _window_rect() -> Rect2i:
	return Rect2i(DisplayServer.window_get_position(), DisplayServer.window_get_size())


func _screen_rect(i: int) -> Rect2i:
	return Rect2i(DisplayServer.screen_get_position(i), DisplayServer.screen_get_size(i))


func _main_pos() -> Vector2i:
	return DisplayServer.screen_get_position(DisplayServer.get_primary_screen())


func _native_screen() -> int:
	var rects := []
	for i in DisplayServer.get_screen_count():
		rects.append(_native.get_monitor_work_rect(i))
	return maxi(0, _Layout.native_index_for(_screen_rect(get_current_screen()), rects, _main_pos()))


func _validate_property(property: Dictionary) -> void:
	var floating_only: bool = property.name in ["floating_size", "floating_position"]
	var edge_only: bool = property.name in ["thickness", "length_percent", "reserve_space"]
	if (floating_only and edge != Edge.FLOATING) or (edge_only and edge == Edge.FLOATING):
		property.usage &= ~PROPERTY_USAGE_EDITOR


func _get_configuration_warnings() -> PackedStringArray:
	var out := PackedStringArray()
	if is_inside_tree() and get_tree().get_nodes_in_group(_GROUP).size() > 1:
		out.append("There is more than one DesktopDock node. Only the first one will work.")
	if transparent and not ProjectSettings.get_setting("display/window/per_pixel_transparency/allowed", false):
		out.append("A transparent window needs a project setting. Choose Project > Tools > Set up Desktop Dock.")
	var parsed: Dictionary = _Layout.parse_hotkey(hotkey) if hotkey.strip_edges() != "" else {"error": ""}
	if parsed.error != "":
		out.append("Hotkey: " + parsed.error)
	if OS.get_name() == "Windows" and not is_native_available():
		out.append("The Windows helper is not loaded. Restart the editor, and check that addons/desktop_dock/bin has the DLL file.")
	return out
