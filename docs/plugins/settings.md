# Plugin settings, commands and storage

[RLOverlay](../../README.md) / Plugins

[Tutorial](getting-started.md) | [Manifest and layout](manifest.md) | [Visibility](visibility.md) | **Settings and data** | [Events](events.md)

## Settings, storage and console commands

For plugins that need a selected account, set `"requiresPlayer": true` in `plugin.json`. Settings offers a shortcut to player selection and the console explains how to complete setup on enable. The flag is advisory. Your plugin still receives events, so handle a missing `rl.player_id()` and subscribe to `IdentityChanged`.

The directory name is the plugin ID. Set a short `description` in `plugin.json` to explain what the widget shows in `plugin.enable` suggestions. The console shows the display name alongside the description and reads the manifest without running the disabled plugin. Add optional top-level fields to `plugin.json` such as `"enabled": false` for opt-in loading and `"settings": {"showNotes": true}` for typed defaults. Settings accept strings, booleans and finite numbers. Read them with `rl.setting(key)`. Only the affected plugin receives `SettingsChanged`, with the complete settings table.

For more control, replace an individual default with an object. The value returned by `rl.setting(key)` stays a scalar. The [Session Tracker manifest](../../plugins/session/plugin.json) uses the following controls.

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

## Confirm a command

Call `rl.confirmCommand` after registering a console command. Return a question for destructive arguments and `nil` to proceed immediately. Keep this callback free of side effects. The host handles the confirmation timeout. The special `reset` command already gets a confirmation.

```lua
rl.confirmCommand("write", function(args)
    if args == "-" then return "Replace the note with a dash?" end
end)
```

## Player records in Settings

Register a command named `reset` to appear under **Settings → Saved data** for the selected player. RLOverlay supplies the plugin heading, confirmation and a **Reset** button. Your handler is responsible for clearing only the selected player's records. The optional fifth argument sets the button text.

```lua
rl.registerCommand("reset", "Clear your best time", function(args)
    if args ~= "" then return "Use reset without arguments" end
    local id = rl.player_id()
    if not id then return "Select your account first" end
    rl.store.player.set("best", nil)
    return "Best time cleared"
end, nil, "Reset best time")
```

For multiple actions, return the choices from your completion callback and pass a table of labels such as `{best="Reset best time", all="Reset all times"}` as the fifth argument. Settings uses each choice's description, places `all` last and defaults missing labels to **Reset**. See [Demolition Derby](../../plugins/demos/main.lua) for a working example.

## Storage

| API | Lifetime |
| --- | --- |
| `rl.store` | This plugin’s saved data |
| `rl.store.player` | Saved data for the selected account |
| `rl.store.session` | In memory until the overlay exits, including across reloads |
| `rl.store.match` | In memory until the next `MatchReset` |

All four offer `get(key)`, `set(key, value)` and `clearPrefix(prefix)`. Player data uses the selected ID and a slash as a prefix inside the plugin’s saved storage. Reads return `nil` when no account is selected. Check `rl.player_id()` before writing or clearing. `rl.store.player.clear()` removes only the selected player’s keys. Session and match values are shared across account switches within the plugin. Developer previews start with fresh storage on each reload.

```lua
rl.on("MatchResult", function(result)
    if not result.won then return end
    local wins = (rl.store.player.get("wins") or 0) + 1
    rl.store.player.set("wins", wins)
    return {wins = wins}
end)
```

To make persistence optional, set `"persistStorageWhen": "keepResults"` in the plugin manifest and define `keepResults` as a boolean setting that defaults to false. With the setting off, the host keeps the plugin’s storage in memory across reloads and omits it from disk. Plugin settings are always saved. An unknown key, a non-boolean default or a default of true fails validation before any data is filtered.

Storage supports the same scalar types as settings. A missing key returns `nil`. Use `rl.store.set(key, nil)` to delete it. Use `rl.store.clearPrefix(prefix)` to delete keys starting with a nonempty prefix and return the number removed. Use `rl.store.player` for account-specific keys. The host batches writes for up to 750 ms and flushes pending changes on reload and normal shutdown. Preferences and storage are scoped to the absolute plugin directory and plugin ID. They are saved as **unencrypted JSON** in `plugins.json` for live play and `plugins-preview.json` for test sources, beside the layout file. Avoid storing secrets.
