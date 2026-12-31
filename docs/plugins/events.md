# Lua events and game commands

[RLOverlay](../../README.md) / Plugins

[Tutorial](getting-started.md) | [Manifest and layout](manifest.md) | [Visibility](visibility.md) | [Settings and data](settings.md) | **Events**

## Lua subscriptions

Use `rl.on("MatchReset", reset)` to clear local counters when a match is created, destroyed, replaced, a saved replay starts or the connection drops. It runs before the new batch of handlers, after clearing match-scoped keys. The callback can run on both teardown and creation, so make it safe to call twice.

```lua
rl.on("StateUpdated", function(state)
    if state.ballSpeed then
        return {speed = math.floor(state.ballSpeed + 0.5)}
    end
end)
```

Use `MatchChanged` for scores and whole seconds. It excludes ball speed to avoid updates on every frame.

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

## Event reference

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
| StateUpdated, ClockUpdated | Match snapshot on every update with optional `ballSpeed` in km/h, or just `seconds` and `isOvertime` on clock packets |
| MatchChanged | First match snapshot and subsequent snapshots where the clock, score, match ID, phase, overtime or replay flags changed. `seconds` is rounded down to a whole second |
| TeamShotsChanged | Initial `blue` and `orange` shot totals and subsequent changes. Includes bots and players without account IDs. Freezes during a goal replay, refreshes on the next live snapshot and follows playback in saved replays. |
| RosterChanged | First live roster, first live snapshot after replay and changes to player IDs, names, teams or bot flags. Read `rl.players()` for both teams. Stat updates and list reordering alone do not trigger it |
| OpponentsChanged | First live roster and subsequent changes to opponent IDs or encounter counts. Read `rl.opponents()` for the current list. Replay snapshots are ignored. The first live roster after replay is sent again |
| MatchCreated, MatchDestroyed, MatchPaused, MatchResumed, PodiumStarted | Game lifecycle notifications |
| MatchStarted | First initialization or round start for a match |
| MatchPhaseChanged | `previousPhase` and `phase` from the transition above |
| MatchAbandoned | MatchDestroyed after an observed start without MatchEnded, a winner flag or podium. A disconnect alone never triggers it. This means the result is unknown and says nothing about intent or a loss |
| CountdownStarted, RoundStarted | Each kickoff |
| OvertimeStarted | First observed live overtime snapshot per match |
| MatchResult | Personal result with `matchId`, `winner` and `won`. See [count a personal result](#count-a-personal-result). |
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

### Count a personal result

Use `MatchResult` for a win or loss. The host combines an overtime goal with an identified scorer, a unique winner in a match snapshot, or a winning team on `MatchEnded`. The first conclusive observation wins. The event needs a match ID and a selected player on a known team. Spectators, saved replays and an ordinary lead do not produce results.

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
