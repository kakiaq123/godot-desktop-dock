# Contributing

Bug reports and pull requests are welcome. Reports from setups that are not tested yet help most: several screens, Windows 10, macOS and Linux.

## Where things are

| Folder | What it holds |
|---|---|
| `addons/desktop_dock` | The plugin. This is all that users download |
| `addons/desktop_dock/examples` | The example game |
| `docs` | The documentation |
| `native` | C++ source of the Windows helper |

Open the repository itself as a Godot project to work on the plugin. It starts Desk Pet, the example.

## Building the Windows helper

The DLL is included, so you only need this to change it. Close the editor, install MinGW-w64 or the Visual Studio C++ tools, then run:

```powershell
powershell -NoProfile -File native/build.ps1
```
