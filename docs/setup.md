# Connect to Rocket League

[RLOverlay](../README.md)

Run commands from the repository root. In Windows PowerShell with the Visual Studio build, use `.\build-msvc\Release\rloverlay.exe` wherever you see `./build/rloverlay`.

Start with [Player setup](#player-setup) on Windows or Linux. The manual settings below are available if you prefer to edit the game file yourself.

## Live data

For manual setup, before launching Rocket League, edit the active game's TAGame/Config/TAStatsAPI.ini (DefaultStatsAPI.ini if absent). Under the existing section set these values, preserving unrelated settings.

```ini
[TAGame.MatchStatsExporter_TA]
PacketSendRate=60
WebPort=49124
```

The [official configuration reference](https://www.rocketleague.com/developer/stats-api) caps PacketSendRate at 120. Zero disables the API. Start at 60 Hz for a live ball speed display. A scoreboard can use 10 Hz. Hit and goal events arrive independently of the snapshot rate. Restart the game and run `.\build-msvc\Release\rloverlay.exe` on Windows with MSVC or `./build/rloverlay` on Linux. The app connects to loopback, retries after disconnect and accepts JSON in text or binary frames. Pass `--port N` for a different WebPort. The TCP port must be distinct. Steam and Epic installations use the same client code and must expose the port to the host. Steam gameplay has been checked on Hyprland. Heroic and Lutris still need live verification. A waiting HUD means no usable match state has arrived yet. Open **Player setup → Advanced settings** or run `status` to see the observed rate of valid `UpdateState` snapshots. The rate takes about a second to appear. After 2.5 seconds without an update the readout shows the age of the last snapshot. A connected socket can be idle between matches.

## Launcher connection status

On Windows and Linux, click **Port · Edit** on **Home** to change the
Stats API port. Enter the `WebPort` configured in Rocket League (1–65535,
default 49124), then click **Save** or press **Enter**. RLOverlay remembers
the port and reconnects immediately if it changed. **Cancel** or **Esc**
discards the edit. This leaves Rocket League's files unchanged.
An explicit `--port` overrides the saved value for that launch.

While RLOverlay connects, the dot beside **Stats API** pulses gently. It
stays steady once connected or when you launch with `--no-motion`. Hover
over the connection card to see the attempt count, elapsed time and any
connection errors.

Linux waits two seconds between attempts. Windows retries quickly at first
if the server closes the WebSocket handshake, then waits two seconds. Time
spent waiting for the server adds to that delay.

Enter Free Play to check the incoming update rate. If the connection keeps
failing, open **Settings → Player setup** to check the port and setup instructions.

## Player setup

Start RLOverlay without arguments. The launcher opens **Player setup** if you haven’t saved a connection or selected a player. Choose that tab later or run `./build/rloverlay --setup` to open it directly.

1. **Connect to Rocket League.** If RLOverlay finds one installation, it selects it for you. If several appear, select the one you play. If none appear, click **Choose game folder** in the launcher and select the Rocket League or `TAGame/Config` folder.
2. Click **Enable live stats**. RLOverlay backs up the game settings before changing them. If you see **Game configured**, you can skip this step.
3. **Choose your account.** Start or restart Rocket League and enter Free Play. Return to the same page and select **This is me** beside your name.

Windows checks Steam libraries and Epic Games installations. Linux checks Steam, Heroic, Legendary and Lutris, including Flatpak locations. Wine and Proton prefix copies appear separately.

### Advanced settings

Open **Advanced settings** to check the packet rate, change the WebSocket port (default 49124), or enter a path to `TAStatsAPI.ini` or `DefaultStatsAPI.ini`. **Save overlay only** saves your path and port without editing the game. Clear the path to save just the port. **Enable live stats** sets the packet rate to 60 Hz if disabled, preserves a positive rate and leaves TCP settings alone.

Path and port preferences are stored in `game.json` alongside `layouts.json`. Before editing, RLOverlay copies the original file to the same location with `.rloverlay.bak` appended. **Restore backup** requires confirmation, restores the original file and removes that backup on success. It keeps the overlay port. Restart the game after restoring. If the game file has diverged from the expected edits, compare it with the backup manually before making further changes.

## Select your account

In the launcher or in-game Settings, open **Player setup**. Enter Free Play, a private match with bots or a regular match. Check your name and platform, then choose **This is me**. Hover over the account for its full ID. RLOverlay never selects a player automatically.

In game, use **Back to game** to enter Free Play. When RLOverlay detects a player, a notification appears for 10 seconds. Press the console shortcut (F2 by default) while it’s visible to return directly to the picker. If you miss it, open **Settings → Player setup**.

Select **Choose plugins** to enable personal stats. Return to **Player setup** to switch accounts or clear the selection. Clearing keeps your saved records.

The roster updates while the page is open. Selection pauses during goal replays and saved replays. Bot placeholders, players marked as bots and IDs shared by multiple rows are excluded. To try the picker without Rocket League, run `./build/rloverlay --mode demo --preview --settings` and open **Player**.

The console shows your display name and platform once the game reports your selected account. Run `player.status` to check whether the overlay is still waiting for game data or couldn’t find your account in the roster. Both omit the full account ID. The account picker and `player.list` still show it so you can distinguish players with the same name.

For console setup, run `player.list` in Free Play or during a match. Check the displayed name and account, then type `player.select 1` if the first row is yours. The number refers to that listing even if roster order changes. Selection requires the ID to still be present. Run `player.status` to see whether your account is detected, `player.opponents` for previous meetings, or `player.clear` to unselect. You can also select yourself from a normal roster.

Live mode stores the full Platform|Uid|Splitscreen ID and encounter keys in profile.sqlite in Qt's AppDataLocation (normally ~/.local/share/rloverlay on Linux). Clearing selection retains encounter history. History is scoped to the selected account and counts unique MatchGuids with each opposing account, excluding the current match. It counts observed participation, including private matches, even if the match was never finished. Replay ticks, teammates, missing IDs and known bot placeholders such as Unknown|0|0 are excluded. No saved RLToolkit data is imported. Demo and replay use a separate in-memory database. Try `./build/rloverlay --mode demo --player-id 'Steam|123|0' --console`.
