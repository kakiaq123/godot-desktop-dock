# Recipes

Short pieces of code for your own game. They use the `dock` variable from the [tutorial](getting-started.md):

```gdscript
@onready var dock: DesktopDock = $DesktopDock
```

Paste these at the end of `_ready()`, with one tab in front of each line.

**Move the dock from code**

```gdscript
	dock.edge = DesktopDock.Edge.RIGHT
	dock.thickness = 300
```

**Keep other windows out of the way.** Maximised windows stop where your dock begins:

```gdscript
	dock.reserve_space = true
```

**Pause while hidden**

```gdscript
	dock.dock_hidden.connect(func(_reason): get_tree().paused = true)
	dock.dock_shown.connect(func(): get_tree().paused = false)
```

**Let clicks go through to the programs behind.** This is for the whole window, your buttons too, so turn it off again somewhere:

```gdscript
	dock.set_click_through(true)
```

**Do something when the dock moves or changes size**

```gdscript
	dock.layout_changed.connect(func(rect): print("The dock is now at ", rect))
```

**Let players drag the dock with a button.** Add a Button node named `Handle` under your main node first. A docked window takes its `floating_size` while it is dragged:

```gdscript
	$Handle.button_down.connect(dock.begin_drag)
```

Everything the node can do is in the [reference](reference.md).
