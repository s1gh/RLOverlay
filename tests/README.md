# RLOverlay · Private match checks

[Build and test](../docs/development/README.md) · [Benchmarks](#benchmarks)

## Current test progress

### Windows borderless mode (2026-12-31)

- [x] Focusing Rocket League opened the console automatically with `--console`.
- [x] The console accepted `status` without a click.
- [x] Clicking Play outside the console reached the game.
- [x] F2 closed the console and restored game input.
- [x] F2 reopened the console.
- [x] After enabling the Stats API and restarting Rocket League, `game.info` reported Free Play (playlist 9), live updates at 60.0 Hz and one player.
- [x] Settings detected the player in Free Play and accepted the account selection.
- [x] After restarting RLOverlay, the account and Settings tab focus styling looked correct.
- [x] In Free Play, outside clicks on both the console and Settings kept the cursor available.
- [x] Alt+Tab hid the overlay. Notepad accepted typing and F2, F3 and F4 did not trigger overlay actions. Returning restored the unfinished console command. Closing the console restored game input immediately.
- [x] F4 opened the editor. Moving, resizing, snapping, resuming a draft after Alt+Tab and saving the layout all worked.
- [x] The updated editor and focus styling felt much better in the Windows retest.
- [x] Closing Settings with X and opening the console with F2 no longer flashed the previous Settings frame.
- [x] The open panel stayed visible when switching to an app on the second display.
- [x] Starting with the console open in Free Play no longer flashed the screen when the Stats API connected.
- [x] With Free Play already running, the first WebSocket request was closed by the server after 26 ms. Attempt 9 connected after 16,133 ms in total with the original two-second retry delay.
- [x] The Free Play launch felt faster with shorter handshake retries. No new timing was recorded.
- [x] With the console closed, moving Rocket League to the other monitor and reopening the console placed it on the game display. The game could not be moved with the console focused.
- [x] The HUD followed Rocket League in both directions between 1080p and 1440p. The console fit both screens and no widgets remained on the previous display.
- [x] In a private match with bots, clicking outside the console and Settings kept the cursor available. Closing Settings restored game input immediately.
- [x] During a goal replay, `|` opened the console and `status` worked immediately without a click. The cursor stayed controllable and Escape restored game input without flicker.
- [x] After using the second display and clicking back into the overlay, `|` closed and reopened the console without another click. Closing the console returned focus to Rocket League.
- [x] The Stats API reconnected after restarting Rocket League with RLOverlay running. The HUD and shortcuts initially stayed inactive until Alt+Tab restored both.
- [x] After the Windows focus fix, the HUD and shortcuts recovered on a game restart without Alt+Tab. The console appeared early over the small Rocket League splash screen.
- [x] With `--console`, the console stayed hidden through the splash and the titled black startup window, then opened once when Rocket League filled the monitor.
- [x] The standalone Windows typing test verified all 13 characters of `Amazing Save!` in three runs (614 ms, 611 ms and 612 ms).
- [x] The Windows Unicode probe received F8 and requested two G presses and releases at 250, 271, 291 and 312 ms. The Rocket League chat field stayed empty.
- [x] The Windows probe with `--game --scan` typed `gg` in Rocket League chat at the default timing.
- [x] The Windows probe with `--game --scan --phrase` typed `Good Luck, Have Fun!` correctly, including case and punctuation.
- [x] The live Windows Chat plugin worked with scan codes at 20 ms per press and gap. Typing felt slow.
- [x] In a private bot match, `Good Luck, Have Fun!` sent once with all characters intact at 5 ms per press and gap.
- [x] Velocity hid on the final scoreboard. Team Shots, Déjà Vu and Demolition Derby still appeared alongside Session Tracker.
- [x] All six widgets stayed visible during goal replays. Team Shots kept the last live totals and updated again when play resumed.
- [x] With default visibility, all six widgets hid on the podium and final scoreboard and returned for the rematch. Session Tracker counted the previous result.
- [x] With visibility overrides, only Velocity appeared in Free Play and only Session Tracker appeared on the final scoreboard. All six widgets appeared in matches and goal replays.
- [x] Both overrides survived an RLOverlay restart. **Reset visibility** restored Matches and Goal replays only for each widget.
- [x] Mixed DPI scaling worked on both monitors. HUD placement, console and Settings click targets, and F4 editor dragging and resizing worked on each display.
- Known limitation: closely spaced widgets can overlap when changing from 1440p to 1080p on the same monitor. Reposition them in the editor if needed.
- Skipped monitor disconnection and reconnection testing.
- [x] Win+D hid the widgets. After restoring Rocket League, Esc did not open the pause menu until the game regained focus. Clicking inside the game restored the HUD.
- [x] In windowed mode, widgets followed Rocket League as it moved and scaled correctly when the in-game resolution changed.
- [x] In windowed mode, console typing, Settings input and scrolling, title bar dragging with panels open and F4 editing worked. Cancelling edits and returning to borderless restored the original layout.
- [x] PresentMon on the 165 Hz Odyssey G50A, 3 rounds of 15 seconds per case, 120 Hz simulated packets. Scoreboard and Team Shots only. Balanced P99 was 3.337 ms versus 3.299 ms baseline, with a median paired increase of 0.037 ms. All 15 captures used Composed Flip.
- [x] The initial all-widget run left Demolition Derby idle. The revised scripted workload triggered effects on all six widgets in offscreen Balanced and Quality tests.
- [x] All six widgets animated in every Balanced trial on the 165 Hz Odyssey G50A (3 rounds, 15 seconds per capture, 120 Hz scripted feed). Each trial logged 474 animation starts including 154 for Demolition Derby. Median paired P99 increased by 0.055 ms over baseline and 0.050 ms over the same updates without motion. All 16,165 animated present intervals were below 6.06 ms, with a maximum of 4.575 ms. The single 9.156 ms gap occurred in the listener-only trial.
- [x] Quality under the same conditions triggered all 474 animations per trial and averaged 359.98 presents/s. Median paired P99 increased by 0.078 ms over baseline and 0.026 ms over the same updates without motion. The longest of 16,173 animated intervals was 4.521 ms. All 15 captures used Composed Flip. These measurements cover scripted activity, with GPU headroom and live-match stability still untested.
- [x] Windows offscreen resource check recorded CPU and working-set samples for Competitive, Balanced and Quality. GPU counters were unavailable in the test sandbox.
- [x] Windows performance passed on the 165 Hz setup with all six widgets. Across three rounds, Competitive, Balanced and Quality added 0.032, 0.062 and 0.050 ms respectively to median paired p99 present intervals. Average overlay CPU stayed below 0.6% and peak working set below 69 MiB. System GPU increased by 0.18–0.27 percentage points. Windows provided no valid per-process GPU readings for RLOverlay.

### Hyprland checkpoint

**2026-12-31 · Hyprland · Private match testing complete for this checkpoint.** These results cover the tested desktop with DP-2 (2560 × 1440) and DP-3 (1920 × 1080). Use the sections below for targeted regression checks when a related feature changes. See the [roadmap](../docs/development/roadmap.md#validation-and-remaining-work) for outstanding work.

### Connection and match visibility

- [x] Free Play detected the selected account. A later private match recognized it again. Restarting Rocket League with the overlay running reconnected the feed and detected the player.
- [x] Captured `game.info` at about 60 Hz in Free Play (playlist 9), Custom Training (21), a private match (6) and a saved replay (6). The private 3v3 reported no explicit bot flags. Playlist ID alone cannot distinguish saved replays.
- [x] Main menu, loading and empty team selection hid the HUD. Restarting on Choose Team kept it hidden. Widgets appeared around the first countdown.
- [x] Spectating hid personal widgets without flashing them. Scoreboard, Shot Tracker and Velocity stayed available. Switching teams hid personal widgets until joining again.
- [x] Goal replays kept the roster stable. Post-match highlight loops stopped changing Velocity and flickering the HUD. Ready and rematch transitions restored the expected widgets and reset match stats.

### Widget behavior

- [x] **Scoreboard and Shot Tracker** matched game totals. The clock counted up in overtime and widgets stayed visible.
- [x] **Velocity** retained a pinch peak, showed goal speed and switched between km/h and mph. The first goal appeared to match the game. Restoring defaults kept placement, size and match stats.
- [x] **Demolition Derby** showed the victim, combo stages and progress through replays and countdowns. Restarting during a match restored saved demo and Velocity records.
- [x] **Session Tracker** recorded W W L as 67%, best streak two and loss streak one. Default restart cleared the session. Enabling persistence kept results across restarts. Switching it off kept the current run.
- [x] A winning goal counted immediately, including in overtime. Leaving unfinished or finishing as a spectator preserved the record. Switching teams used the final team for the result.
- [x] **Déjà Vu** showed separate bot rows in 2v2, 3v3 and 4v4. The selected player returned to the top after unhiding. Team counts included hidden rows. Team swaps and bot substitutions refreshed the roster. The widget hid while alone, spectating or filtering for returning opponents with no matches.

### HUD, input and plugins

- [x] Chat sent All and Team messages and Auto GG in private matches on Hyprland. Confirmed `Good Luck, Have Fun! :)` and `ÆØÅ æøå @ # <3` with the Norwegian keyboard layout.
- [x] On Hyprland, main menu clicks worked outside both the console and Settings. Free Play retained cursor control outside the console.
- [x] Console keyboard focus and cursor handoff to Settings worked on Hyprland. Moving the pointer to the second monitor kept the HUD on the game screen. The pipe key typed normally outside the game and toggled the console on return.
- [x] All three shortcut changes survived restart. Conflicts restored the saved binding. Restoring defaults returned F2, F3 and F4.
- [x] All six widgets were visually checked at tall and wide sizes. Hidden widgets kept tracking. Interrupted edits resumed at the draft position. Entering and leaving edit mode stopped flickering.
- [x] The HUD followed the game between monitors. Copying a named preset retained placement, scale and visibility. Deleting the active copy switched to default and left the original intact after restart.
- [x] Reloading one plugin and then all plugins retained live values and layout without drawing above the console. Disabling and re-enabling Demolition Derby preserved its records and placement.

### Account and data boundaries

- [x] Resetting the best combo kept 33 lifetime demolitions. Resetting the lifetime count cleared the total. Resetting all demo records also cleared the live widget. Resetting the session preserved demo data.
- [x] Canceling a reset kept one demolition and a best combo of one. Both survived a restart, clearing the player selection and reselecting the same account.
- [x] Clearing encounter history preserved demo records. A bot-only lobby had no identified opponents, so removal of real prior meetings still needs multiplayer verification.
- [x] Clearing Demolition Derby storage through **Manage all accounts** kept the player selected and returned zero after restart. This run used one account.

### Follow-up

- [ ] If console lag recurs after the layout and logging changes, note whether it was the first open and capture frame times. The original in-game hitch remains unconfirmed.
- [ ] Check real opponent history, notes and human substitutions in multiplayer. See [Save for human matches](#save-for-human-matches).

## Repeat a targeted check

Close other copies of RLOverlay. From the project root, run the following in the same terminal for each launch. Keep the same test directory for both matches.

```sh
testdir="$PWD/build/bot-check"
mkdir -p "$testdir"
XDG_DATA_HOME="$testdir/data" ./build/rloverlay --settings \
  --layout-file "$testdir/layouts.json" \
  --diagnostics "$testdir/run-$(date +%s).json"
```

These checks use the default F2, F3 and F4 shortcuts. If you have saved other bindings, use those instead. This uses live game data. The test account selection, records, plugin preferences, layouts, shortcuts and diagnostics stay in `build/bot-check`. Normal launch settings are separate. Leave out `--preview` so focus behavior is real. If you configured a different WebPort, add `--port NUMBER`.

Use `status` to check the monitor, shortcut registration and connection. Run `game.info` for mode, phase, update rate and recent HUD transitions. Use `player.status`, `player.opponents` and `plugin.demos.stats` to compare account data before and after changes.

For an overtime check, let a private match without bots reach 0–0, then score the winner. For roster changes, start with a full bot lobby, switch teams, spectate and rejoin. For reset tests, use only the isolated profile above.

If the session stays unchanged, try `events.watch StateUpdated` for a moment during the next match, then `events.stop`. Check whether a `matchId` field is present. To inspect a finish, use `events.watch MatchEnded` and keep the console visible when the game ends, if practical. Look for `matchId`, `winner` and `won`. Only one event can be watched at a time, and the console only prints watched payloads while visible.

Close the overlay normally with `quit` to finish the diagnostic file. If something fails, share the relevant screenshot or diagnostic filename. Redact account and match IDs. Keep the database and plugin data files private.

## Save for human matches

Cross-platform identification of other accounts, teammate tracking, joining and leaving mid-match, a bot being replaced by a human, same-match reconnects, notes following the right person, returning opponents across matches and the gold highlight all need real players for live confirmation. Rare awards can wait until they occur naturally. Other operating systems and formal timing benchmarks are separate checks.

## Benchmarks

Build Release, close RLOverlay and use the same replay, display settings and FPS cap for every trial. Run commands from the repository root.

- **Windows** — put the x64 PresentMon console executable at `build-msvc\PresentMon.exe` and run `.\benchmark.cmd`.
- **Linux** — use an X11 or XWayland game window. The HUD can run under Wayland.
- **Without a game** — use the offscreen check below. It measures overlay work only.

```sh
python tools/benchmark.py --offscreen --rounds 1 --seconds 5 --warmup 1
python tools/motion_benchmark.py
```

For in-game tests, run one command and switch back to Rocket League within ten seconds. Keep it focused. Use simulated stats for a repeatable workload or [enable live stats](../docs/setup.md) for the second command.

```sh
python tools/benchmark.py --simulate-hz 120 --seconds 15 --rounds 3
python tools/benchmark.py --rounds 3 --seconds 60
```

Read `build/bench-*/report.txt` and `results.json`. Inspect the raw CSVs for outliers. Compare p99 and p99.9 game frame times against the baseline across rounds. Widget paints and presentation intervals cannot establish input latency.

<details>
<summary>Manual comparison and reporting</summary>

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

</details>
