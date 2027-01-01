# RLOverlay

A customizable Rocket League overlay for **Windows and Linux**. Track live match stats, arrange widgets around the field, and build your own with Lua.

[Install and update](docs/releases.md) · [Build guide](docs/build.md) · [Player setup](docs/setup.md#player-setup) · [Controls](docs/overlay.md) · [Plugin tutorial](docs/plugins/getting-started.md)

![Six widgets in a simulated Rocket League match showing the score, shots, ball speed, demolitions, session results, and player history](preview.png)

[GitHub Releases](https://github.com/s1gh/RLOverlay/releases) includes a Windows installer and a Linux AppImage. See [all packages](docs/releases.md) for the native Arch package and archive builds. Check **Settings → Updates** for new app and widget versions.

## What's on the HUD

**Scoreboard** puts the clock, score, team shots and saves at the top center. Its goal timeline highlights the latest scorer, time and speed. Scoreboard is the only plugin enabled by default.

In **Settings → Plugins**, choose when each [widget](docs/widgets.md) appears and enable any of the six optional widgets.

- **Shot Tracker** shows each team's share of shots.
- **[Bingo](docs/widgets.md#bingo)** lets you play solo, race friends, share a card or play Lockout on a self-hosted server.
- **Velocity** shows live and peak ball speed and the fastest goal.
- **Demolition Derby** tracks demolitions, combos, and personal bests.
- **Session Tracker** shows wins, losses, win rate, and streaks.
- **Déjà Vu** shows who you've played before and your notes about them.

## Default controls

<kbd>F2</kbd> Toggle console &nbsp; · &nbsp; <kbd>F3</kbd> Toggle HUD &nbsp; · &nbsp; <kbd>F4</kbd> Edit or save layout

Open **Settings** from the console to change shortcuts, adjust visibility, or configure [text chat](docs/chat.md).

## Try it without Rocket League

Run these build commands from the repository root. Type `quit` in the console to exit the demo.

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

1. Launch `.\build-msvc\Release\rloverlay.exe` on Windows or `./build/rloverlay` on Linux.
2. Open [Player setup](docs/setup.md#player-setup) to configure live stats. Start or restart Rocket League. On Windows, use borderless or windowed mode.
3. Enter Free Play and [select your account](docs/setup.md#select-your-account) to enable personal stats. Start a match to see the scoreboard.

If the HUD doesn't appear, check [game focus](docs/overlay.md#game-focus) and [monitor selection](docs/overlay.md#monitor-selection).

## Build a plugin

Follow the [tutorial](docs/plugins/getting-started.md) to customize the [starter widget](examples/starter). Developer mode simulates matches and reloads your widget on save.

[Package and publish a widget](docs/plugins/distribution.md) or install a trusted `.rlplugin` file from **Settings → Plugins**. Installed packages cannot send Stats API commands.

- [Manifest and rendering](docs/plugins/manifest.md) · [Visibility](docs/plugins/visibility.md) · [Settings and storage](docs/plugins/settings.md)
- [Lua events and helpers](docs/plugins/events.md) · [Editor definitions](sdk/rloverlay.lua) · [JSON schema](sdk/plugin.schema.json)

## Contributing

[Development guide](docs/contributing.md) · [Manual tests](BOT-TEST.md) · [Performance benchmarks](docs/performance.md) · [Roadmap](ROADMAP.md)
