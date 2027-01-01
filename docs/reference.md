# Overlay reference

[HUD controls](overlay.md) · [Setup](setup.md)

Press **F2** for console commands. Launch flags beginning with `--` go after the executable in a terminal.

## Shortcuts

Type `bind` to list keys. Try `bind console F2`, `bind overlay Ctrl+Alt+O` or `bind edit off`. Restore defaults with `bind reset`. If F2 is unavailable, start RLOverlay with `--console`.

For overlay controls, function keys F1–F24, Grave and Pipe (`|`) work alone. Letters and numbers require Ctrl, Alt or Super. Shift is optional. Chat messages require F1–F24 without modifiers.

Shortcuts register while the game or overlay has focus. Hyprland uses temporary bindings and leaves conflicting keys alone. Other Wayland desktops may prompt for permission. Check `status` for conflicts. Use `--no-shortcuts` to opt out.

Linux signals affect all running instances.

| Console | HUD | Editor |
| --- | --- | --- |
| `pkill -USR1 -x rloverlay` | `pkill -USR2 -x rloverlay` | `pkill -RTMIN -x rloverlay` |

## Game configuration

**Enable live stats** sets a disabled packet rate to 60 Hz and preserves an existing positive rate. It leaves TCP settings alone. The game backup sits beside the INI with a `.rloverlay.bak` suffix. Compare the files before restoring if you edited the INI yourself.

The launcher stores path and port preferences in `game.json`. Use `--setup` to open the picker or `--port 49124` to override the saved port for one launch.

In Free Play, run `player.list`, verify your account, then use `player.select 1` if you’re first. The list shows full IDs, so avoid showing it on stream. Use `player.status` to check the selection and `player.opponents` for previous meetings.

Live profiles use `profile.sqlite` in Qt’s AppDataLocation, usually `~/.local/share/rloverlay` on Linux. The selected account’s last known display name is stored locally and updated from live play. Clearing the selection removes the saved name. History counts each observed match once per opponent, including unfinished and private matches. Demo and replay profiles stay in memory.

## Diagnostics

| Task | Console command |
| --- | --- |
| Check connection, packet rate or shortcuts | `status` |
| Check playlist, arena, roster and match phase | `game.info` |
| Browse topics or all events | `events.list`, `events.list all` |
| Filter by topic, name or requirement | `events.list boost`, `events.list spectator` |
| [Check boost visibility](plugins/events.md#check-boost-visibility) during play | `boost.info start`, `boost.info`, `boost.info stop` |
| Inspect an event while the console is open | `events.watch GoalScored`, `events.stop` |
| Get help for a command | `help player.select` |
| Quit completely | `quit` |

Use **Tab** for suggestions, **Up/Down** for history, **Ctrl+F** to search, **Ctrl+L** to clear and **F11** for full width.

Start with `--verbose` for terminal logs. Linux uses `$XDG_STATE_HOME/rloverlay/logs`, usually `~/.local/state/rloverlay/logs`. Windows uses `%LOCALAPPDATA%\\rloverlay\\logs`. Factory reset keeps logs.

## Displays and motion

- Run with `--list-monitors` to find display names and `--monitor DP-2` to pin one. If unplugged, the overlay returns when that display reconnects.
- On Windows and Hyprland, switching to another display can leave the HUD visible. Switching away on the game display hides it. If Wayland menus lose pointer control, try `--no-menu-click-through`.
- Use `--layout practice` for a named preset. Changing resolution discards unsaved edits. Demo and live modes share layouts, shortcuts and motion preferences. Use `--layout-file PATH` in another directory to isolate them.
- Use `--profile competitive`, `--profile balanced` or `--profile quality`. The `--no-motion` flag overrides the profile. Data keeps updating with animations off.

## Widget commands

| Task | Command |
| --- | --- |
| List installed plugins | `plugin.list` |
| Enable Shot Tracker | `plugin.enable shots` |
| Switch ball speed to mph | `plugin.set velocity units mph` |
| Check demolition records | `plugin.demos.stats` |
| Preview a session streak | `plugin.session.preview WLWWWWW` |
| End the preview | `plugin.session.preview off` |
| Keep sessions after closing | `plugin.set session keepResults true` |
| Show returning opponents only | `plugin.set rivals returningOnly true` |
| Hide your own row | `plugin.set rivals hideSelf true` |
| Hide notes | `plugin.set rivals showNotes false` |
| Reload a widget | `plugin.reload rivals` |

Demo preferences and records are separate from live play. See [widget previews](plugins/getting-started.md#preview-the-bundled-widgets) for testing without Rocket League.

## Reset commands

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

## Chat input

- Check the Stats API connection and close any overlay panel.
- If you changed Rocket League’s chat keys, exit RLOverlay and set `allKey` and `teamKey` in `chat.json` to match the game’s single-letter bindings.
- On Windows, release modifiers and turn off Caps Lock. Characters requiring AltGr or dead keys are unsupported.
- On Wayland, the compositor needs virtual keyboard support. On X11, builds need `xcb-xtest` and `xkbcommon-x11`. Check the console for unsupported characters.
- Each [chat message](widgets.md#chat) accepts up to 64 printable characters on one line.
