# Getting started: your first dock game

Desktop Dock turns your game window into a strip along the edge of the screen, like the Windows taskbar. You add **one node**, and it looks after the window. Everything else is normal Godot.

In this tutorial you make a small game where coins fall on the grass and you click them:

![The finished game](images/tutorial_game.png)

- **Part 1** puts a dock on your screen (5 minutes)
- **Part 2** turns it into a game (10 minutes)

You need **Godot 4.7 or newer** on **64-bit Windows**. You don't need to know much code: you can copy and paste all of it.

Stuck? Look at [Troubleshooting](troubleshooting.md).

---

# Part 1: a dock on your screen

## Step 1. Make a project

Open Godot, click **Create**, type a name and choose the **Compatibility** renderer. It is the lightest one, which suits a game that stays open all day.

## Step 2. Add the plugin

1. Download `desktop_dock_v1.0.0.zip` from the [Releases page](../../../releases).
2. In Godot, find the **FileSystem** panel, right-click `res://` and choose **Open in File Manager**. Your project folder opens.
3. Unzip the file there. It should look like this:

   ```
   your project
   ├── addons
   │   └── desktop_dock
   └── project.godot
   ```

4. Go back to Godot and wait a moment while it loads the new files.
5. Open **Project > Project Settings > Plugins** and tick **Enable** next to Desktop Dock.

## Step 3. Change two settings

You only do this once per project.

1. **Let the window become a dock.** Choose **Project > Tools > Set up Desktop Dock...** and click **Change settings**.
2. **Let the game run in its own window.** Godot normally runs your game inside the editor, and a game in there cannot dock. Click the **Game** tab at the top, open the three dots at the **far right**, and turn off **Embed Game on Next Play**.

![The three dots at the far right of the Game tab](images/game_tab.png)

## Step 4. Add the DesktopDock node

1. In the **Scene** panel click **2D Scene**. Rename the new node to `Main`.
2. With `Main` selected, press **Ctrl+A**, search for `DesktopDock` and add it. Keep its name.
3. Click the DesktopDock node. In the **Inspector** on the right, set **Thickness** to `160`.
4. Press **Ctrl+S** and save the scene as `main.tscn`.

Your scene should look like this:

```
Main
└── DesktopDock
```

## Step 5. Run it

Press **F5** and choose **Select Current**.

**You should see** an empty grey strip along the bottom of your screen, just above the taskbar. That is your game window, docked.

![An empty dock](images/tutorial_1_empty.png)

The strip has no close button. To stop it, go back to Godot and press **F8**.

## Step 6. Play with it

Stop the game, change one of these in the Inspector, and press **F5** again:

| Change this | To this | What happens |
|---|---|---|
| **Edge** | Right | The dock moves to the right side |
| **Thickness** | 300 | It gets thicker |
| **Length Percent** | 50 | It covers half of the edge |
| **Edge** | Floating | It becomes a small window in the middle |

That is all there is to docking. Before you go on, set them back: **Edge** Bottom, **Thickness** 160, **Length Percent** 100.

---

# Part 2: make it a game

You'll build one script in four small pieces. Each new piece goes **at the very bottom** of the file, so you never have to change what is already there.

## Step 7. Draw some grass

First make the window see-through, so your desktop shows behind the game: click the DesktopDock node and turn on **Transparent**, under **Window**.

![Transparent in the Inspector](images/inspector.png)

Then right-click `Main`, choose **Attach Script** and click **Create**. Delete everything in the file and paste this:

```gdscript
extends Node2D

const GROUND := 30.0  # how tall the grass is

@onready var dock: DesktopDock = $DesktopDock

var coins: Array[Vector2] = []  # where each coin is
var score := 0
var wait := 0.0  # seconds until the next coin


func _draw() -> void:
	var area := get_viewport_rect().size  # how big the window is right now
	draw_rect(Rect2(0, area.y - GROUND, area.x, GROUND), Color("4f8f5b"))
	for coin in coins:
		draw_circle(coin, 12, Color("ffb347"))
		draw_circle(coin, 8, Color("ffd580"))
	draw_string(ThemeDB.fallback_font, Vector2(16, area.y - 9), "Coins: %d" % score)
```

Press **F5**. **You should see** a green strip with "Coins: 0", and your desktop above it.

![Grass, with the desktop behind it](images/tutorial_2_grass.png)

## Step 8. Make coins fall

Paste this at the bottom of the script:

```gdscript


func _process(delta: float) -> void:
	var area := get_viewport_rect().size
	# A new coin every second, but never more than 10.
	wait -= delta
	if wait <= 0.0 and coins.size() < 10:
		wait = 1.0
		coins.append(Vector2(randf_range(20, area.x - 20), 0))
	# Every coin falls until it lands on the grass.
	for i in coins.size():
		coins[i].y = minf(coins[i].y + 90 * delta, area.y - GROUND - 12)
	queue_redraw()  # draw everything again
```

