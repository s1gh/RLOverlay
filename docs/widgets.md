# Bundled widgets

[RLOverlay](../README.md)

Run commands from the repository root. In Windows PowerShell with the Visual Studio build, use `.\build-msvc\Release\rloverlay.exe` wherever you see `./build/rloverlay`.

## Bingo

Enable **Plugins → Bingo** in the launcher. Select your Rocket League account for automatic tracking. All players need the same [Bingo server](../server/README.md). Open **Edit connection** to change your saved details. Enter its public address, for example `wss://your-host/v1/ws`, and a display name. The launcher remembers the address and display name locally. Enter the shared server password if required. The password stays in memory for reconnects and is cleared from the form if you change the address. Re-enter it when you reopen the settings page if the field is empty.

The launcher masks the address, password and room code. Use **Copy code** to invite a friend without displaying the code. Clipboard managers and desktop notifications can still show copied text on stream. A first-run address can also be supplied in `RLO_BINGO_URL`. For development on the same PC use `ws://127.0.0.1:3000/v1/ws`.

Before creating a card, pick the **Playlist** you plan to play and a **Difficulty**. Defaults are 2v2 and Standard. The playlist determines which objectives can appear. For example, 1v1 excludes assists and teammate plays. The selection does not change your Rocket League queue or restrict which live matches count. Joining a friend uses their settings.

**Casual** skips advanced mechanics and rare highlights in the bundled deck. **Standard** includes two mechanics and two highlights. **Challenging** includes four mechanics and three highlights. You’ll get at most one pinch challenge and one flip reset challenge per card. A rematch favors different objectives from the previous card.

Choose **Solo** and click **Start solo** to play alone on the server. Your private card opens immediately. Complete a row, column or diagonal to win. The center is free.

For multiplayer, choose **Co-op**, **Versus** or **Lockout**, then click **Create room**. Share the six-character code with friends. They select **Join room** beside the Overview and Visibility tabs, enter the code and confirm. Cancel returns to the previously selected mode. Once everyone is present, the host selects **Start game** before queuing for a new Rocket League match.

- Co-op pools progress for two or three players. A shared win counts once. A square marked * must be completed by one player in one match.
- Versus gives two players identical layouts and independent progress. In both Versus and Co-op, a row, column or diagonal wins.
- Lockout awards each square to the first player the server accepts. Red squares belong to your opponent. Claim 13 to win.

Each card has at most one automatic challenge per stat. Single-match and cumulative targets share a slot, as do ordinary and overtime wins. Claim personal challenges only when you’re involved. An open-net miss or own goal counts if it’s yours. Both players can claim a double whiff if they both went for the same ball and missed. Team results such as a comeback win can count for teammates.

Some blue squares can also complete automatically, including a first goal, an epic save and a two-goal comeback to a tie. Hover over a square for the exact condition. If Rocket League omits an event, you can still claim that square yourself.

Left-click a blue-outlined square to claim a manual challenge. Green squares are complete. Right-click your own manual claim to undo it before the game ends. You can click the launcher card while a game is in progress. The HUD accepts clicks after the match and in the detected game menu. Disable **Visibility → Post-match** to keep the card off those screens.

**Match Point** marks the squares that would complete a line. A gold underline on a blue square means you can claim it manually. **Rival Match Point** warns when your opponent is one away. A 12–12 Lockout shows **Sudden Death**. Friend activity briefly replaces the card footer. Turn it off in **Edit connection**. In Co-op, automatic totals are shared and only manual claims name the contributor.

When you win, a short trophy animation plays inside the card. Competitive mode and `--no-motion` go straight to the result. Gold highlights your winning line or Lockout squares. Once the result appears, the card is locked. In Solo, choose **Play again** to deal a new card.

In Versus and Lockout a loss highlights the opponent’s winning squares in red, then shows a broken shield and the result. In **Plugins → Bingo**, either player can select **Rematch**. The other player selects **Accept rematch** to deal a fresh card in the same room. The invitation can be canceled until accepted. In Co-op, everyone selects **Rematch** or **Play again**. You can withdraw your vote until the last player agrees. A disconnected player must reconnect to vote.

The results panel shows the winning objective, elapsed time from the deal, distinct matches observed, and each player’s automatic and manual squares. Solo shows the free center separately in the square count. Multiplayer claim totals exclude it. Choose **Final card** to inspect the board and **Results** to return. Co-op credits a shared objective to the player whose update completed it. The Versus and Lockout series score stays with the room through rematches and reconnects. Create a new room to start at zero. Update the server and each player’s app for all features.

Only join a server you trust. It receives the display name, room actions, a room-specific match identifier and personal totals for goals, assists, shots, saves, demos, score, overtime and wins. Automatic progress begins with a newly observed match start. The client reconnects to the same room after a temporary disconnect. Leaving, disabling Bingo or quitting RLOverlay discards the private reconnect token. The server reserves disconnected seats, so create a fresh room if someone leaves permanently.

## Goal Detail scoreboard

The Scoreboard starts at the top center of the game area. Saved layouts take priority. To restore the new position and size, press **F4**, select Scoreboard, press **Shift+R**, then press **F4** to save. The widget covers the game HUD visually. Adjust its size in the editor if your game uses a different HUD scale.

The wings show team shots and saves. The white line marks the current time on a five-minute countdown. Blue circles and orange diamonds mark the last 32 goals observed by the overlay. A ring and timestamp identify the latest goal, with the scorer on the left and speed in km/h on the right. Overtime counts up in gold with the cursor at the end of regulation.

The overlay uses the most recent match clock when a goal arrives. Joining mid-match gives you the current score but no earlier goal events. Reloading the plugin preserves observed goals until the match resets. Very narrow, tall or wide layouts show just the score and clock.

## Try all six widgets

Only Scoreboard (`scoreboard`) starts enabled. Turn on Shot Tracker (`shots`) in **Settings → Plugins** to see shot share. Scoreboard appears when the match clock and both scores arrive. During goal replays, Shot Tracker keeps the last live shot totals for blue and orange, and Déjà Vu keeps the last live roster until play resumes.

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

The optional [Déjà Vu widget](../plugins/rivals) groups up to eight players by team. Platform icons from RLToolkit identify Steam, Epic, PlayStation, Xbox and Switch accounts. **YOU** and **ALLY** mark your own slot and teammates. Each bot gets its own row with a robot icon and **BOT** in the platform column. Bots have no past-game count. A dash means the information is unavailable.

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
