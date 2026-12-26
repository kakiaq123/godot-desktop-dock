extends RefCounted
## Answers "has this moved away from what the last layout used?" without reacting too early or forever.
## Says yes once a new value has been seen twice in a row, because screens settle in steps. After three tries at the same
## value it gives up, so a size that Windows refuses never causes an endless loop.

var _pending := ""
var _tries := 0
var _given_up := ""


func changed(live: String, used: String) -> bool:
	if live == used:
		_pending = ""
		_tries = 0
		_given_up = ""
		return false
	if live == _given_up:
		return false
	if live != _pending:
		_pending = live
		return false
	_pending = ""
	_tries += 1
	if _tries > 3:
		_given_up = live
		_tries = 0
		return false
	return true
