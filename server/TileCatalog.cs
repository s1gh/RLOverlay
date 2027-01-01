using System.Security.Cryptography;
using System.Text.Json;
using System.Text.Json.Serialization;

static class TileCatalog
{
    static readonly JsonSerializerOptions Options = new(JsonSerializerDefaults.Web) {
        UnmappedMemberHandling = JsonUnmappedMemberHandling.Disallow,
        AllowTrailingCommas = true
    };

    public static string PathName => Environment.GetEnvironmentVariable("BINGO_TILES")
        ?? Path.Combine(AppContext.BaseDirectory, "config", "tiles.json");

    public static Square[] Load(string path)
    {
        var tiles = JsonSerializer.Deserialize<Square[]>(File.ReadAllBytes(path), Options)
            ?? throw new InvalidDataException("Expected an array of tiles.");
        var labels = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var rules = new HashSet<(string, int, bool)>();
        var active = new List<Square>();
        for (int i = 0; i < tiles.Length; i++) {
            var tile = tiles[i];
            InvalidDataException Invalid(string detail) => new($"Tile {i + 1}: {detail}");
            if (tile == null || string.IsNullOrWhiteSpace(tile.Label) || tile.Label.Length > 80 ||
                tile.Label.Any(char.IsControl))
                throw Invalid("label must be 1–80 printable characters.");
            if (!tile.Enabled) continue;
            if (!labels.Add(tile.Label.Trim())) throw Invalid("duplicate label.");
            bool manual = tile.Stat == "manual";
            bool wins = tile.Stat is "wins" or "otWins";
            if (!manual && !wins && tile.Stat is not ("goals" or "assists" or "shots" or "saves" or "demos" or "score"))
                throw Invalid($"unknown stat '{tile.Stat}'.");
            if (tile.Target < 1 || (manual && tile.Target != 1))
                throw Invalid("target must be positive and manual tiles require 1.");
            if ((manual || wins) && tile.SingleMatch)
                throw Invalid("singleMatch is only supported for personal counters.");
            if (!manual && !rules.Add((tile.Stat, tile.Target, tile.SingleMatch)))
                throw Invalid("duplicate automatic objective.");
            var title = tile.ShortLabel ?? (manual ? tile.Label : null);
            if (title != null) {
                var lines = title.Split('\n');
                if (lines.Length > (manual ? 2 : 1) || lines.Any(line =>
                    string.IsNullOrWhiteSpace(line) || line.Length > 10 || line.Any(char.IsControl)))
                    throw Invalid("provide a shortLabel of up to 10 characters per line, two lines for manual tiles or one for automatic.");
            }
            active.Add(tile);
        }
        if (active.Count < 25) throw new InvalidDataException("At least 25 enabled tiles are required.");
        return active.ToArray();
    }

    public static Square[] Deal(bool lockout)
    {
        // Each room persists its own deal. Editing the file never changes a game in progress.
        Square[] pool;
        try {
            pool = Load(PathName);
        } catch (Exception e) when (e is JsonException or IOException or InvalidDataException or UnauthorizedAccessException) {
            Console.Error.WriteLine($"Cannot load {PathName}: {e.Message}");
            throw new InvalidOperationException("invalid_tile_configuration", e);
        }
        RandomNumberGenerator.Shuffle(pool.AsSpan());
        if (!lockout) pool[12] = new("Free", "free", 1);
        return pool[..25];
    }
}
