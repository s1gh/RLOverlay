# Build your first widget

[RLOverlay](../../README.md) / Plugins

**Tutorial** | [Manifest and layout](manifest.md) | [Visibility](visibility.md) | [Settings and data](settings.md) | [Events](events.md) | [Packaging](distribution.md)

Run commands from the repository root. In Windows PowerShell with the Visual Studio build, use `.\build-msvc\Release\rloverlay.exe` wherever you see `./build/rloverlay`.

## Develop a plugin

The [starter widget](../../examples/starter) shows both teams’ shot totals. It has three files and runs separately from the bundled plugins.

From the repository root, open the example directory in developer mode. You can work without Rocket League.

**Windows PowerShell with Visual Studio**

```powershell
.\build-msvc\Release\rloverlay.exe --mode dev --plugins examples
```

**Linux or MSYS2**

```sh
./build/rloverlay --mode dev --plugins examples
```

Enter these commands in the overlay console. The sample starts at 7–5. The next packet changes the totals to 9–6. The replay commands hide and restore the widget.

```text
plugin.preview starter
events.emit UpdateState {"Game":{"PlaylistId":6},"Players":[{"TeamNum":0,"Shots":9},{"TeamNum":1,"Shots":6}]}
events.emit GoalReplayStart
events.emit GoalReplayEnd
```

Run `overlay.edit` or press the edit shortcut (F4 by default), then drag a side until the frame is taller than it is wide. The totals should stack around the title. The same Lua handler updates either arrangement.

