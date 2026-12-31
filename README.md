# RLOverlay feasibility prototype

A standalone C++23 HUD for Rocket League's [Stats API](https://www.rocketleague.com/developer/stats-api). The process reads local WebSocket messages and creates small transparent Qt 6 windows. It does not inject code or inspect game memory. Outbound commands require explicit per-plugin opt-in.

![Offscreen rendering of all six widgets with sample data](preview.png)

This build uses Qt Widgets, Qt stylesheets and Lua 5.4. It measures the feasibility of separate native windows. It does not implement RmlUi, browser CSS, custom keyframes, DirectComposition or a production sandbox.

## Try it locally

Run commands from the repository root. Use only trusted local plugins.

### Windows with Visual Studio 2022

Install Desktop development with C++, C++ CMake tools for Windows, vcpkg, Git and Python 3. In PowerShell, run

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\build.ps1
```

The script builds the overlay, runs tests and opens a standalone preview. Type `quit` in the console to close it. See the [build guide](docs/build.md) for prerequisites and other build options.

### Linux

Follow the [Linux build instructions](docs/build.md#linux), then try the overlay without Rocket League.

```sh
./build/rloverlay --mode demo --preview --console
```

## Play with the overlay

1. [Connect the Stats API and select your account](docs/setup.md).
2. [Open Settings and arrange the HUD](docs/overlay.md). The default console shortcut is F2. Press F4 to edit your layout.
3. [Choose widgets](docs/widgets.md) and optionally [set up text chat](docs/chat.md).

See [game focus](docs/overlay.md#game-focus), [monitor selection](docs/overlay.md#monitor-selection) and [local data](docs/overlay.md#inspect-and-reset-local-data) for troubleshooting.

## Create a plugin

[Build your first widget](docs/plugins/getting-started.md) with the [starter example](examples/starter). Developer mode supplies a sample match and reloads your widget on save.

| Task | Guide |
| --- | --- |
| Define labels, artwork, layouts and animations | [Manifest and rendering](docs/plugins/manifest.md) |
| Control where a widget appears | [Visibility](docs/plugins/visibility.md) |
| Add options, console commands and saved data | [Settings and storage](docs/plugins/settings.md) |
| Read the game state and subscribe to events | [Lua API](docs/plugins/events.md) and [editor definitions](sdk/rloverlay.lua) |

## Work on RLOverlay

- [Host code, formatting and tests](docs/contributing.md)
- [Performance benchmarks](docs/performance.md)
- [Manual tests](BOT-TEST.md) and [roadmap](ROADMAP.md)
