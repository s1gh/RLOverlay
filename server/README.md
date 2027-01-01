# RLOverlay Bingo server

A standalone .NET 10 service for solo play and private games between friends. The [Bingo client](../docs/widgets.md#bingo) ships with RLOverlay. This directory builds independently of the Qt application.

## Deploy through Dokploy

1. Create a Docker Compose project using the RLOverlay repository. Select `server/compose.yaml` and keep the build context relative to that file. Run one replica on one host. Keep the project name stable so Docker reuses the named volume.
2. Leave Dokploy domains and published ports empty. The two containers communicate over the Compose network.
3. In the Dokploy environment, set `BINGO_PASSWORD` to a unique random password of 16–128 characters. Use a password manager to generate it. Share it privately with friends. Keep it separate from `TUNNEL_TOKEN`, which belongs only to the connector.
4. Update every player’s RLOverlay client to a build with the **Password** field before deploying the protected server. Choose the tunnel mode below and deploy. Changing either secret requires recreating its container.

### Friends-only access

Enter the password under **Plugins → Bingo → Edit connection**. The server requires it to create, join or resume a room, including Solo. Joining also needs a room code. Resuming also needs the private session token. Anyone with the shared password can create their own games. Rotate it and redeploy to revoke shared access.

The health check and WebSocket handshake remain publicly reachable. Password verification happens on the first WebSocket message, before any room lookup. Use WSS and connect only to a trusted server. The launcher masks the address, password and join code. **Copy code** puts the invitation on the system clipboard. Hide clipboard notifications and clipboard history from your stream.

The supplied Compose network isolates Bingo behind the tunnel and sets `BINGO_TRUST_CLOUDFLARE=true`. This uses [Cloudflare’s visitor IP header](https://developers.cloudflare.com/fundamentals/reference/http-headers/#cf-connecting-ip) for limits. Leave that setting off for direct connections and never publish the application port with it enabled. A different reverse proxy will share one IP budget unless it has its own access controls.

### Quick Tunnel for testing

Leave `TUNNEL_TOKEN` unset or empty. **This publishes the server on a public, temporary URL.** Anyone with the address can reach the service. No domain or Cloudflare account is required.

1. Open the **tunnel** service logs in Dokploy and find the generated `https://…trycloudflare.com` address.
2. Append `/health` in a browser and verify `{"status":"ok"}`.
3. In **Plugins → Bingo**, replace `https://` with `wss://` and append `/v1/ws`. For example, `https://example.trycloudflare.com` becomes `wss://example.trycloudflare.com/v1/ws`. Give everyone the same server address, then share the room code.

The hostname changes when the connector restarts. Check the logs again and update every client. Automatic reconnect uses the previous hostname and cannot discover its replacement. Avoid restarting the connector during a game.

### Named tunnel for a stable address

Set a nonempty `TUNNEL_TOKEN` in Dokploy to select the remotely managed tunnel. Configure the public hostname in Cloudflare to route to `http://bingo:3000`. Enable WebSockets and avoid browser challenges on the desktop endpoint. Keep the token out of Git and desktop builds. A rejected token will fail the named connection without switching to a Quick Tunnel.

Check `https://YOUR_HOST/health` and connect two clients to `wss://YOUR_HOST/v1/ws`. To test alone, choose **Solo → Start solo** in Bingo, claim a blue-outlined square, then undo it. Start a game, then redeploy with the same hostname and verify room recovery.

### Read the server logs

In Dokploy, open **Logs** for the **bingo** service. The **tunnel** service has separate connector logs. With local Compose, run `docker compose -f server/compose.yaml logs -f --tail 100 bingo` from the repository root.

Each server event is a single line on stdout with a UTC timestamp and severity. Search for `room=` followed by the diagnostic ID to follow a game across players and reconnects. A new socket gets a new `connection=` ID. The room ID is independent of the invitation code. The server omits passwords, session tokens, invitation codes, player names, client addresses and raw messages from these events.

Set `BINGO_LOG_LEVEL` in Dokploy and recreate **bingo** to change verbosity. For a standalone .NET process, set `Logging__LogLevel__Bingo` instead.

| Level | What appears |
| --- | --- |
| `Information` (default) | Startup, restored room count, connections, room creation, joins, reconnects, rounds, cleanup and shutdown, plus warnings and errors |
| `Debug` | Also records accepted actions, sequence numbers, revisions and duplicate acknowledgements. Use temporarily to investigate missed updates. |
| `Warning` | Rejected requests, connection limits, invalid messages, interrupted sockets and errors |
| `Error` | Storage, session and catalog failures, plus critical startup errors |

For connection problems, look for `Handshake rejected` before a socket opens or `Request rejected` after it opens. A missing visitor address points to the tunnel configuration. For a rejected deal, check the preceding `Tile catalog failed` event for validation details. If the connector is reachable but there are no connection events, check the tunnel logs and routing.

### Room storage

The named volume at /data stores one file per room. Each accepted change replaces the previous snapshot before acknowledgement. Back up the volume and avoid overlapping replicas during deployment. Cleanup runs at startup and every minute. Rooms with connected players are retained. Disconnected lobbies expire 15 minutes after the last saved change, finished games after one hour and unfinished games after 24 hours. Allow the container's app user to write the volume.

## Edit Bingo tiles

Edit [config/tiles.json](config/tiles.json) and rebuild to change the bundled defaults. For live editing in Dokploy, create a persistent file mount containing your custom `tiles.json` at `/app/config/tiles.json`. Keep that file outside the disposable Git checkout. For a different location set `BINGO_TILES` to the path inside the server.

Each new deal, including a rematch, reloads the file. Rooms already in play keep their saved tiles, including after a server restart. Invalid configuration prevents new deals until corrected. The host can retry Start in the same lobby. Check server logs for the tile number or JSON location.

Run `dotnet run -- --check-tiles config/tiles.json` from this directory, or `dotnet Server.dll --check-tiles` in the container. A nonzero exit means the file needs attention.

Keep at least **25 distinct enabled challenges** in the complete file. All targets and time windows for one stat count as a single challenge. Wins and overtime wins share one slot. Each manual label counts separately. If you mounted an older custom catalog, add distinct challenges before upgrading.

The dealer picks one variant of each eligible stat and fills the remaining slots with distinct manual challenges. A rematch prefers unused labels from the previous card. Solo, Co-op and Versus compare 96 arrangements by total difficulty across rows, columns and diagonals. Lockout uses a plain shuffle because it rewards any 13 squares. For example, 500 points in one match and 1,200 total points can appear on different cards, but never together.

Manual tiles can have an optional **category**. A Standard 2v2 or 3v3 card includes five personal plays (`play`), three scoring challenges (`finish`), two advanced shots (`mechanic`), two highlights (`wild`) and five match moments (`moment`, six in Lockout). Custom packs can still reserve up to two `garage` sightings and one `chat` tile. The server never reads chat. Players claim opponent taunts and quick chat spam manually.

Give related manual challenges the same **group** to deal at most one per card. For example, all pinch variants use `"group": "pinch"`. Use 1–32 ASCII letters, digits or hyphens. Each group counts once toward the minimum of 25 distinct challenges.

Optional **difficulty** rates an entry from 1 (easy) to 3 (hard), default 2. **minTeamSize** is 1, 2 or 3, default 1. Assists always require at least two players on a team. Casual favors easier targets, takes four finishes and skips mechanics and highlights. Challenging favors harder targets and takes four mechanics and three highlights. Custom catalogs may fill missing slots from any remaining eligible category.

The optional **detect** key on a manual square enables a matching client-side event detector. Use each key at most once. See [the bundled catalog](config/tiles.json) for supported keys and their intended meanings. A client can send `detected` as an array of zero-based card indices on its stats action. The server rejects indices without a detector. Ordinary manual claims still work if no signal arrives.

Example entries

```json
[
  { "label": "Make four saves in one game", "stat": "saves", "target": 4, "singleMatch": true, "shortLabel": "Saves" },
  { "label": "Score after a fake", "stat": "manual", "target": 1, "shortLabel": "Fake\\ngoal" }
]
```

- **label** is the full tooltip. Use a unique name of up to 80 characters.
- **shortLabel** controls the HUD caption. Use up to 10 characters per line. Manual tiles allow two lines separated by `\n`. Automatic tiles reserve the second line for progress and default to the stat name. Use short words because glyph widths vary.
- **stat** accepts `goals`, `assists`, `saves`, `shots`, `demos`, `score`, `wins`, `otWins` or `manual`. New kinds of automatic detection still require game data and code.
- **target** is a positive integer. Manual tiles always use 1. Set **singleMatch** to true for an individual performance in one game. It defaults to false and cannot be used with wins or manual claims.
- Set **enabled** to false to exclude an entry. Avoid duplicate automatic rules with the same stat, target and scope. The server samples without replacement. It supplies the free center for Solo, Versus and Co-op. Lockout uses all 25 slots.

See the [Bingo roadmap](../docs/bingo-roadmap.md) for planned editing and balancing tools.

## Local checks

Run from server/ with .NET 10 and Node 24. Node is only used for tests.

```sh
dotnet build
node test.mjs
```

The test starts a temporary local server and restarts it with the same data. Where loopback is unavailable, exercise the same messages over paired WebSocket streams instead.

```sh
dotnet build tests/Bridge.csproj
node test.mjs --memory
```

For a cross-language test, build the desktop `bingo_tests` target, set `TEST_BINGO_BRIDGE` to the absolute path of `tests/bin/Debug/net10.0/Bridge.dll` under this folder, then run the `bingo` CTest from the desktop build. Two Qt clients exchange messages through the server's in-memory WebSockets. The test exercises the actual Lua card, claims, undo and stat updates. It does not exercise the HTTP upgrade or Cloudflare.

For manual testing set `BINGO_PASSWORD` in the server environment and run `dotnet run --urls http://127.0.0.1:3000`. For an isolated passwordless local test only, leave the password unset and set `BINGO_ALLOW_PUBLIC=true` explicitly. The supplied Compose deployment requires a password. Override DATA_DIR to change storage from ./data.

## WebSocket protocol v1

Send one JSON object per text message. Choose one opening message per connection. Include the shared password only on this opening message. Never place it in the URL.

```json
{"type":"create","password":"SERVER_PASSWORD","mode":"solo","name":"Alex"}
{"type":"create","password":"SERVER_PASSWORD","mode":"coop","name":"Alex"}
{"type":"join","password":"SERVER_PASSWORD","code":"ABC234","name":"Sam"}
{"type":"resume","password":"SERVER_PASSWORD","code":"ABC234","token":"PRIVATE_TOKEN"}
```

A create message accepts optional `teamSize` (1, 2 or 3, default 2) and `difficulty` (`casual`, `standard` or `challenging`, default `standard`). These settings control the deal for the whole room.

The server sends a private session with code, player id, token and last accepted seq, followed by a state snapshot. Keep the token private. A resume replaces any previous connection for that player. Share only the room code. In multiplayer, player 0 starts the game after everyone joins. Membership locks at start.

- solo deals a private card on creation. Skip the start message and send the first manual or stats action with seq 1. The session token still supports reconnects.
- coop supports 2–3 players. Personal totals combine, single-match objectives require one player, and wins count once per distinct match across the room. Players may play separate matches.
- versus supports two players with the same layout and independent progress.
- lockout supports two players. First accepted completion owns a square. Thirteen wins the room.
- Other modes use a free center and the first complete row, column or diagonal wins. The winning move is final.

Each player sends sequential actions starting at 1. These examples are for the host. Replace index 7 with a manual square from the actual card.

```json
{"type":"start","seq":1}
{"type":"manual","index":7,"checked":true,"seq":2}
{"type":"manual","index":7,"checked":false,"seq":3}
{"type":"stats","match":"shared-match-id","stats":{"goals":2,"assists":1,"saves":0,"shots":3,"demos":0,"score":410,"won":false,"overtime":false},"seq":4}
```

Wait for ack before advancing seq. An error leaves seq unchanged. Repeating the last accepted seq returns ack without applying changes. After reconnect use the session seq to reconcile pending actions. Retry with backoff and jitter. Respond to WebSocket pings.

After a win, send `{"type":"rematch","checked":true,"seq":N}` with the next sequence number to vote. Withdraw with `checked:false`. The state includes player IDs in `rematchVotes` and the first voter or -1 in `rematchBy`. When all players agree, the server deals a fresh card, clears round progress and increments `round`. Solo needs one vote. The room code, series wins, sessions and action sequences continue.

Finished rounds expose `result.winningTiles`, `elapsedSeconds` and `matches`. Elapsed time includes breaks. Match IDs shared by multiple players count once. Player totals exclude the free center. A shared automatic square goes to the player whose report finished it. Only the current round and room wins persist.

State contains code, mode, revision, card, owners, winner, rematchBy and players. Render card in row-major order using zero-based indices. Compare each player's progress array to the corresponding card targets. Claims identify manual squares clicked by that player. Only that player may undo them before the win. Owners maps lockout square indices to player ids. Presence changes may reuse the current revision.

Send cumulative personal totals only when relevant stats change, including the final outcome. Use a consistent opaque match identifier across teammates. Ignore replays, spectators, practice and pre-room stats. Never send session keys in URLs, raw game packets or opponent identities. Clients are trusted to report honest gameplay.

## Limits

The service serializes changes in one process. Each IP has a one-minute window with up to 30 WebSocket handshakes and 10 room creation attempts. After eight failed password, join or resume checks, room access from that IP pauses for the rest of the window. These limits are shared by players on the same public IP and reset on server restart. Global limits are 1,000 rooms, 256 connections, 120 handshake attempts per minute globally, 50 messages per socket per 10 seconds, 4 KiB per request and 200 matches per player per room. These are guardrails, not measured capacity. Configure per-IP edge limits before wider distribution. There is no account system, host migration or public ranking.

