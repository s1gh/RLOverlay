# Customize the plugin overview

Most widgets only need the [manifest](manifest.md) and [settings](settings.md). RLOverlay automatically renders a preview, controls and a visibility summary. Add an optional `overview.json` beside `plugin.json` when a mode needs an illustration, a different explanation or a different set of controls.

RLOverlay owns the plugin header, icon frame, typography, spacing, focus behavior, theme and controls. The plugin supplies plain text, static artwork and bindings to its own settings and commands. HUD styles stay inside the widget.

## Example

Add these settings to `plugin.json` inside the top-level object.

```json
{
  "settings": {
    "detail": {"default": "brief", "choices": ["brief", "full"]},
    "showTotals": {"default": true, "label": "Show totals"}
  }
}
```

Create `overview.json` in the same directory.

```json
{
  "$schema": "../../sdk/overview.schema.json",
  "version": 1,
  "components": [
    {
      "type": "modeSelector",
      "setting": "detail",
      "options": [
        {
          "value": "brief",
          "label": "Compact",
          "card": {"title": "Keep the score in view", "description": "Show the score and clock."}
        },
        {
          "value": "full",
          "label": "Detailed",
          "card": {"title": "Compare both teams", "description": "Add shots and saves below the score."}
        }
      ]
    },
    {"type": "toggle", "setting": "showTotals", "label": "Show totals", "when": ["full"]},
    {"type": "action", "label": "Use compact view", "action": "set", "setting": "detail", "value": "brief", "when": ["full"]}
  ]
}
```

Read the stable values with `rl.setting("detail")` and `rl.setting("showTotals")`. Handle `SettingsChanged` to update the HUD. Changing a label or reordering choices preserves the saved value. Hiding a setting leaves its value intact.

## Components

| Type | Behavior |
| --- | --- |
| `modeSelector` | Place first. Each option has a `value`, `label` and `card`. The selected mode controls the card and any `when` conditions. |
| `featureCard` | Place first for a single static `card` with no selector. |
| `segmentedControl` | Bind a choice setting to labeled buttons. Include each value declared in the manifest once. |
| `toggle` | Bind a boolean setting to a switch. |
| `setting` | Use the standard editor for a manifest setting, including sliders and color pickers. |
| `action` | Use `"action": "set"` to write a validated setting, or `"action": "command"` with a local `command` name registered by this widget using `rl.registerCommand`. The command takes no arguments. The launcher respects existing confirmations. |

Use a setting only once as a control. Additional settings appear automatically in the standard editor. An optional `when` array lists the mode values that show a control or action. Include a `hint` for a toggle or segmented control to add a tooltip.

Each card needs a `title` and `description`. It can include a short `eyebrow` and an `illustration` such as `"compact.svg"`. Put static SVGs directly next to the manifest. Use letters, digits, underscores or hyphens in the base filename. Each illustration and the overview file have a 64 KiB limit. The overview supports 1–32 components and up to 12 choices per selector.

## Bingo and room actions

[Bingo](../../plugins/bingo/overview.json) supplies mode cards, illustrations, button labels, playlist and difficulty choices, and the rules for showing friend activity. The `room.*` bindings, `createRoom` action, mode-specific `actionLabel` and `join` state are reserved for Bingo. RLOverlay handles credentials, connection validation, room state and the results screen. The form never receives the password, server address or room code.

The [server protocol](../../server/protocol.md) determines which games can run. A new server-supported mode can be exposed in the selector using its protocol ID. A new win condition or change to game mechanics may also require changes to the server or native client.

## Validate and ship

Use the [editor schema](../../sdk/overview.schema.json) and [validate and package the widget](getting-started.md#package-a-widget). The packer checks the overview, setting references, choice values and static artwork. Plugin loading also checks that each referenced command exists. Run the widget locally before publishing.

Ship the launcher with overview support before publishing packages that include `overview.json`. Older launchers reject the extra archive entry. Once the launcher supports this version, the overview and artwork ship with the plugin. Increment the plugin version for each release.
