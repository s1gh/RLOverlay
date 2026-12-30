# RLOverlay · Live bot match checklist

Use this on your Linux setup. Start with a full 4v4, then restart the overlay and try a smaller match on the opposite team. If 4v4 is unavailable, use 3v3. A private match with bots is ideal. Local Exhibition is useful too, although the game may omit the match ID. Mark anything you cannot reproduce as skipped.

## Current test progress

- [x] Session Tracker recorded W W L across three games, with 67% wins, a best win streak of two and a current loss streak of one.

- [x] Velocity retained the peak speed after a pinch in Free Play. The first goal speed also appeared to match Rocket League.
- [x] Free Play detected the player. The saved account was recognized in later private matches.
- Captured `game.info` for Free Play (9), Custom Training (21), a private 3v3 (6) and a saved replay (6). The private match reported no explicit bot flags for any of the six players.
- The latest two saved runs reported zero invalid packets and zero disconnects. Only Scoreboard and Shot Tracker were enabled. The console cursor handoff improved on Hyprland.
- [x] Verified Session Tracker restart behavior with persistence on, off and switched back off, along with shot totals and the overtime clock.
- [x] The winning goal counted immediately. Leaving an unfinished match preserved the streak. Match stats reset for the next game, post-match highlights stayed steady and restarting at team selection kept the HUD hidden.
- [x] Velocity and Demolition Derby restored their records after restarting in the same match. Rematching reset the match records.
- [x] Déjà Vu showed seven individual bots in 4v4 and restored the selected player at the top when Hide myself was turned off.
- [x] Déjà Vu filtering worked. In 2v2, team changes reordered rows and spectating replaced the selected player with a bot.
- [x] Finishing the match as a spectator recorded no win or loss.
- [x] `game.info` reported `isSpectating` while watching. Demolition Derby and Session Tracker hid during live play.
- [x] Déjà Vu also hid while spectating.
- [x] Personal widgets stayed hidden from Spectate through Choose Team and returned after joining.
- [x] Starting as a spectator no longer flashed personal widgets. Restarting during post-match highlights kept Velocity steady and personal widgets hidden.
- [x] After the replay fix, pressing Ready during post-match highlights no longer left only Velocity visible.
- [x] During Change Team, personal widgets hid until joining a team. Déjà Vu restored the selected player at the top.
- [x] Velocity switched between km/h and mph. The settings pickers stayed in place.
- [x] All six widgets were visually checked at tall and wide extremes. Hidden widgets continued tracking, an interrupted edit resumed at the draft position and entering edit mode stopped flickering.
- [x] Reloading Shot Tracker kept it behind the open console.

**Next check**. Restart Rocket League while RLOverlay stays open. Check that the connection recovers and the selected player returns in a private match. Use the saved shortcut (`|` in this profile) wherever the checklist says F2.

The sections below are a reusable regression checklist. The summary above records the checks already observed on Hyprland.

## 1. Start a separate test profile

Close other copies of RLOverlay. From the project root, run the following in the same terminal for each launch. Keep the same test directory for both matches.

```sh
testdir="$PWD/build/bot-check"
mkdir -p "$testdir"
XDG_DATA_HOME="$testdir/data" ./build/rloverlay --settings \
  --layout-file "$testdir/layouts.json" \
  --diagnostics "$testdir/run-$(date +%s).json"
```

These checks use the default F2, F3 and F4 shortcuts. If you have saved other bindings, use those instead. This uses live game data. The test account selection, records, plugin preferences, layouts, shortcuts and diagnostics stay in `build/bot-check`. Normal launch settings are separate. Leave out `--preview` so focus behavior is real. If you configured a different WebPort, add `--port NUMBER`.

