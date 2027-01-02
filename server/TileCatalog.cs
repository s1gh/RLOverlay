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

    // A different threshold or time window is a variant of the same challenge.
    static string Family(Square tile) => tile.Stat switch {
        "manual" when tile.Group != null => "group:" + tile.Group,
        "manual" => "manual:" + tile.Label.Trim(),
        "otWins" => "wins",
        _ => tile.Stat
    };

    public static Square[] Load(string path)
    {
        var tiles = JsonSerializer.Deserialize<Square[]>(File.ReadAllBytes(path), Options)
            ?? throw new InvalidDataException("Expected an array of tiles.");
        var labels = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        var rules = new HashSet<(string, int, bool)>();
        var detections = new HashSet<string>();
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
            if (tile.Difficulty is < 1 or > 3 || tile.MinTeamSize is < 1 or > 3)
                throw Invalid("difficulty and minTeamSize must be 1, 2 or 3.");
            if (tile.Group != null && (!manual || tile.Group.Length is < 1 or > 32 ||
                tile.Group.Any(c => !char.IsAsciiLetterOrDigit(c) && c != '-')))
                throw Invalid("group must be 1–32 letters, digits or hyphens on a manual tile.");
            if (tile.Detect != null && (!manual || tile.Detect is not
                ("crossbar" or "demolished" or "aerial" or "poolShot" or "firstGoal" or "backwards" or
                 "fastGoal" or "slowGoal" or "slowFinish" or "turtle" or "sevenOne" or "ownGoal" or "shutout" or
                 "myTurtle" or "myOwnGoal" or "myLowFive" or "leadSevenOne" or
                 "zeroBoostGoal" or "longGoal" or "lateEqualizer" or "zeroSecondGoal" or
                 "zeroBoostSave" or "saveGoal" or "comebackWin" or "postDemoGoal" or
                 "quickGoal" or "kickoffDemo" or "doubleDemo" or "kickoffGoal" or
                 "lateOtGoal" or "respawnGoal" or "lateWin" or "otKickoffGoal" or
                 "rebound" or "keepUp" or "teamGoal" or
                 "comeback" or "mvp" or "epicSave" or "lowFive")))
                throw Invalid("unknown detection or detection on an automatic stat.");
            if (tile.Detect != null && !detections.Add(tile.Detect)) throw Invalid("duplicate detection.");
            if (tile.Category != null && (!manual || tile.Category is not
                ("play" or "moment" or "garage" or "mechanic" or "finish" or "wild" or "chat")))
                throw Invalid("category must be play, moment, garage, mechanic, finish, wild or chat on a manual tile.");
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
        if (active.Select(Family).Distinct().Count() < 25)
            throw new InvalidDataException("Need 25 distinct challenges. Each automatic stat counts once, including variants.");
        return active.ToArray();
    }

    public static readonly int[][] Lines = [
        ..Enumerable.Range(0, 5).Select(i => Enumerable.Range(5 * i, 5).ToArray()),
        ..Enumerable.Range(0, 5).Select(i => Enumerable.Range(0, 5).Select(j => i + j * 5).ToArray()),
        [0, 6, 12, 18, 24], [4, 8, 12, 16, 20]
    ];

    // Compare whole boards so the free center, columns and diagonals all count.
    static Square[] Arrange(List<Square> card, bool lockout)
    {
        var tiles = card.ToArray();
        if (lockout) {
            RandomNumberGenerator.Shuffle(tiles.AsSpan());
            return tiles;
        }
        var deal = new Square[25];
        deal[12] = new("Free", "free", 1);
        var best = new Square[25];
        int cost = int.MaxValue, total = card.Sum(t => t.Difficulty);
        for (int trial = 0; trial < 96; trial++) {
            RandomNumberGenerator.Shuffle(tiles.AsSpan());
            Array.Copy(tiles, deal, 12);
            Array.Copy(tiles, 12, deal, 13, 12);
            int score = 0;
            foreach (var line in Lines) {
                int weight = 0;
                foreach (int i in line) if (i != 12) weight += deal[i].Difficulty;
                int delta = 5 * weight - total;
                score += delta * delta;
            }
            if (score >= cost) continue;
            cost = score;
            deal.CopyTo(best, 0);
        }
        return best;
    }

    public static Square[] Deal(bool lockout, int teamSize, string difficulty, Square[] previous)
    {
        // Each room persists its own deal. Editing the file never changes a game in progress.
        Square[] pool;
        try {
            pool = Load(PathName);
        } catch (Exception e) when (e is JsonException or IOException or InvalidDataException or UnauthorizedAccessException) {
            throw new InvalidOperationException("invalid_tile_configuration", e);
        }
        // Choose one variant per automatic counter before sampling manual tiles.
        RandomNumberGenerator.Shuffle(pool.AsSpan());
        var recent = previous.Select(t => t.Label).ToHashSet();
        int Rank(Square t) => difficulty switch {
            "casual" => t.Difficulty,
            "challenging" => -t.Difficulty,
            _ => 0
        };
        // Stable ordering keeps the shuffle as the tie breaker. Prefer a fresh
        // variant, then use the selected difficulty within each category.
        var eligible = pool.Where(t => t.MinTeamSize <= teamSize && (teamSize > 1 || t.Stat != "assists"))
            .OrderBy(t => recent.Contains(t.Label)).ThenBy(Rank).ToArray();
        var card = eligible.Where(t => t.Stat != "manual").DistinctBy(Family).ToList();
        int slots = lockout ? 25 : 24;
        // Select one variant, then shuffle again so large groups do not
        // crowd out single challenges with the same priority.
        var variants = eligible.Where(t => t.Stat == "manual").DistinctBy(Family).ToArray();
        RandomNumberGenerator.Shuffle(variants.AsSpan());
        var manual = variants.OrderBy(t => recent.Contains(t.Label)).ThenBy(Rank).ToArray();
        void Pick(string category, int count) =>
            card.AddRange(manual.Where(t => t.Category == category).Take(count));
        Pick("play", 5);
        Pick("finish", difficulty == "casual" ? 4 : 3);
        Pick("mechanic", difficulty switch { "casual" => 0, "challenging" => 4, _ => 2 });
        Pick("garage", 2);
        Pick("wild", difficulty switch { "casual" => 0, "challenging" => 3, _ => 2 });
        Pick("chat", 1);
        Pick("moment", slots - card.Count);
        card.AddRange(manual.Except(card).Take(slots - card.Count));
        if (card.Count < slots) throw new InvalidOperationException("not_enough_playlist_tiles");
        return Arrange(card, lockout);
    }
}
