# RLOverlay feasibility prototype

A standalone C++23 HUD for Rocket League's [Stats API](https://www.rocketleague.com/developer/stats-api). The process reads local WebSocket messages and creates small transparent Qt 6 windows. It does not inject code or inspect game memory. Outbound commands require explicit per-plugin opt-in.

![Offscreen rendering of all five widgets with sample data](preview.png)

This build uses Qt Widgets, Qt stylesheets and Lua 5.4. It measures the feasibility of separate native windows. It does not implement RmlUi, browser CSS, custom keyframes, DirectComposition or a production sandbox.

## Build and try

Use CMake 3.22+, Ninja, a C++23 compiler, Qt 6.5+ Widgets, SVG, WebSockets, SQL and the QSQLITE driver, Lua 5.4 development files, and Qt Test and Python 3 for tests. Linux also needs LayerShellQt and its Wayland shell integration, XCB, xcb-present, xcb-keysyms, wayland-client, wayland-scanner and libportal with GlobalShortcuts support (tested build with 0.11). Install the optional Qt 6 KWayland development package before configuring CMake for KDE Plasma focus support. Tests also use wayland-server. On Windows point CMake at Qt and Lua through your toolchain or CMAKE_PREFIX_PATH. Windows code is untested.

Run from this directory so the default plugin path resolves correctly.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
./build/rloverlay --mode demo --console
```

On Windows run build/rloverlay.exe. For native Wayland use `QT_QPA_PLATFORM=wayland ./build/rloverlay --mode demo`. Wayland requires layer shell plus a supported focus source. GNOME Wayland is unsupported. On X11 use a compositing window manager. On Windows use borderless mode. Surface stacking, focus return, click-through and VRR need verification on each desktop.

### Game focus

By default, the HUD stays hidden until Rocket League has focus, including in demo mode. Developer mode runs standalone. The console and editor can take keyboard focus while you use them. Switching away on the game monitor hides the HUD and dismisses interactive windows. Returning restores your HUD visibility preference. Press Ctrl+Shift+E to resume an interrupted layout draft. Reloading plugins, changing display geometry or exiting clears the suspended draft. Stats and plugin state keep updating in the background.

On Hyprland with multiple monitors, moving the pointer or keyboard focus to a different monitor keeps the widgets visible while Rocket League is still the last focused window on the game monitor’s visible workspace. The console and editor release focus, and overlay shortcut actions stay inactive until you return. Other desktops continue to use foreground window focus.

On Lua-based Hyprland, RLOverlay installs a session-only layer rule with `no_anim = true` for the exact `rloverlay` namespace. The HUD appears and disappears without compositor fades. The overlay controls widget effects and the console slide independently. The rule is reused between launches, including benchmark runs, and does not edit your configuration files.

The launch flags `--console` and `--edit` wait for the first game focus. Shortcut actions are ignored outside the game. On Wayland the desktop may still reserve those key combinations. When the console opens on Wayland, it briefly requests exclusive keyboard focus, then switches back to on-demand input on activation, dismissal or a 250 ms timeout. The layout editor uses on-demand focus throughout. For standalone development use `./build/rloverlay --mode demo --preview --console`. This explicitly keeps the overlay available outside the game.

| Desktop | Focus source | HUD when the game loses focus |
| --- | --- | --- |
| Windows | Foreground executable | Hide the window with [DWM transitions disabled](https://learn.microsoft.com/windows/win32/api/dwmapi/ne-dwmapi-dwmwindowattribute) |
| Native X11 | Window manager’s active window and WM_CLASS | Clear the contents of the click-through surface |
| Hyprland | [Compositor events](https://wiki.hypr.land/ipc/) | Hide the window with the layer rule, or clear it if the rule is unavailable |
| KDE Plasma Wayland | KWayland Plasma window management, when available | Clear the contents of the click-through surface |
| Other layer-shell Wayland desktops | [wlr foreign toplevel management](https://wayland.app/protocols/wlr-foreign-toplevel-management-unstable-v1), when available | Clear the contents of the click-through surface |

Without focus information the UI stays hidden. On desktops that clear the HUD, already visible widget windows stay mapped with transparent contents to avoid compositor animations when switching away and back. Interactive windows always close or suspend and release input. The desktop may still animate their removal.

To verify focus behavior, open the console during training, then switch to a second monitor and an empty workspace. Check that typing goes to the other application, switching workspaces on the game monitor hides the widgets, and returning to the game leaves the console closed.

### Monitor selection

By default the HUD follows the Rocket League window. Moving the mouse to another display does not move the HUD. Moving the game loads the destination monitor’s layout, refits the console and updates `rl.display()`. If you move the game while editing, each screen keeps its own unsaved draft for the session. Run `status` in the console to see the selected monitor and whether it is pinned.

- Windows uses the [monitor containing the largest part of the game window](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-monitorfromwindow). Native X11 and KDE Plasma use the window’s overlap with each display.
- Hyprland reports the game window’s monitor directly. Other wlroots compositors can report multiple outputs for a window. RLOverlay stays on its current output until the game leaves it. This requires [Qt 6.7 or newer](https://doc.qt.io/qt-6/qnativeinterface-qwaylandscreen.html) on the wlroots backend.
- When display information is unavailable, RLOverlay keeps the current display, initially the primary. Standalone `--preview` mode skips game detection.

Use `./build/rloverlay --list-monitors` to list outputs and `./build/rloverlay --monitor DP-2` to pin the overlay. If that display is unplugged, the overlay temporarily uses an available screen and returns when the named display reconnects.

### Controls

| Action | Default shortcut | Linux signal fallback |
| --- | --- | --- |
| Toggle console | Ctrl+Shift+K | `pkill -USR1 -x rloverlay` |
| Toggle HUD | Ctrl+Shift+O | `pkill -USR2 -x rloverlay` |
| Customize or save | Ctrl+Shift+E | `pkill -RTMIN -x rloverlay` |

Run `bind` in the console to list the configured shortcuts. Changes take effect immediately and persist in `shortcuts.json` beside `layouts.json`. For example, use any of these commands individually.

```text
bind console F2
bind console Grave
bind console |
bind overlay Ctrl+Alt+O
bind edit off
bind reset
```

Use F1–F24, Grave or the vertical bar alone or with modifiers. On a standard Norwegian keyboard the key left of 1 is `|`. The aliases `Bar` and `Pipe` work too. The saved binding appears as `Bar`. For letters and digits, include Ctrl, Alt or Super so normal typing and gameplay remain available. Shift can be added to any combination. Grave refers to the backtick key and depends on keyboard layout. Use `off` to disable an action and `bind reset` to restore all defaults. Invalid combinations and duplicate assignments leave your settings unchanged. The desktop may reserve a requested shortcut. Check `status` for registration errors. If the console key is unavailable, launch with `--console` and run `bind reset`.

Windows and native X11 register the enabled shortcuts when the game gains focus and release them when you switch away. Native Wayland on Lua-based Hyprland uses the [global shortcuts protocol](https://wiki.hypr.land/configuring/core/binds/globals/) and `hyprctl eval` to add temporary bindings. It checks existing key combinations first, leaves conflicts alone, and removes its own binding handles on normal shutdown, including Ctrl+C. No dotfiles are changed. While tracking game focus, RLOverlay rechecks conflicts and restores its temporary bindings after a Hyprland configuration reload. Standalone previews skip the focus watcher, so restart a preview after reloading Hyprland. After a forced kill, restarting and quitting normally clears leftover handles.

Other Wayland sessions request the shortcuts through the desktop GlobalShortcuts portal. The desktop can prompt, change, or decline the proposed keys. Check the startup output or console `status` for registration results. Hyprland should report `3/3 confirmed` when all defaults are available. Use `--no-shortcuts` to opt out. The benchmark runner disables registration during trials. If the desktop does not support automatic assignment, the signal commands above still work and affect all running instances.

The console requests focus while open. Escape closes it. Up and Down recall commands. Try `status`, `plugin.list`, `plugin.reload`, `overlay.toggle`, `clear`, `help` and `quit`. Start with `--console` if a shortcut is unavailable. For a first test use training and check focus before playing online.

### Developer console

Open with Ctrl+Shift+K or launch `./build/rloverlay --mode demo --console`. The panel is centered at the top of the selected display. Its default width is 65% (620–1800 logical pixels, limited to the display) and its default height is 45%. Drag the bottom grip to resize. Full width bypasses the centered width cap. The console slides down in 180 ms and closes in 130 ms, even with Competitive selected. Losing game focus hides it immediately. Run `console.motion false` to turn off just the slide. Static mode and `--no-motion` disable all motion.

Select **Competitive**, **Balanced** or **Quality** in the console header to change widget motion immediately. You can also type `profile` to check the active profile or `profile quality`, `profile balanced` or `profile competitive` to change it. The selection persists across restarts and applies to all monitors and layouts.

- The shortcut row stays fixed. A single matching command or argument appears inline in muted text. Press Tab or click the suggested ending to accept it. Multiple matches appear in a compact list above the prompt. Click a row to fill the input. Tab and Shift+Tab cycle through matches and keep the highlighted row in view. Space closes the list so you can type arguments. Enter runs the command. Up and Down recall up to 100 commands from this session.
- After typing a full command, press Tab or Space to see arguments. For example, `plugin.enable` offers disabled plugins. With `plugin.set`, select a plugin, press Space, select a setting, then press Space for its values. Numeric ranges and free-form inputs show hints. For `player.select`, run `player.list` first to establish the row numbers.
- Type `help` for commands grouped by category or `help player.select` for a single command. Consecutive identical event names share one row with a count and the latest timestamp. Inspected event payloads stay separate.
- Ctrl+F searches the log. Enter and Shift+Enter navigate results. Escape closes Find first, then the console. Ctrl+L clears the log. F11 switches between centered and full width.
- The header shows the data source or connection state and active plugin count. The timestamped log includes match events, commands and plugin failures. Frequent state, clock, touch and boost packets are omitted. Up to 250 entries wait in memory while the console is hidden.

Preferences persist in console.ini alongside layouts.json. These commands restore the defaults.

```text
console.width 65
console.height 45
console.opacity 0.95
console.font_size 16
console.fullwidth false
console.motion true
```

Width accepts 30–100 and exits full-width mode. Height accepts 20–95 with a minimum to keep controls accessible. Opacity accepts 0.4–1 and applies to the background. Text size accepts 11–28 pixels. The console uses JetBrains Mono when installed and falls back to a system monospace font.

### Inspect and reset local data

Run `plugin.data demos` to see how many keys Demolition Derby stores, the compact JSON size and which file is in use. This works for disabled plugins too. Use `demos.stats` for the actual records.

For a reset, read the warning and type `confirm` as the next command within 30 seconds. Enter `cancel`, run another command or close the console to cancel. Confirmation is never added to command history.

| Command | Scope |
| --- | --- |
| `player.clear` | Unselect the account immediately. Keep its history and records. Use `player.list` and `player.select N` to select again. |
| `player.history.reset` | Clear the selected account’s previous encounters. Keep notes. Opponents in a running match count as new. |
| `demos.reset best` | Clear the selected account’s best combo. The active combo keeps running and can set a new record on the next hit. |
| `demos.reset total` | Clear only the lifetime count. Keep the best combo and per-opponent counts. |
| `demos.reset all` | Clear this account’s demolition records, current match counter and combo. |
| `rivals.reset notes` | Remove all notes for the selected account. Keep encounter history. |
| `session.reset` | Clear this account’s recorded session results and streaks. |
| `plugin.reset rivals` | Restore one plugin’s default settings. Keep its stored data. |
| `plugin.data.reset rivals` | Erase one plugin’s storage for **all accounts** in the current plugin directory and data file. Keep settings, enablement and layout. Enabled plugins reload. |
| `factory.reset` | Reset local data as described below and exit RLOverlay. |

**Factory reset in live mode** clears the local profile database, both plugin data files, layouts, shortcuts and console preferences in the active configuration locations. It keeps installed plugin files and Rocket League accounts. Close any other RLOverlay instances first so they cannot write old data back. If a write fails, some files may already have been cleared.

**Factory reset in demo, replay, static or simulated mode** clears only test plugin data and preferences and the temporary player database. Live data and shared layouts, shortcuts and console preferences stay intact. The `--preview` flag alone changes focus handling, so check the mode in the warning.

### Customize the HUD

Run `./build/rloverlay --mode demo --preview --edit` to arrange widgets without launching the game. Demo and live mode share layout preferences. You can also run `overlay.edit` from the console or use the shortcut above.

The selected widget’s toolbar appears only in the editor. Both individual resets preserve visibility and can be undone with Ctrl+Z.

During editing the overlay takes focus and shows live previews. Drag a widget to move it or drag a corner to scale it proportionally from 50% to 300%, subject to screen bounds. **Shift-drag a corner** to change width and height independently. Normal corner drags preserve the new proportions. Release the mouse to see text reflow at the new size. The mint guides snap to screen and widget edges and centers. Hold Alt while dragging to bypass snapping.

| Control | Action |
| --- | --- |
| Tab | Cycle the selection, including hidden and overlapping widgets |
| Arrows / Shift + arrows | Move by 1 / 10 logical pixels |
| + / − | Resize in 5% steps |
| R / circular arrow | Reset the selected widget’s size, keeping its top-left position within screen bounds |
| Shift+R / home | Restore the selected widget’s default size and position |
| H / eye | Hide or restore the selected widget |
| T | Switch toolbar between top and bottom |
| Ctrl+Z / Undo | Revert the last layout edit |
| Reset all | Restore all current widgets to their manifest defaults |
| Done / Enter / Escape | Save and return to click-through mode |
| Cancel | Discard the draft |

Changes are saved atomically in Qt AppConfigLocation/layouts.json (typically ~/.config/rloverlay/layouts.json on Linux). Use `--layout practice` to keep another named arrangement, `--layout-file PATH` to choose a different file, and `--monitor DP-2` to choose a display. Each output and layout name has independent placement. Coordinates are fractions of the available horizontal and vertical travel so left, center and right anchors survive resolution changes. Sizes use logical pixels with Qt display scaling. Switching resolution while editing discards the unsaved draft. Unplugging the target selects another available display and its layout.

**Rendering profiles** apply to fades and impacts. Competitive disables both, Balanced (default) targets up to 30 FPS, and Quality targets up to 60 FPS. The shared timer sleeps between effects. The profile selected with Done is global. `--profile competitive|balanced|quality` sets the initial profile for a run and `--no-motion` takes priority. Static test mode always disables motion. Use `--animation-profile quality` with the benchmark runner to measure the higher rate. Updates due to new data are independent of the fade rate.

Plugin authors can call `rl.display()` to get a fresh table containing name, logical width and height, desktop origin (x, y), scale, physicalWidth, physicalHeight and hz. Set an optional `name` in plugin.json for the editor. Label bounds and SVGs scale independently on each axis. QSS pixel values, including font sizes, use the smaller scale to keep text proportional. Extreme aspect ratios can stretch artwork.

### Live data

Before launching Rocket League, edit the active game's TAGame/Config/TAStatsAPI.ini (DefaultStatsAPI.ini if absent). Under the existing section set these values, preserving unrelated settings.

```ini
[TAGame.MatchStatsExporter_TA]
PacketSendRate=10
WebPort=49124
```

The [official configuration reference](https://www.rocketleague.com/developer/stats-api) caps PacketSendRate at 120. Zero disables the API. The value above is an example. Restart the game and run `./build/rloverlay`. The app connects to loopback, retries after disconnect and accepts JSON in text or binary frames. Pass `--port N` for a different WebPort. The TCP port must be distinct. Steam and Epic installations use the same client code and must expose the port to the host. Neither launcher has been tested here. A waiting HUD means no usable match state has arrived yet. Check stderr and `status` for packet counts.

### Develop a plugin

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

The demolition advances Alex’s combo from ×8 to ×9. The replay commands hide and restore Shot Tracker. Each `plugin.preview <id>` starts a fresh sample match with a stationary clock. Only one widget runs at a time. Use `events.emit` with a Stats API event name and its optional JSON data object. Tab lists the names. `UpdateState` replaces the entire snapshot.

Save a Lua, QSS, SVG or JSON file in the selected plugin directory to reload the widget. Reloading keeps the match snapshot and starts the Lua script with fresh storage. If the script fails to load, the console shows the error and the previous widget stays on screen. Save the correction to retry.

The host sends `StateUpdated` when a snapshot exists, then calls an optional developer-only handler. Use it for widget-specific sample data.

```lua
rl.on("Preview", function(match)
    return {title = "Five wins in a row"}
end)
```

Developer mode uses an in-memory player profile and temporary settings and layouts. It never connects to the game. The separate `--preview` flag only bypasses focus checks.

### Try all five widgets

Scoreboard (`scoreboard`) and Shot Tracker (`shots`) start enabled. The shots bar divides the total between blue and orange. To preview the optional widgets with simulated data, run the following from the project directory.

```sh
./build/rloverlay --mode demo --preview --console --player-id 'Steam|123|0'
```

Enter these commands in the overlay console, then press Escape.

```text
plugin.enable demos
plugin.enable rivals
plugin.enable session
```

**Demolition Derby** counts your own demolitions. Each one restores a 20-second combo window. The meter follows changes in the reported game clock during live play or when the phase is unknown, including the count up in overtime. Pauses, countdowns and replays suspend it. Balanced and Quality smooth the meter between clock updates. Competitive shows the reported steps. The last tier stays on screen for one playable second after expiry. A hit during the hold starts a new streak.

Every demolition from ×1 to ×20 has a distinct title. Lightning appears at ×14, hazard stripes at ×16 and a gold blast marks ×20 WAR CRIME. Higher counts keep the final design. Competitive keeps all the artwork and skips the shockwave. Long names and notes end in an ellipsis when space runs out. Use `rivals.list` or `demos.stats` for full names of identified current opponents.

In demo mode, enabling or reloading Demolition Derby starts a fresh sequence of 20 hits, three seconds apart. With Alex selected (`Steam|123|0`), ×20 appears after 58 seconds. Run `plugin.reload demos` to try again. The sequence repeats every 100 seconds when the full streak and expiry fit in the match. If you start a sequence with fewer than 79 seconds left, the simulator starts a new match.

The HUD shows the match count since loading, last victim, best combo and current tier. Use `demos.stats` for lifetime totals and counts against identified rivals in the current lobby. Lifetime records are stored per selected account.

**Session Tracker** shows wins, losses, win rate and the current streak. The trophy marks your longest winning streak this session. Read the last eight results from left to right, with the newest on the right. The shield gains wings at three consecutive wins, lightning at five, flames at seven and a crown at ten. Competitive mode keeps the artwork and disables motion.

Run `session.preview WLWWWWW` to see a five-win streak or `session.preview WWWWWWWWWW` for the crown. The preview accepts up to 64 wins (W) and losses (L) in play order. It leaves your saved results untouched. Use `session.preview off` to return to your record. The next recorded match also ends the preview.

Only completed matches with a known result and match ID count. Each account keeps its session across restarts until you run `session.reset`.

Demo and live enablement are separate. In live play select your account with `player.list` and `player.select N` if needed, then enable the widgets you want.

### Déjà Vu

The optional [Déjà Vu widget](plugins/rivals) shows up to three identified opponents. **NEW** means no earlier meetings were recorded for your selected account. Numbers count previous matches, excluding the current one. In a live match, use `player.list` and `player.select N` to select yourself if needed. To try it without the game, run `./build/rloverlay --mode demo --preview --console --player-id 'Steam|123|0'`.

Run these commands in the overlay console, one at a time. Use the number from the opponent list to add a note.

```text
plugin.enable rivals
rivals.list
rivals.note 1 Fast kickoffs
```

Notes follow the opponent's ID and your selected account. Use `rivals.note 1 -` to clear a note. The list includes all identified opponents and their notes even if you filter the HUD.

| Console command | Effect |
|---|---|
| `plugin.list` | Show installed plugins and their status |
| `plugin.settings rivals` | Show current settings |
| `plugin.set rivals returningOnly true` | Show only previously encountered opponents on the HUD |
| `plugin.set rivals showNotes false` | Hide notes on the HUD |
| `plugin.reset rivals` | Restore default settings and keep notes |
| `plugin.reload rivals` | Reload only this plugin |
| `plugin.disable rivals` | Unload the widget, event handlers and commands |

The editor's visibility toggle keeps a plugin running. Enablement persists across launches. Demo, replay, static and simulated runs share separate preferences and storage, so enable the widget again in live mode. The `--preview` flag alone only changes focus behavior.

### Write a plugin

Only load **trusted local files**. Each directory under `--plugins PATH` contains three required files and optional artwork. Copy plugins/shots to get started, change its y coordinate and run `plugin.reload`. A failed initial load aborts startup. A failed reload preserves the previous set. Successful reloads reset Lua state and deliver the latest StateUpdated snapshot.

* plugin.json defines API version 1, x/y offsets from the primary screen, width/height in logical pixels, fadeMs (0–1000) and labels with unique ids, text, x/y/w/h and optional center.
* style.qss styles #panel and each #labelId using Qt stylesheet syntax. Each widget has its own stylesheet.
* main.lua registers subscriptions with rl.on or rl.raw.on (see below). Arrays use one-based indices. Return a table mapping label ids to plain text or numbers, or nil for no change. Disconnected is a local event. Missing and null fields are nil. Only changed strings trigger updates.

Each plugin has a separate Lua state with limited base, math and string functions. A 100,000-instruction hook interrupts runaway Lua loops. Native library calls, memory use and stylesheets are not isolated. Plugins run on the UI thread. Do not install unreviewed plugins. Widgets support proportional resizing and label fades. Use `plugin.reload <id>` after editing a plugin, or `plugin.reload` to reload the whole directory.

#### Artwork, meters and impact animation

Add `"background": "panel.svg"` to the manifest for static SVG artwork behind the labels. The host rasterizes the artwork at widget size. The bundled [Fira Sans and Fira Sans Condensed fonts](fonts/OFL.txt) provide consistent captions and bold italic numerals. See [Demolition Derby](plugins/demos) for a complete example.

Set `"elide": true` on a text label for a single line that ends in an ellipsis when needed. The renderer measures the current font and available width after resizing. For artwork layers, use `"svg": "bolts.svg", "visible": false` on a label and return `{bolts={visible=true}}` to show it. SVGs are rasterized at load and resize.

A label update can be a string, a number or a table. Omitted fields retain their previous values. Set `state` to select a QSS rule such as `#combo[state="fire"] { color: #ff8852; }`. Use `fill` from 0 to 1 on a label with a background color to make a horizontal meter, or set `"vertical": true` in the label manifest for bottom-up fill. Optional `drainMs` specifies the time for a full meter to drain. Refresh it with each clock tick. The renderer interpolates for up to one second per update and stops if updates stop. Send `{drainMs=0}` without a fill value to freeze the current level. Impact levels 1–3 briefly scale and shake changing text. Level 4 adds a 540 ms shockwave. Competitive mode and `--no-motion` disable these effects.

