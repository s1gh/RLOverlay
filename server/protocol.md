# Bingo server development

[Deployment](README.md) · [Tile reference](tiles.md)

## Play against a test player

1. Create a private Co-op, Versus or Lockout room in the Bingo plugin. Leave the lobby open.
2. From the repository root run `node server/player2.mjs` or `./server/player2.mjs` (tested on Node 20.20 and 24, no npm install). Press Enter to use RLOverlay’s saved server when offered, or type the hostname. Then enter the server password and room code. Both stay hidden as you type.
3. Click **Start game** in RLOverlay. Player 2 makes a move every 20 seconds and accepts your rematch votes.

Use `--seconds 5` for a faster game or `--manual` to start paused. During play, type `pause`, `step`, `auto 10` or `board`. Squares are numbered 1–25 from the top left. `take 7` claims a manual tile or reports simulated stats for an automatic tile. `undo 7` reverses your own manual claim. Use `rematch` when paused and `quit` to disconnect.

Use a test room. Simulated stats count toward real results in that room, and each stats report counts as a separate match. Keep the terminal open to preserve the seat across temporary disconnects.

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

```jsonl
{"type":"create","password":"YOUR_SERVER_PASSWORD","mode":"solo","name":"Alex"}
{"type":"create","password":"YOUR_SERVER_PASSWORD","mode":"coop","name":"Alex"}
{"type":"join","password":"YOUR_SERVER_PASSWORD","code":"ABC234","name":"Sam"}
{"type":"resume","password":"YOUR_SERVER_PASSWORD","code":"ABC234","token":"PRIVATE_TOKEN"}
```

A create message accepts optional `teamSize` (1, 2 or 3, default 2) and `difficulty` (`casual`, `standard` or `challenging`, default `standard`). These settings control the deal for the whole room.

The server sends a private session with code, player id, token and last accepted seq, followed by a state snapshot. Keep the token private. A resume replaces any previous connection for that player. Share only the room code. In multiplayer, player 0 starts the game after everyone joins. Membership locks at start.

- solo deals a private card on creation. Skip the start message and send the first manual or stats action with seq 1. The session token still supports reconnects.
- coop supports 2–3 players. Personal totals combine, single-match objectives require one player, and wins count once per distinct match across the room. Players may play separate matches.
- versus supports two players with the same layout and independent progress.
- lockout supports two players. First accepted completion owns a square. Thirteen wins the room.
- Other modes use a free center and the first complete row, column or diagonal wins. The winning move is final.

Each player sends sequential actions starting at 1. These examples are for the host. Replace index 7 with a manual square from the actual card.

```jsonl
{"type":"start","seq":1}
{"type":"manual","index":7,"checked":true,"seq":2}
{"type":"manual","index":7,"checked":false,"seq":3}
{"type":"stats","match":"shared-match-id","stats":{"goals":2,"assists":1,"saves":0,"shots":3,"demos":0,"score":410,"won":false,"overtime":false},"seq":4}
```

Wait for ack before advancing seq. An error leaves seq unchanged. Repeating the last accepted seq returns ack without applying changes. After reconnect use the session seq to reconcile pending actions. Retry with backoff and jitter. Respond to WebSocket pings.

After a win, send `{"type":"rematch","checked":true,"seq":N}` with the next sequence number to vote. Withdraw with `checked:false`. The state includes player IDs in `rematchVotes` and the first voter or -1 in `rematchBy`. When all players agree, the server deals a fresh card, clears round progress and increments `round`. Solo needs one vote. The room code, series wins, sessions and action sequences continue.

Finished rounds expose `result.winningTiles`, `elapsedSeconds` and `matches`. Elapsed time includes breaks. Match IDs shared by multiple players count once. Player totals exclude the free center. A shared automatic square goes to the player whose report finished it. Only the current round and room wins persist.

State contains code, mode, revision, card, owners, winner, rematchBy and players. Render card in row-major order using zero-based indices. Compare each player's progress array to the corresponding card targets. Owners maps lockout square indices to player ids. Presence changes may reuse the current revision.

When state includes `canCorrect: true`, a `manual` action can also complete an unfinished counter. This leaves match reports intact. The player's `claims` includes both manual squares and corrections. Only that player can undo them before the win. Undo restores live progress. Free squares and squares locked by another player cannot be claimed.

Send cumulative personal totals only when relevant stats change, including the final outcome. Use a consistent opaque match identifier across teammates. Ignore replays, spectators, practice and pre-room stats. Never send session keys in URLs, raw game packets or opponent identities. Clients are trusted to report honest gameplay.

## Logging

Use `docker compose -f server/compose.yaml logs -f --tail 100 bingo` from the repository root. Set `BINGO_LOG_LEVEL` in Compose or `Logging__LogLevel__Bingo` for standalone .NET.

| Level | Events |
| --- | --- |
| `Information` (default) | Startup, restored rooms, connections, joins, rounds, cleanup and shutdown |
| `Debug` | Also includes accepted actions, sequence numbers, revisions and duplicate acknowledgements |
| `Warning` | Rejected requests, limits, interrupted sockets and errors |
| `Error` | Storage, session, catalog and critical startup failures |

Application logs use UTC and omit passwords, tokens, room codes, player names, client IPs and raw messages. Each connection has a fresh ID. The room ID survives saves and reconnects.

## Limits

[Per-IP limits](README.md#access-and-limits) reset when the server restarts. The server permits 1,000 rooms, 256 concurrent connections and 120 handshakes per minute globally. Each socket accepts 50 messages per 10 seconds, up to 4 KiB each. Each player can report up to 200 matches per room.
