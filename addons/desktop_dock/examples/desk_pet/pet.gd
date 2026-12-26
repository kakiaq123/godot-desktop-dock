extends Node2D
## Wanders along the grass, walks to the nearest berry and eats it. Stands on y = 0 of its parent.

signal ate

const SPEED := 70.0
const HUNGRY_SPEED := 130.0
const MARGIN := 30.0
const REACH := 14.0

var _goal := 200.0
var _rest := 1.0      # seconds left of standing still
var _happy := 0.0     # seconds left of showing a heart
var _facing := 1.0
var _time := 0.0
var _walking := false


func _process(delta: float) -> void:
	_time += delta
	_happy = maxf(0.0, _happy - delta)

	# The window can change size at any moment, so ask for the width every time.
	var right := maxf(MARGIN, get_viewport_rect().size.x - MARGIN)
	position.x = clampf(position.x, MARGIN, right)

	var berry := _nearest_berry()
	if berry != null:
		_goal = berry.position.x
		_rest = 0.0
	_goal = clampf(_goal, MARGIN, right)

	_walking = false
	if _rest > 0.0:
		_rest -= delta
	elif absf(_goal - position.x) > REACH:
		_walking = true
		_facing = signf(_goal - position.x)
		position.x = move_toward(position.x, _goal, (HUNGRY_SPEED if berry != null else SPEED) * delta)
	elif berry != null:
		if berry.landed:
			berry.queue_free()
			_happy = 1.5
			_rest = 0.6
			ate.emit()
	else:
		_rest = randf_range(1.0, 4.0)
		_goal = randf_range(MARGIN, right)
	queue_redraw()


func is_at(spot: Vector2) -> bool:
	return spot.distance_to(position + Vector2(0, -20)) < 30.0


func cuddle() -> void:
	_happy = 1.5
	_rest = 1.5


func _nearest_berry() -> Node2D:
	var best: Node2D = null
	for berry in get_tree().get_nodes_in_group("berries"):
		if not berry.is_queued_for_deletion() and (best == null or absf(berry.position.x - position.x) < absf(best.position.x - position.x)):
			best = berry
	return best


func _draw() -> void:
	var hop := absf(sin(_time * 9.0)) * 7.0 if _walking else 0.0
	var breathe := sin(_time * 3.0) * 0.03
	# Body: a circle that is squashed a little, with its feet on the grass.
	draw_set_transform(Vector2(0, -hop), 0.0, Vector2(1.1 - breathe, 0.9 + breathe))
	draw_circle(Vector2(-12, -39), 7, Color("e58a4e"))
	draw_circle(Vector2(12, -39), 7, Color("e58a4e"))
	draw_circle(Vector2(0, -22), 22, Color("f6a85f"))
	draw_circle(Vector2(4 * _facing, -14), 12, Color("ffd9a8"))
	# Face, on the side it is looking at. The eyes close when it is happy and when it blinks.
	for side in [-1, 1]:
		var eye := Vector2(6 * _facing + 7 * side, -26)
		if _happy > 0.0 or fmod(_time, 3.5) < 0.12:
			draw_line(eye - Vector2(3, 0), eye + Vector2(3, 0), Color("5b3423"), 2.0)
		else:
			draw_circle(eye, 2.8, Color("5b3423"))
	draw_circle(Vector2(6 * _facing, -20), 2.0, Color("c9604a"))
	draw_set_transform(Vector2.ZERO)
	if _happy > 0.0:
		var heart := Vector2(0, -58 - (1.5 - _happy) * 8.0)
		var pink := Color("ff6f91")
		draw_circle(heart + Vector2(-4, 0), 5, pink)
		draw_circle(heart + Vector2(4, 0), 5, pink)
		draw_colored_polygon([heart + Vector2(-8.5, 2), heart + Vector2(8.5, 2), heart + Vector2(0, 11)], pink)
