# Rocket League Bingo roadmap

[Project roadmap](../ROADMAP.md) · [How to play](widgets.md#bingo) · [Hosting and tile configuration](../server/README.md) · [Tile catalog](../server/config/tiles.json)

**First milestone** — Two friends can start a private game, play several real Rocket League matches and finish the same synchronized card after a brief disconnect. Three friends can pool contributions without counting one match win three times.

## Built and tested locally

- [x] Keep the server in the same repository with an independent Docker build. Run one .NET service with persistent room files and a Cloudflare Tunnel connector.
- [x] Use the existing launcher for display names, room codes, joining, starting and leaving. Keep private reconnect tokens in Core and expose board state to the Bingo widget.
- [x] Deal 5×5 cards. Solo deals a private card immediately. Versus uses identical layouts with independent progress. Co-op shares a card across two or three players. Lockout awards each tile once and ends at 13.
- [x] Count goals, assists, shots, saves, demolitions, points, wins and overtime wins. Distinguish individual single-match totals from pooled session totals.
- [x] Allow mouse claims and owner-only undo. Keep live gameplay click-through. Support the launcher card and post-match HUD.
- [x] Load validated tiles when the host starts. Preserve the dealt card on disk. Test custom labels, disabled entries, larger pools, invalid edits and recovery.
- [x] Exercise Qt clients and the .NET room logic through in-memory WebSockets. Test duplicate reports, claim ownership, reconnect tokens and server restarts.

## 1. Get a hosted game working

1. Deploy [Compose](../server/compose.yaml) in Dokploy with the tunnel token in secrets, persistent room storage and a readable tile directory. Keep the application port private. Choose the public hostname and set the client default.
2. Check HTTPS health and a real WSS upgrade through Cloudflare. Verify the desktop client can connect without a browser challenge. Check edge rate limits, application message limits and invalid room attempts.
3. Start a two-PC Versus game. Play one match together and another in separate queues. Check personal totals, highlighting, free center, diagonal wins and finality.
4. Run three-player Co-op. Verify one shared win, additive personal contributions and a hat trick belonging to one player. Race two Lockout claims and confirm every client sees one owner.
5. Break a connection during a claim, leave the room idle between games, then restart the container. Confirm the same card returns, pending actions apply once and offline claims cannot steal a tile.
6. Repeat post-match and menu clicks on Windows, Linux X11 and supported Wayland desktops. Check keyboard and controller gameplay, focus changes, scaling and multiple monitors. Test with replays, training, spectators and late joins.

**Ready when** the clients agree on the board and winner in all three multiplayer modes, the reconnect tests pass over the hosted route and the HUD never intercepts gameplay input. Record the platform, playlist, server version and any missed events.

## 2. Make sessions easier to manage

- [ ] Add ready indicators, host transfer, explicit seat release and a rematch button. Distinguish a temporary disconnect from leaving for good.
- [ ] Offer opt-in resumption after restarting RLOverlay. Decide how to protect and expire stored credentials. Today reconnect only works while the desktop process stays open.
- [ ] Show contributors, recent claims, remaining objectives and the closest line. Add a compact board, an expanded view, up to three pinned goals and optional completion notifications.
- [ ] Add a post-game summary with winning tile, match count, elapsed time and contributions. Keep personal history locally. Allow a local offline Solo card.
- [ ] Test backup restoration, room expiration, concurrent rooms and memory use. Verify Windows and Linux upgrades, older client compatibility, registry delivery and rollback before public distribution.

## 3. Improve the challenge pool

- [ ] Add a visual editor with a 5×5 preview, validation, import/export and named packs. Let hosts choose a pack, difficulty, playlist, free center and automatic/manual mix. Keep the server responsible for the final deal.
- [ ] Verify extra events in live matches before enabling them. Candidates include first goal, goal speed, shutout, comeback, streaks, epic save, aerial, backwards goal, turtle goal and low five. Keep subjective mechanics and social events manual.
- [ ] Tag challenges by category, difficulty, playlist and scope. Support objectives requiring the same match or a contribution from every player. Filter impossible combinations and discourage disruptive play.
- [ ] Aim for 60–100 verified objectives. Measure match counts to first line and balance rows, columns and diagonals. Try Quick 3×3, Normal 5×5, Hard and Extreme presets. Treat duration estimates as playtest hypotheses.
- [ ] Offer identical, shuffled and difficulty-matched random cards. Keep identical cards as the competitive default.

## 4. Explore after the core experience works

| Idea | First experiment |
| --- | --- |
| More win conditions | Blackout, Triple Bingo, timed Blitz, Endless and team versus team |
| Shared community play | Daily seeded cards, themed challenge packs and shareable results |
| Spectators | Read-only browser and OBS views with separate viewer links |
| Social features | Discord invitations, presence and private friend standings |
| Other plugins | Extract reusable room features when another plugin needs shared statistics, challenges or events |

## Decisions to preserve

Use simple mouse clicks for manual challenges, including for PC players who drive with a controller. Controller menus, radial shortcuts, phone pairing, assisted prompts and approval votes are outside the current plan. Private rooms use the honor system. A server can enforce claim order and room rules, but client-reported stats alone cannot establish competitive integrity. Keep public rankings and prizes out of scope until that changes.
