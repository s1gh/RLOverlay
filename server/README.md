# RLOverlay Bingo server

A standalone .NET 10 service for solo play and private games between friends. The [Bingo client](../docs/widgets.md#bingo) ships with RLOverlay. This directory builds independently of the Qt application.

## Deploy through Dokploy

1. Create a Docker Compose project using the RLOverlay repository. Select `server/compose.yaml` and keep the build context relative to that file. Run one replica on one host. Keep the project name stable so Docker reuses the named volume.
2. Leave Dokploy domains and published ports empty. The two containers communicate over the Compose network.
3. Choose the tunnel mode below and deploy. Changing the token requires recreating the connector.

### Quick Tunnel for testing

Leave `TUNNEL_TOKEN` unset or empty. **This publishes the server on a public, temporary URL.** Anyone with the address can reach the service. No domain or Cloudflare account is required.

1. Open the **tunnel** service logs in Dokploy and find the generated `https://…trycloudflare.com` address.
2. Append `/health` in a browser and verify `{"status":"ok"}`.
3. In **Plugins → Bingo**, replace `https://` with `wss://` and append `/v1/ws`. For example, `https://example.trycloudflare.com` becomes `wss://example.trycloudflare.com/v1/ws`. Give everyone the same server address, then share the room code.

The hostname changes when the connector restarts. Check the logs again and update every client. Automatic reconnect uses the previous hostname and cannot discover its replacement. Avoid restarting the connector during a game.

### Named tunnel for a stable address

Set a nonempty `TUNNEL_TOKEN` in Dokploy to select the remotely managed tunnel. Configure the public hostname in Cloudflare to route to `http://bingo:3000`. Enable WebSockets and avoid browser challenges on the desktop endpoint. Keep the token out of Git and desktop builds. A rejected token will fail the named connection without switching to a Quick Tunnel.

Check `https://YOUR_HOST/health` and connect two clients to `wss://YOUR_HOST/v1/ws`. To test alone, choose **Solo → Start solo** in Bingo, claim an amber square, then undo it. Start a game, then redeploy with the same hostname and verify room recovery.

### Room storage

The named volume at /data stores one file per room. Each accepted change replaces the previous snapshot before acknowledgement. Back up the volume and avoid overlapping replicas during deployment. Disconnected rooms expire 24 hours after the last saved change, checked every 15 minutes. Allow the container's app user to write the volume.

## Edit Bingo tiles

Edit [config/tiles.json](config/tiles.json) and rebuild to change the bundled defaults. For live editing in Dokploy, create a persistent file mount containing your custom `tiles.json` at `/app/config/tiles.json`. Keep that file outside the disposable Git checkout. For a different location set `BINGO_TILES` to the path inside the server.

Each press of **Start game** reloads the file. Rooms already in play keep their saved tiles, including after a server restart. Invalid configuration prevents new deals until corrected. The host can retry Start in the same lobby. Check server logs for the tile number or JSON location.

Run `dotnet run -- --check-tiles config/tiles.json` from this directory, or `dotnet Server.dll --check-tiles` in the container. A nonzero exit means the file needs attention.

These example entries illustrate the format. Keep at least 25 enabled entries in the complete file.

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

For manual testing run `dotnet run --urls http://127.0.0.1:3000`. Override DATA_DIR to change storage from ./data.

## WebSocket protocol v1

Send one JSON object per text message. Choose one opening message per connection.

```json
{"type":"create","mode":"solo","name":"Alex"}
{"type":"create","mode":"coop","name":"Alex"}
{"type":"join","code":"ABC234","name":"Sam"}
{"type":"resume","code":"ABC234","token":"PRIVATE_TOKEN"}
```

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

State contains code, mode, revision, card, owners, winner and players. Render card in row-major order using zero-based indices. Compare each player's progress array to the corresponding card targets. Claims identify manual squares clicked by that player. Only that player may undo them before the win. Owners maps lockout square indices to player ids. Presence changes may reuse the current revision.

Send cumulative personal totals only when relevant stats change, including the final outcome. Use a consistent opaque match identifier across teammates. Ignore replays, spectators, practice and pre-room stats. Never send session keys in URLs, raw game packets or opponent identities. Clients are trusted to report honest gameplay.

## Limits

The service serializes changes in one process. Limits are 1,000 rooms, 256 connections, 120 handshake attempts per minute globally, 50 messages per socket per 10 seconds, 4 KiB per request and 200 matches per player per room. These are guardrails, not measured capacity. Configure per-IP edge limits before wider distribution. There is no account system, host migration or public ranking.

