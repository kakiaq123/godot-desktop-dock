# Troubleshooting

| Problem | Fix |
|---|---|
| The game opens inside the editor | Step 3: turn off **Embed Game on Next Play** |
| `DesktopDock` is not in the node list | Check that the folder is `addons/desktop_dock`, then choose **Project > Reload Current Project** |
| The background is black or grey | Turn on **Transparent** (step 7), and run **Set up Desktop Dock...** again (step 3) |
| An error about `null` or `DesktopDock` when the game starts | The node must be named `DesktopDock` and sit right under `Main` (step 4) |
| An error about a function that already exists | A piece was pasted twice. Delete one of them |
| "The Windows helper is not loaded" | Reload the project, and check that `addons/desktop_dock/bin` has the DLL |
| "another program is using it" about the hotkey | Choose another one in the Inspector: **Behavior > Hotkey** |
| The game vanished | Press **Ctrl+Alt+H**, or **F8** in Godot to stop it |
| A strip of screen stays empty after a crash | Restart Windows Explorer from the Task Manager |

Step numbers are from the [tutorial](getting-started.md).

Still stuck? [Open an issue](../../../issues) and include the messages from the Output panel.
