# Connect to Rocket League

[RLOverlay](../README.md)

Run commands from the repository root. In Windows PowerShell with the Visual Studio build, use `.\build-msvc\Release\rloverlay.exe` wherever you see `./build/rloverlay`.

On Windows, start with manual configuration below. Linux users can use the [setup window](#first-launch-on-linux).

## Live data

For manual setup, before launching Rocket League, edit the active game's TAGame/Config/TAStatsAPI.ini (DefaultStatsAPI.ini if absent). Under the existing section set these values, preserving unrelated settings.

```ini
[TAGame.MatchStatsExporter_TA]
PacketSendRate=60
WebPort=49124
```

The [official configuration reference](https://www.rocketleague.com/developer/stats-api) caps PacketSendRate at 120. Zero disables the API. Start at 60 Hz for a live ball speed display. A scoreboard can use 10 Hz. Hit and goal events arrive independently of the snapshot rate. Restart the game and run `.\build-msvc\Release\rloverlay.exe` on Windows with MSVC or `./build/rloverlay` on Linux. The app connects to loopback, retries after disconnect and accepts JSON in text or binary frames. Pass `--port N` for a different WebPort. The TCP port must be distinct. Steam and Epic installations use the same client code and must expose the port to the host. Steam gameplay has been checked on Hyprland. Heroic and Lutris still need live verification. A waiting HUD means no usable match state has arrived yet. Open **Settings → Player** or run `status` to see the observed rate of valid `UpdateState` snapshots. The rate takes about a second to appear. After 2.5 seconds without an update the readout shows the age of the last snapshot. A connected socket can be idle between matches.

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
failing, open **Settings → Player** to check the port and setup instructions.

## First launch on Linux

Run `./build/rloverlay` without arguments. The launcher opens on **Game setup** if you have no selected account or previous setup. Use the same tab to change the port later. You can also start with `./build/rloverlay --setup` or use **Settings → Game setup** in the game.

1. Choose your installation. RLOverlay checks Steam libraries, Heroic/Legendary and common Lutris configurations, including Flatpak locations. Wine and Proton prefix copies appear separately. Start with the game installation. Only the selected file is edited.
2. To override detection, enter a game directory, a `TAGame/Config` directory, or the exact path to `TAStatsAPI.ini` or `DefaultStatsAPI.ini`. Use **Browse** in the desktop launcher to select a file.
3. Enter the WebSocket port (default 49124). **Save overlay only** remembers the path and port without touching the game. You can clear the path to save just the port. In live settings a port change reconnects immediately. The next launch uses the saved port unless you specify `--port`.
4. If needed, **Apply to game** also updates the selected INI file. It preserves a positive packet rate, enables 60 Hz when disabled and leaves TCP settings alone. The ports must differ. Restart Rocket League if it was running.
5. Enter Free Play, then open **Player** in the launcher to select your account. With the standalone setup wizard, choose **Continue to overlay** first.

Path and port preferences are stored in `game.json` alongside `layouts.json`. Before editing, RLOverlay copies the original file to the same location with `.rloverlay.bak` appended. **Restore backup** requires confirmation, restores the original file and removes that backup on success. It keeps the overlay port. Restart the game after restoring. If the game file has diverged from the expected edits, compare it with the backup manually before making further changes.

## Select your account

1. Launch `./build/rloverlay --settings` and focus Rocket League. You can also press F2 and open **Settings → Player**. Settings only opens when requested.
2. Once connected, **Choose your account** shows three steps and the console shortcut. The footer shows the connection and port. If the connection fails, the page shows the [Stats API settings](#live-data) for your configured WebPort. Restart Rocket League after editing its configuration.
3. Choose **Back to game** and enter **Free Play**. You can also start a private match with bots or join a regular match. When RLOverlay detects a player, a notification appears in the top right for 10 seconds. You can keep driving. If there’s one account, you’ll see its name and platform. With several accounts, you’ll see the player count.
4. While the notification is visible, press your console shortcut (F2 by default) to go straight to **Player**. If you missed it or closed Settings with Escape, use the same shortcut to open the console and choose **Settings → Player**. Check your name and platform (hover for the full account ID), then choose **This is me**. The overlay never selects a player automatically.
5. Select **Choose plugins** to enable personal stats. Return to **Player** to switch accounts or clear the selection. Clearing keeps your saved records.

The roster updates while the page is open. Selection pauses during goal replays and saved replays. Bot placeholders, players marked as bots and IDs shared by multiple rows are excluded. To try the picker without Rocket League, run `./build/rloverlay --mode demo --preview --settings` and open **Player**.

The console shows your display name and platform once the game reports your selected account. Run `player.status` to check whether the overlay is still waiting for game data or couldn’t find your account in the roster. Both omit the full account ID. The account picker and `player.list` still show it so you can distinguish players with the same name.

For console setup, run `player.list` in Free Play or during a match. Check the displayed name and account, then type `player.select 1` if the first row is yours. The number refers to that listing even if roster order changes. Selection requires the ID to still be present. Run `player.status` to see whether your account is detected, `player.opponents` for previous meetings, or `player.clear` to unselect. You can also select yourself from a normal roster.

Live mode stores the full Platform|Uid|Splitscreen ID and encounter keys in profile.sqlite in Qt's AppDataLocation (normally ~/.local/share/rloverlay on Linux). Clearing selection retains encounter history. History is scoped to the selected account and counts unique MatchGuids with each opposing account, excluding the current match. It counts observed participation, including private matches, even if the match was never finished. Replay ticks, teammates, missing IDs and known bot placeholders such as Unknown|0|0 are excluded. No saved RLToolkit data is imported. Demo and replay use a separate in-memory database. Try `./build/rloverlay --mode demo --player-id 'Steam|123|0' --console`.
