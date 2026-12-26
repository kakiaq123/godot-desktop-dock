extends RefCounted
## Position maths for the DesktopDock node. It only calculates: no nodes and no DisplayServer here.
##
## There are two coordinate spaces, and they must never be mixed:
##   * Godot: what DisplayServer uses. The top-left corner of the whole desktop is (0, 0).
##   * Windows: what the DLL returns. The main screen is at (0, 0), so screens left of it or above it are negative.
## Windows position + Godot position of the main screen = Godot position.

# Same order as DesktopDock.Edge.
const EDGE_BOTTOM := 0
const EDGE_TOP := 1
const EDGE_LEFT := 2
const EDGE_RIGHT := 3
const EDGE_FLOATING := 4

## A floating window keeps at least this much on the screen, so it can always be dragged back.
const GRAB := Vector2i(64, 48)
## The mouse has to move this far before a press counts as a drag.
const DRAG_START := 16


static func is_side(edge: int) -> bool:
	return edge == EDGE_LEFT or edge == EDGE_RIGHT


static func native_to_godot(rect: Rect2i, main_screen_pos: Vector2i) -> Rect2i:
	return Rect2i(rect.position + main_screen_pos, rect.size)


## Windows and Godot can number the screens differently. Returns the index in `native_rects` that overlaps `screen` most, or -1.
static func native_index_for(screen: Rect2i, native_rects: Array, main_screen_pos: Vector2i) -> int:
	var best := -1
	var best_area := 0
	for i in native_rects.size():
		var overlap := native_to_godot(native_rects[i], main_screen_pos).intersection(screen)
		var area := overlap.size.x * overlap.size.y
		if area > best_area:
			best_area = area
			best = i
	return best


## Names a screen by its size and its place next to the main screen, which stays true when screens get renumbered.
static func screen_id(screen: Rect2i, main_screen_pos: Vector2i) -> String:
	var offset := screen.position - main_screen_pos
	return "%dx%d@%d,%d" % [screen.size.x, screen.size.y, offset.x, offset.y]


## The usable area as it would be without our own reserved strip. Without this the dock would creep inwards on every update.
static func add_back_band(work: Rect2i, edge: int, band: Rect2i, screen: Rect2i) -> Rect2i:
	if band.size.x <= 0 or band.size.y <= 0:
		return work
	var r := work
	match edge:
		EDGE_BOTTOM:
			r.size.y += band.size.y
		EDGE_TOP:
			r.position.y -= band.size.y
			r.size.y += band.size.y
		EDGE_LEFT:
			r.position.x -= band.size.x
			r.size.x += band.size.x
		EDGE_RIGHT:
			r.size.x += band.size.x
		_:
			return work
	return r.intersection(screen)


## Guards against a nonsense usable area from the system (empty, off screen, or most of the screen missing).
static func sane_work(work: Rect2i, screen: Rect2i) -> Rect2i:
	if screen.size.x <= 0 or screen.size.y <= 0:
		return work
	if work.size.x <= 0 or work.size.y <= 0:
		return screen
	var clipped := work.intersection(screen)
	if clipped.size.x * 4 < screen.size.x or clipped.size.y * 4 < screen.size.y:
		return screen
	return clipped


## A strip along one edge of `area`. `length_percent` shortens it, centred on the edge.
static func strip_rect(edge: int, area: Rect2i, thickness: int, length_percent: float) -> Rect2i:
	var full := Vector2i(maxi(1, area.size.x), maxi(1, area.size.y))
	var part := clampf(length_percent, 1.0, 100.0) / 100.0
	if is_side(edge):
		var w := clampi(thickness, 1, full.x)
		var h := clampi(roundi(full.y * part), 1, full.y)
		var x := area.position.x if edge == EDGE_LEFT else area.position.x + full.x - w
		return Rect2i(x, area.position.y + (full.y - h) / 2, w, h)
	var tall := clampi(thickness, 1, full.y)
	var wide := clampi(roundi(full.x * part), 1, full.x)
	var y := area.position.y if edge == EDGE_TOP else area.position.y + full.y - tall
	return Rect2i(area.position.x + (full.x - wide) / 2, y, wide, tall)


static func clamp_floating(pos: Vector2i, size: Vector2i, work: Rect2i) -> Vector2i:
	var min_x := work.position.x - maxi(0, size.x - GRAB.x)
	var max_x := work.end.x - mini(GRAB.x, size.x)
	var max_y := work.end.y - mini(GRAB.y, size.y)
	return Vector2i(clampi(pos.x, min_x, maxi(min_x, max_x)), clampi(pos.y, work.position.y, maxi(work.position.y, max_y)))


## The edge a dropped window should snap to, or EDGE_FLOATING.
## `from` is the edge the drag started on and `travel` how far the mouse went. A new edge counts only when the drag moved
## towards it, so pulling a dock straight off its edge never snaps it to a side that happened to be close.
static func snap_edge(window: Rect2i, work: Rect2i, distance: int, from: int, travel: Vector2i) -> int:
	if distance <= 0:
		return EDGE_FLOATING
	if from != EDGE_FLOATING and travel.length() < distance:
		return from
	# How far the mouse moved towards each edge, and the gap that is left (none when the window hangs over it).
	var towards := {EDGE_TOP: -travel.y, EDGE_BOTTOM: travel.y, EDGE_LEFT: -travel.x, EDGE_RIGHT: travel.x}
	var gaps := {
		EDGE_TOP: maxi(0, window.position.y - work.position.y),
		EDGE_BOTTOM: maxi(0, work.end.y - window.end.y),
		EDGE_LEFT: maxi(0, window.position.x - work.position.x),
		EDGE_RIGHT: maxi(0, work.end.x - window.end.x),
	}
	var best := EDGE_FLOATING
	var best_gap := distance + 1
	for edge in gaps:
		if towards[edge] >= DRAG_START and gaps[edge] < best_gap:
			best_gap = gaps[edge]
			best = edge
	if best == EDGE_FLOATING and from != EDGE_FLOATING and -towards[from] < distance:
		return from
	return best


## Turns "Ctrl+Alt+H" into the numbers Windows wants: {"modifiers": int, "key": int, "error": String}.
static func parse_hotkey(text: String) -> Dictionary:
	var modifiers := 0
	var key := 0
	for raw in text.split("+"):
		var part := raw.strip_edges().to_upper()
		var found := 0
		match part:
			"ALT":
				modifiers |= 1
				continue
			"CTRL", "CONTROL":
				modifiers |= 2
				continue
			"SHIFT":
				modifiers |= 4
				continue
			"WIN", "META", "SUPER":
				modifiers |= 8
				continue
		if part.length() == 1 and ((part >= "A" and part <= "Z") or (part >= "0" and part <= "9")):
			found = part.unicode_at(0)
		elif part.begins_with("F") and part.substr(1).is_valid_int() and int(part.substr(1)) >= 1 and int(part.substr(1)) <= 24:
			found = 0x6F + int(part.substr(1))
		if found == 0:
			return {"modifiers": 0, "key": 0, "error": "\"%s\" is not a key it knows. Use letters, digits or F1 to F24." % raw.strip_edges()}
		if key != 0:
			return {"modifiers": 0, "key": 0, "error": "use only one key besides Ctrl, Alt, Shift and Win."}
		key = found
	if key == 0:
		return {"modifiers": 0, "key": 0, "error": "add a letter, digit or F key."}
	if key < 0x70 and (modifiers & ~4) == 0:
		return {"modifiers": 0, "key": 0, "error": "add Ctrl, Alt or Win, or that key would stop working in every other program."}
	return {"modifiers": modifiers, "key": key, "error": ""}
