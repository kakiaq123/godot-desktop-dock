@tool
extends EditorPlugin
## Adds Project > Tools > Set up Desktop Dock. The DesktopDock node itself works without this plugin being enabled.

const _MENU := "Set up Desktop Dock..."
## Project settings that make the window start as a dock. Without them the node still docks, but a normal window flashes up first.
const SETTINGS := {
	"display/window/size/borderless": true,
	"display/window/size/always_on_top": true,
	"display/window/size/transparent": true,
	"display/window/per_pixel_transparency/allowed": true,
	"display/window/size/resizable": false,
}


func _enter_tree() -> void:
	add_tool_menu_item(_MENU, _ask)


func _exit_tree() -> void:
	remove_tool_menu_item(_MENU)


static func missing_settings() -> Array:
	return SETTINGS.keys().filter(func(key): return ProjectSettings.get_setting(key) != SETTINGS[key])


static func apply_settings() -> Error:
	for key in SETTINGS:
		ProjectSettings.set_setting(key, SETTINGS[key])
	return ProjectSettings.save()


func _ask() -> void:
	var embed := "\n\nTo test the dock, also open the Game tab at the top of the editor, open the menu with three dots at the far right of its toolbar and turn off \"Embed Game on Next Play\"."
	var missing := missing_settings()
	var dialog: AcceptDialog
	if missing.is_empty():
		dialog = AcceptDialog.new()
		dialog.dialog_text = "This project is already set up." + embed
	else:
		dialog = ConfirmationDialog.new()
		dialog.ok_button_text = "Change settings"
		dialog.dialog_text = "These project settings will change:\n\n" + "\n".join(missing.map(func(key): return "%s = %s" % [key, SETTINGS[key]])) + embed
		dialog.confirmed.connect(_confirmed)
	dialog.title = "Desktop Dock"
	dialog.visibility_changed.connect(func(): if not dialog.visible: dialog.queue_free())
	EditorInterface.popup_dialog_centered(dialog)


func _confirmed() -> void:
	var err := apply_settings()
	if err != OK:
		push_error("Desktop Dock: could not save project.godot (%s)." % error_string(err))
	else:
		print("Desktop Dock: project settings saved.")
