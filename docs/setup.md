# Connect Rocket League

[Install RLOverlay](releases.md) · [Controls](overlay.md) · [Widgets](widgets.md)

## Player setup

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

### Advanced settings

In **Player setup → Advanced settings**, check the update rate during Free Play or select an INI file. **Save overlay only** leaves the game files alone. **Restore backup** restores the original file and removes the backup. Restart the game afterward.

## Live data

If you prefer manual setup, close Rocket League. Edit `TAGame/Config/TAStatsAPI.ini` in the active installation, or `DefaultStatsAPI.ini` if the first file is missing. Keep unrelated settings intact.

```ini
[TAGame.MatchStatsExporter_TA]
PacketSendRate=60
WebPort=49124
```

A rate of zero disables live stats. Restart Rocket League and check **Home**.

[Advanced setup and account storage](reference.md#game-configuration) · [Stats API reference](https://www.rocketleague.com/developer/stats-api)
