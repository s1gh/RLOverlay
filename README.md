# RLOverlay feasibility prototype

A standalone C++23 HUD for Rocket League's [Stats API](https://www.rocketleague.com/developer/stats-api). The process reads local WebSocket messages and creates small transparent Qt 6 windows. It does not inject code or inspect game memory. Outbound commands require explicit per-plugin opt-in.

![Offscreen rendering of all six widgets with sample data](preview.png)

This build uses Qt Widgets, Qt stylesheets and Lua 5.4. It measures the feasibility of separate native windows. It does not implement RmlUi, browser CSS, custom keyframes, DirectComposition or a production sandbox.

## Build and try

Use CMake 3.22+, Ninja, a C++23 compiler, Qt 6.5+ Widgets, SVG, WebSockets, SQL and the QSQLITE driver, Lua 5.4 development files, and Qt Test and Python 3 for tests. Linux also needs LayerShellQt and its Wayland shell integration, XCB, xcb-present, xcb-keysyms, wayland-client, wayland-scanner, libxkbcommon and libportal with GlobalShortcuts support (tested build with 0.11). Install the optional Qt 6 KWayland development package before configuring CMake for KDE Plasma focus support. Tests also use wayland-server. On Windows point CMake at Qt and Lua through your toolchain or CMAKE_PREFIX_PATH. The Windows x64 Release build has been tested in standalone preview mode. In-game validation is pending.

### Windows with Visual Studio 2022

Install Desktop development with C++, C++ CMake tools for Windows, vcpkg, Git and Python 3. From PowerShell in the repository root, run

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\build.ps1
```

The script uses the bundled CMake and vcpkg to install Qt and Lua, build x64 Release in `build-msvc`, run CTest and launch a standalone preview. The first run needs internet access and may spend a while compiling Qt. Enter `quit` in the overlay console before rebuilding. Append `-NoPreview` to stop after tests or `-Jobs 2` to limit the project build to two parallel jobs.

The x64 vcpkg build deploys Qt plugins and SQLite next to the executable. To start another preview without rebuilding, run this from the repository root so RLOverlay can find its Lua plugins.

```powershell
.\build-msvc\Release\rloverlay.exe --mode demo --preview --console
```

No `QT_PLUGIN_PATH` setting is needed. Keep the DLLs and Qt plugin directories next to the executable.

### Windows with MSYS2 UCRT64

Install [MSYS2](https://www.msys2.org/), open **MSYS2 UCRT64** and run `pacman -Syu`. If prompted to close the terminal, reopen UCRT64 and repeat the update. Install the build tools and libraries in that shell.

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,cmake,ninja,python,qt6-base,qt6-svg,qt6-websockets,lua54}
```

Change to the repository root (for example, `cd /c/Users/yourname/Desktop/RLOverlay`). Stay in UCRT64 so Windows can find the Qt and Lua DLLs. Use a fresh build directory when switching compilers.

```sh
export PYTHONUTF8=1
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_CHAT_PROBE=ON
cmake --build build --parallel 2
ctest --test-dir build --output-on-failure
./build/rloverlay.exe --mode demo --preview --console
```

The preview runs without Rocket League. Run from the repository root so the overlay finds its plugins. After quitting the preview, run `./build/chat_tests.exe --input` separately to test native input in a dedicated test window. For live play, use borderless mode, run `./build/rloverlay.exe --console` and focus Rocket League.

### Linux

