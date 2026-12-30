# RLOverlay roadmap

## Design principles

Keep the native event API tied to game packets and observable state changes. Put widget-specific rules, streaks and other interpretations in Lua. Add shared helpers when multiple real plugins need them.

## Implemented

- Standalone [plugin development mode](README.md#develop-a-plugin) with reload on save, sample matches and simulated packets.
- Unified Lua event subscriptions, player and match helpers, raw Stats API access, and console event inspection. See the [event reference](README.md#event-reference).
- Per-plugin enablement, reload, typed settings, persistent storage and console commands with help and completion.
- Optional Déjà Vu widget with prior match counts, account-specific notes and filters.
- Optional Demolition Derby and Session Tracker plugins with account-specific records, combo tiers, win streak badges, recent results and a session preview command.
- Static SVG backgrounds, bundled typography, dynamic QSS states, fill meters and impact animations.
- Native HUD and temporary full-display editor with automatic game-monitor detection, optional pinning, independent layout drafts and display context for Lua.
- Named layouts per monitor, normalized placement, proportional scaling, live preview, guides, keyboard nudges, visibility, undo, reset and cancel.
- Global Competitive, Balanced and Quality profiles with a shared animation timer.
- Native Hyprland shortcuts with temporary bindings, Wayland portal registration, Linux signal fallback, X11 and Windows hotkeys, console command and startup switch for customization.
- Event-driven game focus on Windows, native X11, Hyprland, wlroots and optionally KDE Plasma, with on-demand Wayland input and resumable layout drafts.
- Windows and X11 hotkeys follow game focus. Offscreen session tests cover focus loss during console animation, background shortcuts, repeated focus events and interrupted editing.
- Persistent console-configurable shortcuts and automatic restoration after Hyprland configuration reloads during game tracking.
- Independent width and height with Shift-drag, proportional resizing at the current aspect ratio and per-layout persistence.
- Optional [Lua visibility rules](README.md#widget-visibility) based on match state, including replay-only widgets. Hidden widgets keep their subscriptions and remain available in the editor.
- [Data inspection and resets](README.md#inspect-and-reset-local-data) for individual accounts, plugin storage and local factory defaults with confirmation.

## Validation and remaining work

- Verify editor focus restoration, input passthrough and monitor hotplug on Hyprland, KDE Plasma, wlroots, X11 and Windows. Check whether empty HUD surfaces affect direct scanout outside the game. Check mixed DPI, ultrawide, rotated displays and negative desktop origins.
- Compare repeated game benchmarks at both animation rates and verify VRR and direct scanout on hardware.
- Explore additional plugin animations. Evaluate RmlUi with a comparable workload.
