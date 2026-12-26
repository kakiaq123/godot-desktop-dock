# Desktop Dock

![Godot 4.7+](https://img.shields.io/badge/Godot-4.7%2B-478cbf?logo=godotengine&logoColor=white) [![MIT licence](https://img.shields.io/badge/licence-MIT-green)](LICENSE)

**Turn your Godot game window into a dock on any edge of the screen, like the Windows taskbar.** Good for idle games, desktop pets, widgets and toolbars.

![Desk Pet, the example game, on different screen edges](docs/images/demo.gif)

## Features

- **Docks anywhere:** bottom, top, left or right edge, or floating. Players can drag it to another edge
- **Reserves its space** ⊞, so maximised windows stop where the dock begins
- **Gets out of the way** ⊞ while another app is fullscreen
- **Global hotkey** ⊞ to hide and show it from any program
- **See-through, click-through** ⊞ and always-on-top windows
- **Follows the screen** when the taskbar, resolution or monitors change

⊞ = needs 64-bit Windows

## Installation

1. Download `desktop_dock_v1.0.0.zip` from the [Releases page](../../releases).
2. Unzip it into your project, so that you have `addons/desktop_dock` next to `project.godot`.
3. Turn on **Desktop Dock** in **Project > Project Settings > Plugins**.

Needs **Godot 4.7 or newer**.

## Quick start

1. Choose **Project > Tools > Set up Desktop Dock...** and confirm. This makes your window borderless and allows transparency.
2. Open the **Game** tab, open the three dots at the far right and turn off **Embed Game on Next Play**. A game inside the editor cannot dock.
3. Add a **DesktopDock** node to your main scene and press **F5**.

Your game is now a strip along the bottom of the screen. Change it in the Inspector or from code:

```gdscript
@onready var dock: DesktopDock = $DesktopDock

func _ready() -> void:
	dock.edge = DesktopDock.Edge.RIGHT
	dock.thickness = 320
	dock.reserve_space = true
```

## Documentation

- **[Getting started](docs/getting-started.md):** a dock on your screen in five minutes, then a small game, one step at a time
- **[Recipes](docs/recipes.md):** short code to copy for common things
- **[Reference](docs/reference.md):** every property, method and signal
- **[Troubleshooting](docs/troubleshooting.md):** when something does not work

## Example

The plugin comes with **Desk Pet**, a complete little dock game that saves its place, fits every edge and pauses while hidden. Open [`addons/desktop_dock/examples/desk_pet/main.tscn`](addons/desktop_dock/examples/desk_pet/main.tscn) and press **F6**.

![Desk Pet](docs/images/desk_pet.png)

## Good to know

- It controls the game's main window, so use one DesktopDock node.
- **Tested on 64-bit Windows 11 with one screen at 125% scaling.** Not tried on real hardware yet: several screens, changing the resolution or taskbar, unplugging a screen and Windows Explorer restarting. The code is written to handle them. Reports are welcome.
- **Windows 10 is not tested.** It uses the same Windows functions.
- **macOS and Linux are not tested.** Placement, always-on-top and transparency use Godot's own functions there. The features marked ⊞ are off, and `hide_dock()` minimises the window. Wayland does not let programs place their own windows.
- Windows on ARM has no helper build yet.
- While `reserve_space` is on, each change of `edge` or `thickness` makes maximised windows resize. Avoid animating them.
- A dock runs all day. Set `Engine.max_fps` lower, or turn on `application/run/low_processor_mode`, to keep it light.

## Contributing

Bug reports and pull requests are welcome, see [CONTRIBUTING.md](CONTRIBUTING.md). Changes are listed in the [changelog](CHANGELOG.md).

## Licence

[MIT](LICENSE), free for any use, including commercial games. `native/gdextension_interface.h` is part of Godot Engine, also MIT.

This plugin was written with AI coding tools.