```lua
return {
    combo = {text = "×4", state = "fire", impact = 2},
    meter = {fill = 0.65, state = "fire", drainMs = 20000}
}
```

#### Settings, storage and console commands

The directory name is the plugin ID. Set a short `description` in `plugin.json` to explain what the widget shows in `plugin.enable` suggestions. The console shows the display name alongside the description and reads the manifest without running the disabled plugin. Add optional top-level fields to `plugin.json` such as `"enabled": false` for opt-in loading and `"settings": {"showNotes": true}` for typed defaults. Settings accept strings, booleans and finite numbers. Read them with `rl.setting(key)`. Only the affected plugin receives `SettingsChanged`, with the complete settings table.

For a plugin named `memo` with a label named `title` and the setting above, this adds a `memo.write` command.

```lua
local function render()
    local text = rl.store.get("note") or ""
    return {title = rl.setting("showNotes") and text or ""}
end

rl.on("SettingsChanged", render)
rl.on("StateUpdated", render)
rl.registerCommand("write", "Save a note", function(args)
    rl.store.set("note", args)
    return "Saved", render()
end)
```

Register commands at startup. Names start with a lowercase letter and may contain lowercase letters, digits and underscores. The console adds the plugin ID prefix and includes the command in help and Tab completion. The callback receives the argument text and can return a message, label changes, both in that order, or nothing. Local commands do not grant permission to send game commands through `rl.command`.