- [ ] Focus Rocket League. Settings opens on Player on the first run. From the main menu, look for the three steps under “Set up your player” on the Player page and check that all HUD widgets are hidden. If it stays disconnected in a match, check [Live data](README.md#live-data) before continuing.
- [ ] Choose **Back to game** and check that the entire menu is accessible. Enter **Free Play**. Look for **Player detected** in the top right with your name and platform. Settings should stay closed and you should still be able to drive.
- [ ] Press **F2** while the notification is visible. It should take you directly to **Player**. If you wait 10 seconds, the notification disappears and **F2 → Settings → Player** works as usual. Check your name and platform, then pick **This is me**. If your account doesn’t appear in Free Play, try a private match with bots.
- [x] Enable all six widgets in Settings → Plugins. Check Scoreboard, Shot Tracker, Velocity, Demolition Derby, Session Tracker and Déjà Vu. Set Déjà Vu’s **Returning opponents only** to off and match Velocity’s units to the game.
- [ ] Start a private match with bots. Check **Settings → Player** again. Your account should appear once. Report missing or duplicate accounts, selectable bots or placeholder IDs.
- [ ] During active play, wait a few seconds, open the console with F2 and run the commands below one at a time. Record the observed update rate, invalid packet count, detected monitor and shortcut status. Expect live mode, a rate near your configured PacketSendRate, zero invalid packets, the game monitor and **Player detected** with your name and platform. With all default shortcuts on Hyprland, expect 3/3 confirmed.

```text
status
player.list
player.status
plugin.list
```

### Compare Free Play, Custom Training and a bot match

Start RLOverlay at the main menu and leave it running. Enter each mode from the menu. Once you can drive, open the console and run `game.info`. For a bot match, wait until after kickoff. Copy the output or take a screenshot and label it with the mode. If a player notification is visible, wait for it to disappear before opening the console. No online opponents are needed.

- [ ] Check that `game.info` shows `freeplay` for playlist 9, `training` for playlist 21 and `match` for a private match. Scoreboard and Shot Tracker should only appear in the match.
- [ ] In Free Play, only Velocity should be visible among the six bundled widgets. Check that Session Tracker returns with the same results in the next match.
- [ ] While watching a saved replay, check that Velocity follows the ball speed when available. Leave the pointer below the console. Open the console, type `game.info` without clicking, then press Escape. The replay speed menu should stay closed and the speed should remain unchanged. Repeat with the pointer over the console and check that changing monitors releases keyboard input.

## 2. Full lobby and match play

- [x] Widgets stayed hidden in the main menu, loading screen and team selection, then appeared just before the countdown.

- [ ] Restart RLOverlay on **Choose Team** while both teams are empty. Confirm the HUD stays hidden until you join and appears at kickoff. Restart again during play and check that it returns immediately.
- [ ] **Déjà Vu** shows both teams in the correct colors. Compare all eight names and the 4 vs 4 totals (six names and 3 vs 3 if needed) with the in-game scoreboard. Check for duplicate names, missing slots, clipping, overlap with other widgets and text that is too small at your usual resolution.
- [x] Private 3v3 showed STEAM and YOU for the selected player. All five bots had separate rows, robot icons, BOT labels and dashes under Past Games.
- [ ] Toggle **Hide myself** in Déjà Vu. Only your row should disappear and the header should keep both team counts. Turn it off and check that your row returns to the top on both blue and orange.
- [ ] Run `rivals.list` and `player.opponents`. With only recognized bots, expect no identified opponents. Turn **Returning opponents only** on briefly, check that the widget hides when nobody qualifies, then turn it off.
- [ ] **Scoreboard** starts at the correct score and time. Check both teams’ goals, kickoff, the final seconds and overtime if it happens. The clock should stay legible without blinking. Compare after the next game update.
- [ ] **Shot Tracker** starts at zero. Compare the blue and orange totals to the sum of every player’s shots on each team, including bots. Check the share bar after shots on both sides.
- [ ] **Velocity** settles near zero for a stationary ball and changes in flight. Try a pinch. PEAK should retain the highest live speed you saw as the ball slows down. Either team can set a record.
- [ ] **First goal** is the most useful speed check. Note the exact speed and units shown by Rocket League and the GOAL value in Velocity after the replay. Later GOAL readings are the fastest goal so far. A slower goal should leave that value unchanged. Try switching km/h and mph once and check that all three readings change together.
- [ ] **Demolition Derby** counts one demolition when you demolish a bot. The victim name was confirmed in the private 3v3. Being demolished or watching bots demolish one another should leave your total unchanged. Run `demos.stats` to compare.
- [ ] If possible, get a second demo within 20 seconds of playing time. Look for ×2 and a refilled meter. Check that the meter empties and READY appears together after 20 seconds of play. Then get another demolition. The next combo should start at ×1 while the match total keeps growing.
- [ ] **Pause and replay** a goal without skipping, then skip a later replay. Déjà Vu keeps the last live roster visible. Shot Tracker hides during goal replays and returns at kickoff. Velocity stays visible and follows the ball without changing PEAK or GOAL. Scoreboard, Demolition Derby and Session Tracker stay visible during a recognized match goal replay. Check for duplicate scores, demos or records. The combo timer should freeze during replays, countdowns and actual pauses, then resume without refilling when the clock moves. Opening the online menu may leave the match clock running.
- [ ] **Session Tracker** should add one correct result when the match finishes if the game supplies a match ID, a winner and your team. Stay through the podium. Check the latest result on the right, streak, wins, losses and win rate. Returning to the menu should not count it again.

## 3. Restart and smaller lobby

- [ ] Note `demos.stats`, the session record, position of one moved widget and the active profile. Run `quit` in the overlay console, leave Rocket League running and repeat the launch command. Confirm the same selected account, enabled widgets, settings, layout, lifetime demo count and best combo. Session Tracker should start empty by default.
- [x] Enable **Keep results after restart** after recording a result. Restart RLOverlay and check the result returns. Turn the setting off and verify the result remains until the next restart.
- [ ] After restarting in the menu, check the console for **Player profile loaded** and **Waiting for game data**. On joining the next match, look for one automatic **Player detected** line with your name and platform. Run `player.status` to check the current result. Neither message should show your full account ID.
- [ ] Try 1v1 or 2v2 on the other team. Check that unused rows disappear, old names and icons clear, YOU moves to the correct side and no previous bots are counted as returning opponents. If convenient, also check a 3v3.
- [x] Match-specific statistics reset when rematching in the same lobby.
- [x] Velocity stays steady during post-match highlights.
- [ ] Watch two full highlight loops on the rematch screen. Check that widgets stay steady and the scoreboard stays hidden. Start a rematch and verify speed updates resume. Finish with the opposite outcome if convenient. Check that the streak changes and the earlier result survives between matches in the same run. A rematch in the same lobby is especially useful for testing resets.
- [ ] Optional third match. Leave before completion and check that an unfinished match does not create a result. If you can switch teams, spectate or change bots, compare the roster after the change. Skip unavailable controls.
- [ ] Return to the main menu. All HUD widgets should disappear after match teardown. Check both loading screens on the way out and back in. Try F3 twice in the menu and confirm the widgets stay hidden. F4 should still show them in the HUD editor. Cancel editing and check that they stay hidden until game data arrives.
- [ ] Optional reconnect. Leave the overlay running, restart Rocket League and start a match. Verify the connection recovers and the selected player is recognized without restarting the overlay.

## 4. Focus, controls and layout

These can be checked during warm-up or after the two matches.

- [ ] Open the console while driving. Type immediately without pausing or clicking the input. Escape should restore game control. Check that typing does not trigger actions in the game. Try `plugin.` with Tab and Shift+Tab, command history, and switching the animation profile twice without moving the pointer away.
- [ ] On Wayland, move from the console onto the game below it, then back. Click Settings, move outside the panel again and return. The cursor should stay visible and the tabs should respond. Close Settings with Done and verify that the game has control again. Repeat with Escape.
- [ ] Move the mouse to the other monitor. The HUD stays on the game display. On Hyprland, click another app there while the game remains visible. Check that you can type and click freely, including when the console was open. The HUD should stay on the game monitor and the console should release input. Repeat with Settings open. The same page should stay visible while you type into the other app. Scroll partway down Settings and move the pointer between the terminal and game monitors several times. Check that the panel stays visible and keeps its scroll position as the pointer returns.
- [ ] Switch workspaces **on the game monitor** or cover the game with another focused app there. The HUD should disappear immediately without fading. Shortcuts should not open the overlay in the other app. Return to the game and check that the console remains closed. Repeat with Settings open. Settings should return to the same page when Rocket League regains focus. Close it with Done and repeat. It should now stay closed.
- [ ] Toggle the HUD twice with F3. Mouse clicks should pass through visible widgets during normal play. Check Rocket League’s menus and game controls.
- [ ] Press F4. Move a widget, drag a corner, then Shift-drag a corner of Velocity. The ball should stay round as the panel switches between wide, compact and vertical layouts. At the narrowest, tallest size, release Shift and drag the right edge outward, then the top edge down. Check guides, text fit and undo. Press R to reset only its size, Shift+R for size and position. Check that edit controls disappear after saving. **Escape saves** in the editor. Use **Cancel** to discard.
- [ ] Hide one widget with H and save. For example, take a shot while Shot Tracker is hidden. Restore it in the editor and check the current total. On Hyprland, move a widget and move the pointer to another monitor. The editor should stay open with the unsaved position intact. Switch workspaces mid-edit and return. The editor should reopen automatically at the draft position without briefly showing the saved layout. Cancel should still restore the saved position.
- [ ] If convenient, move Rocket League between DP-2 and DP-3. Check `status`, console centering, the correct per-monitor layout and placement when moving back. Skip any hardware changes you cannot easily make.
- [ ] Try Competitive, Balanced and Quality during a demo or speed record. Check that Competitive removes widget motion and the other profiles animate. Note any obvious input lag, flicker or stutter and what triggered it. No benchmark run needed.
- [ ] Optional, in this test profile only. Try your preferred console binding, restart and confirm it persists. Check that canceling a data-reset confirmation leaves the values unchanged. Clearing the selected account and reselecting it should restore the same records.

## 5. What to report

A short summary is enough. Include the mode (private or Exhibition), launcher, team sizes, configured and measured update rates, and any failed or skipped items. Prioritize these observations.

1. Did only your account appear in the picker, and did it survive restart?
2. What did the full roster look like? Include a screenshot if possible. Did the rows clear in a smaller game?
3. What were the first goal’s in-game speed and Velocity GOAL value, including units?
4. Did demolishing a bot count exactly once? Did the victim name and combo timer behave correctly?
5. What did Session Tracker show before and after each match?
6. Were there focus, shortcut or layout issues? Give the exact sequence and monitor.

If the session stays unchanged, try `events.watch StateUpdated` for a moment during the next match, then `events.stop`. Check whether a `matchId` field is present. To inspect a finish, use `events.watch MatchEnded` and keep the console visible when the game ends, if practical. Look for `matchId`, `winner` and `won`. Only one event can be watched at a time, and the console only prints watched payloads while visible.

Close the overlay normally with `quit` to finish the diagnostic file. If something fails, share the relevant screenshot or diagnostic filename. Redact account and match IDs. Keep the database and plugin data files private.

## Save for human matches

Cross-platform identification of other accounts, teammate tracking, joining and leaving mid-match, a bot being replaced by a human, same-match reconnects, notes following the right person, returning opponents across matches and the gold highlight all need real players for live confirmation. Rare awards can wait until they occur naturally. Other operating systems and formal timing benchmarks are separate checks.