Press **F5**. **You should see** coins falling and landing on the grass.

## Step 9. Click the coins, drag the dock

Paste this at the bottom:

```gdscript


func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed and event.button_index == MOUSE_BUTTON_LEFT:
		# Did the click hit a coin?
		for coin in coins:
			if coin.distance_to(event.position) < 24:
				coins.erase(coin)
				score += 1
				return
		# Did it hit the grass? Then the player can drag the dock.
		if event.position.y > get_viewport_rect().size.y - GROUND:
			dock.begin_drag()
```

Press **F5** and try both:

- **Click a coin.** It disappears and the score goes up.
- **Hold the mouse on the grass and drag.** The dock comes loose and follows the mouse. Let go near an edge of the screen and it docks there. Let go in the middle and it floats.

`dock.begin_drag()` is all you need for that. The plugin notices when the mouse button is let go.

## Step 10. Add Hide and Quit buttons

A dock has no close button, so give your game its own. Paste this at the bottom:

```gdscript


func _ready() -> void:
	Engine.max_fps = 30  # a dock runs all day, so keep it light
	var row := HBoxContainer.new()
	row.position = Vector2(8, 8)
	add_child(row)

	var hide_button := Button.new()
	hide_button.text = "Hide"
	hide_button.pressed.connect(dock.hide_dock)
	row.add_child(hide_button)

	var quit_button := Button.new()
	quit_button.text = "Quit"
	quit_button.pressed.connect(get_tree().quit)
	row.add_child(quit_button)
```

Press **F5** and click **Hide**. The game disappears. Press **Ctrl+Alt+H** to bring it back. That shortcut works in every program, and you can change it in the Inspector: **Behavior > Hotkey**.

**That's it, you made a dock game!**

---

## Three things to remember

1. **The size of your window changes.** Players can move the dock, and screens differ. Ask `get_viewport_rect().size` instead of using fixed numbers. For menus, use Control nodes with anchors and containers.
2. **See-through parts still catch the mouse.** Players cannot click what is behind them, so keep the dock as thin as you can.
3. **It runs all day.** Keep `Engine.max_fps` low. 30 is plenty for most dock games.

## Where to go next

- **[Desk Pet](../addons/desktop_dock/examples/desk_pet)** is a complete little dock game that came with the plugin. Open `addons/desktop_dock/examples/desk_pet/main.tscn` and press **F6**.
- **[Recipes](recipes.md):** short code for reserving space, pausing while hidden, click-through and more.
- **[Reference](reference.md):** every property, method and signal.

![Desk Pet](images/desk_pet.png)

## Share your game

Choose **Project > Export**, add **Windows Desktop** and export. Godot puts `desktop_dock.windows.x86_64.dll` next to your exe. **Send both files**, or the hotkey and the reserved space won't work.

<details>
<summary><b>The whole script, to compare with yours</b></summary>

```gdscript
extends Node2D

const GROUND := 30.0  # how tall the grass is

@onready var dock: DesktopDock = $DesktopDock

var coins: Array[Vector2] = []  # where each coin is
var score := 0
var wait := 0.0  # seconds until the next coin


func _draw() -> void:
	var area := get_viewport_rect().size  # how big the window is right now
	draw_rect(Rect2(0, area.y - GROUND, area.x, GROUND), Color("4f8f5b"))
	for coin in coins:
		draw_circle(coin, 12, Color("ffb347"))
		draw_circle(coin, 8, Color("ffd580"))
	draw_string(ThemeDB.fallback_font, Vector2(16, area.y - 9), "Coins: %d" % score)


func _process(delta: float) -> void:
	var area := get_viewport_rect().size
	# A new coin every second, but never more than 10.
	wait -= delta
	if wait <= 0.0 and coins.size() < 10:
		wait = 1.0
		coins.append(Vector2(randf_range(20, area.x - 20), 0))
	# Every coin falls until it lands on the grass.
	for i in coins.size():
		coins[i].y = minf(coins[i].y + 90 * delta, area.y - GROUND - 12)
	queue_redraw()  # draw everything again


func _unhandled_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed and event.button_index == MOUSE_BUTTON_LEFT:
		# Did the click hit a coin?
		for coin in coins:
			if coin.distance_to(event.position) < 24:
				coins.erase(coin)
				score += 1
				return
		# Did it hit the grass? Then the player can drag the dock.
		if event.position.y > get_viewport_rect().size.y - GROUND:
			dock.begin_drag()


func _ready() -> void:
	Engine.max_fps = 30  # a dock runs all day, so keep it light
	var row := HBoxContainer.new()
	row.position = Vector2(8, 8)
	add_child(row)

	var hide_button := Button.new()
	hide_button.text = "Hide"
	hide_button.pressed.connect(dock.hide_dock)
	row.add_child(hide_button)

	var quit_button := Button.new()
	quit_button.text = "Quit"
	quit_button.pressed.connect(get_tree().quit)
	row.add_child(quit_button)
```

</details>