An optional fourth argument to `rl.registerCommand` supplies completions. The function receives the previous arguments as a space-separated string, excluding the word being typed. Return a table mapping single-word choices to descriptions. An empty key adds a non-selectable hint. Return nil when there are no more arguments. Keep this callback quick and free of side effects. The console filters the choices while the player types. The command handler still validates the submitted text.

```lua
rl.registerCommand("theme", "Choose a theme", function(args)
    if args ~= "dark" and args ~= "light" then return "Choose dark or light" end
    rl.store.set("theme", args)
    return "Saved theme " .. args
end, function(previous)
    if previous == "" then return {dark="Dark background", light="Light background"} end
end)
```

Storage supports the same scalar types as settings. A missing key returns `nil`. Use `rl.store.set(key, nil)` to delete it. Use `rl.store.clearPrefix(prefix)` to delete keys starting with a nonempty prefix and return the number removed. For account-specific keys, include the separator after the full player ID. The host batches writes for up to 750 ms and flushes pending changes on reload and normal shutdown. Preferences and storage are scoped to the absolute plugin directory and plugin ID. They are saved as **unencrypted JSON** in `plugins.json` for live play and `plugins-preview.json` for test sources, beside the layout file. Avoid storing secrets.

### Repeatable tests

```sh
QT_QPA_PLATFORM=offscreen ./build/rloverlay --preview --mode static --duration 500 --snapshot preview.png
./build/rloverlay --replay events.jsonl
```

