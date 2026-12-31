# Widget visibility

[RLOverlay](../../README.md) / Plugins

[Tutorial](getting-started.md) | [Manifest and layout](manifest.md) | **Visibility** | [Settings and data](settings.md) | [Events](events.md)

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

## Additional Lua conditions

Use one optional `rl.visibleWhen` callback in `main.lua` to narrow the allowed contexts. For example, a widget with `"visibility": {"match": true}` can restrict itself to overtime.

```lua
rl.visibleWhen(function(m)
    return m.isOvertime == true
end)
```

Register the callback at startup and return a boolean. It receives the fields of `rl.match()`. Both the effective visibility settings and the Lua rule must allow the widget. [Scoreboard](../../plugins/scoreboard/main.lua) waits for scores and a clock. [Déjà Vu](../../plugins/rivals/main.lua) waits for other players to display.

The host checks the rule at load, on match changes and when the roster, identity, history or settings change. You do not need a separate subscription to trigger these checks. Keep the callback free of side effects. Hidden widgets still receive events. For example, `TeamShotsChanged` freezes on goal replays and follows saved replay playback independently of visibility.

## HUD readiness and debugging

RLOverlay hides all HUD widgets at startup, on disconnect and when a match or replay resets. Widgets need an `UpdateState` with a nonempty `Game` object. If RLOverlay saw `MatchCreated`, it also waits for `MatchInitialized`, `CountdownBegin` or `RoundStarted` so team selection stays clear. Free Play, training and replay playback skip this wait. When RLOverlay connects without seeing any start events, it waits for a player on blue or orange, or a kickoff signal. This keeps the HUD hidden in empty and spectator-only lobbies while allowing mid-match restarts. The Stats API has no loading screen signal, so the timing can differ from the loading screen itself. The console, Settings and HUD editor remain available.

Player HUD settings, manual widget hiding and game focus take precedence. The HUD editor previews all enabled widgets. Run `game.info` to see game-driven visibility changes. In developer mode, try `plugin.preview shots`, `events.emit GoalReplayStart`, `events.emit GoalReplayEnd` and `events.emit MatchEnded` in order. Shot Tracker should stay visible through the replay and disappear at match end.
