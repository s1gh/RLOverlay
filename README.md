# RLOverlay

A Rocket League HUD for Windows and Linux. See live stats, arrange widgets and play Bingo with friends.

**[Download RLOverlay](https://github.com/s1gh/RLOverlay/releases/latest)** · [Installation help](docs/setup.md) · [Troubleshooting](docs/setup.md#troubleshooting)

![Scoreboard, shot totals, ball speed and player history during a simulated match](preview.png)

## Play your first match

1. **Install RLOverlay.** On Windows, run `RLOverlay-Setup-x64.exe` and use borderless or windowed mode in Rocket League. On Linux, [run the AppImage](docs/setup.md#run-the-appimage).
2. **Enable live stats.** Open RLOverlay → **Player setup**, select your game and click **Enable live stats**. Restart Rocket League.
3. **Select your account.** Enter Free Play, return to **Player setup** and click **This is me** beside your name.
4. **Start a match.** The scoreboard appears at the top of the screen. Enable more [widgets](docs/widgets.md) under **Plugins**.

**F2** opens the console · **F3** toggles the HUD · **F4** edits or saves the layout

RLOverlay runs separately from the game and reads the local [Stats API](https://www.rocketleague.com/developer/stats-api). It doesn’t inject code or read game memory.

## What would you like to do?

- [Move or hide a widget](docs/overlay.md#customize-the-hud) · [Change shortcuts](docs/overlay.md#controls) · [Set up chat](docs/widgets.md#chat)
- [Play Bingo](docs/widgets.md#bingo) · [Host a private server](server/README.md)

<details>
<summary>For developers</summary>

[Build and test](docs/development/README.md) · [Make a Lua widget](docs/plugins/getting-started.md)

</details>