Run from this directory so the default plugin path resolves correctly.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
cmake --build build
ctest --test-dir build --output-on-failure
./build/rloverlay --mode demo --console
```

For native Wayland use `QT_QPA_PLATFORM=wayland ./build/rloverlay --mode demo`. Wayland requires layer shell plus a supported focus source. GNOME Wayland is unsupported. On X11 use a compositing window manager. Surface stacking, focus return, click-through and VRR need verification on each desktop.

### First launch on Linux

Run `./build/rloverlay` without arguments. With no selected account or previous setup, the connection window opens before the game needs focus. You can reopen it with `./build/rloverlay --setup` or use **Settings → Game setup** during live play.

1. Choose your installation. RLOverlay checks Steam libraries, Heroic/Legendary and common Lutris configurations, including Flatpak locations. Wine and Proton prefix copies appear separately. Start with the game installation. Only the selected file is edited.
2. To override detection, enter a game directory, a `TAGame/Config` directory, or the exact path to `TAStatsAPI.ini` or `DefaultStatsAPI.ini`. The standalone window also has **Browse**.
3. Enter the WebSocket port (default 49124). **Save overlay only** remembers the path and port without touching the game. You can clear the path to save just the port. In live settings a port change reconnects immediately. The next launch uses the saved port unless you specify `--port`.
4. If needed, **Apply to game** also updates the selected INI file. It preserves a positive packet rate, enables 60 Hz when disabled and leaves TCP settings alone. The ports must differ. Restart Rocket League if it was running.
5. Choose **Continue to overlay**. With no selected account, the Player page opens when Rocket League gains focus. Enter Free Play and follow the prompt to select your account.

Path and port preferences are stored in `game.json` alongside `layouts.json`. Before editing, RLOverlay copies the original file to the same location with `.rloverlay.bak` appended. **Restore backup** requires confirmation, restores the original file and removes that backup on success. It keeps the overlay port. Restart the game after restoring. If the game file has diverged from the expected edits, compare it with the backup manually before making further changes.

### Game focus

By default, the HUD stays hidden until Rocket League has focus, including in demo mode. Developer mode runs standalone. The console, settings and editor can take keyboard focus while you use them. Switching away on the game monitor hides the HUD and Settings and suspends the editor. The console follows the HUD when switching away and returns with your unfinished command. Returning automatically resumes an interrupted edit with your unsaved changes intact. Otherwise, it restores your HUD visibility preference. Reloading plugins, changing display geometry or exiting clears the suspended draft. Stats and plugin state keep updating in the background.

On Windows, the HUD, console, Settings and layout editor stay visible when you focus an app on another monitor while Rocket League remains visible on the overlay's monitor. The other app gets the keyboard, including the overlay shortcuts. Click the panel or the game to resume using those shortcuts. Minimizing the game or focusing another app on the game monitor hides the overlay.

On Hyprland with multiple monitors, the same panels stay visible when you move to another monitor, provided Rocket League is still the last focused window on its visible workspace. The console and Settings release the keyboard without closing. The editor keeps showing your unsaved changes. Overlay shortcuts stay inactive until you return. Other desktops continue to use foreground window focus.

On Lua-based Hyprland, RLOverlay installs a session-only layer rule with `no_anim = true` for the exact `rloverlay` namespace. The HUD appears and disappears without compositor fades. The overlay controls widget effects and the console slide independently. The rule is reused between launches, including benchmark runs, and does not edit your configuration files.

The launch flags `--console`, `--settings` and `--edit` wait for the first game focus. Shortcut actions are ignored outside the game. On Wayland the desktop may still reserve those key combinations. In Rocket League’s main menu, clicks outside the console or Settings go to the game. In live play on Windows and Wayland, the console and Settings share a window that covers the game display while either panel is open. It absorbs outside clicks during Free Play and matches. Close the panel to resume game input. X11 uses panel-sized windows throughout. On Wayland the surface requests keyboard focus briefly on opening and returns to on-demand input on pointer entry and activation, focus loss or after 250 ms. Standalone previews and developer mode use panel-sized windows so the surrounding desktop remains accessible. The layout editor uses on-demand focus throughout. For standalone development use `./build/rloverlay --mode demo --preview --console`. This explicitly keeps the overlay available outside the game.

| Desktop | Focus source | HUD when the game loses focus |
| --- | --- | --- |
| Windows | Foreground executable and monitor | Keep visible across monitors, otherwise hide with [DWM transitions disabled](https://learn.microsoft.com/windows/win32/api/dwmapi/ne-dwmapi-dwmwindowattribute) |
| Native X11 | Window manager’s active window and WM_CLASS | Clear the contents of the click-through surface |
| Hyprland | [Compositor events](https://wiki.hypr.land/ipc/) | Hide the window with the layer rule, or clear it if the rule is unavailable |
| KDE Plasma Wayland | KWayland Plasma window management, when available | Clear the contents of the click-through surface |
| Other layer-shell Wayland desktops | [wlr foreign toplevel management](https://wayland.app/protocols/wlr-foreign-toplevel-management-unstable-v1), when available | Clear the contents of the click-through surface |

On Windows, automatic panel opening waits until the focused game's client area fills its monitor. This skips both the splash and the smaller window that appears during startup. In windowed mode, use your shortcuts to open panels manually. Both work even when the Stats API is disabled.

Windows keeps outside clicks available to the game while disconnected from the Stats API. Wayland menu click-through requires a live Stats API connection. The overlay infers the menu while waiting for game data after connection or match teardown. If your compositor loses cursor control in menus, start with `./build/rloverlay --no-menu-click-through` to keep full pointer capture there too.

Without focus information the UI stays hidden. On desktops that clear the HUD, already visible widget windows stay mapped with transparent contents to avoid compositor animations when switching away and back. Interactive windows release input when the game loses focus. If Settings was open, it returns to the same page when the game regains focus. Pending confirmations are canceled. The desktop may still animate their removal.

To verify focus behavior, open the console during training, then type in an app on a second monitor. On Windows and Hyprland, the console should remain visible on the game monitor. Switching to another app on the game monitor should hide the entire overlay until you return. Press Escape and switch away and back again. The console should stay closed.

### Monitor selection

By default the HUD follows the Rocket League window. Moving the mouse to another display does not move the HUD. Moving the game loads the destination monitor’s layout, refits the console and updates `rl.display()`. If you move the game while editing, each screen keeps its own unsaved draft for the session. Run `status` in the console to see the selected monitor and whether it is pinned.

- Windows uses the [monitor containing the largest part of the game window](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-monitorfromwindow). Native X11 and KDE Plasma use the window’s overlap with each display.
- Hyprland reports the game window’s monitor directly. Other wlroots compositors can report multiple outputs for a window. RLOverlay stays on its current output until the game leaves it. This requires [Qt 6.7 or newer](https://doc.qt.io/qt-6/qnativeinterface-qwaylandscreen.html) on the wlroots backend.
- When display information is unavailable, RLOverlay keeps the current display, initially the primary. Standalone `--preview` mode skips game detection.

Use `./build/rloverlay --list-monitors` to list outputs and `./build/rloverlay --monitor DP-2` to pin the overlay. If that display is unplugged, the overlay temporarily uses an available screen and returns when the named display reconnects.

### Controls

| Action | Default shortcut | Linux signal fallback |
| --- | --- | --- |
| Toggle console | F2 | `pkill -USR1 -x rloverlay` |
| Toggle HUD | F3 | `pkill -USR2 -x rloverlay` |
| Customize or save | F4 | `pkill -RTMIN -x rloverlay` |

The defaults use function keys because Rocket League uses Shift and Ctrl for replay controls. Existing saved bindings take precedence. Run `bind` in the console to list the configured shortcuts. Changes take effect immediately and persist in `shortcuts.json` beside `layouts.json`. For example, use any of these commands individually.

```text
bind console F2
bind console Grave
bind console |
bind overlay Ctrl+Alt+O
bind edit off
bind reset
```

Use F1–F24, Grave or the vertical bar alone or with modifiers. On a standard Norwegian keyboard the key left of 1 is `|`. The aliases `Bar` and `Pipe` work too. The saved binding appears as `Bar`. For letters and digits, include Ctrl, Alt or Super so normal typing and gameplay remain available. Shift can be added to any combination. Grave refers to the backtick key and depends on keyboard layout. Use `off` to disable an action and `bind reset` to restore all defaults. Invalid combinations and duplicate assignments leave your settings unchanged. The desktop may reserve a requested shortcut. Check `status` for registration errors. If the console key is unavailable, launch with `--console` and run `bind reset`.

In normal play, shortcuts are registered only while the game or overlay has focus. Switching to another app releases them, even if the HUD remains visible on a different monitor. Standalone developer and preview modes bypass game focus. Use `--no-shortcuts` in those modes to leave desktop shortcuts free. Native Wayland on Lua-based Hyprland uses the [global shortcuts protocol](https://wiki.hypr.land/configuring/core/binds/globals/) and `hyprctl eval` to add temporary bindings. It checks existing key combinations first, leaves conflicts alone, and removes its own binding handles on normal shutdown, including Ctrl+C. No dotfiles are changed. While tracking game focus, RLOverlay rechecks conflicts and restores its temporary bindings after a Hyprland configuration reload. Standalone previews skip the focus watcher, so restart a preview after reloading Hyprland. After a forced kill, restarting and quitting normally clears leftover handles.

Other Wayland sessions request the shortcuts through the desktop GlobalShortcuts portal. The session closes on focus loss. The desktop can prompt again on return, change, or decline the proposed keys. Check the startup output or console `status` for registration results. Hyprland should report `3/3 confirmed` when all defaults are available. Use `--no-shortcuts` to opt out. The benchmark runner disables registration during trials. If the desktop does not support automatic assignment, the signal commands above still work and affect all running instances.

The console requests focus while open. Escape closes it. Up and Down recall commands. Try `status`, `plugin.list`, `plugin.reload`, `overlay.toggle`, `clear`, `help` and `quit`. Start with `--console` if a shortcut is unavailable. For a first test use training and check focus before playing online.

### Settings

Open the console with F2 and click **Settings** or enter `settings`. Press Ctrl+Tab or Ctrl+Shift+Tab to switch pages. Escape closes an open picker, cancels a confirmation or closes the panel. Switching away from the game also cancels pending confirmations. To try it without Rocket League, run the following command.

```sh
./build/rloverlay --mode demo --preview --settings
```

- **Plugins** shows the selected widget with sample data, even when disabled. Click **Replay animation** with Balanced or Quality selected. Enable Session Tracker to try the recent results slider, summary dropdown and wins color picker. Restoring defaults keeps your results.
  - Select a widget and open **Visibility** to choose when it appears. All six bundled widgets default to **Matches** and **Goal replays** only. Turn on **After the match** for Session Tracker to keep it on the final scoreboard, or **Free Play** for Velocity to see ball speeds in practice. **While spectating** extends your chosen match views to spectators and players waiting to join a team. A disabled widget keeps your choices for the next time you enable it.
  - Changes apply immediately across monitors and presets. Edited rows show the original value. **Reset visibility** restores just that widget's visibility. **Restore defaults** on Overview resets its other settings too. Both keep stored results. Test mode keeps its own preferences.
  - A widget hidden in the HUD editor stays hidden. Plugins can also require data before drawing, such as a score and clock for Scoreboard. Chat has no HUD widget.
- **HUD layout** shows presets for the game monitor. Each thumbnail maps the enabled widgets that you have left visible. The selected name follows the game between monitors for this run. Each monitor saves its own positions, sizes and visibility. If that name is missing on another monitor, widgets use their original positions until you save. Use `--layout NAME` to start with a saved preset.
  - **Copy from another monitor** appears when another monitor has saved presets. Copying keeps relative positions, widget scales and visibility. The copy is independent. Replacing a local preset requires confirmation.
  - **Delete** removes a custom preset from the displayed monitor after confirmation. Deleting the active preset switches to `default`. The default preset is protected. Animation profiles apply across all monitors and presets.
- **Shortcuts** accepts the same keys as `bind`. Click **Record** and press a combination, or type it directly. Escape cancels recording and Delete enters `off`. Press Enter or click **Apply** to save. A key reserved by the desktop may need to be typed manually.
- **Player** shows the Stats API connection and updates the roster automatically. The first time you open Settings in live mode without a selected account, this page opens first. See [Select your account](#select-your-account).
- **Saved data** separates the selected player’s records from plugin storage across all accounts. Enabled plugins can offer individual resets, such as clearing your best demolition combo.

Demo mode uses test plugin preferences and storage and a temporary player profile. **Layouts, animation profiles and shortcuts are shared with live play.** Use `--layout-file` in a separate directory to isolate those files too. Developer mode has its own single-widget console workflow.

### Developer console

Open with F2 or launch `./build/rloverlay --mode demo --console`. The panel is centered at the top of the selected display. Its default width is 65% (620–1800 logical pixels, limited to the display) and its default height is 45%. Drag the bottom grip to resize. Full width bypasses the centered width cap. The console slides down in 180 ms and closes in 130 ms, even with Competitive selected. When the HUD hides, the console hides with it. Returning to the game restores the console immediately without replaying the slide. Run `console.motion false` to turn off just the slide. Static mode and `--no-motion` disable all motion.

Select **Competitive**, **Balanced** or **Quality** in the console header to change widget motion immediately. You can also type `profile` to check the active profile or `profile quality`, `profile balanced` or `profile competitive` to change it. The selection persists across restarts and applies to all monitors and layouts.

- The shortcut row stays fixed. A single matching command or argument appears inline in muted text. Press Tab or click the suggested ending to accept it. Multiple matches appear in a compact list above the prompt. Click a row to fill the input. Tab and Shift+Tab cycle through matches and keep the highlighted row in view. Space closes the list so you can type arguments. Enter runs the command. Up and Down recall up to 100 commands from this session.
- After typing a full command, press Tab or Space to see arguments. For example, `plugin.enable` offers disabled plugins. With `plugin.set`, select a plugin, press Space, select a setting, then press Space for its values. Numeric ranges and free-form inputs show hints. For `player.select`, run `player.list` first to establish the row numbers.
- Type `help` for commands grouped by category or `help player.select` for a single command. Repeated single-line status messages and warnings share a row with a count and the latest timestamp. Commands and inspected event payloads stay separate.
- Ctrl+F searches the log. Enter and Shift+Enter navigate results. Escape closes Find first, then the console. Ctrl+L clears the log. F11 switches between centered and full width.
- The header shows the data source or connection state and active plugin count. The console shows commands, replies, connection and player status, warnings and errors. It keeps the last 100 lines of output and a separate history of 100 commands. While closed, it queues only the latest 20 messages and formats them together when reopened.
- Gameplay events stay out of the log by default. Use `events.list` to find an event, `events.watch GoalScored` to inspect it while the console is open, and `events.stop` to stop watching. Plugin subscriptions and diagnostics run independently.

### Appearance

Open **Settings → Appearance** to choose RLOverlay, Rosé Pine or Catppuccin Mocha. The theme applies to Settings, the console and the HUD editor. Plugins keep their own artwork and team colors.

- **Console background** and **Settings background** each accept 40–100% opacity. Text stays opaque. The console slider and `console.opacity` share one setting.
- **HUD widgets** sets opacity for all widgets, including text and icons, from 10–100%. At 100% there is no additional opacity effect.
- **Restore defaults** resets just the theme and these three controls to RLOverlay, 90%, 95% and 95% respectively.

Appearance and console preferences persist in `console.ini` alongside `layouts.json`. These commands restore the console defaults.

```text
console.width 65
console.height 45
console.opacity 0.90
console.font_size 16
console.fullwidth false
console.motion true
```

Width accepts 30–100 and exits full-width mode. Height accepts 20–95 with a minimum to keep controls accessible. Opacity accepts 0.4–1 and applies to the background. Text size accepts 11–28 pixels. The console uses JetBrains Mono when installed and falls back to a system monospace font.

### Compare game modes

Run `game.info` in the overlay console for a one-time summary of the latest `UpdateState`. It shows the playlist, arena, roster and bot counts, team scores, clock and replay flags. It reports whether `MatchGuid` is present and omits its value, player names and account IDs. Missing fields stay distinct from zero, false and empty values.

**Overlay phase** is RLOverlay’s interpretation. **Start events** lists each observed start signal once, even after several kickoffs. Start RLOverlay before entering Free Play, training or a match to catch those events. “None observed” can also mean the overlay connected late. The command leaves any active `events.watch` subscription unchanged.

### Inspect and reset local data

Run `plugin.data demos` to see how many keys Demolition Derby stores, the compact JSON size and which file is in use. This works for disabled plugins too. Use `plugin.demos.stats` for the actual records.

For a reset, read the warning and type `confirm` as the next command within 30 seconds. Enter `cancel`, run another command or close the console to cancel. Confirmation is never added to command history.

| Command | Scope |
| --- | --- |
| `player.clear` | Unselect the account immediately. Keep its history and records. Use `player.list` and `player.select N` to select again. |
| `player.history.reset` | Clear the selected account’s previous encounters. Keep notes. Opponents in a running match count as new. |
| `plugin.demos.reset best` | Clear the selected account’s best combo. The active combo keeps running and can set a new record on the next hit. |
| `plugin.demos.reset total` | Clear only the lifetime count. Keep the best combo and per-opponent counts. |
| `plugin.demos.reset all` | Clear this account’s demolition records, current match counter and combo. |
| `plugin.rivals.reset notes` | Remove all notes for the selected account. Keep encounter history. |
| `plugin.session.reset` | Clear this account’s recorded session results and streaks. |
| `plugin.reset rivals` | Restore one plugin’s default settings and visibility. Keep its stored data. |
| `plugin.data.reset rivals` | Erase one plugin’s storage for **all accounts** in the current plugin directory and data file. Keep settings, enablement and layout. Enabled plugins reload. |
| `factory.reset` | Reset local data as described below and exit RLOverlay. |

**Factory reset in live mode** clears the local profile database, both plugin data files, layouts, shortcuts, console preferences and saved connection settings in the active configuration locations. It keeps installed plugin files, game INI files, backups and Rocket League accounts. Close any other RLOverlay instances first so they cannot write old data back. If a write fails, some files may already have been cleared.

**Factory reset in demo, replay, static or simulated mode** clears only test plugin data and preferences and the temporary player database. Live data and shared layouts, shortcuts and console preferences stay intact. The `--preview` flag alone changes focus handling, so check the mode in the warning.

### Customize the HUD

Run `./build/rloverlay --mode demo --preview --edit` to arrange widgets without launching the game. Demo and live mode share layout preferences. You can also run `overlay.edit` from the console or use the shortcut above.

In the editor, the controls attach to the selected widget’s edge. They tuck to the side in tight stacks and disappear while you drag or resize. Both individual resets preserve visibility and can be undone with Ctrl+Z.

During editing the overlay takes focus and shows live previews. Drag a widget to move it or drag a corner to scale it proportionally from 50% to 300%, subject to screen bounds. All bundled widgets support free resizing. To change their shape, drag a side to change one dimension or **Shift-drag a corner** to adjust both independently. A regular corner drag keeps the current proportions unless one dimension is at its minimum and the other at its maximum. The mint guides snap to screen and widget edges and centers. Hold Alt while dragging to bypass snapping.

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

**Rendering profiles** apply to preset effects and meter interpolation. Competitive shows the final state immediately, Balanced (default) targets up to 30 FPS, and Quality targets up to 60 FPS. The shared timer sleeps between effects. The profile selected with Done is global. `--profile competitive|balanced|quality` sets the initial profile for a run and `--no-motion` takes priority. Static test mode always disables motion. Use `--animation-profile quality` with the benchmark runner to measure the higher rate. Updates due to new data are independent of the animation rate.

Plugin authors can call `rl.display()` to get a fresh table containing name, logical width and height, desktop origin (x, y), scale, physicalWidth, physicalHeight and hz. Set an optional `name` in plugin.json for the editor. Set `resizeMode` in `plugin.json` to control how the widget fits its frame.

| Mode | Behavior |
| --- | --- |
| `proportional` (default) | Keeps the original aspect ratio. Older stretched layouts use the saved width to restore the correct height. |
| `responsive` | Rows and columns reflow as you drag. Fonts and fixed dimensions scale uniformly. |
| `stretch` | Scales label bounds and artwork independently on both axes. Use this for elements like simple bars. |

For a simple widget, omit `resizeMode`. To allow free resizing, set `"resizeMode": "responsive"`. No Lua resize handler is needed. Use `size` for square icons. Let tracks and backplates fill their groups by leaving their dimensions unset.

### Arrange labels without coordinates

Start with the [starter plugin](examples/starter/plugin.json). A row is the default. The title gets two shares of the available width. Each counter gets one. In portrait the same three labels share the height instead.

```json
{
  "api": 1, "width": 240, "height": 56,
  "resizeMode": "responsive",
  "layout": {
    "children": [
      {"id": "blue", "center": true},
      {"id": "title", "text": "SHOTS", "grow": 2, "center": true},
      {"id": "orange", "center": true}
    ]
  },
  "portrait": {
    "below": 1, "width": 120, "height": 144,
    "layout": {"direction": "column"}
  }
}
```

- Groups accept `direction` (`row`, `column`, or `stack`), uniform `padding`, and a `gap` between siblings. Nest groups inside `children`. A stack overlays its children in declaration order.
- Give a child a fixed `w`, `h`, or square `size`. Unspecified sizes share the remaining space along a row or column. Use `grow` for a relative weight, such as 2 for twice a sibling’s share. Fixed children stay centered when none grow. Use `{"spacer":true,"grow":4}` to reserve space without creating a label.
- Across a row or column, children fill the available space by default. Use `align` (`start`, `center`, or `end`) to position children with a fixed cross-axis size. A label’s `center` controls text inside its box.
- A string child like `"rail"` is shorthand for `{"id":"rail"}`. Lua updates the same IDs in every layout. Hidden labels keep their space. Set `"collapseWhenEmpty":true` on a text label to release its space while the text is empty. Demolition Derby uses this for the victim name. Changing one nonempty value to another or updating a meter does not trigger layout work.

The portrait layout inherits the base group and changes its direction when the widget becomes taller than it is wide. If the order changes, supply a replacement `children` array using the same leaf IDs. Define text, SVGs and styling once in the base layout. See [Shot Tracker](plugins/shots/plugin.json) for nested rows and a shared progress bar.

**Reusing groups and repeating rows**

- Give a group a name with `"group":"reading"`. In a later layout, `{"use":"reading","h":70}` reuses its children and sets the group height. [Velocity](plugins/velocity/plugin.json) moves the speed and unit together this way.
- Put `"repeat":8` on a child to create eight copies. [Déjà Vu](plugins/rivals/plugin.json) repeats one player row, so Lua can update `name1` through `name8`. Use 1–32 copies. Keep named groups outside repeated rows and avoid nested repeats.
- Add `"columns":2` to a column group to arrange its children in pairs, left to right. The child count must fill complete rows. Déjà Vu uses `{"use":"players","columns":2,"gap":2,"h":146}` in its wide layout to display the same eight slots in four rows.

**Choosing a layout**

Breakpoints use the frame’s width divided by its height. Velocity uses portrait below 0.96, compact from 0.96 up to 2.3, the base layout from 2.3 through 6.5 and a single row above 6.5. [Session Tracker](plugins/session/plugin.json) adds a wide layout above 5.5. Each variant’s width and height describe its design in logical pixels. Fonts and fixed dimensions scale with the smaller axis.

Use `#panel[compact="true"]`, `#panel[portrait="true"]` or `#panel[wide="true"]` in QSS for layout-specific styles. [Scoreboard](plugins/scoreboard/plugin.json) swaps its artwork using `compactSvg` and `portraitSvg`. A wide layout can use `wideSvg`.

