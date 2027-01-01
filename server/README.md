# Host Bingo with Dokploy

[Play Bingo](../docs/widgets.md#bingo) · [Edit tiles](tiles.md) · [Server development](protocol.md)

One person hosts the server. Friends need the same server address and password. For v0.1.12, **update every player’s app before upgrading the server**.

## Deploy through Dokploy

1. Create a **Docker Compose** project from this repository. Select `server/compose.yaml` and keep the build context relative to that file.
2. Use one replica. Leave domains and published ports empty. The included Cloudflare connector handles public access.
3. In **Environment**, set `BINGO_PASSWORD` to a unique random password of 16–128 characters. Keep it out of Git.
4. Choose a tunnel below, then deploy.

### Quick Tunnel for testing

Leave `TUNNEL_TOKEN` empty. Open the **tunnel** logs and copy the generated `https://…trycloudflare.com` address. It changes when the connector restarts. Give everyone the new address after a restart.

### Named tunnel for a stable address

Set `TUNNEL_TOKEN` to your Cloudflare tunnel token. Route your public hostname to `http://bingo:3000`. Allow WebSockets and avoid browser challenges on `/v1/ws`.

**Keep the tunnel token private.** Players only need the Bingo password. Recreate the affected container after changing either secret.

## Test the connection

1. Visit `https://YOUR_HOST/health`. Expect `{"status":"ok"}`.
2. Open **Plugins → Bingo → Edit connection**. Enter your hostname (such as `bingo.example.com`), display name and Bingo password. RLOverlay adds `wss://` and `/v1/ws` automatically.
3. Select **Solo → Start solo**. A card should appear immediately. Click a blue square, then right-click it to undo.
4. To [play with friends](../docs/widgets.md#bingo), create a multiplayer room and share its code privately.

## Read the server logs

In Dokploy, open **Logs → bingo** for game activity or **Logs → tunnel** for routing. Search by `room=` to follow a game or `connection=` to follow one socket. These IDs don’t reveal invitation codes.

| Log event | What to check |
| --- | --- |
| `Handshake rejected` | WebSocket routing and the Cloudflare visitor IP header |
| `invalid_password` | The player’s password and the server’s `BINGO_PASSWORD` |
| `rate_limited` | Wait a minute before trying again. |
| `Tile catalog failed` | Check the tile number or JSON location in [your catalog](tiles.md). |
| `Startup failed` | Check password length, saved rooms and write access to `/data`. |

For detailed action logs, set `BINGO_LOG_LEVEL=Debug` and recreate **bingo**. Return to `Information` afterward. [Logging and local tests](protocol.md#logging)

## Access and limits

The public endpoint accepts connections. Creating, joining and resuming require the password. Joining also needs an open seat and a code. Resuming requires the player’s private token. Rotate the password and redeploy to revoke access. Players report their own gameplay stats.

Each public IP gets 30 connections and 10 room creation attempts per minute. Eight failed access checks pause entry for the rest of that minute. Players on the same network can share a limit.

Compose trusts [Cloudflare’s visitor IP header](https://developers.cloudflare.com/fundamentals/reference/http-headers/#cf-connecting-ip) on its isolated tunnel network. **Never publish the application port with this trust enabled.** Leave `BINGO_TRUST_CLOUDFLARE` off for direct connections.

## Room storage

Keep the Dokploy project name stable and back up the volume mounted at `/data`. Avoid overlapping replicas.

Cleanup runs at startup and every minute. Connected rooms stay open. After the last saved change, disconnected lobbies expire in 15 minutes, finished games in one hour and unfinished games in 24 hours.
