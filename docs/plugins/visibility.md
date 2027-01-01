# Widget visibility

[RLOverlay](../../README.md) / Plugins

[Tutorial](getting-started.md) | [Manifest and layout](manifest.md) | **Visibility** | [Settings and data](settings.md) | [Events](events.md)

Set `visibility` in `plugin.json`, then run `plugin.reload <id>`. This example shows a widget during matches and goal replays.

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

If a widget is missing, check these in order.

1. Focus Rocket League, enable the HUD and check the widget in **F4**. The editor previews enabled widgets.
2. Run `game.info`. The HUD needs a nonempty `Game` snapshot. After `MatchCreated`, it also waits for initialization, countdown or round start. A mid-match connection needs a team player or kickoff signal. Training, Free Play and replay playback skip the start check.
3. Check the player’s visibility overrides and any Lua rule. Both must allow the widget.

In developer mode, run `plugin.preview shots`, then `events.emit GoalReplayStart`, `events.emit GoalReplayEnd` and `events.emit MatchEnded`. Shot Tracker should stay visible through the replay and disappear at match end.