For precise artwork placement, combine a layout with absolute `labels` as in [Demolition Derby](plugins/demos/plugin.json). These rectangles use `x`, `y`, `w` and `h` from the top left. Override a rectangle with `"portrait":[x,y,w,h]`, `compact` or `wide`. Use `stretch:true` for full-frame artwork or `anchorX` and `anchorY` from 0 to 1 to keep related labels together as the frame expands.

### Live data

For manual setup, before launching Rocket League, edit the active game's TAGame/Config/TAStatsAPI.ini (DefaultStatsAPI.ini if absent). Under the existing section set these values, preserving unrelated settings.

```ini
[TAGame.MatchStatsExporter_TA]
PacketSendRate=60
WebPort=49124
```

The [official configuration reference](https://www.rocketleague.com/developer/stats-api) caps PacketSendRate at 120. Zero disables the API. Start at 60 Hz for a live ball speed display. A scoreboard can use 10 Hz. Hit and goal events arrive independently of the snapshot rate. Restart the game and run `./build/rloverlay`. The app connects to loopback, retries after disconnect and accepts JSON in text or binary frames. Pass `--port N` for a different WebPort. The TCP port must be distinct. Steam and Epic installations use the same client code and must expose the port to the host. Steam gameplay has been checked on Hyprland. Heroic and Lutris still need live verification. A waiting HUD means no usable match state has arrived yet. Open **Settings → Player** or run `status` to see the observed rate of valid `UpdateState` snapshots. The rate takes about a second to appear. After 2.5 seconds without an update the readout shows the age of the last snapshot. A connected socket can be idle between matches.

### Develop a plugin

The [starter widget](examples/starter) shows both teams’ shot totals. It has three files and runs separately from the bundled plugins. From the repository root, launch the example directory.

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
| Content and placement | [plugin.json](examples/starter/plugin.json) | Change the static title or the extra space it gets with `grow`. |
| When the widget appears | [plugin.json](examples/starter/plugin.json) | Add `"goalReplay": true` inside [`visibility`](#widget-visibility) and repeat the replay commands. |
| Appearance | [style.qss](examples/starter/style.qss) | Change the color of `#blue`. |
| Live values | [main.lua](examples/starter/main.lua) | Subscribe to `TeamShotsChanged` and return only the labels that changed. |

```lua
rl.on("TeamShotsChanged", function(shots)
    return {blue = shots.blue, orange = shots.orange}
end)
```

Each key matches a label ID. Numbers such as `7.0` display as `7`. Pass a string such as `"07"` to preserve formatting. The host sends the current totals on load, so the starter needs no polling loop or custom preview data.

To start your own plugin, copy `examples/starter` to `plugins/mywidget`, change its name in `plugin.json`, and launch `./build/rloverlay --mode dev`. Enter `plugin.preview mywidget` and edit the three files. A file save reloads the active preview. If a change fails, check the console. JSON syntax errors include the line number. A message such as `wide: Unknown label scroe` points to a variant that uses the wrong ID. A message such as `TeamShotsChanged — Unknown label 'scroe'` points to the Lua callback. Correct the ID in the indicated file and save again.

#### Try a widget that changes color

In the same session with `--plugins examples`, switch to [Goal Gap](examples/goalgap). The sample starts tied. Send these snapshots one at a time to see **BLUE +2**, **TIED** and **ORANGE +1**.

```text
plugin.preview goalgap
events.emit UpdateState {"Game":{"PlaylistId":6,"Teams":[{"TeamNum":0,"Score":3},{"TeamNum":1,"Score":1}]}}
events.emit UpdateState {"Game":{"PlaylistId":6,"Teams":[{"TeamNum":0,"Score":3},{"TeamNum":1,"Score":3}]}}
events.emit UpdateState {"Game":{"PlaylistId":6,"Teams":[{"TeamNum":0,"Score":3},{"TeamNum":1,"Score":4}]}}
```

[main.lua](examples/goalgap/main.lua) returns a label's text and `state` together. [style.qss](examples/goalgap/style.qss) maps each state to colors. Try editing the orange background while Orange leads. Reloading picks up the current score, and rotating the layout requires no Lua changes.

Choose an event based on what the widget needs when enabled halfway through a match.

| What to show | Subscribe to | On load with a current snapshot |
| --- | --- | --- |
| Current score or lead | `MatchChanged` | Current score if both teams reported one |
| Team shot totals | `TeamShotsChanged` | Current totals |
| A change in score | `TeamScoreChanged` | Waits for a change |
| A scorer announcement | `GoalScored` | Waits for the next goal |

See the [event reference](#event-reference) for payload fields. Each `UpdateState` replaces the entire snapshot. If the score is missing, Goal Gap shows a dash until both scores arrive.

#### Preview the bundled widgets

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

### Try all six widgets

Scoreboard (`scoreboard`) and Shot Tracker (`shots`) start enabled. Scoreboard appears when the match clock and both scores arrive. During goal replays, Shot Tracker keeps the last live shot totals for blue and orange, and Déjà Vu keeps the last live roster until play resumes.

By default all six widgets hide when the match ends. Session Tracker still records results while hidden. To preview the optional widgets with simulated data, run the following from the project directory.

```sh
./build/rloverlay --mode demo --preview --console --player-id 'Steam|123|0'
```

Enter these commands in the overlay console, then press Escape.

```text
plugin.enable demos
plugin.enable rivals
plugin.enable session
plugin.enable velocity
```

**Velocity** shows current ball speed, the highest live speed observed (PEAK) and the fastest goal by either team (GOAL). PEAK includes pinches and bounces, even when the ball speeds up after contact. It runs without a selected player. Use `plugin.set velocity units mph` for miles per hour or `plugin.set velocity units km/h` to switch back. The meter fills at 216 km/h. The live number stays steady between rounded changes, and new records animate in Balanced and Quality. During goal replays, the speed follows playback while PEAK and GOAL keep their live records. Enable Free Play, Custom Training or Saved replays separately in **Settings → Plugins → Velocity → Visibility**. When Rocket League supplies a `MatchGuid`, Velocity restores PEAK and GOAL after a reconnect, plugin reload or overlay restart in the same match. A new match or saved replay starts fresh.

Velocity reads `Game.Ball.Speed` from `UpdateState` for both the live reading and PEAK, and the speed at the goal line from `GoalScored`. The [Stats API reference](https://www.rocketleague.com/developer/stats-api) labels these fields as Unreal units per second. Based on live gameplay, Velocity reads them as km/h and converts only when you select mph. The host passes the packet values through unchanged. A missing reading appears as a dash. To test without a game, launch `./build/rloverlay --mode dev` and run these commands one at a time.

```text
plugin.preview velocity
events.emit UpdateState {"MatchGuid":"speed-test","Game":{"Ball":{"Speed":112}}}
events.emit UpdateState {"MatchGuid":"speed-test","Game":{"Ball":{"Speed":90}}}
events.emit GoalScored {"GoalSpeed":90}
```

With km/h selected, the final values should be 90, 112 and 90. Switch to mph and expect 56, 70 and 56.

**Demolition Derby** counts your own demolitions. Each one restores a 20-second combo window. The meter follows changes in the reported game clock during live play or when the phase is unknown, including the count up in overtime. Pauses, countdowns and goal replays freeze the meter at its displayed level. It resumes when the game clock advances. Balanced and Quality smooth the meter between clock updates. Competitive shows the reported steps. The last sliver stays visible until the clock reaches 20 seconds of play. The meter then empties and the tier returns to READY on the same tick.

Every demolition from ×1 to ×20 has a distinct title. Lightning appears at ×14, hazard stripes at ×16 and a gold blast marks ×20 WAR CRIME. Higher counts keep the final design. Competitive keeps all the artwork and skips the shockwave. Long names and notes end in an ellipsis when space runs out. Use `plugin.rivals.list` or `plugin.demos.stats` for full names of identified current opponents.

In demo mode, enabling or reloading Demolition Derby starts a fresh sequence of 20 hits, three seconds apart. With Alex selected (`Steam|123|0`), ×20 appears after 58 seconds. Run `plugin.reload demos` to try again. The sequence repeats every 100 seconds when the full streak and expiry fit in the match. If you start a sequence with fewer than 78 seconds left, the simulator starts a new match.

The HUD shows the match count, last victim, best combo and current tier. When the selected account and `MatchGuid` match the saved records, Demolition Derby restores the count and victim. Only the time left on the game clock for the combo carries over. Neither plugin can recover events missed while RLOverlay was closed. Use `plugin.demos.stats` for lifetime totals and counts against identified rivals in the current lobby. Lifetime records are stored per selected account.

**Session Tracker** shows wins, losses, win rate and the current streak. It appears in matches and keeps your session results between games. The trophy marks your longest winning streak this session. Read the last eight results from left to right, with the newest on the right. The shield gains wings at three consecutive wins, lightning at five, flames at seven and a crown at ten. Competitive mode keeps the artwork and disables motion.

Run `plugin.session.preview WLWWWWW` to see a five-win streak or `plugin.session.preview WWWWWWWWWW` for the crown. The preview accepts up to 64 wins (W) and losses (L) in play order. It leaves your saved results untouched. Use `plugin.session.preview off` to return to your record. The next recorded match also ends the preview.

Only completed matches with a known result and match ID count. By default, each account starts fresh when RLOverlay launches. Results survive match changes, reconnects and plugin reloads. Enable **Keep results after restart** in Settings → Plugins → Session Tracker or run `plugin.set session keepResults true` to continue the current session across launches. Turning it off keeps the current results until you close RLOverlay. Use `plugin.session.reset` to start fresh immediately for the selected account.

Demo and live enablement are separate. In live play select your account with `player.list` and `player.select N` if needed, then enable the widgets you want.

### Déjà Vu

The optional [Déjà Vu widget](plugins/rivals) groups up to eight players by team. Platform icons from RLToolkit identify Steam, Epic, PlayStation, Xbox and Switch accounts. **YOU** and **ALLY** mark your own slot and teammates. Each bot gets its own row with a robot icon and **BOT** in the platform column. Bots have no past-game count. A dash means the information is unavailable.

For identified opponents, **NEW** means your selected account has no recorded meetings with them. **×3** means three previous matches. The current match counts only once, even if someone leaves and rejoins. Gold highlights the single most frequent opponent when you have met at least twice.

Déjà Vu hides while you are alone and returns when another player or bot joins. Your row appears first, followed by your teammates and then the opposing team. Turn on **Hide myself** in Settings → Plugins → Déjà Vu or run `plugin.set rivals hideSelf true` to omit your selected account. The header still counts both full teams.

Joins, departures and substitutions appear on the next live roster snapshot. Empty rows disappear. The layout editor shows faint placeholders for unused slots so you can position the full eight-player roster. To opt in, set `"editorPlaceholder":true` on the repeated SVG background. The editor draws placeholders only in empty slots, including the last slot of a partially filled row. Try a full 4v4 in Settings → Plugins → Déjà Vu or run `plugin.preview rivals` in developer mode.

In a live match, use `player.list` and `player.select N` to select yourself if needed. To try notes without the game, run `./build/rloverlay --mode demo --preview --console --player-id 'Steam|123|0'`.

Run these commands in the overlay console, one at a time. Use the number from the opponent list to add a note.

```text
plugin.enable rivals
plugin.rivals.list
plugin.rivals.note 1 Fast kickoffs
```

Notes follow the opponent's ID and your selected account. Use `plugin.rivals.note 1 -` to clear a note. The list includes all identified opponents and their notes even if you filter the HUD.

| Console command | Effect |
|---|---|
| `plugin.list` | Show installed plugins and their status |
| `plugin.settings rivals` | Show current settings |
| `plugin.set rivals returningOnly true` | Show only previously encountered opponents. Hide Déjà Vu when none are present. |
| `plugin.set rivals showNotes false` | Hide notes on the HUD |
| `plugin.reset rivals` | Restore default settings and visibility and keep notes |
| `plugin.reload rivals` | Reload only this plugin |
| `plugin.disable rivals` | Unload the widget, event handlers and commands |

The editor's visibility toggle keeps a plugin running. Enablement persists across launches. Demo, replay, static and simulated runs share separate preferences and storage, so enable the widget again in live mode. The `--preview` flag alone only changes focus behavior.

### Write a plugin

Open this repository in Neovim or another LuaLS editor. [The project configuration](.luarc.json) selects Lua 5.4 and loads [the editor definitions](sdk/rloverlay.lua). Type `rl.` to explore the API or `rl.on("` for event names. Raw snapshots have field hints for `Game` and `Players`. The six `rl.command` overloads describe their individual arguments. With `rl.on("PlayerDemolished", function(event) ... end)`, completing `event.attacker.` lists player fields. Restart the language server if the project was already open. The overlay supplies `rl` at runtime, so plugins should never import the definitions.

Only load **trusted local files**. Each directory under `--plugins PATH` contains three required files and optional artwork. Use [the starter](examples/starter) as a template. A failed initial load aborts startup. A failed reload preserves the previous set. Successful reloads reset Lua state and deliver current values to subscribed handlers.

* `plugin.json` defines API version 1, [widget visibility](#widget-visibility), x/y offsets from the selected screen, width/height in logical pixels, fadeMs (0–1000) and a layout. Give each label a unique ID. Use `layout` to arrange children automatically or `labels` for absolute x/y/w/h rectangles.
* style.qss styles #panel and each #labelId using Qt stylesheet syntax. Each widget has its own stylesheet.
* main.lua registers subscriptions with rl.on or rl.raw.on (see below). Arrays use one-based indices. Return a table mapping label ids to plain text or numbers, or nil for no change. Disconnected is a local event. Missing and null fields are nil. Omit unchanged labels. An unknown label ID or unsupported label value stops that plugin and reports the callback.

Each plugin has a separate Lua state with limited base, math and string functions. A 100,000-instruction hook interrupts runaway Lua loops. Native library calls, memory use and stylesheets are not isolated. Plugins run on the UI thread. Do not install unreviewed plugins. Widgets support proportional and responsive resizing and label fades. Use `plugin.reload <id>` after editing a plugin, or `plugin.reload` to reload the whole directory.

#### Artwork, meters and animation presets

For a repeating list in an absolute layout, define `rows` with a `count` from 1 to 32, a vertical step in pixels called `height`, and a `labels` array for the first row. Set `rows.y` to the top of the first row to keep related icons and text together around each row’s center during resizing. At load time, the host adds a one-based suffix to each label ID and offsets its y position for each row. For automatic layouts, use `repeat` instead.

Add `"background": "panel.svg"` to the manifest for static SVG artwork behind the labels. The host rasterizes the artwork at widget size. The bundled [Fira Sans and Fira Sans Condensed fonts](fonts/OFL.txt) provide consistent captions and bold italic numerals. See [Demolition Derby](plugins/demos) for a complete example.

Set `"elide": true` on a text label for a single line that ends in an ellipsis when needed. The renderer measures the current font and available width after resizing. Set `"visible": false` to start any text or artwork label hidden. For example, give an artwork label `"id": "bolts", "svg": "bolts.svg", "visible": false` and return `{bolts={visible=true}}` to show it. SVGs are rasterized at load and resize.

A label update can be a string, a number or a table. Omitted fields retain their previous values. Set `state` to select a QSS rule such as `#combo[state="fire"] { color: #ff8852; }`. Use `fill` from 0 to 1 on a label with a background color to make a horizontal meter, or set `"vertical": true` in the label manifest for bottom-up fill. Set `"vertical":"auto"` to fill along the longer side of the track, as in Demolition Derby. Optional `drainMs` specifies the time for a full meter to drain. Refresh it with each clock tick. The renderer interpolates for up to one second per update and stops if updates stop. Send `{drainMs=0}` without a fill value to freeze the current level. For a meter that follows changing data, use `smoothMs` with `fill` to ease from its current position to the new value over up to 1000 ms. A positive `drainMs` takes precedence.

Use `animation` on a text or SVG label. The renderer handles each frame. A label with updated text, state, fill or visibility plays only when a value changes. To trigger an effect every time an event occurs, send just the animation and its timing, as on the skull below.

```lua
return {
    skull = {animation = "shake"},
    combo = {text = "×8", state = "crimson", animation = "slam"},
    rank = {text = "MASSACRE", animation = "slideIn", delayMs = 90, durationMs = 200},
    meter = {fill = 0.65, smoothMs = 180}
}
```

| Presets | Default duration | Effect |
|---|---:|---|
| `fade`, `slideIn` | 240 ms | Fade or slide into place |
| `pop`, `pulse`, `slam` | 240 ms | Overshoot, gentle expansion or a hard landing |
| `shake`, `flash` | 240 ms | Tilt and shake or a diagonal sweep of light across the artwork |
| `bounce`, `glow` | 400 ms | Vertical bounce or a golden halo around the artwork |
| `burst` | 460 ms | Tapered sparks flying out from behind the artwork |
| `shockwave` | 540 ms | Brief rebound with split waves moving out to both sides |

Use `delayMs` (up to 1000) to stagger different labels and `durationMs` (up to 2000) to adjust the length. A new effect on the same label replaces the previous one. Competitive and `--no-motion` skip delays and effects. Balanced draws eight sparks and Quality draws eighteen. These names replace numeric `impact` levels. When migrating a plugin, try `pop`, `bounce`, `slam` and `shockwave` for levels 1 through 4.

Try the [motion gallery](examples/motion) with `./build/rloverlay --mode dev --plugins examples --profile quality`. Run each console command separately.

```text
plugin.preview motion
plugin.motion.play
plugin.motion.play shake
plugin.motion.play shockwave
plugin.motion.play meter
```

Press Tab after `plugin.motion.play ` to choose an effect. Run `profile balanced` or `profile competitive` and play again to compare.

#### Settings, storage and console commands

For plugins that need a selected account, set `"requiresPlayer": true` in `plugin.json`. Settings offers a shortcut to player selection and the console explains how to complete setup on enable. The flag is advisory. Your plugin still receives events, so handle a missing `rl.player_id()` and subscribe to `IdentityChanged`.

The directory name is the plugin ID. Set a short `description` in `plugin.json` to explain what the widget shows in `plugin.enable` suggestions. The console shows the display name alongside the description and reads the manifest without running the disabled plugin. Add optional top-level fields to `plugin.json` such as `"enabled": false` for opt-in loading and `"settings": {"showNotes": true}` for typed defaults. Settings accept strings, booleans and finite numbers. Read them with `rl.setting(key)`. Only the affected plugin receives `SettingsChanged`, with the complete settings table.

For more control, replace an individual default with an object. The value returned by `rl.setting(key)` stays a scalar. The [Session Tracker manifest](plugins/session/plugin.json) uses the following controls.

```json
{
  "settings": {
    "recentGames": {"default": 8, "label": "Recent results", "min": 1, "max": 8},
    "summary": {"default": "Win rate", "label": "Summary stat", "choices": ["Win rate", "Games played"]},
    "winColor": {"default": "#85efd5", "type": "color", "label": "Wins color", "description": "Tint the win counter and recent victories."}
  }
}
```

- Add `label` and `description` to any option, including booleans. A boolean produces an On/Off button.
- Specify both `min` and `max` for an integer slider. The range includes both ends. Dragging updates the readout and releasing saves the value.
- Use `choices` for a dropdown of distinct strings. Include the default in the list.
- A color accepts `#RRGGBB`. Choose a swatch or enter a hex code. Use `{{winColor}}` in `style.qss`, for example `#wins { color: {{winColor}}; }`. Only validated color settings are substituted.

Settings and `plugin.set` share validation. If a saved override no longer fits the manifest, the plugin uses its default.

For a plugin named `memo` with a label named `title` and the setting above, this adds a `plugin.memo.write` command.

```lua
local function render()
    local text = rl.store.get("note") or ""
    return {title = rl.setting("showNotes") and text or ""}
end

rl.on("SettingsChanged", render)
rl.on("Loaded", render)
rl.registerCommand("write", "Save a note", function(args)
    rl.store.set("note", args)
    return "Saved", render()
end)
```

Register commands at startup. Names start with a lowercase letter and may contain lowercase letters, digits and underscores. The console adds the `plugin.<id>.` prefix and includes the command in help and Tab completion. The callback receives the argument text and can return a message, label changes, both in that order, or nothing. Local commands do not grant permission to send game commands through `rl.command`.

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

#### Player records in Settings

Register a command named `reset` to appear under **Settings → Saved data** for the selected player. RLOverlay supplies the plugin heading, confirmation and a **Reset** button. Your handler is responsible for clearing only the selected player's records. The optional fifth argument sets the button text.

```lua
rl.registerCommand("reset", "Clear your best time", function(args)
    if args ~= "" then return "Use reset without arguments" end
    local id = rl.player_id()
    if not id then return "Select your account first" end
    rl.store.set(id .. "/best", nil)
    return "Best time cleared"
end, nil, "Reset best time")
```

For multiple actions, return the choices from your completion callback and pass a table of labels such as `{best="Reset best time", all="Reset all times"}` as the fifth argument. Settings uses each choice's description, places `all` last and defaults missing labels to **Reset**. See [Demolition Derby](plugins/demos/main.lua) for a working example.

#### Storage

To make persistence optional, set `"persistStorageWhen": "keepResults"` in the plugin manifest and define `keepResults` as a boolean setting that defaults to false. With the setting off, the host keeps the plugin’s storage in memory across reloads and omits it from disk. Plugin settings are always saved.

Storage supports the same scalar types as settings. A missing key returns `nil`. Use `rl.store.set(key, nil)` to delete it. Use `rl.store.clearPrefix(prefix)` to delete keys starting with a nonempty prefix and return the number removed. For account-specific keys, include the separator after the full player ID. The host batches writes for up to 750 ms and flushes pending changes on reload and normal shutdown. Preferences and storage are scoped to the absolute plugin directory and plugin ID. They are saved as **unencrypted JSON** in `plugins.json` for live play and `plugins-preview.json` for test sources, beside the layout file. Avoid storing secrets.

### Where to start in the host code

[main.cpp](src/main.cpp) validates startup options and starts an [Overlay session](src/overlay.cpp). [commands.cpp](src/commands.cpp) handles console actions, suggestions and confirmations. [settings.cpp](src/settings.cpp) builds the native controls when opened. [monitors.cpp](src/monitors.cpp) handles monitor selection, resizing and hotplug.

To follow a packet from the game to a widget, start with `feed.receive` and `Overlay::send` in [overlay.cpp](src/overlay.cpp).

1. [Feed](src/feed.cpp) supplies live, recorded or simulated packets. [Api](src/api.cpp) decodes each packet once. In the same file, `Profile` tracks the selected account and encounters.
2. [Events](src/events.cpp) turns a packet into a batch of events. To add an event, update its name, payload, [Lua editor definition](sdk/rloverlay.lua) and [event tests](tests/events.cpp) together.
3. [Plugins](src/plugins.cpp) manages loading, settings and storage. Each [Plugin](src/plugin.cpp) owns one Lua state. `deliver` calls subscribed handlers and `applyLabel` applies their changes to the widget.
4. [Layout](src/layout.cpp) handles placement and editing. [Focus](src/focus.h) controls when the HUD appears. Hidden widgets still receive their events.

[Metrics](src/metrics.cpp) records optional timings. When a plugin reloads, its counters and delivery timings start over. Packet and dispatch timings cover the whole measurement period.

### Formatting

Run `python tools/format.py` to check tracked C/C++, Lua, Python and JSON files. Use `python tools/format.py --write` to apply the same rules, including Python import order. Stage new files first so Git lists them. The check skips local build output.

To install pinned formatter versions locally in an isolated environment on Linux, run these commands from the project root.

```sh
python3 -m venv build/format-ci
. build/format-ci/bin/activate
python -m pip install clang-format==23.1.8 ruff==0.17.7
npm install --prefix build/format-ci @johnnymorganz/stylua-bin@2.7.0 @biomejs/biome@2.6.10
export PATH="$PWD/build/format-ci/node_modules/.bin:$PATH"
python tools/format.py
```

### Repeatable tests

Use `ctest --test-dir build -R "sdk|api|preview" --output-on-failure` for a focused plugin check after building. The SDK test compares Lua function names, event names and raw subscriptions with the host, then exercises both example widgets in wide and portrait layouts. The API tests check command declarations. Run the `events` test for event payloads and `plugin` for layout validation.

```sh
QT_QPA_PLATFORM=offscreen ./build/rloverlay --preview --mode static --duration 500 --snapshot preview.png
./build/rloverlay --replay events.jsonl
```

Replay accepts one complete Stats API envelope per line and advances every 16 ms, independent of original timing. The smoke test generates synthetic packets and verifies duplicate suppression, reset, parse errors, script errors and runaway loop handling. Offscreen runs cannot measure desktop composition or gameplay latency.

## Chat

Chat is a built-in plugin available in live mode. It starts disabled and has no HUD widget. Lua plugins have no access to keyboard input.

1. Open **Settings → Plugins → Chat**. Choose **All** or **Team** beside each message. Existing shortcuts keep their previous destination when upgrading from the default all-chat or team-chat key.
2. Edit the three messages and click **Enable**. Each accepts up to 64 printable characters on one line. Capitalization is preserved.
3. Open **Shortcuts** and assign an unused function key to a message, or use `bind chat1 F8` in the console. All three start unbound. Use `bind chat1 off` to release a shortcut.
4. Test in a private bot match with chat closed. The macro waits 100 ms after the shortcut, opens chat, waits 100 ms after releasing the chat key, then types the phrase and **sends it with Enter**. The opening key and Enter are held for 80 ms each. Message text uses 5 ms key presses and 5 ms gaps.

**Auto GG** starts **Off**. Choose **All** or **Team** and press **Done** to send `gg` automatically. The three shortcut messages are independent of Auto GG. Switching tabs or plugins also saves your edits. No shortcut is needed. With your account selected, the plugin tries once at match end if you were on a team and the match has an ID. It skips spectators, saved replays and matches already over when you connect. Keep chat closed at match end. The game cannot tell the overlay whether you are already typing.

The plugin needs a connected Stats API and a focused match. It ignores overlapping requests and stops on focus loss or when an overlay panel opens. A key already in flight can reach another window. The API cannot confirm that chat opened. If the binding is wrong, chat is disabled or another field is open, input may trigger game controls or submit unintended text. Check the game's rules before using macros online.

Messages and channels are stored in `chat.json` beside the layout file. If you remapped chat in Rocket League, close the overlay and update `allKey` and `teamKey` in that file to match your single-letter bindings. Function keys are stored in `shortcuts.json`. Disabling the plugin releases its bindings and keeps the saved settings.

Windows uses `SendInput` scan codes with Rocket League's keyboard layout. Turn Caps Lock off and release modifier keys before triggering a message. Chat supports plain keys and Shift on Windows. Characters requiring AltGr or a dead key are unsupported.

Wayland needs a compositor exposing `zwp_virtual_keyboard_manager_v1`. Native X11 requires the `xcb-xtest` and `xkbcommon-x11` development packages at build time. Linux uses the first layout in the keyboard map and supports plain keys, Shift and AltGr. On Wayland, `XKB_DEFAULT_LAYOUT` overrides the compositor layout. If a character needs a compose sequence or is unavailable, Chat stops before opening the input and names the character in the console.

## Optional typing test

This test runs independently of the overlay and Rocket League. Windows uses Unicode keyboard input via `SendInput`. Linux uses the same keyboard backends as Chat.

Build on either platform with the project's dependencies installed.

```sh
cmake -S . -B build/chat-probe -G Ninja -DBUILD_CHAT_PROBE=ON -DBUILD_TESTING=OFF
cmake --build build/chat-probe --target rl-chat-probe
```

- Windows — run `.\build\chat-probe\rl-chat-probe.exe`.
- Wayland — run `QT_QPA_PLATFORM=wayland XKB_DEFAULT_LAYOUT=no ./build/chat-probe/rl-chat-probe`. Use `no` for Norwegian or another XKB layout such as `us`.

Focus the test field and press **F8**. The probe types “Amazing Save!” and checks the field after every character. It never presses Enter or uses the clipboard.

For a cancellation test, press **F8** again and switch to an empty workspace mid-phrase. The probe should report that focus changed. The desktop routes keys to the focused window, so a key already in flight can reach another application.

### One-shot game compatibility check

Close RLOverlay first because the test reuses its shortcut registration. In a private bot match, run the same probe command with `--game` appended. Focus Rocket League, open an empty chat field manually and tap **F8** within 60 seconds. The probe waits 250 ms after F8, types `gg` once and exits. Add `--phrase` to try `Good Luck, Have Fun!` instead. Both test modes hold each key for 20 ms by default, then wait 20 ms before the next press. Use `--hold 30` or `--hold 40` to test a longer press with the same gap. Check the field visually and press **Esc** to discard the draft.

On Windows, use `--game --scan` for `gg` or `--game --scan --phrase` for `Good Luck, Have Fun!`. The probe uses Rocket League's keyboard layout to select scan codes and press Shift as needed. Turn Caps Lock off and release any modifier keys before testing. Timing stays the same as the default Unicode test. This option only affects the probe.

The probe checks game focus. It cannot detect an open chat field or confirm delivery. Outside chat, the game may treat the letters as controls. This test does not establish permission to use macros in online play.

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

The offscreen check uses the default widgets and keeps its settings in the benchmark output directory. You can run it without a desktop or game.

```sh
python tools/benchmark.py --offscreen --rounds 1 --seconds 5 --warmup 1
```

Run `python tools/motion_benchmark.py` to compare all three animation profiles offscreen. Each trial replays two short synthetic matches through all six HUD widgets, including 20 demolitions per match. The report shows median paint counts, p99 dispatch time (excluding deferred painting) and, on POSIX, process CPU time including startup. This cannot measure game frame pacing or GPU contention.

For a single instrumented run, add `--warmup 2000 --duration 62000 --diagnostics build/stress.json` to the overlay command. `--simulate-hz 120` works with live and listener modes. Times in these three flags are milliseconds. Per-plugin `callbacks` counts Lua event handler calls, including handlers that return nothing. Visibility rules are separate. Compare with `updates` (widget changes) and `paints` (rendering). Screen-aware layout and the customize mode are tracked in [ROADMAP.md](ROADMAP.md).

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

## Select your account

1. Launch `./build/rloverlay --settings` and focus Rocket League. You can also press F2 and open **Settings → Player**. Settings only opens when requested.
2. Once connected, **Choose your account** shows three steps and the console shortcut. The footer shows the connection and port. If the connection fails, the page shows the [Stats API settings](#live-data) for your configured WebPort. Restart Rocket League after editing its configuration.
3. Choose **Back to game** and enter **Free Play**. You can also start a private match with bots or join a regular match. When RLOverlay detects a player, a notification appears in the top right for 10 seconds. You can keep driving. If there’s one account, you’ll see its name and platform. With several accounts, you’ll see the player count.
4. While the notification is visible, press your console shortcut (F2 by default) to go straight to **Player**. If you missed it or closed Settings with Escape, use the same shortcut to open the console and choose **Settings → Player**. Check your name and platform (hover for the full account ID), then choose **This is me**. The overlay never selects a player automatically.
5. Select **Choose plugins** to enable personal stats. Return to **Player** to switch accounts or clear the selection. Clearing keeps your saved records.

The roster updates while the page is open. Selection pauses during goal replays and saved replays. Bot placeholders, players marked as bots and IDs shared by multiple rows are excluded. To try the picker without Rocket League, run `./build/rloverlay --mode demo --preview --settings` and open **Player**.

The console shows your display name and platform once the game reports your selected account. Run `player.status` to check whether the overlay is still waiting for game data or couldn’t find your account in the roster. Both omit the full account ID. The account picker and `player.list` still show it so you can distinguish players with the same name.

For console setup, run `player.list` in Free Play or during a match. Check the displayed name and account, then type `player.select 1` if the first row is yours. The number refers to that listing even if roster order changes. Selection requires the ID to still be present. Run `player.status` to see whether your account is detected, `player.opponents` for previous meetings, or `player.clear` to unselect. You can also select yourself from a normal roster.

Live mode stores the full Platform|Uid|Splitscreen ID and encounter keys in profile.sqlite in Qt's AppDataLocation (normally ~/.local/share/rloverlay on Linux). Clearing selection retains encounter history. History is scoped to the selected account and counts unique MatchGuids with each opposing account, excluding the current match. It counts observed participation, including private matches, even if the match was never finished. Replay ticks, teammates, missing IDs and known bot placeholders such as Unknown|0|0 are excluded. No saved RLToolkit data is imported. Demo and replay use a separate in-memory database. Try `./build/rloverlay --mode demo --player-id 'Steam|123|0' --console`.

## Lua subscriptions

Use `rl.on(name, callback)` at plugin startup. Event names are case sensitive. Return a table of label changes or nothing. Callbacks run in registration order. The plugin receives `Loaded` once on load or reload, even outside a match. If a snapshot exists, the host then sends the current values for subscribed `StateUpdated`, `MatchChanged`, `TeamShotsChanged` and the live roster handlers `RosterChanged` and `OpponentsChanged`. Historical goals and encounters are never replayed. Use `fadeMs: 0` for a steady clock.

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

- `rl.match()` always returns a table with `mode` and `phase`. The optional `winner` is the team index when `Game.bHasWinner` is true and `Game.Winner` matches a unique team name. The optional `playlistId` is the raw `Game.PlaylistId`. Before a snapshot arrives, other fields can be nil. Snapshot fields include `matchId`, `seconds`, `isOvertime`, `isReplay` and `score.blue` / `score.orange`.
- `rl.players()`, `rl.teammates()` and `rl.opponents()` return one-based lists. Team filters require a selected player in the roster. `rl.me()` returns that player or nil. `rl.player_id()` returns the selected account ID even outside a match.
- Player fields include `id`, `platform` (the account ID prefix, such as `Steam`), `name`, `team` (0 blue, 1 orange), `isMe`, `isTeammate`, `isOpponent`, `isBot`, `previousMatches`, `score`, `goals`, `shots`, `assists`, `saves`, `touches`, `demos` and `boost`. Unknown fields are nil. Identity uses the full account ID or a unique roster match using the available name, team and shortcut. Ambiguous names stay unresolved. Previous meetings are available for identified opponents only. The optional `isBot` field uses `bBot` when present. When the flag is missing, a named player with the shared `Unknown|0|0` ID is treated as a bot. This fallback comes from observed behavior and does not create a persistent account.

### Match phases

Use `rl.match().mode` to tell what the player is doing. Run `game.info` to compare the mode with the raw fields. Its HUD lines show the last ten game-driven visibility changes with milliseconds since launch, the incoming event, mode, phase and any active replay or winner flags. These decisions are independent of desktop focus and manual hiding. With `--diagnostics`, the run file saves the same entries under `hud_history` on exit. The playlist numbers below come from observed sessions.

| Mode | Evidence |
| --- | --- |
| `freeplay` | Playlist 9 |
| `training` | Custom Training, playlist 21, including paused training with the replay flag set |
| `match` | Private playlist 6, a match ID, or a clock and two teams outside the recognized practice and playback modes |
| `replay` | A saved replay or replay footage without a known live match |
| `menu` | MatchDestroyed was received |
| `unknown` | Startup, disconnection or insufficient information |

An established match stays in `match` mode when the phase changes to `replay`, even if `bReplay` arrives before `GoalReplayStart`. If the overlay connects during replay footage, the snapshot alone cannot tell whether it is a goal replay or a saved recording. Check `isSavedReplay` for explicit confirmation from `ReplayCreated`.

`rl.match().isOnTeam` is true once the selected player joins blue or orange. It is false while waiting for a team and absent without a selected account. Personal widgets wait for this confirmation so they stay hidden when you start as a spectator. RLOverlay saves the last finished match ID and spectator status in the local profile to recognize post-match highlights after restarting. A new match ID or an explicit saved replay starts separately.

`rl.match().isSpectating` is true when the overlay detects a spectator view in a match. It checks for spectator-only player fields (`bHasCar` or `bOnGround`) while the selected account is off both teams. If the selected player was on a team and leaves the field while other players remain, the overlay also treats team selection as spectating. An empty roster or an account never seen on the field is inconclusive on its own. Goal replays preserve the last live role. Once spectating is detected, opening team selection keeps personal widgets hidden until the selected account joins blue or orange. Check `game.info` to see the detected value. Déjà Vu, Demolition Derby and Session Tracker hide while spectating, and spectator finishes do not count toward your session.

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

Add a top-level `visibility` object to your plugin's `plugin.json` to choose when it appears. All six bundled widgets use the following defaults. You can change these keys in your own manifest and run `plugin.reload <id>` without editing or rebuilding RLOverlay.

```json
{
  "visibility": {
    "match": true,
    "goalReplay": true
  }
}
```

**With a visibility object**, every omitted key defaults to `false`. An empty object hides the widget by default. Use the exact keys below and JSON booleans. Unknown keys and other value types cause a load error. **Without the object**, existing API 1 plugins allow all contexts by default, subject to any Lua rule and HUD readiness.

Players can override these defaults in **Settings → Plugins → Visibility**. Only changed keys are saved in the plugin's preferences, so other keys follow manifest updates. The overlay leaves `plugin.json` untouched. Use Lua for conditions that must hold even when the player enables a context.

| Key | When it applies |
| --- | --- |
| `match` | Normal match play including countdowns, overtime, pauses and mid-match connections with an unknown phase. Excludes goal replays and post-match screens. |
| `goalReplay` | Goal playback in an established match, including a replay flag that arrives before the replay event. Works independently of `match`. |
| `postMatch` | Match end, podium, final scoreboard and looping highlights. These take precedence over goal replays. |
| `spectator` | Also allow the selected match contexts while spectating or waiting to join a team. This flag alone shows nothing. It has no effect on practice or saved replays. |
| `freeplay` | Free Play. |
| `training` | Custom Training, including paused training with a replay flag. |
| `savedReplay` | Standalone replay playback. This includes footage detected before the overlay can identify a live match. For confirmed saved files only, also check `m.isSavedReplay` in Lua. |

For example, use `"visibility": {"match": true, "freeplay": true}` for a widget that appears during play and Free Play. Add `"goalReplay": true` to keep it visible through goals or `"postMatch": true` to show it on the final scoreboard.

With a selected account, the host checks the last known team assignment. A player off both teams needs `spectator` permission. With no selected account, a missing team assignment alone does not imply spectating. Set `"requiresPlayer": true` to prompt for account setup and handle a missing `rl.player_id()` in Lua.

#### Additional Lua conditions

Use one optional `rl.visibleWhen` callback in `main.lua` to narrow the allowed contexts. For example, a widget with `"visibility": {"match": true}` can restrict itself to overtime.

```lua
rl.visibleWhen(function(m)
    return m.isOvertime == true
end)
```

Register the callback at startup and return a boolean. It receives the fields of `rl.match()`. Both the effective visibility settings and the Lua rule must allow the widget. [Scoreboard](plugins/scoreboard/main.lua) waits for scores and a clock. [Déjà Vu](plugins/rivals/main.lua) waits for other players to display.

The host checks the rule on load, when match fields change and after subscribed `RosterChanged`, `SettingsChanged`, `IdentityChanged` and `HistoryReset` handlers run. Keep the callback free of side effects. Hidden widgets still receive events. To freeze a reading during replays, handle that in your data callbacks as [Shot Tracker](plugins/shots/main.lua) does.

#### HUD readiness and debugging

RLOverlay hides all HUD widgets at startup, on disconnect and when a match or replay resets. Widgets need an `UpdateState` with a nonempty `Game` object. If RLOverlay saw `MatchCreated`, it also waits for `MatchInitialized`, `CountdownBegin` or `RoundStarted` so team selection stays clear. Free Play, training and replay playback skip this wait. When RLOverlay connects without seeing any start events, it waits for a player on blue or orange, or a kickoff signal. This keeps the HUD hidden in empty and spectator-only lobbies while allowing mid-match restarts. The Stats API has no loading screen signal, so the timing can differ from the loading screen itself. The console, Settings and HUD editor remain available.

Player HUD settings, manual widget hiding and game focus take precedence. The HUD editor previews all enabled widgets. Run `game.info` to see game-driven visibility changes. In developer mode, try `plugin.preview shots`, `events.emit GoalReplayStart`, `events.emit GoalReplayEnd` and `events.emit MatchEnded` in order. Shot Tracker should stay visible through the replay and disappear at match end.

### Event reference

Events carry `matchId` when known. Choose one event for each job.

- Use `GoalScored` to announce the scorer.
- Use `MatchChanged` to display the current score and `TeamScoreChanged` to react to a score change. The game sends goals and scores separately in either order, so adding a point yourself can double-count a goal.
- Use `MatchChanged` to display the score and clock together. Use `StateUpdated` when you need every packet, for example to read changing boost levels from `rl.players()`.
- Use `Save` for saves and `EpicSave` for epic saves. Each award produces one plugin event. Use `rl.raw.on("StatfeedEvent", ...)` to see every original award.

| Event | Fields and timing |
| --- | --- |
| Connected, Disconnected | Live connection status changes |
| IdentityChanged | `id` is empty when cleared |
| HistoryReset | `id` identifies the account whose encounter history was cleared. Opponent counts are already refreshed. |
| StateUpdated, ClockUpdated | Match snapshot on every update, or just `seconds` and `isOvertime` on clock packets |
| MatchChanged | First match snapshot and subsequent snapshots where the clock, score, match ID, phase, overtime or replay flags changed. `seconds` is rounded down to a whole second |
| TeamShotsChanged | Initial `blue` and `orange` shot totals and subsequent changes. Includes bots and players without account IDs |
| RosterChanged | First live roster, first live snapshot after replay and changes to player IDs, names, teams or bot flags. Read `rl.players()` for both teams. Stat updates and list reordering alone do not trigger it |
| OpponentsChanged | First live roster and subsequent changes to opponent IDs or encounter counts. Read `rl.opponents()` for the current list. Replay snapshots are ignored. The first live roster after replay is sent again |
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

The [session widget](plugins/session/main.lua) counts each match ID once per selected account. It can record a sudden-death overtime goal from `GoalScored` before the goal replay ends. It also accepts an explicit winner from `MatchChanged` or `MatchEnded`. A regulation lead alone never counts as a win. See [the widget guide](#try-all-six-widgets) for activation and reset commands.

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
