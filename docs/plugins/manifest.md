# Plugin manifest and rendering

[RLOverlay](../../README.md) / Plugins

[Tutorial](getting-started.md) | **Manifest and layout** | [Visibility](visibility.md) | [Settings and data](settings.md) | [Events](events.md) | [Packaging](getting-started.md#package-a-widget)

## Files and editor support

Start from [plugin.json](../../examples/starter/plugin.json). Set `id` to the directory name, `api` to 1 and `version` to `1.0.0`. Keep the ID stable across releases to preserve settings and data.

- Keep the relative [schema](../../sdk/plugin.schema.json) path valid for editor suggestions. [Validate the plugin](getting-started.md#validate-a-plugin) after editing.
- Open the repository in a LuaLS editor for [Lua completions](../../sdk/rloverlay.lua). RLOverlay supplies `rl` at runtime.
- Use paths relative to the plugin directory for artwork. Built-in icons live under `:/assets/platforms/` with filenames `steam.svg`, `epic.svg`, `xbox.svg`, `switch.svg` and `playstation.svg`.

Only load **trusted local files**. Each directory under `--plugins PATH` contains three required files and optional artwork. Use [the starter](../../examples/starter) as a template. Directories without a manifest are ignored. A failed widget appears in Settings and `plugin.list` while healthy widgets continue running. Fix the file and run `plugin.reload <id>` to try again. A failed reload preserves the previous set. Successful reloads reset Lua state and deliver current values to subscribed handlers.

* `plugin.json` defines API version 1, [widget visibility](visibility.md#widget-visibility), x/y offsets from the selected screen, width/height in logical pixels, fadeMs (0–1000) and a layout. Give each label a unique ID. Use `layout` to arrange children automatically or `labels` for absolute x/y/w/h rectangles.
* style.qss styles #panel and each #labelId using Qt stylesheet syntax. Each widget has its own stylesheet.
* main.lua registers subscriptions with `rl.on` or `rl.raw.on` (see [events](events.md#event-reference)). Arrays use one-based indices. Return a table mapping label ids to plain text or numbers, or nil for no change. Disconnected is a local event. Missing and null fields are nil. Omit unchanged labels. An unknown label ID or unsupported label value stops that plugin and reports the callback.

Each plugin has a separate Lua state with limited base, math and string functions. A 100,000-instruction hook interrupts runaway Lua loops. Native library calls, memory use and stylesheets are not isolated. Plugins run on the UI thread. Do not install unreviewed plugins. Widgets support proportional and responsive resizing and label fades. Use `plugin.reload <id>` after editing a plugin, or `plugin.reload` to reload the whole directory.

## Appearance in Plugins

Set `name` and `description` in `plugin.json`. Keep the description to one short sentence. RLOverlay shows the same title, description, version and enable switch for every widget. It builds the controls from your [settings](settings.md) and [visibility](visibility.md) declarations.

For a custom icon, place a static `icon.svg` of up to 64 KiB beside `plugin.json`. The packager includes it automatically. Use a transparent background and a square view box, as in [Session Tracker](../../plugins/session/icon.svg). RLOverlay fits the artwork inside a 32 px list tile and a 48 px inspector tile. Missing, invalid, oversized or animated icons use the default grid. The plugin’s `style.qss` applies only to its HUD widget.

For illustrated modes, conditional settings and action buttons, see [Customize the plugin overview](overview.md).

## Resizing a widget

Set `"centerX": true` at the top level to center a widget horizontally in the game area by default. It overrides the initial x offset and respects saved positions. A label with `"baseOnly": true` can be omitted from alternate layouts. Its geometry is empty while a variant is active.

Set `"markerWidth": 16` on a label to move a 16-pixel marker horizontally with `fill`. Zero places its left edge at the start of the label box and one places its right edge at the end. The width scales with the widget. For example, the [scoreboard](../../plugins/scoreboard/plugin.json) stacks its goal markers above a progress bar.

Plugin authors can call `rl.display()` to get a fresh table containing name, logical width and height, desktop origin (x, y), scale, physicalWidth, physicalHeight and hz. Set an optional `name` in plugin.json for the editor. Set `resizeMode` in `plugin.json` to control how the widget fits its frame.

| Mode | Behavior |
| --- | --- |
| `proportional` (default) | Keeps the original aspect ratio. |
| `responsive` | Rows and columns reflow as you drag. Fonts and fixed dimensions scale uniformly. |
| `stretch` | Scales label bounds and artwork independently on both axes. Use this for elements like simple bars. |

For a simple widget, omit `resizeMode`. To allow free resizing, set `"resizeMode": "responsive"`. No Lua resize handler is needed. Use `size` for square icons. Let tracks and backplates fill their groups by leaving their dimensions unset.

## Arrange labels without coordinates

Start with the [starter plugin](../../examples/starter/plugin.json). A row is the default. The title gets two shares of the available width. Each counter gets one. In portrait the same three labels share the height instead.

```json
{
  "api": 1, "width": 240, "height": 56,
  "resizeMode": "responsive",
  "layout": {
    "children": [
      {"id": "blue", "center": true},
      {"id": "title", "text": "SHOTS", "grow": 2, "center": true},
      {"id": "orange", "center": true}
    ]
  },
  "portrait": {
    "below": 1, "width": 120, "height": 144,
    "layout": {"direction": "column"}
  }
}
```

- Groups accept `direction` (`row`, `column`, or `stack`), uniform `padding`, and a `gap` between siblings. Nest groups inside `children`. A stack overlays its children in declaration order.
- Give a child a fixed `w`, `h`, or square `size`. Unspecified sizes share the remaining space along a row or column. Use `grow` for a relative weight, such as 2 for twice a sibling’s share. Fixed children stay centered when none grow. Use `{"spacer":true,"grow":4}` to reserve space without creating a label.
- Across a row or column, children fill the available space by default. Use `align` (`start`, `center`, or `end`) to position children with a fixed cross-axis size. A label’s `center` controls text inside its box.
- A string child like `"rail"` is shorthand for `{"id":"rail"}`. Lua updates the same IDs in every layout. Hidden labels keep their space. Set `"collapseWhenEmpty":true` on a text label to release its space while the text is empty. Demolition Derby uses this for the victim name. Changing one nonempty value to another or updating a meter does not trigger layout work.

The portrait layout inherits the base group and changes its direction when the widget becomes taller than it is wide. If the order changes, supply a replacement `children` array using the same leaf IDs. Define text, SVGs and styling once in the base layout. See [Shot Tracker](../../plugins/shots/plugin.json) for nested rows and a shared progress bar.

**Reusing groups and repeating rows**

- Give a group a name with `"group":"reading"`. In a later layout, `{"use":"reading","h":70}` reuses its children and sets the group height. [Velocity](../../plugins/velocity/plugin.json) moves the speed and unit together this way.
- Put `"repeat":8` on a child to create eight copies. [Déjà Vu](../../plugins/rivals/plugin.json) repeats one player row, so Lua can update `name1` through `name8`. Use 1–32 copies. Keep named groups outside repeated rows and avoid nested repeats.
- Add `"columns":2` to a column group to arrange its children in pairs, left to right. The child count must fill complete rows. Déjà Vu uses `{"use":"players","columns":2,"gap":2,"h":146}` in its wide layout to display the same eight slots in four rows.

**Choosing a layout**

Breakpoints use the frame’s width divided by its height. Velocity uses portrait below 0.96, compact from 0.96 up to 2.3, the base layout from 2.3 through 6.5 and a single row above 6.5. [Session Tracker](../../plugins/session/plugin.json) adds a wide layout above 5.5. Each variant’s width and height describe its design in logical pixels. Fonts and fixed dimensions scale with the smaller axis.

Use `#panel[compact="true"]`, `#panel[portrait="true"]` or `#panel[wide="true"]` in QSS for layout-specific styles. [Scoreboard](../../plugins/scoreboard/plugin.json) swaps its artwork using `compactSvg` and `portraitSvg`. A wide layout can use `wideSvg`.

For precise artwork placement, combine a layout with absolute `labels` as in [Demolition Derby](../../plugins/demos/plugin.json). These rectangles use `x`, `y`, `w` and `h` from the top left. Override a rectangle with `"portrait":[x,y,w,h]`, `compact` or `wide`. Use `stretch:true` for full-frame artwork or `anchorX` and `anchorY` from 0 to 1 to keep related labels together as the frame expands.

## Selectable designs

A plugin can offer a string setting named `style` with a list of choices. The default choice uses the usual layout and breakpoints. For each alternate choice, add an entry in `designs` with its natural `width`, `height` and a `boxes` object mapping existing label IDs to `[x, y, width, height]` rectangles inside that frame. The host scales alternate designs proportionally. Labels omitted from a design keep their data but occupy no space.

Use selectors such as `#panel[design="Ticket"] #clock` for design-specific styling. [Scoreboard](../../plugins/scoreboard/plugin.json) shows how to share the same score and clock between five designs. The standard settings page shows clickable previews for up to five choices.

## Artwork, meters and animation presets

For a repeating list in an absolute layout, define `rows` with a `count` from 1 to 32, a vertical step in pixels called `height`, and a `labels` array for the first row. Set `rows.y` to the top of the first row to keep related icons and text together around each row’s center during resizing. At load time, the host adds a one-based suffix to each label ID and offsets its y position for each row. For automatic layouts, use `repeat` instead.

Add `"background": "panel.svg"` to the manifest for static SVG artwork behind the labels. The host rasterizes the artwork at widget size. The bundled [Fira Sans and Fira Sans Condensed fonts](../../fonts/OFL.txt) provide consistent captions and bold italic numerals. See [Demolition Derby](../../plugins/demos) for a complete example.

Set `"elide": true` on a text label for a single line that ends in an ellipsis when needed. The renderer measures the current font and available width after resizing. Set `"visible": false` to start any text or artwork label hidden. For example, give an artwork label `"id": "bolts", "svg": "bolts.svg", "visible": false` and return `{bolts={visible=true}}` to show it. SVGs are rasterized at load and resize.

A label update can be a string, a number or a table. Omitted fields retain their previous values. Set `state` to select a QSS rule such as `#combo[state="fire"] { color: #ff8852; }`. Use `fill` from 0 to 1 on a label with a background color to make a horizontal meter, or set `"vertical": true` in the label manifest for bottom-up fill. Set `"vertical":"auto"` to fill along the longer side of the track, as in Demolition Derby. Optional `drainMs` specifies the time for a full meter to drain. Refresh it with each clock tick. The renderer interpolates for up to one second per update and stops if updates stop. Send `{drainMs=0}` without a fill value to freeze the current level. For a meter that follows changing data, use `smoothMs` with `fill` to ease from its current position to the new value over up to 1000 ms. A positive `drainMs` takes precedence.

Use `animation` on a text or SVG label. The renderer handles each frame. A label with updated text, state, fill or visibility plays only when a value changes. To trigger an effect every time an event occurs, send just the animation and its timing, as on the skull below.

```lua
return {
    skull = {animation = "shake"},
    combo = {text = "×8", state = "crimson", animation = "slam"},
    rank = {text = "MASSACRE", animation = "slideIn", delayMs = 90, durationMs = 200},
    meter = {fill = 0.65, smoothMs = 180}
}
```

| Presets | Default duration | Effect |
|---|---:|---|
| `fade`, `slideIn` | 240 ms | Fade or slide into place |
| `pop`, `pulse`, `slam` | 240 ms | Overshoot, gentle expansion or a hard landing |
| `shake`, `flash` | 240 ms | Tilt and shake or a diagonal sweep of light across the artwork |
| `bounce`, `glow` | 400 ms | Vertical bounce or a golden halo around the artwork |
| `embers` | 2000 ms | Falling sparks along the sides of the artwork |
| `burst` | 460 ms | Tapered sparks flying out from behind the artwork |
| `shockwave` | 540 ms | Brief rebound with split waves moving out to both sides |

Use `delayMs` (up to 1000) to stagger different labels and `durationMs` (up to 2000) to adjust the length. A new effect on the same label replaces the previous one. Competitive and `--no-motion` skip delays and effects. Balanced draws eight sparks and Quality draws eighteen.

Try the [motion gallery](../../examples/motion) with `./build/rloverlay --mode dev --plugins examples --profile quality`. Run each console command separately.

```text
plugin.preview motion
plugin.motion.play
plugin.motion.play shake
plugin.motion.play shockwave
plugin.motion.play meter
```

Press Tab after `plugin.motion.play ` to choose an effect. Run `profile balanced` or `profile competitive` and play again to compare.