Replay accepts one complete Stats API envelope per line and advances every 16 ms, independent of original timing. The smoke test generates synthetic packets and verifies duplicate suppression, reset, parse errors, script errors and runaway loop handling. Offscreen runs cannot measure desktop composition or gameplay latency.

## Automated frame-time benchmark

Build Release first. Close all copies of RLOverlay. Start the game, use a repeatable free-play scene or long replay, and keep it focused. For a first pass, use synthetic overlay traffic so no game settings need changing. The **game must still be running** for this pass. The runner detects the selected monitor's refresh rate. Use `--hz` only to override the budget calculation. Specify the output with `--monitor DP-2` if the game is on a secondary monitor, using the exact name printed by Qt.

```sh
./build/rloverlay --list-monitors
python tools/benchmark.py --simulate-hz 120 --seconds 15 --rounds 3
```

Switch back to Rocket League within ten seconds and keep it focused for about five and a half minutes. The runner probes capture, shuffles five cases and rotates the starting case each round. It leaves the overlay closed during baseline. The simulated listener measures JSON decoding without a socket. Both dynamic cases use the same generated six-player workload. No game inputs, launches or replay controls are automated.

For live testing, enable the Stats API as above. Keep a match with changing stats active throughout. The default three rounds of 60-second trials take roughly 17 minutes. Shorten trials as needed. A replay ending, disconnect or inactive scoreboard can invalidate a run.

