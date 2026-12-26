# Example: Desk Pet

A complete little dock game. Click to drop a berry, click the pet to cuddle it. **Ctrl+Alt+P** hides it and brings it back.

Run **Project > Tools > Set up Desktop Dock...** first and turn off **Embed Game on Next Play** in the Game tab. Then open `desk_pet/main.tscn` and press **F6**.

Where to look in `desk_pet/main.gd`:

| You want to | Look at |
|---|---|
| Remember the dock's place after a restart | `_save_game()` and `_load_game()` |
| Use another size on the left and right | `_fit_thickness()` |
| Pause and save power while hidden | `_on_dock_hidden()` and `_on_dock_shown()` |
| Have buttons that fit a wide and a narrow window | `_place_world()`, and the `Ground` node in `main.tscn` |

You can delete this folder. The plugin does not need it.
