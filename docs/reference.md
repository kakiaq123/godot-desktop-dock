# Reference

You can also read this in Godot: press **F1** and search for `DesktopDock`.

## Properties

| Property | Default | What it does |
|---|---|---|
| `edge` | Bottom | Bottom, Top, Left, Right or Floating |
| `thickness` | 200 | Height of a top or bottom dock, width of a side dock |
| `length_percent` | 100 | How much of the edge it covers, centred |
| `floating_size`, `floating_position` | 480 x 300, middle | Only for a floating dock |
| `screen` | -1 | Which screen to use. -1 is the main one |
| `reserve_space` ⊞ | off | Keep other windows out of the dock's space |
| `always_on_top` | on | Stay above other windows |
| `transparent` | off | Show the desktop where the game draws nothing |
| `show_in_taskbar` ⊞ | on | Show a taskbar button |
| `hide_for_fullscreen_apps` ⊞ | on | Hide while another app is fullscreen on that screen |
| `hotkey` ⊞ | Ctrl+Alt+H | Works in every program. Empty for none |
| `hotkey_toggles_dock` | on | The hotkey hides and shows the dock |
| `snap_distance` | 48 | How close to an edge a dragged dock snaps |
| `auto_apply` | on | Update as soon as a property changes |

⊞ = Windows only. All sizes are real screen pixels.

## Methods and signals

| Method | What it does |
|---|---|
| `show_dock()`, `hide_dock()`, `toggle_dock()` | The game keeps running while hidden |
| `is_dock_visible()` | False while the dock is hidden or minimised |
| `set_click_through(on)` ⊞ | Mouse clicks go to whatever is behind the window |
| `begin_drag()`, `end_drag()`, `is_dragging()` | Drag with the mouse |
| `get_dock_rect()`, `get_work_rect()`, `get_current_screen()` | Where the dock is, the usable screen area, the screen number |
| `apply()` | Place the window now, if `auto_apply` is off |
| `is_native_available()` | Whether the Windows helper is loaded |

| Signal | When it is sent |
|---|---|
| `layout_changed(rect)` | The dock moved or changed size |
| `dock_shown`, `dock_hidden(reason)` | `reason` is `HideReason.USER`, `FULLSCREEN_APP` or `MINIMIZED` |
| `hotkey_pressed` ⊞ | The hotkey was pressed in any program |
| `screens_changed` | A monitor, the resolution or the taskbar changed |

