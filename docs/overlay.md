# Use the HUD

[Player setup](setup.md) · [Widgets](widgets.md) · [Console reference](reference.md)

## Controls

| Key | Action |
| --- | --- |
| **F2** | Open or close the console |
| **F3** | Show or hide the entire HUD |
| **F4** | Edit the layout or save your changes |

To change a key, select **Record** on the **Shortcuts** page and press the new combination. Valid recordings save immediately. Type a shortcut or clear the field to disable it. Press Enter or leave the field to save. If nothing happens, focus Rocket League and check for a [shortcut conflict](reference.md#shortcuts).

## Customize the HUD

1. Press **F4**. Click a widget or press **Tab** to cycle through widgets, including hidden ones.
2. Drag to move. Drag a corner to resize, or a side to change the shape. Hold **Alt** to skip snapping.
3. Press **F4** again to save. **Enter** and **Esc** also save. Choose **Cancel** to discard changes.

| While editing | Action |
| --- | --- |
| **H** | Hide or restore the selection. It keeps tracking while hidden. |
| **R** / **Shift+R** | Reset size / reset size and position |
| **Ctrl+Z** | Undo the last edit |
| **Arrows** / **Shift+Arrows** | Move 1 / 10 pixels |
| **+** / **−** | Resize in 5% steps |
| **Shift+drag a corner** | Adjust width and height independently |
| **T** | Move the toolbar between top and bottom |

## Settings

Use the launcher or press **F2 → Settings** in game. Drag the bottom-right corner of the in-game panel to resize it. RLOverlay remembers the size. Double-click the corner to reset it.

- **Plugins → Visibility** controls when each widget appears. For example, enable **Free Play** for Velocity. Disabling a plugin stops it entirely.
- **HUD layout** saves presets. Under **Widget animations**, choose **Competitive** to turn animations off, **Balanced** for up to 30 FPS or **Quality** for up to 60 FPS. The same profile applies to every preset on every monitor.
- **Appearance** sets the theme, console and settings opacity, and default HUD opacity. Scoreboard defaults to 100%. Adjust individual widgets in **Plugins → Visibility**.

## Game focus

If the HUD is missing, start a match and focus Rocket League. Press **F3** to check the HUD toggle. If only one widget is missing, check **Plugins → Visibility**, then use **F4**, **Tab** to select it, then **H** to restore a hidden widget.

| Desktop | What to check |
| --- | --- |
| Windows | Use borderless or windowed mode. Open panels manually in windowed mode. |
| X11 | Enable compositing in the window manager. |
| Wayland | Use a compositor with layer shell and game focus support, such as Hyprland or a supported KDE Plasma setup. GNOME Wayland is unsupported. |

## Monitor selection

Move the game to the desired screen. The HUD follows the game window. Each monitor stores its own positions, sizes and hidden widgets. Use **HUD layout → Copy from another monitor** to reuse a preset.

## Launcher logs

Open **Saved data → Open logs folder** and check `rloverlay.log`. Review paths and plugin messages before sharing. See [diagnostics](reference.md#diagnostics) for more detail.

## Inspect and reset local data

Use **Saved data** to reset a specific record. Check the scope before confirming. Some plugin resets affect every account. [Review reset commands and what they erase](reference.md#reset-commands).
