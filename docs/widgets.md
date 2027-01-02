# Choose your widgets

[Player setup](setup.md) · [Move or hide a widget](overlay.md#customize-the-hud)

Open **Plugins** in the launcher. Only **Scoreboard** starts enabled. Select a widget to turn it on, then open **Visibility** to choose when it appears and adjust its opacity.

**Scoreboard** defaults to 100% opacity so the game clock and score underneath stay hidden. Other widgets follow **Appearance → HUD default**, initially 95%. Moving a widget’s slider back to its default removes its override. **Reset visibility** restores both opacity and display rules for that widget.

| Widget | What it shows |
| --- | --- |
| [Scoreboard](#goal-ribbon-scoreboard) | Clock, scores, shots, saves and a goal timeline |
| Shot Tracker | Each team’s share of shots |
| Velocity | Current ball speed, peak speed and fastest goal in km/h or mph |
| Demolition Derby | Your demos, best combo and time left to chain another hit |
| Session Tracker | Wins, losses, streaks and your last eight results |
| [Déjà Vu](#déjà-vu) | Players you’ve met before and your notes |
| [Bingo](#bingo) | Challenges you can complete across matches |

For personal stats, [select your account](setup.md#select-your-account). To keep Session Tracker results when you close RLOverlay, enable **Keep results after restart**.

## Bingo

Even Solo needs a server. Ask your friend for the address and password, or [host your own](../server/README.md).

1. Enable **Plugins → Bingo**. Open **Edit connection** and enter the server hostname (such as `bingo.example.com`), display name and password. RLOverlay adds `wss://` and `/v1/ws` automatically.
2. If you’re creating a card, pick the playlist and difficulty. For example, 1v1 leaves out assists. Casual skips advanced mechanics. Standard includes two and Challenging includes four.
3. Start a card **before** your next Rocket League match. Automatic tracking begins with a new match.

| Mode | Players | How to win |
| --- | --- | --- |
| Solo | 1 | Complete a row, column or diagonal. |
| Co-op | 2–3 | Complete a line together on one shared card. |
| Versus | 2 | Complete a line first. Both players get the same card and track progress separately. |
| Lockout | 2 | Claim 13 squares first. Each square belongs to one player. |

**Playing alone?** Select **Solo → Start solo**.

**Hosting friends?** Choose a multiplayer mode, click **Create room** and share the six-character code with **Copy code**. Click **Start game** once everyone joins. The room then closes to new players.

**Joining a friend?** Select **Join room** and enter the code. The host picks the settings.

### Mark your card

- Hover over a square to read the challenge. An asterisk (`*`) indicates a single-match target. In Co-op, one player must meet it.
- Left-click a manual square to claim it. If a counter misses a play, **middle-click** that square to complete it. This requires an updated Bingo server.
- **Right-click** your own claim or correction to undo it before the game ends. Corrected squares return to the latest tracked count.
- Blue icons mark manual challenges. Counters show automatic progress. You can click the HUD in the game menu or after a match.
- During play, use the launcher card or enable **Plugins → Bingo → Click HUD tiles with the console open** (off by default). Open the RLOverlay console to click exposed tiles, then close it to resume play.
- To hide the card and keep tracking, press **F4**, select Bingo, press **H**, then **F4** again.
- Green means complete. In Lockout, red belongs to your opponent. **Match Point** highlights a possible winning move.

In **Versus**, the scores count completed squares. Mint fills your squares. An orange stripe marks your opponent’s claims. A mint square with a stripe counts for both of you. A flag marks a winning move. Check the message below the card to see who can win.

Turn off **Claim alerts** in the active room to hide claim banners while keeping the scores and markers. RLOverlay remembers this choice.

### After the game

Choose **Final card** to review the winning play. Choose **Play again** in Solo or **Rematch** with friends. Everyone must agree. A new room resets the series score.

Temporary disconnects reconnect automatically. Leaving, disabling Bingo or quitting RLOverlay discards your seat token. Start a new room if someone leaves permanently.

### Privacy

Use a server you trust. It receives your display name, match totals, a room-specific match ID and claims.

RLOverlay saves your name, server address and password in plain text in `bingo.ini` when you click **Done** in **Edit connection** or connect. Use a unique Bingo password. To forget it, clear the password field and click **Done**. Switching servers clears a saved password. You can enter new details in either order.

The address, password and invitation code are masked. If you stream, hide clipboard notifications before using **Copy code**.

## Goal Ribbon scoreboard

Choose a style in **Plugins → Scoreboard → Overview**. The preview uses sample scores. Switching styles keeps the live score and goal history.

| Style | What you see |
| --- | --- |
| Goal Ribbon (default) | Score, clock, shots, saves, goal timeline and last goal |
| Pinstripe | Compact score and clock with team-colored edges |
| Pit Wall | Team names, scores, shots and saves in two rows beside the clock |
| Ticket | Large score blocks and a light clock face with the match phase |
| Floodlight | Scores and clock with shot and save meters. Each segment represents one shot or save. The numbers keep counting past ten. |

The four alternate designs keep their proportions when resized. Goal Ribbon adapts to the shape of the frame.

Blue circles and orange diamonds mark the last 32 goals RLOverlay observed in this match, including goals scored while the scoreboard was disabled. The ring marks the latest goal. The ribbon below the timeline shows the last scorer, goal time and ball speed. Long names shorten with an ellipsis to keep the time and speed readable. Narrow layouts show just the clock and scores.

Goal history stays in memory across plugin reloads. After a Stats API reconnect, RLOverlay restores it only if the match ID and score still match. If RLOverlay started mid-match or missed a goal during a disconnect, “Last goal unavailable” appears until the next observed goal. Closing RLOverlay clears the history.

To restore the default size and position, press **F4**, select Scoreboard, press **Shift+R**, then **F4**.

## Déjà Vu

**NEW** means you haven’t met that opponent on this account. **×3** means three previous matches. Bots have no history.

Press **F2** and run `plugin.rivals.list`. To add a note for opponent 1, run `plugin.rivals.note 1 Fast kickoffs`. Remove it with `plugin.rivals.note 1 -`.

[Widget commands and previews](reference.md#widget-commands)

## Chat

Chat sends messages through the game’s keyboard controls. It starts disabled and has no HUD widget.

1. Open **Plugins → Chat**. Enter up to three messages, choose **Team** or **All** for each and click **Enable**.
2. Assign an unused function key under **Shortcuts**.
3. Test in a private bot match with chat closed. The shortcut types the message and **presses Enter**.

Valid messages and channel changes save immediately. For **Auto GG**, select your account and choose **Team** or **All**. It sends `gg` once at match end without a shortcut.

Keep chat closed and the game focused. RLOverlay can’t detect an open text field. Incorrect bindings can trigger controls or send unintended text. Check game rules before using macros online. [Troubleshoot chat](reference.md#chat-input)
