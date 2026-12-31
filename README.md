# RLOverlay

A customizable Rocket League overlay for **Windows and Linux**. Track live match stats, arrange widgets around the field, and build your own with Lua.

[Build guide](docs/build.md) · [Game setup](docs/setup.md) · [Controls](docs/overlay.md) · [Plugin tutorial](docs/plugins/getting-started.md)

<img align="right" width="200" src="preview.png" alt="All six RLOverlay widgets showing a simulated match">

## What's on the HUD

**Scoreboard** and **Shot Tracker** show the score, match clock, and team shots by default. Shot totals stay visible during goal replays.

Enable four more [widgets](docs/widgets.md) in **Settings → Plugins**.

- **Velocity** shows live and peak ball speed and the fastest goal.
- **Demolition Derby** tracks demolitions, combos, and personal bests.
- **Session Tracker** shows wins, losses, win rate, and streaks.
- **Déjà Vu** shows who you've played before and your notes about them.

Set visibility per widget. Show Velocity in Free Play or keep just Session Tracker on the final scoreboard.

## Default controls

| Key | Action |
| --- | --- |
| <kbd>F2</kbd> | Open or close the console |
| <kbd>F3</kbd> | Show or hide the HUD |
| <kbd>F4</kbd> | Edit the layout or save your changes |

Open **Settings** from the console to change shortcuts, adjust visibility, or configure [text chat](docs/chat.md).

<br clear="right">

## Try it without Rocket League

Run commands from the repository root so RLOverlay can find its plugins. Type `quit` in the console to exit the demo.

### Windows

[Set up Visual Studio 2022](docs/build.md#windows-with-visual-studio-2022), then run the build script in PowerShell.

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\build.ps1
```

The script builds and tests RLOverlay, then starts the demo. The first run also installs dependencies and compiles Qt.

### Linux

Follow the [Linux build guide](docs/build.md#linux), then launch the demo.

```sh
./build/rloverlay --mode demo --preview --console
```

Use a compositing window manager on X11 or a [supported Wayland desktop](docs/overlay.md#game-focus). GNOME Wayland is currently unsupported.

## Play with live stats

RLOverlay connects to Rocket League's [Stats API](https://www.rocketleague.com/developer/stats-api) locally. It runs in a separate process without injecting code or reading game memory.

1. [Enable the Stats API](docs/setup.md) and restart Rocket League. On Windows, use borderless or windowed mode.
2. Launch `.\build-msvc\Release\rloverlay.exe` on Windows or `./build/rloverlay` on Linux.
3. Enter Free Play and [select your account](docs/setup.md#select-your-account) to enable personal stats. Start a match to see the default widgets.

If the HUD doesn't appear, check [game focus](docs/overlay.md#game-focus) and [monitor selection](docs/overlay.md#monitor-selection).

## Build a plugin

Follow the [tutorial](docs/plugins/getting-started.md) to customize the [starter widget](examples/starter). Developer mode simulates matches and reloads your widget on save.

Use only trusted plugins. Each plugin needs explicit permission to send Stats API commands.

- [Manifest and rendering](docs/plugins/manifest.md) · [Visibility](docs/plugins/visibility.md) · [Settings and storage](docs/plugins/settings.md)
- [Lua events and helpers](docs/plugins/events.md) · [Editor definitions](sdk/rloverlay.lua) · [JSON schema](sdk/plugin.schema.json)

## Contributing

[Development guide](docs/contributing.md) · [Manual tests](BOT-TEST.md) · [Performance benchmarks](docs/performance.md) · [Roadmap](ROADMAP.md)
