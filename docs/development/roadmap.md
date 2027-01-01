# RLOverlay roadmap

## Multiplayer Bingo

[Play Bingo](../widgets.md#bingo) · [Host a server](../../server/README.md) · [Configure tiles](../../server/tiles.md)

- [ ] Test [Dokploy](../../server/README.md#deploy-through-dokploy) with two PCs in Versus and Lockout and three players in Co-op. Check shared wins, simultaneous claims and final results.
- [ ] Disconnect during a claim and restart the server. Verify the card returns and the action counts once. Test backup recovery and upgrades.
- [ ] Check HUD clicks and controller focus on Windows, X11 and Wayland. Compare automatic awards with live play and measure time to Bingo by difficulty.
- [ ] Explore optional session recovery, pinned goals and a visual tile editor. Keep identical cards as the competitive default and manual claims on the honor system.

## Design principles

Keep the native event API tied to game packets and observable state changes. Put widget-specific rules, streaks and other interpretations in Lua. Add shared helpers when multiple real plugins need them.

## Implemented

- Optional [Chat](../widgets.md#chat) plugin with three message shortcuts, All and Team destinations and opt-in Auto GG.
- Optional [Velocity](../../plugins/velocity) widget with live ball speed, match records and switchable units.
- [Windows and Linux player setup](../setup.md#player-setup) with launcher detection, manual config path and WebPort, automatic reconnect, backup and restore.
- [Player setup](../setup.md#select-your-account) with connection guidance, measured snapshot rate, automatic roster updates and explicit account selection.
- Native [Settings](../overlay.md#settings) for on-demand animated previews, typed controls, layouts, shortcut recording, player selection and confirmed data resets.
- [Starter widget](../../examples/starter), [Goal Gap example](../../examples/goalgap), LuaLS definitions and automated checks against the running plugin API.
- Local [build and test instructions](README.md#build-and-try) for Linux and Windows.
- Standalone [plugin development mode](../plugins/getting-started.md#develop-a-plugin) with reload on save, sample matches and simulated packets.
- Unified Lua event subscriptions, player and match helpers, raw Stats API access, and console event inspection. See the [event reference](../plugins/events.md#event-reference).
- Per-plugin enablement, reload, typed settings, persistent storage and console commands with help and completion.
- Optional Déjà Vu widget with a live eight-player roster, platform icons, previous opponent counts, account-specific notes and filters.
- Optional Demolition Derby and Session Tracker plugins with account-specific records, combo tiers, win streak badges, recent results and a session preview command.
- Static SVG backgrounds, bundled typography, dynamic QSS states, smooth meters and [named text and artwork animations](../plugins/manifest.md#artwork-meters-and-animation-presets) with a [motion gallery](../../examples/motion).
- Native HUD and temporary full-display editor with automatic game-monitor detection, optional pinning, independent layout drafts and display context for Lua.
- Named HUD presets with monitor-specific previews, copying, confirmed deletion and a protected default. Placement is normalized and animation profiles are shared. The editor supports guides, keyboard nudges, visibility, undo, reset and cancel.
- Global Competitive, Balanced and Quality profiles with a shared animation timer.
- Native Hyprland shortcuts with temporary bindings, Wayland portal registration, Linux signal fallback, X11 and Windows hotkeys, console command and startup switch for customization.
- Event-driven game focus on Windows, native X11, Hyprland, wlroots and optionally KDE Plasma, with on-demand Wayland input and resumable layout drafts.
- Windows, X11 and Wayland shortcut registrations follow game focus during normal play. Offscreen session tests cover focus loss during console animation, background shortcuts, repeated focus events and interrupted editing.
- Persistent console-configurable shortcuts and automatic restoration after Hyprland configuration reloads during game tracking.
- Six bundled widgets use responsive layouts. Drag a side or Shift-drag a corner to resize freely. Bingo keeps its grid proportional. The starter demonstrates a row and a portrait column using the same label IDs.
- Layout errors identify the affected variant. Lua update errors identify the callback and unknown label. The host formats whole-number counters automatically.
- Optional [Lua visibility rules](../plugins/visibility.md#widget-visibility) based on match state, including replay-only widgets. Hidden widgets keep their subscriptions and remain available in the editor.
- [Data inspection and resets](../overlay.md#inspect-and-reset-local-data) with player records separated from all-account plugin storage. Lua reset commands supply the individual actions and optional button labels. Local factory reset also requires confirmation.

## Packaging and distribution

- [x] [Build and package](README.md#publishing) a per-user Windows installer, Windows ZIP, Linux AppImage, Arch package and portable Linux archive with GitHub Actions.
- [x] Resolve bundled files independently of the working directory. Keep user-installed plugins and their data separate.
- [x] [Pack and install plugins](../plugins/getting-started.md#package-a-widget), review registry submissions and update the application and widgets from Settings or the standalone update launcher.
- [ ] Verify fresh installs, upgrades and uninstall on clean machines, including Wayland and X11. Test the first hosted release and registry update end to end.
- [ ] Enforce registry reviews on GitHub and decide on release signing.

## Validation and remaining work

**2026-12-31 checkpoint** · The [private match checklist](../../tests/README.md#current-test-progress) records the completed Hyprland run, including restart recovery, overtime, spectating, team changes, presets, shortcut conflicts, plugin reloads and data resets. Repeat affected checks after changes.

- Explore optional controller bindings alongside Chat’s keyboard shortcuts. Check for duplicate sends, conflicts with game controls and held buttons across focus changes. Verify with Steam Input enabled and disabled.
- If console lag recurs, capture game frame times around opening and distinguish the first open from later opens. In 2560 × 1440 offscreen tests, preparing the layout at startup reduced the first toggle from about 13 ms to 1 ms. A full 20-message queue took about 0.4 ms to reopen. These timings exclude presentation and game frames. Hyprland shortcut registration still runs synchronous IPC requests on focus changes. Check for focus transitions if a stall recurs.
- Verify live setup on Heroic and Lutris. Steam and Heroic detection were checked locally. Custom Lutris locations and INI edits were tested with temporary fixtures.
- Verify returning opponents, notes, platform IDs, human substitutions, reconnects and rare awards in online matches. Bot matches cannot confirm those cases.
- Verify console and Settings input in Rocket League on each desktop below. X11 uses separate panel windows.
  - [x] Windows borderless mode. Outside clicks passed with both panels in Free Play and a private match. Keyboard focus passed during a goal replay. The rebound console key worked after returning from the second display.
  - [ ] KDE Plasma Wayland with KWayland
  - [ ] Native X11 with compositing
  - [ ] Another supported Wayland compositor, such as Sway
  - [x] Hyprland with two monitors and a Steam account. Retest if shared input handling changes.

  On each desktop, click Play outside the console and Settings in the main menu, then return to each panel. Open the console while driving and during replay. Type immediately with the pointer outside the panel. Move out and back, switch to Settings and back, then try another monitor and workspace. Verify that other apps receive input, Escape and Done restore game control, and ordinary HUD widgets never intercept clicks. Record the desktop, launcher, display mode and any failures. GNOME Wayland remains unsupported.
- Verify editor focus restoration and input passthrough on the remaining desktops. Test monitor hotplug on all platforms. Check whether empty HUD surfaces affect direct scanout outside the game. Check mixed DPI, ultrawide, rotated displays and negative desktop origins.
- Later, compare repeated game benchmarks at both animation rates and verify VRR and direct scanout on hardware.
- Measure simultaneous effects during gameplay, especially bursts at Quality and rapid meter changes.
- Prototype Qt Quick in a standalone `QQuickWindow` with the same Lua API, artwork, dimensions, events and animation profiles as the Qt Widgets HUD. Compare idle and active CPU/GPU use, game frame times and focus behavior before deciding whether to migrate. Keep the prototype separate from the shipping renderer.
