# Lua events and game commands

[RLOverlay](../../README.md) / Plugins

[Tutorial](getting-started.md) | [Manifest and layout](manifest.md) | [Visibility](visibility.md) | [Settings and data](settings.md) | **Events**

## Lua subscriptions

Register `rl.on(name, callback)` when your plugin loads. Names are case sensitive. Return a table of label updates or nothing.

| To display | Use |
| --- | --- |
| Score and clock | `MatchChanged` |
| Live speed | `StateUpdated` |
| Shot totals | `TeamShotsChanged` |
| The latest scorer | `GoalScored` |
| A clean slate for a new match | `MatchReset` |

[Player data](#reading-match-and-player-data) · [Match phases](#match-phases) · [All events](#event-reference) · [Raw packets](#raw-packets) · [Game commands](#commands)

```lua
rl.on("StateUpdated", function(state)
    if state.ball.speed then
        return {speed = math.floor(state.ball.speed + 0.5)}
    end
end)
```

Use `MatchChanged` for scores and whole seconds. It excludes ball speed to avoid updates on every frame.

Callbacks run in registration order. The plugin receives `Loaded` once on load or reload, even outside a match. If a snapshot exists, the host then sends the current values for subscribed `StateUpdated`, `MatchChanged`, `TeamShotsChanged` and the live roster handlers `RosterChanged` and `OpponentsChanged`. Historical goals and encounters are never replayed. Use `fadeMs: 0` for a steady clock.

Use `events.list` for topics or `events.list all` for every watchable event. Filter by name, topic or requirement with `events.list boost` or `events.list spectator`.

Run `events.watch GoalScored` to see one event’s JSON while the console is visible. Stop with `events.stop`. Inside a handler, use [`rl.debug("Event:", event)`](getting-started.md#log-to-the-console).

```lua
rl.on("GoalScored", function(event)
    if event.scorer and event.scorer.isMe then
        return {title = "YOUR GOAL"}
    end
end)

rl.on("OpponentEncountered", function(event)
    local p = event.player
    if p.previousMatches and p.previousMatches > 0 then
        return {title = (p.name or "Opponent") .. " ×" .. p.previousMatches}
    end
end)
```

### Reading match and player data

- `rl.match()` always returns a table with `mode` and `phase`. The optional `winner` is the team index when `Game.bHasWinner` is true and `Game.Winner` matches a unique team name. The optional `playlistId` is the raw `Game.PlaylistId`. Before a snapshot arrives, other fields can be nil. Snapshot fields include `matchId`, `seconds`, `isOvertime`, `isReplay` and `score.blue` / `score.orange`.
- `rl.recent_goals()` returns up to 32 goals observed with a match clock, oldest first, including goals scored while your plugin was disabled. Each entry has `seconds` and, when available, `isOvertime`, `scoringTeam`, `name` (scorer) and `speed` (km/h). Read it on `Loaded` to rebuild a timeline. Reloading does not replay `GoalScored` callbacks. An empty list can mean the overlay joined mid-match.
- `rl.players()`, `rl.teammates()` and `rl.opponents()` return one-based lists. Team filters require a selected player in the roster. `rl.me()` returns that player or nil. `rl.player_id()` returns the selected account ID even outside a match.
- Player fields include `shortcut`, `id`, `platform` (the account ID prefix, such as `Steam`), `name`, `team` (0 blue, 1 orange), `isMe`, `isTeammate`, `isOpponent`, `isBot`, `previousMatches`, `score`, `goals`, `shots`, `assists`, `saves`, `touches`, `demos` and `boost`. Unknown fields are nil. Identity uses the full account ID or a unique roster match using the available name, team and shortcut. Ambiguous names stay unresolved. Only identified opponents have encounter history. Other valid IDs report zero. The optional `isBot` field uses `bBot` when present. When the flag is missing, a named player with the shared `Unknown|0|0` ID is treated as a bot. This fallback comes from observed behavior and does not create a persistent account.

Player snapshots can also include `speed`, `isSupersonic`, `isBoosting`, `isOnGround`, `isOnWall` and `isDemolished`. Availability depends on your role. A missing flag is nil.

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

## Event reference

Events carry `matchId` when known. Use `MatchChanged` for the score. Goal notifications and score updates can arrive in either order, so adding a point yourself can double-count a goal.

| Event | Fields and timing |
| --- | --- |
| Loaded | Once when the widget loads, before any cached snapshot |
| SettingsChanged | Current settings keyed by name |
| MatchReset | Match storage has cleared on a match change, disconnect or replay load |
| Preview | Sample match data when the host previews the widget |
| BingoState | RLOverlay sends this event directly to the Bingo widget. It includes the card, players, progress, local player index (`me`), connection status and animation flags. Other widgets do not receive it. |
| Connected, Disconnected | Live connection status changes |
| IdentityChanged | `id` is empty when cleared |
| HistoryReset | `id` identifies the account whose encounter history was cleared. Opponent counts are already refreshed. |
| StateUpdated, ClockUpdated | Match snapshot on every update with `ball.speed` and last-touch `ball.team` when known, or just `seconds` and `isOvertime` on clock packets |
| MatchChanged | First match snapshot and subsequent snapshots where the clock, score, match ID, phase, overtime or replay flags changed. `seconds` is rounded down to a whole second |
| TeamShotsChanged | Initial `blue` and `orange` shot totals and subsequent changes. Includes bots and players without account IDs. Freezes during a goal replay, refreshes on the next live snapshot and follows playback in saved replays. |
| RosterChanged | First live roster, first live snapshot after replay and changes to player IDs, names, teams or bot flags. Read `rl.players()` for both teams. Stat updates and list reordering alone do not trigger it |
| OpponentsChanged | First live roster and subsequent changes to opponent IDs or encounter counts. Read `rl.opponents()` for the current list. Replay snapshots are ignored. The first live roster after replay is sent again |
| MatchCreated, MatchDestroyed, MatchPaused, MatchResumed, PodiumStarted | Game lifecycle notifications |
| MatchStarted | First initialization or round start for a match |
| MatchPhaseChanged | `previousPhase` and `phase` from the transition above |
| MatchAbandoned | MatchDestroyed after an observed start without MatchEnded, a winner flag or podium. A disconnect alone never triggers it. This means the result is unknown and says nothing about intent or a loss |
| CountdownStarted, RoundStarted | Each kickoff |
| OvertimeStarted | First observed live overtime snapshot per match, with the same fields as StateUpdated |
| MatchResult | Personal result with `matchId`, `winner` and `won`. See [count a personal result](#count-a-personal-result). |
| MatchEnded | Winning team index `winner`, team name `winnerName` from the latest team snapshot and last observed live `score`, when known. `won` is true for a win, false for a loss and nil when the local team or winner is unknown |
| TeamScoreChanged, ScoreEqualized, LeadChanged | `previousScore` and `score`. Taking a lead includes `team`. Initial snapshots establish a baseline |
| PlayerJoined, PlayerLeft | `player` from the roster packet, enriched where possible |
| OpponentEncountered | `player` once per identified opponent per match, including first meetings. Changing identity restarts detection |
| PlayerStatsChanged | `player` and `delta` with only changed score, goals, assists, shots, saves, touches or demos |
| PlayerRespawned | `player` when the observed demolition flag changes from true to false |
| BoostPickedUp | Spectator only. `player`, `amount`, `type` (`BoostType_Pad` or `BoostType_Pill`) and `location` |
| BoostGained, BoostConsumed | `player` and positive `amount` for the net increase or decrease between samples |
| BoostDepleted, BoostFull | `player` once on reaching 0 or 100 respectively |
| PossessionChanged | `previousTeam` and `team` when the last touch changes sides. Optional `touch.player` and `touch.ball` from a matching hit within 250 ms |
| BallHit, FirstTouch | `players`, `ball.speed`, `ball.previousSpeed`, `ball.location`. First touch fires once after each round start |
| BallTouch | `player` and `amount` when the game credits one or more touches |
| CrossbarHit | `ball.speed`, `ball.location`, `ball.lastTouch` and `impactForce` from the first contact in a group |
| CrossbarContact | Same fields as CrossbarHit for every live crossbar packet |
| GoalScored | `scorer`, `assister`, `scoringTeam`, `concedingTeam`, `ball`, `modifiers`, previous round duration (`roundSeconds`) and latest `isOvertime` when available |
| FirstGoal | Same payload as GoalScored, once after observing the initial countdown or a round start at 0–0. Skipped if the opening goal cannot be established |
| Goal, Win | `stat`, `player` and optional `other` for the scorer or each winning player |
| StatAwarded | `stat`, `player`, optional `other` for awards without a dedicated event |
| Shot, Save, EpicSave, Assist | Award fields plus optional `ball` on Shot, `shot` on saves and `goal` on Assist |
| Center, Clear, BicycleHit, FlipReset, HatTrick | Same fields as StatAwarded when Rocket League sends that exact award name |
| AerialGoal, BackwardsGoal, BicycleGoal, LongGoal, TurtleGoal, OvertimeGoal, PoolShot, HoopsSwishGoal, OwnGoal | `player`, `stat` and optional `other` from the exact statfeed award. Availability depends on the game and mode |
| MVP, Playmaker, Savior, HighFive, LowFive | `stat`, `player`, optional `other` for the matching statfeed name |
| PlayerDemolished | `attacker`, `victim` and, when identifiable, `isSelfDemo` and `isTeamDemo` |
| GoalReplayStarted, GoalReplayWillEnd, GoalReplayEnded | GoalReplayStarted includes the previous `goal` if observed within 10 seconds in the same play |
| ReplayCreated | `fileName`, `date` when a Match History replay loads. This does not report a file save |

Speeds pass through unchanged. The [Stats API](https://www.rocketleague.com/developer/stats-api) lists Unreal units per second for snapshot and goal speeds. Velocity and Scoreboard treat those numbers as km/h based on observed gameplay. Replay and disconnect boundaries reset player comparisons.

### Boost changes

For a meter, read `rl.me().boost` on `StateUpdated` so the display follows kickoffs, respawns and mid-match joins. This example uses a text label named `value` and a [fill bar](manifest.md) named `meter`.

```lua
rl.on("StateUpdated", function()
    local me = rl.me()
    local boost = me and me.boost
    return {
        value = boost or "—",
        meter = {visible = boost ~= nil, fill = (boost or 0) / 100}
    }
end)
```

Use `BoostGained` and `BoostConsumed` for changes. A rise from 95 to 100 fires `BoostGained` with `amount = 5` and `BoostFull` once. Either pad can cause that change. Only `BoostPickedUp` identifies the pad. Kickoff and detected respawn refills to 33 are excluded.

In a live match, a reading of 1 followed by an omitted `Boost` field is treated as zero for your selected player. This estimate can differ briefly from the game HUD. Other missing readings stay nil. Raw packets are unchanged.

### Check boost visibility

1. Select your account, join a match and run `boost.info start` in the F2 console.
2. Close the console, spend boost down to zero, then collect a full pad.
3. Run `boost.info` for a live summary or `boost.info stop` to finish. Starting again clears the counts.

`Boost 300/300` means all 300 player samples had a valid value, including zero. `Raw changes` compares consecutive readings. `Your events` includes inferred depletion. `Bot pairs` counts comparisons using a unique bot name on the same team. Duplicate names break the comparison.

For your car, `1 → 30 missing → 12` means 30 consecutive samples omitted `Boost` between readings of 1 and 12. A `?` means there was no adjacent reading. The last six gaps are shown. Explicit zero and `false` values count separately from missing fields.

The [Stats API](https://www.rocketleague.com/developer/stats-api) marks the `BoostPickup` packet and the `Boost` and `bBoosting` player fields as spectator-only. In live tests, the selected player and a bot teammate had boost readings. Opponents had none. Check visibility in your own match before relying on teammate data.

### Award names and verification

The [official StatfeedEvent reference](https://www.rocketleague.com/developer/stats-api) gives examples such as `Demolish` and `Save`. It does not enumerate all possible awards. RLOverlay matches the exact `EventName`, independent of the localized `Type`. Live matches confirmed `MVP`, `HatTrick`, `Savior`, `AerialGoal`, `LongGoal` and `BackwardsGoal`. `Playmaker`, `HighFive` and `LowFive` still need live confirmation. Check `event.stat` in a `StatAwarded` handler for other names. Awards can arrive after MatchEnded.

`MatchPhaseChanged`, `FirstGoal` and `MatchAbandoned` are local interpretations. They have no corresponding raw packet. Observation gaps can cause missed milestones. The game can omit MatchGuid outside online and LAN play. The decoder also accepts lowercase envelope keys, stringified data and `ReplayWillEnd` as compatibility inputs.

### Goal awards

Use `GoalScored` to print the modifiers for one goal. Each matching award sets a key to true. Missing keys mean no matching award was observed.

```lua
rl.on("GoalScored", function(goal)
    rl.log("Goal modifiers", goal.modifiers)
    if goal.modifiers.AerialGoal then return {title = "AERIAL GOAL!"} end
end)
```

Possible keys are `AerialGoal`, `BackwardsGoal`, `BicycleGoal`, `LongGoal`, `TurtleGoal`, `OvertimeGoal`, `PoolShot` and `HoopsSwishGoal`. A separate `FlipReset` does not prove a flip reset goal.

RLOverlay matches awards to the scorer within 100 ms before or after the goal. `GoalScored` and `FirstGoal` can wait 100 ms for late awards. An `Assist` can wait up to 100 ms for the goal and then share that delay. A replay, kickoff, winner snapshot or match end can end the wait early. `MatchResult` can arrive before the overtime goal callback. Raw packets and individual modifier callbacks arrive immediately.

### Ball and shot details

`goal.ball.speed` comes from `GoalSpeed`. When `goal.ball.location` is present, its `z` field gives impact height. On goals and crossbar contacts, check `ball.lastTouch` before reading its optional `player` or `speed`. The last player to touch the ball can differ from the scorer.

The game supplies no shared shot ID. A shot can include `ball` from a recent single-player hit by the shooter. A save can include `shot.player` and optionally `shot.ball` from one recent opposing shot. Each link uses a two-second window. A contested hit has no single shooter, and multiple pending shots leave `save.shot` unset. Check for nil before use.

### Count touches

Use `BallHit` for collision details. Use `BallTouch` to count credited touches. One snapshot can report several at once. The first snapshot establishes a baseline. Players need a stable ID or a unique bot name on their team.

```lua
rl.on("BallTouch", function(event)
    if event.player.isMe then
        rl.debug("Touches added:", event.amount)
    end
end)
```

For a single effect on impact, use `CrossbarHit`. Contacts up to 100 ms apart stay grouped until another `BallHit`, a change of last player or a break in play. Use `CrossbarContact` for every live contact.

### Trace repeated events

Close RLOverlay, then start it from a terminal with a new filename. Play a private match, watch one goal replay, skip another, then quit RLOverlay. Run the second command from the repository root.

```sh
./build-ui/rloverlay --record-events match.trace.jsonl
python3 tools/event_trace.py match.trace.jsonl --timeline
```

Replace the executable path with your build or AppImage. Omit `--timeline` for a summary with findings. Add `--window-ms 15000` to compare packets across a longer replay.

- **REPEAT** means identical decoded event data arrived within two seconds by default. Separate plays can look identical. The report shows what RLOverlay emitted before Lua subscriptions ran. `filtered` means no normalized event was emitted.
- **BURST** groups consecutive live `BallHit` or `CrossbarHit` events with matching player references when available. Adjust the maximum gap with `--burst-ms 100`. A burst can include several legitimate contacts.
- **REVIEW** flags unexpected timing, repeated match milestones or a score decrease. Check the surrounding plays before deciding whether anything was counted twice.

New traces show unknown award identifiers, ball speeds, crossbar force and position when provided. Compare each player's `BallHit` appearances with observed increases in `Touches`. Older traces support timing analysis only for contacts.

Player aliases such as `P1` apply to one recording. Matching bots and incomplete references is best effort. The recorder omits player names, account IDs and raw payloads. It stops at 64 MiB. Use original Stats API packets for `--replay`.

### Count a personal result

Use `MatchResult` for your own win or loss. `Win` fires for each player who receives the award. The host combines an overtime goal with an identified scorer, a unique winner in a match snapshot, or a winning team on `MatchEnded`. The first conclusive observation wins. The event needs a match ID and a selected player on a known team. Spectators, saved replays and an ordinary lead do not produce results.

```lua
rl.on("MatchResult", function(result)
    return {title = result.won and "VICTORY" or "DEFEAT"}
end)
```

Enable `postMatch` in [visibility](visibility.md) to keep a result on screen. If records survive a restart, keep the match ID alongside the result so reopening the same match cannot double-count it. See [Session Tracker](../../plugins/session/main.lua).

## Raw packets

Use `rl.raw.on("UpdateState", function(data) ... end)` for original packet fields and `rl.raw.state()` for the latest raw snapshot. The [official Stats API](https://www.rocketleague.com/developer/stats-api) describes the fields. Both object and stringified JSON Data envelopes work. After any local reset, raw handlers run first and receive replay packets too.

- UpdateState, BallHit, BoostPickup, ClockUpdatedSeconds, CountdownBegin, CrossbarHit
- GoalReplayEnd, GoalReplayStart, GoalReplayWillEnd, GoalScored
- MatchCreated, MatchDestroyed, MatchEnded, MatchInitialized, MatchPaused, MatchUnpaused
- PlayerJoined, PlayerLeft, PodiumStart, ReplayCreated, RoundStarted, StatfeedEvent

## Commands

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
