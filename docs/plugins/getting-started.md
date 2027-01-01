# Build your first widget

[Build RLOverlay](../development/README.md) · [Manifest](manifest.md) · [Events](events.md) · [Package a widget](#package-a-widget)

Use the [Shot Race example](../../examples/starter) to show each team’s shots. Developer mode runs without Rocket League.

## Develop a plugin

From the repository root, start a preview with the command for your build.

**Windows PowerShell (Visual Studio)**

```powershell
.\build-msvc\Release\rloverlay.exe --mode dev --plugins examples
```

**Linux or MSYS2**

```sh
./build/rloverlay --mode dev --plugins examples
```

In the overlay console, enter these commands one at a time. The shot totals should change from 7–5 to 9–6.

```text
plugin.preview starter
events.emit UpdateState {"Game":{"PlaylistId":6},"Players":[{"TeamNum":0,"Shots":9},{"TeamNum":1,"Shots":6}]}
```

### Change the widget

Edit the color of `#blue` in [style.qss](../../examples/starter/style.qss) and save. The widget reloads automatically. Press **F4** and drag a side until the frame is taller than it is wide. The totals should stack.

[plugin.json](../../examples/starter/plugin.json) defines the labels and layout. [main.lua](../../examples/starter/main.lua) updates the two labels whenever the shot totals change.

```lua
rl.on("TeamShotsChanged", function(shots)
    rl.debug("Shots:", shots)
    return {blue = shots.blue, orange = shots.orange}
end)
```

The returned keys must match label IDs. If a change fails, read the console error, fix the file and save again. The last working preview stays visible.

### Log to the console

Save the handler above in `main.lua`. In developer mode, repeat the shot update and look for `[starter] Shots:` in **F2** or the terminal. RLOverlay adds the plugin ID automatically.

| Lua | Output |
| --- | --- |
| `rl.log("Plugin loaded")` | Normal message |
| `rl.debug("Shots:", shots)` | Developer mode only, including nested tables |
| `rl.warn("Player not found")` | Warning |
| `rl.error("Invalid configuration")` | Error message. The callback keeps running. |

All four accept multiple values. Use them instead of Lua’s disabled `print()` and `warn()`. Only `--mode dev` mirrors messages to the terminal (`stderr`).

Each widget can log 10 messages per second. Extra messages trigger one warning and are skipped. Lines truncate at 1,024 characters. Large tables are abbreviated and circular references appear as `<cycle>`. Avoid logging secrets or player IDs.

### Make your own copy

1. Copy `examples/starter` to `plugins/mywidget`.
2. In the copy’s `plugin.json`, set `id` to `mywidget` and choose a display name. Keep version `1.0.0`.
3. Restart developer mode with `--plugins plugins` and enter `plugin.preview mywidget`.

## Test a scenario

Type `scenario` and press **Tab** to choose a situation such as overtime or a goal replay. To test visibility yourself, run `events.emit GoalReplayStart` followed by `events.emit GoalReplayEnd`. Each `UpdateState` replaces the entire snapshot.

## Preview the bundled widgets

Start with `--mode dev` and no custom plugin directory. Type `plugin.preview` and press **Tab** for the available IDs. Try `plugin.preview scoreboard` or `plugin.preview bingo`. Use `plugin.preview stop` to finish.

For a second example, open [Goal Gap](../../examples/goalgap) with `--plugins examples`. Its Lua handler changes both text and color state as teams take the lead.

## Validate a plugin

Run the validator on trusted code only. It executes Lua with temporary settings and game commands disabled.

```powershell
.\build-msvc\Release\rloverlay.exe --validate-plugin plugins\mywidget
```

```sh
./build/rloverlay --validate-plugin plugins/mywidget
```

Exit code 0 means the checks passed. Code 2 indicates a plugin error. Check the layout visually before packaging.

[Visibility rules](visibility.md) · [Settings and storage](settings.md) · [Lua definitions](../../sdk/rloverlay.lua) · [JSON schema](../../sdk/plugin.schema.json)

## Package a widget

From the repository root, run the command for your build.

```powershell
.\build-msvc\Release\rloverlay.exe --pack-plugin plugins\mywidget
```

```sh
./build/rloverlay --pack-plugin plugins/mywidget
```

The packer validates the widget and writes `mywidget.rlplugin` for both platforms. Open **Plugins → Install from file** to try it. Only install trusted Lua code. Increase `version` before each update.

[Submit a plugin to the registry](../development/README.md#community-plugins)