```sh
python tools/benchmark.py --rounds 3 --seconds 60
```

- Pass `--ini PATH` for an optional read-only check of PacketSendRate and WebPort. Live mode also probes actual UpdateState traffic. Simulated mode does not touch live history. Live trials use your usual profile.
- Linux uses a separate XCB Present observer for X11 and XWayland game windows. The HUD itself can run under Wayland. The collector finds Rocket League by WM_CLASS and follows the busiest matching window or child. Use `--xid 0x12345` to select an explicit game window. Native Wayland game windows and paths without usable Present events need an independent frame-time source. The observer groups completions sharing the same positive server timestamp and counts extras as `shared_ust`. It preserves long gaps, reports skipped pixmaps separately, and rejects missing or backward timestamps. These intervals measure distinct completion times and cannot recover individual game render times within a group.
- Windows requires the [PresentMon console application](https://github.com/GameTechDev/PresentMon/blob/main/README-ConsoleApplication.md) on PATH or `--presentmon PATH`. It uses v1 MsBetweenPresents for the busiest RocketLeague.exe swap chain. Windows present-call intervals and Linux X server completion intervals measure different stages. Neither measures physical scanout or input-to-photon latency.
- Inspect `build/bench-*/report.txt`, raw CSVs, settings.json, results.json and per-trial logs. Each trial includes an extra two seconds of overlay lifetime to keep capture inside the active period. Overlay metrics include this margin. They omit warm-up, keep up to 131072 samples per timing series, and report a truncation flag. Dispatch includes profile processing and plugin delivery. It excludes deferred painting and compositor work. Hyprland monitor state is sampled once before capture when available.
- Inspect p99, p99.9, worst frames, skipped presentations and the fractions over 1.5 and 2 refresh intervals. The lower threshold includes near-double intervals that can fall just below the strict 2× cutoff. These are long gaps in the observed timing stream, not counts of dropped game frames. Compare the per-round p99 deltas and baseline variability. A recurring regression with static surfaces suggests a composition cost. Check VRR and direct scanout before blaming plugin code. A regression only with animations warrants checking redraws. Keep the same monitor, FPS cap, camera, settings and background load. Repeat the series for each VRR setting. A clean run cannot guarantee no future stutter.

To reprint a completed benchmark with the current report format, use `python tools/benchmark.py --report build/bench-YYYYMMDD-HHMMSS`. Keep the original CSV files for older in-game runs. This command reads the saved results without launching the overlay or writing to the capture directory.

The overlay table shows medians of per-trial measurements. Peak dispatch is the slowest measured event across all rounds. Paints per second count repaints across all widgets. The display comparison lists each field that changed, so a change in the reported reasons for blocking direct scanout can be distinguished from a change in the actual scanout target.

For an offline overlay-only check with no desktop or game, run

```sh
python tools/benchmark.py --offscreen --rounds 1 --seconds 5 --warmup 1
```

For a single instrumented run, add `--warmup 2000 --duration 62000 --diagnostics build/stress.json` to the overlay command. `--simulate-hz 120` works with live and listener modes. Times in these three flags are milliseconds. Screen-aware layout and the customize mode are tracked in [ROADMAP.md](ROADMAP.md).

## Manual frame-time experiment

Use the same replay segment, game settings, warm-up, display refresh, FPS cap and VRR state. Capture actual **game** frame intervals with a consistent external measurement setup. Keep measurement overlays off. Repeat each case at least three times in varying order, then repeat with VRR toggled.

| Case | Command after starting the game |
| --- | --- |
| Baseline | No overlay process |
| Decode only | `./build/rloverlay --mode listener --duration 90000` |
| Static surface, no network | `./build/rloverlay --mode static --duration 90000` |
| Live updates | `./build/rloverlay --no-motion --duration 90000` |
| Live with fades | `./build/rloverlay --duration 90000` |

Confirm the listener and live cases report packets. The static case paints sample data once, subject to OS expose events. Paint counters are Qt widget events, not game frames. Compare the baseline to static first to isolate composition costs. Compare live with and without fades to isolate animation cost.

Export one frame per CSV row, with a header identifying the frame interval in milliseconds. Use the first file as baseline.

```sh
python tools/frametimes.py --hz 240 --column frametime baseline.csv listener.csv static.csv live.csv fades.csv
```

The report shows nearest-rank tail percentiles, p99 change and the fraction exceeding two refresh intervals. Compare repeated runs against baseline variation. These numbers cannot establish input latency or guarantee stutter-free play.

## Select your player

Launch `./build/rloverlay --console`, enter a private match with bots and run `player.list`. Check the displayed name and account, then type `player.select 1` if the first row is yours. The number refers to that listing even if roster order changes. Selection requires the ID to still be present. Run `player.status` to check the match, `player.opponents` for previous meetings, or `player.clear` to unselect. You can also select yourself from a normal roster.

Live mode stores the full Platform|Uid|Splitscreen ID and encounter keys in profile.sqlite in Qt's AppDataLocation (normally ~/.local/share/rloverlay on Linux). Clearing selection retains encounter history. History is scoped to the selected account and counts unique MatchGuids with each opposing account, excluding the current match. It counts observed participation, including private matches, even if the match was never finished. Replay ticks, teammates, missing IDs and known bot placeholders such as Unknown|0|0 are excluded. No saved RLToolkit data is imported. Demo and replay use a separate in-memory database. Try `./build/rloverlay --mode demo --player-id 'Steam|123|0' --console`.

## Lua subscriptions

Use `rl.on(name, callback)` at plugin startup. Event names are case sensitive. Return a table of label changes or nothing. Callbacks run in registration order. Reload sends the current `StateUpdated` snapshot once, with no historical goals or encounters. Use `fadeMs: 0` for a steady clock.

Try `events.list`, `events.watch GoalScored` and `events.stop` in the console. Watching prints one event type with its JSON fields while the console is visible. Watch `StateUpdated` in demo mode for a quick test.

```lua
rl.on("GoalScored", function(event)
    if event.scorer and event.scorer.isMe then
        return {title = "YOUR GOAL"}
    end
end)

rl.on("OpponentEncountered", function(event)
    local p = event.player
    if p.previousMatches > 0 then
        return {title = (p.name or "Opponent") .. " ×" .. p.previousMatches}
    end
end)
```

### Reading match and player data

- `rl.match()` always returns a table with `phase`. Before a snapshot arrives, other fields can be nil. Snapshot fields include `matchId`, `seconds`, `isOvertime`, `isReplay` and `score.blue` / `score.orange`.
- `rl.players()`, `rl.teammates()` and `rl.opponents()` return one-based lists. Team filters require a selected player in the roster. `rl.me()` returns that player or nil. `rl.player_id()` returns the selected account ID even outside a match.
- Player fields include `id`, `name`, `team` (0 blue, 1 orange), `isMe`, `isTeammate`, `isOpponent`, `isBot`, `previousMatches`, `score`, `goals`, `shots`, `assists`, `saves`, `touches`, `demos` and `boost`. Unknown fields are nil. Identity uses the full account ID or a unique roster match using the available name, team and shortcut. Ambiguous names stay unresolved. Previous meetings are available for identified opponents only. The optional `isBot` field passes through `bBot` when present. The current official player field list does not guarantee it.

### Match phases

Use `rl.match().phase` for the current phase or subscribe to transitions.

```lua
rl.on("MatchPhaseChanged", function(event)
    return {title = event.phase == "replay" and "REPLAY" or ""}
end)
```

RLOverlay derives the phase from [Stats API lifecycle packets and snapshots](https://www.rocketleague.com/developer/stats-api). It sends a transition only when the phase changes. The new value is available before callbacks run.

| Phase | Evidence |
| --- | --- |
| `none` | No tracked match, match destroyed or socket disconnected |
| `lobby` | MatchCreated |
| `countdown` | MatchInitialized or CountdownBegin |
| `live` | RoundStarted. Overtime uses the separate `isOvertime` flag |
| `paused` | MatchPaused. MatchUnpaused restores the prior phase |
| `replay` | GoalReplayStart, ReplayCreated or Game.bReplay |
| `ended` | MatchEnded or Game.bHasWinner |
| `podium` | PodiumStart |
| `unknown` | A snapshot without a known phase, or a replay that ended before the next phase was announced |

A snapshot alone cannot reliably distinguish a live round from a countdown. `unknown` is expected when connecting mid-match. `none` does not prove that a particular menu is open. To use the actual wire fields, see [raw packets](#raw-packets).

### Widget visibility

Register one optional `rl.visibleWhen` rule at startup. It receives the same fields as `rl.match()` and must return a boolean. For a replay-only widget use

```lua
rl.visibleWhen(function(match)
    return match.phase == "replay"
end)
```

For other widgets, replace the return expression with one of these conditions.

| Show the widget | Condition |
| --- | --- |
| During live overtime | `match.phase == "live" and match.isOvertime == true` |
| During a tracked match, including pauses, excluding lobby and replays | `match.phase ~= "none" and match.phase ~= "lobby" and match.phase ~= "replay"` |
| During recognized saved replay playback | `match.isSavedReplay` |

The host checks the rule on load and when the match fields change. Keep it a pure function of those fields. Use `phase` for replay transitions. The snapshot flag `isReplay` can lag those transitions. `isSavedReplay` tracks playback identified by `ReplayCreated`. A false value alone cannot confirm a goal replay if the overlay missed the start of playback.

Hidden widgets still receive events. The player's HUD and widget toggles and game focus take precedence. Customization mode previews all enabled widgets, including those hidden by their rule. Without a rule, widgets follow the usual player and focus settings. See [Shot Tracker](plugins/shots/main.lua) for an example.

### Event reference

Events carry `matchId` when known. Choose one event for each job.

- Use `GoalScored` to announce the scorer.
- Use `TeamScoreChanged` to display the updated score. The game sends goals and scores separately in either order, so adding a point yourself can double-count a goal.
- Use `StateUpdated` to display the score and clock together.
- Use `Save` for saves and `EpicSave` for epic saves. Each award produces one plugin event. Use `rl.raw.on("StatfeedEvent", ...)` to see every original award.

| Event | Fields and timing |
| --- | --- |
| Connected, Disconnected | Live connection status changes |
| IdentityChanged | `id` is empty when cleared |
| HistoryReset | `id` identifies the account whose encounter history was cleared. Opponent counts are already refreshed. |
| StateUpdated, ClockUpdated | Match snapshot on every update, or just `seconds` and `isOvertime` on clock packets |
| MatchCreated, MatchDestroyed, MatchPaused, MatchResumed, PodiumStarted | Game lifecycle notifications |
| MatchStarted | First initialization or round start for a match |
| MatchPhaseChanged | `previousPhase` and `phase` from the transition above |
| MatchAbandoned | MatchDestroyed after an observed start without MatchEnded, a winner flag or podium. A disconnect alone never triggers it. This means the result is unknown and says nothing about intent or a loss |
| CountdownStarted, RoundStarted | Each kickoff |
| OvertimeStarted | First observed live overtime snapshot per match |
| MatchEnded | `winner` and last observed live `score`. `won` is true for a win, false for a loss and nil when the local team or winner is unknown |
| TeamScoreChanged, ScoreEqualized, LeadChanged | `previousScore` and `score`. Taking a lead includes `team`. Initial snapshots establish a baseline |
| PlayerJoined, PlayerLeft | `player` from the roster packet, enriched where possible |
| OpponentEncountered | `player` once per identified opponent per match, including first meetings. Changing identity restarts detection |
| PlayerStatsChanged | `player` and `delta` with only changed score, goals, assists, shots, saves, touches or demos |
| PlayerRespawned | `player` when the observed demolition flag changes from true to false |
| BoostPickedUp | `player`, `amount`, `type` from the pickup packet |
| BoostConsumed, BoostDepleted, BoostFull | `player` on a visible boost decrease, reaching zero or reaching 100. Consumption reports the observed net decrease as `amount` |
| PossessionChanged | `previousTeam` and `team` when the last touch changes sides |
| BallHit, FirstTouch | `players`, `speed`, `previousSpeed`. First touch fires once after each round start |
| CrossbarHit | `speed`, `lastTouch` |
| GoalScored | `scorer`, `assister`, `lastTouch`, `speed`, `roundSeconds` and the latest `isOvertime` when available |
| FirstGoal | Same payload as GoalScored, once after observing the initial countdown or a round start at 0–0. Skipped if the opening goal cannot be established |
| StatAwarded | `stat`, `player`, optional `other` for awards without a dedicated event |
| Shot, Save, EpicSave, Assist, Center, Clear, BicycleHit, FlipReset, HatTrick | Same fields as StatAwarded when Rocket League sends that exact award name |
| AerialGoal, BackwardsGoal, BicycleGoal, LongGoal, TurtleGoal, OvertimeGoal, PoolShot, HoopsSwishGoal, OwnGoal | `player`, `stat` and optional `other` from the exact statfeed award. Availability depends on the game and mode |
| MVP, Playmaker, Savior, HighFive, LowFive | `stat`, `player`, optional `other` for the matching statfeed name |
| PlayerDemolished | `attacker`, `victim` on a Demolish award |
| GoalReplayStarted, GoalReplayWillEnd, GoalReplayEnded | Goal replay notifications |
| ReplayCreated | `fileName`, `date` when a Match History replay loads. This does not report a file save |

Speeds retain the game's original units. Snapshot comparisons require consecutive visible values. Replay and disconnect boundaries reset player comparisons. Some values such as boost and demolition state may only be visible to spectators. A net boost decrease is an estimate of usage between samples.

### Award names and verification

The [official StatfeedEvent reference](https://www.rocketleague.com/developer/stats-api) gives examples such as `Demolish` and `Save`. It does not enumerate all possible awards. RLOverlay matches the exact `EventName`, independent of the localized `Type`. Names including `MVP`, `Playmaker`, `Savior`, `HighFive` and `LowFive` are supported when reported. They were present in RLToolkit's registry and still need confirmation in live matches. Watch `StatAwarded` to discover other names. Awards can arrive after MatchEnded.

`MatchPhaseChanged`, `FirstGoal` and `MatchAbandoned` are local interpretations. They have no corresponding raw packet. Observation gaps can cause missed milestones. The game can omit MatchGuid outside online and LAN play. The decoder also accepts lowercase envelope keys, stringified data and `ReplayWillEnd` as compatibility inputs.

### Goal awards

Use `GoalScored` to count goals. A single goal can earn several separate awards, and awards can arrive in either order relative to the goal. Each callback fires when its packet arrives. For example, to celebrate your own aerials, use this handler in a widget with a `title` label.

```lua
rl.on("AerialGoal", function(event)
    if event.player.isMe then return {title = "AERIAL GOAL!"} end
end)
```

### Example plugin

The [session widget](plugins/session/main.lua) uses `MatchEnded` to record each known match result once per selected account. See [the widget guide](#try-all-five-widgets) for activation and reset commands.

```lua
rl.on("MatchEnded", function(event)
    if event.won == nil then return end
    return {title = event.won and "VICTORY" or "DEFEAT"}
end)
```

### Migrating prototype plugins

- Replace `MatchWon` and `MatchLost` handlers with `MatchEnded` and check `event.won`. The session widget replaces `rl.session()`, `SessionUpdated`, `WinStreakChanged` and `LossStreakChanged`.
- `StatAwarded` is the fallback for awards without a dedicated name. Use the original statfeed for a complete stream.
- `PlayerDemolished` supplies the attacker and victim for custom streak rules. `DemoChain` has been removed. `OwnGoal` only fires for an explicit game award. A defender's last touch alone cannot distinguish an own goal from a deflection.
- Goal modifiers and nested links between touches, shots, saves, assists and goals are no longer inferred from arrival times. Subscribe to the individual events you need.

### Raw packets

Use `rl.raw.on("UpdateState", function(data) ... end)` for original packet fields and `rl.raw.state()` for the latest raw snapshot. The [official Stats API](https://www.rocketleague.com/developer/stats-api) describes the fields. Both object and stringified JSON Data envelopes work. Raw handlers run first and receive replay packets too.

- UpdateState, BallHit, BoostPickup, ClockUpdatedSeconds, CountdownBegin, CrossbarHit
- GoalReplayEnd, GoalReplayStart, GoalReplayWillEnd, GoalScored
- MatchCreated, MatchDestroyed, MatchEnded, MatchInitialized, MatchPaused, MatchUnpaused
- PlayerJoined, PlayerLeft, PodiumStart, ReplayCreated, RoundStarted, StatfeedEvent

### Commands

Only enable commands for a reviewed plugin with `--allow-commands directory-name` in live mode. Repeat for additional plugins. Call `local queued, reason = rl.command("SetHUDVisibility", {bVisible=false})` inside a handler. Success means queued on the socket. Rocket League controls whether a command applies in the current context.

| Command | Lua fields |
| --- | --- |
| ChangePOV | Focus ("Ball" or numeric string) and/or Perspective |
| LoadReplay | FileName or Path |
| SeekReplay | Frame or TimeSeconds |
| SetGameSpeed | Speed (nonnegative) |
| SetHUDVisibility | bVisible (boolean) |
| SetMatchPaused | bPaused (boolean) |

Use ChangePOV in spectator/replay contexts and SeekReplay and SetGameSpeed in replays. FileName takes precedence over Path when nonempty. Frame takes precedence over TimeSeconds. See the [official command reference](https://www.rocketleague.com/developer/stats-api) for perspective names and restrictions.
