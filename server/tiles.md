# Edit Bingo tiles

[Hosting](README.md) · [Default catalog](config/tiles.json) · [Card rules](../docs/widgets.md#bingo)

1. Copy the default `tiles.json` and edit the entries you want. Keep at least **25 distinct enabled challenges** for each playlist you support.
2. In Dokploy, mount the file at `/app/config/tiles.json` outside the disposable checkout. For a different container path, set `BINGO_TILES`. You can also edit the bundled catalog and rebuild.
3. In the container, run `dotnet Server.dll --check-tiles`. From the source directory `server/`, run `dotnet run -- --check-tiles config/tiles.json`.
4. Start a new card or rematch. Existing games keep their cards. If validation fails, fix the reported entry and retry.

## Example entries

These two entries belong inside a larger catalog.

```json
[
  { "label": "Make 4 saves in one match", "stat": "saves", "target": 4, "singleMatch": true },
  { "label": "Score a floor pinch", "stat": "manual", "target": 1, "shortLabel": "Floor\npinch", "group": "pinch", "category": "mechanic", "difficulty": 3 }
]
```

| Field | Rule |
| --- | --- |
| `label` | Unique tooltip, up to 80 characters. |
| `stat` | `goals`, `assists`, `shots`, `saves`, `demos`, `score`, `wins`, `otWins` or `manual`. |
| `target` | Positive integer. Use 1 for manual tiles. |
| `singleMatch` | Require one player to reach the target in one match. Omit for wins and manual tiles. |
| `shortLabel` | Up to 10 characters per line. Manual tiles allow two lines separated by `\n`. Counters use the second line for progress. |
| `difficulty` | 1 easy, 2 medium (default), 3 hard. |
| `minTeamSize` | 1, 2 or 3. Assists always require at least 2. |
| `enabled` | Set to `false` to exclude a tile. |

## Keep related challenges apart

Counters group automatically by stat. Wins and overtime wins share a slot. A card can include one points target even if the catalog has several thresholds.

Manual tiles support three extra fields.

- **group** — use the same value for related challenges, such as `pinch`. Each group counts once. Use 1–32 ASCII letters, digits or hyphens.
- **category** — choose `play`, `finish`, `mechanic`, `moment`, `wild`, `garage` or `chat`. Casual skips mechanics and highlights when enough other tiles are available. Missing categories draw from the remaining pool.
- **detect** — use a supported event key from the default catalog once. Players can still claim the square manually if an event is missing. New detection rules require client and server support.

The server prefers different challenges on rematches. It balances line difficulty for Solo, Co-op and Versus. Lockout shuffles all 25 squares.
