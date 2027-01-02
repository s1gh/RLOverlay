# Install and set up RLOverlay

[Download the latest release](https://github.com/s1gh/RLOverlay/releases/latest) · [Player setup](#player-setup) · [Troubleshooting](#troubleshooting) · [Updates](#check-for-updates)

## Install RLOverlay

Choose one file under **Assets**.

**Windows** — Run `RLOverlay-Setup-x64.exe`, then open RLOverlay from the Start menu. The installer is unsigned. Use the official release page. For a portable copy, extract the Windows ZIP and run `rloverlay.exe` inside the folder.

### Run the AppImage

On Linux, [check desktop support](overlay.md#game-focus). Download the AppImage, open a terminal in its folder and run

```sh
chmod +x RLOverlay-x86_64.AppImage
./RLOverlay-x86_64.AppImage
```

If FUSE is missing, use `./RLOverlay-x86_64.AppImage --appimage-extract-and-run`.

<details>
<summary>Arch Linux and portable Linux packages</summary>

- **Arch Linux** — install the downloaded package with `sudo pacman -U ./rloverlay-X.Y.Z-1-x86_64.pkg.tar.zst`. Replace `X.Y.Z` with the release version.
- **Archive** — extract `RLOverlay-Linux-x86_64.tar.gz`, then run `./RLOverlay/rloverlay`.

</details>

## Player setup

RLOverlay opens **Player setup** on launch until you select an account. If the Stats API is already connected, go straight to **Select your account** below. After you choose a player, the launcher opens on **Home**.

1. Open **Player setup** in RLOverlay. Select the Rocket League installation you play.
2. Click **Enable live stats**. RLOverlay backs up the game settings first. If you see **Game configured**, skip this step.
3. Start or restart Rocket League. On Windows, choose **Borderless** or **Windowed**.

## Select your account

Enter **Free Play**. Return to **Player setup** and click **This is me** beside your name. Check the platform if two players have the same name.

Start a match to see the scoreboard. For more stats, choose **Plugins** and enable the [widgets](widgets.md) you want. You can switch or clear your account later without losing its history.

## Troubleshooting

| Problem | What to try |
| --- | --- |
| Game missing from the list | Click **Choose game folder** and select Rocket League or its `TAGame/Config` folder. |
| Stats API keeps connecting | Restart the game after setup. Check that [both ports match](#launcher-connection-status). |
| My name is missing | Enter Free Play or a match and wait for live play. The picker skips bots and pauses during replays. |
| Connected but no scoreboard | Start a match, focus the game and check [HUD visibility](overlay.md#game-focus). Free Play is for account setup. |
| Still stuck | Open **Saved data → Open logs folder**. Review [the log](overlay.md#launcher-logs) before sharing it. |

## Launcher connection status

On **Home**, look for the green dot and **Connected to Rocket League**. Hover for the last error. A connected game can be idle between matches.

**Home → Port → Edit** changes the overlay port only. Match the game’s `WebPort` (default `49124`) and press **Enter**. The overlay reconnects automatically.

### Connection settings

Open **Player setup → Connection settings** to check the update rate or change the game configuration path or WebSocket port. **Save connection settings** appears when you change either field. Use it when Rocket League already sends live stats and you only need to update RLOverlay.

To undo RLOverlay’s changes to Rocket League, expand **Advanced options** and choose **Restore original game configuration**. This option appears only when a matching backup exists. Confirm to restore the file and remove the backup, then restart Rocket League. This may disable live stats. RLOverlay keeps its current port.

## Live data

If you prefer manual setup, close Rocket League. Edit `TAGame/Config/TAStatsAPI.ini` in the active installation, or `DefaultStatsAPI.ini` if the first file is missing. Keep unrelated settings intact.

```ini
[TAGame.MatchStatsExporter_TA]
PacketSendRate=60
WebPort=49124
```

A rate of zero disables live stats. Restart Rocket League and check **Home**.

[Advanced setup and account storage](reference.md#game-configuration) · [Stats API reference](https://www.rocketleague.com/developer/stats-api)

## Check for updates

Open **Updates → Check now** between games. Click **Update** to install. Automatic checks run at launch and every 12 hours.

- **Windows ZIP** users should download the new ZIP to stay portable. The updater opens the installer.
- **AppImage** keeps a backup alongside the original. The Linux archive keeps the old folder.
- **Arch** asks for approval in a terminal. Use **Show download** if the terminal doesn’t open.

Closing the launcher leaves RLOverlay running. Choose **Exit RLOverlay** from the tray icon to quit.
