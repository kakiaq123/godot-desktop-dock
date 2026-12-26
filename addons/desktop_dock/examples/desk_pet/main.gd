extends Node2D
## Desk Pet: a small but complete dock game. This script looks after the window, the buttons and the save file.
## The pet itself is in pet.gd and knows nothing about docking.

const SAVE_FILE := "user://desk_pet.cfg"
const BERRY := preload("berry.tscn")
const MAX_BERRIES := 8

# "thickness" is the height of a top or bottom dock but the width of a side dock, so each needs its own number.
const STRIP_HEIGHT := 170
const SIDE_WIDTH := 260

@onready var dock: DesktopDock = $DesktopDock
@onready var world: Node2D = $World  # y = 0 in here is the top of the grass
@onready var pet: Node2D = $World/Pet
@onready var ground: PanelContainer = $UI/Ground
@onready var info: Label = %Info

var eaten := 0


func _ready() -> void:
	Engine.max_fps = 30  # a dock runs all day, so keep it light

	# Auto Apply is off in the scene. That way the saved place is known before the window docks for the first time,
	# and it doesn't jump from the default edge to the saved one.
	_load_game()
	_fit_thickness()
	dock.auto_apply = true
	dock.apply()

	dock.layout_changed.connect(_on_layout_changed)
	dock.dock_hidden.connect(_on_dock_hidden)
	dock.dock_shown.connect(_on_dock_shown)
	pet.ate.connect(_on_pet_ate)

	%Move.button_down.connect(dock.begin_drag)
	%Edge.pressed.connect(_next_edge)
	%Reserve.set_pressed_no_signal(dock.reserve_space)
	%Reserve.toggled.connect(_on_reserve_toggled)
	%Hide.pressed.connect(dock.hide_dock)
	%Hide.tooltip_text = "%s brings it back" % dock.hotkey
	%Quit.pressed.connect(get_tree().quit)

	# The buttons wrap onto more rows in a narrow window, so the grass changes height. Keep the world on top of it.
	ground.item_rect_changed.connect(_place_world)
	get_viewport().size_changed.connect(queue_redraw)  # the sky fills the window
	_place_world()
	_update_info()


func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed and event.button_index == MOUSE_BUTTON_LEFT:
		var spot := world.to_local(event.position)
		if pet.is_at(spot):
			pet.cuddle()
		elif get_tree().get_node_count_in_group("berries") < MAX_BERRIES:
			var berry := BERRY.instantiate()
			berry.position = spot
			world.add_child(berry)


func _draw() -> void:
	# A strip looks good see-through. A tall or floating window gets a sky, or it would be an invisible wall for the mouse.
	if dock.edge != DesktopDock.Edge.BOTTOM and dock.edge != DesktopDock.Edge.TOP:
		draw_rect(get_viewport_rect(), Color("a9d8e8"))


#region The dock

func _next_edge() -> void:
	dock.edge = ((dock.edge + 1) % DesktopDock.Edge.size()) as DesktopDock.Edge
	_fit_thickness()  # both changes are applied together at the end of the frame


func _fit_thickness() -> void:
	var side := dock.edge == DesktopDock.Edge.LEFT or dock.edge == DesktopDock.Edge.RIGHT
	var wanted := SIDE_WIDTH if side else STRIP_HEIGHT
	if dock.thickness != wanted:
		dock.thickness = wanted


## Also called after the player dragged the dock to another edge.
func _on_layout_changed(_rect: Rect2i) -> void:
	_fit_thickness()
	_update_info()
	queue_redraw()
	_save_game()


func _on_reserve_toggled(on: bool) -> void:
	dock.reserve_space = on
	_save_game()


## Nobody is looking: stop the pet and use almost no processor time. The DesktopDock node itself keeps running while the
## game is paused, so the hotkey still works.
func _on_dock_hidden(_reason: int) -> void:
	get_tree().paused = true
	Engine.max_fps = 10


func _on_dock_shown() -> void:
	get_tree().paused = false
	Engine.max_fps = 30

#endregion


func _place_world() -> void:
	world.position.y = ground.position.y


func _on_pet_ate() -> void:
	eaten += 1
	_update_info()
	_save_game()


func _update_info() -> void:
	%Edge.text = "Edge: " + DesktopDock.Edge.keys()[dock.edge].capitalize()
	info.text = "Berries eaten: %d" % eaten
	if Engine.is_embedded_in_editor():
		info.text = "Cannot dock inside the editor: Game tab > three dots > turn off \"Embed Game on Next Play\""


#region Saving

func _save_game() -> void:
	var file := ConfigFile.new()
	file.set_value("pet", "eaten", eaten)
	file.set_value("dock", "edge", dock.edge)
	file.set_value("dock", "screen", dock.screen)
	file.set_value("dock", "floating_position", dock.floating_position)
	file.set_value("dock", "reserve_space", dock.reserve_space)
	file.save(SAVE_FILE)


func _load_game() -> void:
	var file := ConfigFile.new()
	if file.load(SAVE_FILE) != OK:
		return  # first start: keep what the Inspector says
	eaten = file.get_value("pet", "eaten", 0)
	dock.edge = file.get_value("dock", "edge", dock.edge)
	dock.screen = file.get_value("dock", "screen", dock.screen)
	dock.floating_position = file.get_value("dock", "floating_position", dock.floating_position)
	dock.reserve_space = file.get_value("dock", "reserve_space", dock.reserve_space)

#endregion