| To change | Edit | Try this |
| --- | --- | --- |
| Content and placement | [plugin.json](../../examples/starter/plugin.json) | Change the static title or the extra space it gets with `grow`. |
| When the widget appears | [plugin.json](../../examples/starter/plugin.json) | Add `"goalReplay": true` inside [`visibility`](visibility.md#widget-visibility) and repeat the replay commands. |
| Appearance | [style.qss](../../examples/starter/style.qss) | Change the color of `#blue`. |
| Live values | [main.lua](../../examples/starter/main.lua) | Subscribe to `TeamShotsChanged` and return only the labels that changed. |

```lua
rl.on("TeamShotsChanged", function(shots)
    return {blue = shots.blue, orange = shots.orange}
end)
```

Each key matches a label ID. Numbers such as `7.0` display as `7`. Pass a string such as `"07"` to preserve formatting. The host sends the current totals on load, so the starter needs no polling loop or custom preview data.

To make your own plugin, give it a unique directory name. Run these commands once in PowerShell.

```powershell
Copy-Item -Recurse .\examples\starter .\plugins\mywidget
.\build-msvc\Release\rloverlay.exe --mode dev --plugins plugins
```

On Linux or MSYS2, run `cp -R examples/starter plugins/mywidget` and then `./build/rloverlay --mode dev --plugins plugins`. In `plugin.json`, change `id` to `mywidget` and choose a display name. Keep `version` at `1.0.0` for your first package. Enter `plugin.preview mywidget` and edit the three files. A file save reloads the active preview. If a change fails, check the console. JSON syntax errors include the line number. A message such as `wide: Unknown label scroe` points to a variant that uses the wrong ID. A message such as `TeamShotsChanged — Unknown label 'scroe'` points to the Lua callback. Correct the ID in the indicated file and save again.

### Try a widget that changes color

In the same session with `--plugins examples`, switch to [Goal Gap](../../examples/goalgap). The sample starts tied. Send these snapshots one at a time to see **BLUE +2**, **TIED** and **ORANGE +1**.

```text
plugin.preview goalgap
events.emit UpdateState {"Game":{"PlaylistId":6,"Teams":[{"TeamNum":0,"Score":3},{"TeamNum":1,"Score":1}]}}
events.emit UpdateState {"Game":{"PlaylistId":6,"Teams":[{"TeamNum":0,"Score":3},{"TeamNum":1,"Score":3}]}}
events.emit UpdateState {"Game":{"PlaylistId":6,"Teams":[{"TeamNum":0,"Score":3},{"TeamNum":1,"Score":4}]}}
```

[main.lua](../../examples/goalgap/main.lua) returns a label's text and `state` together. [style.qss](../../examples/goalgap/style.qss) maps each state to colors. Try editing the orange background while Orange leads. Reloading picks up the current score, and rotating the layout requires no Lua changes.

Choose an event based on what the widget needs when enabled halfway through a match.

| What to show | Subscribe to | On load with a current snapshot |
| --- | --- | --- |
| Current score or lead | `MatchChanged` | Current score if both teams reported one |
| Team shot totals | `TeamShotsChanged` | Current totals |
| A change in score | `TeamScoreChanged` | Waits for a change |
| A scorer announcement | `GoalScored` | Waits for the next goal |

See the [event reference](events.md#event-reference) for payload fields. Each `UpdateState` replaces the entire snapshot. If the score is missing, Goal Gap shows a dash until both scores arrive.

## Preview the bundled widgets

From the project root, run `./build/rloverlay --mode dev`. The console opens without Rocket League. Press Tab after `plugin.preview` to see installed plugins. Try these commands one at a time.

```text
plugin.preview demos
events.emit StatfeedEvent {"EventName":"Demolish","MainTarget":{"PrimaryId":"Steam|123|0"},"SecondaryTarget":{"PrimaryId":"Epic|456|0"}}
plugin.preview session
plugin.preview rivals
plugin.preview scoreboard
plugin.preview shots
events.emit GoalReplayStart
events.emit GoalReplayEnd
plugin.preview stop
```

The demolition advances Alex’s combo from ×8 to ×9. Shot Tracker keeps the live totals visible through both replay commands. Each `plugin.preview <id>` starts a fresh sample match with a stationary clock. Only one widget runs at a time. Use `events.emit` with a Stats API event name and its optional JSON data object. Tab lists the names. `UpdateState` replaces the entire snapshot.

Save a Lua, QSS, SVG or JSON file in the selected plugin directory to reload the widget. Reloading keeps the match snapshot and starts the Lua script with fresh storage. If the script fails to load, the console shows the error and the previous widget stays on screen. Save the correction to retry.

Settings renders your widget directly. No preview image is required. It creates a temporary instance with your saved settings, empty storage and game commands disabled. After initial sample events, the host sends `Preview` to that instance. Only the selected plugin has a preview. **Replay animation** creates a fresh instance and runs the same events with the selected animation profile. The preview has no game connection or continuous update loop. Closing Settings or switching pages stops its effects. Competitive and `--no-motion` keep previews static.

Use the optional handler below to show a state that needs more than a single match snapshot. Developer mode calls the same handler and keeps the widget running so you can test animations and events.

```lua
rl.on("Preview", function(match)
    return {title = "Five wins in a row"}
end)
```

Developer mode uses an in-memory player profile and temporary settings and layouts. It never connects to the game. The separate `--preview` flag only bypasses focus checks.

## Test a scenario

Select a widget with `plugin.preview <id>`, then type `scenario` and press Tab. The command plays a short sequence of sample packets and leaves the preview in the chosen state. Choose `match`, `freeplay`, `training`, `overtime`, `goal-replay`, `saved-replay`, `post-match`, `spectator` or `disconnected`. Each scenario starts by ending the previous sample. For a custom sequence, continue with `events.emit`.

## Validate a plugin

Run this from the repository root with a trusted plugin directory.

```powershell
.\build-msvc\Release\rloverlay.exe --validate-plugin plugins\mywidget
```

```sh
./build/rloverlay --validate-plugin plugins/mywidget
```

The validator uses temporary settings, runs the script with game commands disabled and checks the manifest, referenced artwork, responsive layouts, initial callbacks, preview and nine scenarios. Exit code 0 means the checks passed. A detected plugin error returns 2. The validator runs real Lua code. It cannot cover every event, input, or visual layout.

## Next steps

Choose [where your widget appears](visibility.md), add [settings](settings.md), or find the [event that delivers your data](events.md#event-reference). Use `events.watch` with an event name to inspect a payload in the console.
