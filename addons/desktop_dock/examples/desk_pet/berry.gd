extends Node2D
## Falls until it reaches the grass (y = 0 of its parent) and waits there for the pet.

const GRAVITY := 900.0

var landed := false
var _speed := 0.0


func _process(delta: float) -> void:
	if landed:
		return
	_speed += GRAVITY * delta
	position.y += _speed * delta
	if position.y >= 0.0:
		position.y = 0.0
		landed = true


func _draw() -> void:
	draw_circle(Vector2(0, -7), 7, Color("d8435e"))
	draw_circle(Vector2(-2, -9), 2, Color("ff9db0"))
	draw_line(Vector2(0, -13), Vector2(3, -18), Color("3f7a4a"), 2.0)
