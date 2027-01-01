# Use the overlay

[RLOverlay](../README.md)

Run commands from the repository root. In Windows PowerShell with the Visual Studio build, use `.\build-msvc\Release\rloverlay.exe` wherever you see `./build/rloverlay`.

## Controls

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

In normal play, shortcuts are registered only while the game or overlay has focus. Switching to another app releases them, even if the HUD remains visible on a different monitor. Standalone developer and preview modes bypass game focus. Use `--no-shortcuts` in those modes to leave desktop shortcuts free. Native Wayland on Lua-based Hyprland uses the [global shortcuts protocol](https://wiki.hypr.land/configuring/core/binds/globals/) and sends Lua commands directly to Hyprland’s IPC socket to add temporary bindings. It checks existing key combinations first, leaves conflicts alone, and removes its own binding handles on normal shutdown, including Ctrl+C. No dotfiles are changed. While tracking game focus, RLOverlay rechecks conflicts and restores its temporary bindings after a Hyprland configuration reload. Standalone previews skip the focus watcher, so restart a preview after reloading Hyprland. After a forced kill, restarting and quitting normally clears leftover handles.

Other Wayland sessions request the shortcuts through the desktop GlobalShortcuts portal. The session closes on focus loss. The desktop can prompt again on return, change, or decline the proposed keys. Check the [launcher log](#launcher-logs) or console `status` for registration results. Hyprland should report `3/3 confirmed` when all defaults are available. Use `--no-shortcuts` to opt out. The benchmark runner disables registration during trials. If the desktop does not support automatic assignment, the signal commands above still work and affect all running instances.

The console requests focus while open. Escape closes it. Up and Down recall commands. Try `status`, `plugin.list`, `plugin.reload`, `overlay.toggle`, `clear`, `help` and `quit`. Start with `--console` if a shortcut is unavailable. For a first test use training and check focus before playing online.

## Settings

Open the console with F2 and click **Settings** or enter `settings`. Press Ctrl+Tab or Ctrl+Shift+Tab to switch pages. Escape closes an open picker, cancels a confirmation or closes the panel. Switching away from the game also cancels pending confirmations. To try it without Rocket League, run the following command.

```sh
./build/rloverlay --mode demo --preview --settings
```

- **Plugins** lists installed plugins on the left. **Install from file** and **Browse updates** sit below the list. Use the switch beside a plugin’s name to enable or disable it. The preview shows sample data even when the widget is disabled. Enable Session Tracker to try the recent results slider, summary dropdown and wins color picker. Restoring defaults keeps your results.
  - Select a widget and open **Visibility** to choose when it appears. All six bundled widgets default to **Matches** and **Goal replays** only. Turn on **After the match** for Session Tracker to keep it on the final scoreboard, or **Free Play** for Velocity to see ball speeds in practice. **While spectating** extends your chosen match views to spectators and players waiting to join a team. A disabled widget keeps your choices for the next time you enable it.
  - Changes apply immediately across monitors and presets. Edited rows show the original value. **Reset visibility** restores just that widget's visibility. **Restore defaults** on Overview resets its other settings too. Both keep stored results. Test mode keeps its own preferences.
  - A widget hidden in the HUD editor stays hidden. Plugins can also require data before drawing, such as a score and clock for Scoreboard. Chat has no HUD widget.
- **HUD layout** shows presets for the game monitor. Each thumbnail maps the enabled widgets that you have left visible. The selected name follows the game between monitors for this run. Each monitor saves its own positions, sizes and visibility. If that name is missing on another monitor, widgets use their original positions until you save. Use `--layout NAME` to start with a saved preset.
  - **Copy from another monitor** appears when another monitor has saved presets. Copying keeps relative positions, widget scales and visibility. The copy is independent. Replacing a local preset requires confirmation.
  - **Delete** removes a custom preset from the displayed monitor after confirmation. Deleting the active preset switches to `default`. The default preset is protected. Animation profiles apply across all monitors and presets.
- **Shortcuts** accepts the same keys as `bind`. Click **Record** and press a combination, or type it directly. Escape cancels recording and Delete enters `off`. Press Enter or click **Apply** to save. A key reserved by the desktop may need to be typed manually.
- **Player setup** lets you configure Rocket League and select your account on the same page. The roster updates automatically. The first time you open Settings in live mode without a selected account, this page opens first. See [Select your account](setup.md#select-your-account).
- **Updates** checks for new [app releases](releases.md) and reviewed plugins. Check manually, turn automatic checks on or off, and confirm each install. To install a trusted local [`.rlplugin` file](plugins/distribution.md), use **Plugins → Install from file**.
- **Saved data** separates the selected player’s records from plugin storage across all accounts. Enabled plugins can offer individual resets, such as clearing your best demolition combo.

Demo and live mode share installed plugin packages. Demo mode uses test plugin preferences and storage and a temporary player profile. **Layouts, animation profiles and shortcuts are shared with live play.** Use `--layout-file` in a separate directory to isolate those files too. Developer mode has its own single-widget console workflow.

## Launcher logs

Normal launches and `--setup` write diagnostics to `rloverlay.log`. Choose **Settings → Saved data → Open logs folder** to find it. The newest archive is `rloverlay.1.log`. RLOverlay keeps up to five files, each up to 2 MiB.

- Linux uses `$XDG_STATE_HOME/rloverlay/logs`, defaulting to `~/.local/state/rloverlay/logs`.
- Windows uses `%LOCALAPPDATA%\rloverlay\logs`.

Run `./build/rloverlay --setup --verbose` to see the same messages in your terminal. Critical errors still appear there, and terminal output resumes if the log cannot be written. Plugin commands, previews, benchmarks and timed runs keep their usual terminal output.

Logs can include local file paths and plugin error messages. Review them before sharing. A factory reset leaves these files in place.

## Developer console

Open with F2 or launch `./build/rloverlay --mode demo --console`. The panel is centered at the top of the selected display. Its default width is 65% (620–1800 logical pixels, limited to the display) and its default height is 45%. Drag the bottom grip to resize. Full width bypasses the centered width cap. The console slides down in 180 ms and closes in 130 ms, even with Competitive selected. When the HUD hides, the console hides with it. Returning to the game restores the console immediately without replaying the slide. Run `console.motion false` to turn off just the slide. Static mode and `--no-motion` disable all motion.

Select **Competitive**, **Balanced** or **Quality** in the console header to change widget motion immediately. You can also type `profile` to check the active profile or `profile quality`, `profile balanced` or `profile competitive` to change it. The selection persists across restarts and applies to all monitors and layouts.

- The shortcut row stays fixed. A single matching command or argument appears inline in muted text. Press Tab or click the suggested ending to accept it. Multiple matches appear in a compact list above the prompt. Click a row to fill the input. Tab and Shift+Tab cycle through matches and keep the highlighted row in view. Space closes the list so you can type arguments. Enter runs the command. Up and Down recall up to 100 commands from this session.
- After typing a full command, press Tab or Space to see arguments. For example, `plugin.enable` offers disabled plugins. With `plugin.set`, select a plugin, press Space, select a setting, then press Space for its values. Numeric ranges and free-form inputs show hints. For `player.select`, run `player.list` first to establish the row numbers.
- Type `help` for commands grouped by category or `help player.select` for a single command. Repeated single-line status messages and warnings share a row with a count and the latest timestamp. Commands and inspected event payloads stay separate.
- Ctrl+F searches the log. Enter and Shift+Enter navigate results. Escape closes Find first, then the console. Ctrl+L clears the log. F11 switches between centered and full width.
- The header shows the data source or connection state and active plugin count. The console shows commands, replies, connection and player status, warnings and errors. It keeps the last 100 lines of output and a separate history of 100 commands. While closed, it queues only the latest 20 messages and formats them together when reopened.
- Gameplay events stay out of the log by default. Use `events.list` to find an event, `events.watch GoalScored` to inspect it while the console is open, and `events.stop` to stop watching. Plugin subscriptions and diagnostics run independently.

## Appearance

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

## Customize the HUD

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

## Game focus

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

## Monitor selection

By default the HUD follows the Rocket League window. Moving the mouse to another display does not move the HUD. Moving the game loads the destination monitor’s layout, refits the console and updates `rl.display()`. If you move the game while editing, each screen keeps its own unsaved draft for the session. Run `status` in the console to see the selected monitor and whether it is pinned.

On Windows in windowed mode, the HUD, console, Settings and F4 editor follow the playable area inside the window frame. Widgets scale down together to fit smaller windows. Moving or resizing the window leaves the saved monitor preset unchanged. Edits you save in F4 apply to both windowed and borderless play on that monitor. A HUD pinned to a different monitor continues to use that entire display.

- Windows uses the [monitor containing the largest part of the game window](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-monitorfromwindow). Native X11 and KDE Plasma use the window’s overlap with each display.
- Hyprland reports the game window’s monitor directly. Other wlroots compositors can report multiple outputs for a window. RLOverlay stays on its current output until the game leaves it. This requires [Qt 6.7 or newer](https://doc.qt.io/qt-6/qnativeinterface-qwaylandscreen.html) on the wlroots backend.
- When display information is unavailable, RLOverlay keeps the current display, initially the primary. Standalone `--preview` mode skips game detection.

Use `./build/rloverlay --list-monitors` to list outputs and `./build/rloverlay --monitor DP-2` to pin the overlay. If that display is unplugged, the overlay temporarily uses an available screen and returns when the named display reconnects.

## Compare game modes

Run `game.info` in the overlay console for a one-time summary of the latest `UpdateState`. It shows the playlist, arena, roster and bot counts, team scores, clock and replay flags. It reports whether `MatchGuid` is present and omits its value, player names and account IDs. Missing fields stay distinct from zero, false and empty values.

**Overlay phase** is RLOverlay’s interpretation. **Start events** lists each observed start signal once, even after several kickoffs. Start RLOverlay before entering Free Play, training or a match to catch those events. “None observed” can also mean the overlay connected late. The command leaves any active `events.watch` subscription unchanged.

## Inspect and reset local data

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
