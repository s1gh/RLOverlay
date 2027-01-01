record Square(string Label, string Stat, int Target, bool SingleMatch = false,
              string? ShortLabel = null, bool Enabled = true, string? Category = null,
              int Difficulty = 2, int MinTeamSize = 1, string? Detect = null, string? Group = null);
record Stats(int Goals, int Assists, int Saves, int Shots, int Demos, int Score, bool Won, bool Overtime)
{
    public int Value(string stat) => stat switch {
        "goals" => Goals, "assists" => Assists, "saves" => Saves,
        "shots" => Shots, "demos" => Demos, "score" => Score,
        "wins" => Won ? 1 : 0, "otWins" => Won && Overtime ? 1 : 0,
        _ => 0
    };
    public bool Valid() => new[] { Goals, Assists, Saves, Shots, Demos }.All(n => n is >= 0 and <= 500)
        && Score is >= 0 and <= 100000;
    public bool Includes(Stats old) => Goals >= old.Goals && Assists >= old.Assists &&
        Saves >= old.Saves && Shots >= old.Shots && Demos >= old.Demos &&
        Score >= old.Score && (!old.Won || Won) && (!old.Overtime || Overtime);
}

class Member
{
    public required string Name { get; init; }
    public required string KeyHash { get; init; }
    public Dictionary<string, Stats> Matches { get; init; } = [];
    public HashSet<int> Claims { get; init; } = [];
    public int Wins { get; set; }
    public int Sequence { get; set; }
}

class Room
{
    // Independent of the invitation code. Kept across saves, omitted from snapshots.
    public string LogId { get; init; } = Guid.NewGuid().ToString("N")[..12];
    public required string Code { get; init; }
    public required string Mode { get; init; }
    public List<Member> Players { get; init; } = [];
    public Square[] Card { get; set; } = [];
    public Dictionary<int,int> Owners { get; init; } = [];
    public long Revision { get; set; }
    public DateTime Updated { get; set; }
    public string? Winner { get; set; }
    public int TeamSize { get; init; } = 2;
    public string Difficulty { get; init; } = "standard";
    public int Round { get; set; }
    public DateTime Started { get; set; }
    public int ElapsedSeconds { get; set; }
    public int[] WinningTiles { get; set; } = [];
    public HashSet<int> RematchVotes { get; init; } = [];
    // First contributor to complete an objective on the shared board.
    public Dictionary<int,int> Contributions { get; init; } = [];
    public Dictionary<int,HashSet<int>> Detected { get; init; } = [];

    public void Deal()
    {
        Card = TileCatalog.Deal(Mode == "lockout", TeamSize, Difficulty, Card);
        Started = DateTime.UtcNow;
        Round++;
        ElapsedSeconds = 0;
        WinningTiles = [];
        Owners.Clear();
        Contributions.Clear();
        Detected.Clear();
        foreach (var p in Players) {
            p.Claims.Clear();
            p.Matches.Clear();
        }
        Winner = null;
        RematchVotes.Clear();
    }

    int Progress(int player, int index)
    {
        var square = Card[index];
        IEnumerable<Member> team = Mode == "coop" ? Players : new[] { Players[player] };
        if (square.Stat == "free") return 1;
        // A correction completes just this square. Keep the match reports intact.
        if (team.Any(m => m.Claims.Contains(index))) return square.Target;
        if (square.Stat == "manual") {
            bool detected = Detected.TryGetValue(index, out var ids) &&
                (Mode == "coop" || ids.Contains(player));
            return detected ? 1 : 0;
        }
        // Merge reports of the same win, but sum personal stats from different teammates.
        var matches = team.SelectMany(m => m.Matches);
        int value = square.Stat is "wins" or "otWins"
            ? matches.Where(k => k.Value.Value(square.Stat) > 0).Select(k => k.Key).Distinct().Count()
            : square.SingleMatch
                ? matches.Select(k => k.Value.Value(square.Stat)).DefaultIfEmpty().Max()
                : matches.Sum(k => k.Value.Value(square.Stat));
        return Math.Min(value, square.Target);
    }

    int[] Board(int player) => Enumerable.Range(0, Card.Length).Select(i =>
        Owners.TryGetValue(i, out int owner) && owner != player ? 0 : Progress(player, i)).ToArray();

    public object Snapshot(HashSet<int> online) => new {
        type = "state", canCorrect = true, Code, Mode, Revision, Card, Owners, Winner, Round, TeamSize, Difficulty,
        RematchVotes, rematchBy = RematchVotes.FirstOrDefault(-1),
        result = Winner == null ? null : new {
            ElapsedSeconds, WinningTiles,
            matches = Players.SelectMany(p => p.Matches.Keys).Distinct().Count()
        },
        players = Players.Select((m, id) => {
            var progress = Board(id);
            int automatic = Enumerable.Range(0, Card.Length).Count(i =>
                Card[i].Stat != "free" && progress[i] >= Card[i].Target &&
                !m.Claims.Contains(i) && (Mode != "coop" || Contributions.GetValueOrDefault(i, -1) == id));
            return new {
                id, m.Name, connected = online.Contains(id), progress, m.Claims, m.Wins,
                matches = m.Matches.Count, manual = m.Claims.Count, automatic
            };
        }).ToArray()
    };

    public void Apply(int player, Request r)
    {
        var member = Players[player];
        if (r.Type == "rematch" && Winner != null && r.Checked is bool accept) {
            if (accept) RematchVotes.Add(player);
            else RematchVotes.Remove(player);
            // Keep sessions and sequence numbers across rounds for safe retries.
            if (RematchVotes.Count == Players.Count) Deal();
            return;
        }
        if (Winner != null) throw new InvalidOperationException("finished");
        if (r.Type == "start") {
            if (player != 0 || Card.Length != 0 || Players.Count < 2)
                throw new InvalidOperationException("cannot_start");
            Deal();
            return;
        }
        if (Card.Length == 0) throw new InvalidOperationException("waiting");
        var previous = Board(player);
        if (r.Type == "manual" && r.Index is int i && i >= 0 && i < Card.Length &&
            Card[i].Stat != "free" && r.Checked is bool mark) {
            if (mark) {
                if (Owners.ContainsKey(i) || previous[i] >= Card[i].Target)
                    throw new InvalidOperationException("claimed");
                member.Claims.Add(i);
            } else {
                if (!member.Claims.Remove(i)) throw new InvalidOperationException("not_yours");
                // A real completion since the correction still counts.
                if (Progress(player, i) >= Card[i].Target) return;
                Contributions.Remove(i);
                if (Mode != "lockout") return;
                // Recheck the rival's real totals when a locked square is released.
                player = 1 - player;
                member = Players[player];
                previous = Board(player);
                Owners.Remove(i);
            }
        } else if (r.Type == "stats" && r.Match is { Length: > 0 and <= 80 } match &&
                   r.Stats is Stats stats && stats.Valid()) {
            if (member.Matches.TryGetValue(match, out var old)) {
                if (!stats.Includes(old)) throw new InvalidOperationException("stale_stats");
            } else if (member.Matches.Count >= 200) throw new InvalidOperationException("match_limit");
            member.Matches[match] = stats;
            foreach (int index in r.Detected ?? []) {
                if (index < 0 || index >= Card.Length || Card[index].Detect == null)
                    throw new InvalidOperationException("invalid_detection");
                if (Progress(player, index) > 0 || Owners.ContainsKey(index)) continue;
                if (!Detected.TryGetValue(index, out var ids)) Detected[index] = ids = [];
                ids.Add(player);
            }
        } else throw new InvalidOperationException("invalid_action");

        var board = Board(player);
        bool Done(int n) => board[n] == Card[n].Target;
        var gained = Enumerable.Range(0, 25).Where(n => Done(n) && previous[n] < Card[n].Target).ToArray();
        if (gained.Length == 0) return;
        if (Mode == "coop")
            foreach (int n in gained) Contributions[n] = player;
        if (Mode == "lockout") {
            foreach (int n in gained) Owners.TryAdd(n, player);
            if (Owners.Values.Count(p => p == player) < 13) return;
            WinningTiles = gained;
        } else {
            var lines = TileCatalog.Lines.Where(line => line.All(Done)).ToArray();
            if (lines.Length == 0) return;
            WinningTiles = gained.Where(n => lines.Any(line => line.Contains(n))).ToArray();
        }
        Winner = Mode == "coop" ? "team" : member.Name;
        if (Mode == "coop") foreach (var p in Players) p.Wins++;
        else member.Wins++;
        if (Started != default) ElapsedSeconds = Math.Max(0, (int)(DateTime.UtcNow - Started).TotalSeconds);
    }
}

record Request(string Type, string? Name = null, string? Mode = null, string? Code = null,
    string? Token = null, int? Seq = null, string? Match = null, Stats? Stats = null,
    int? Index = null, bool? Checked = null, int TeamSize = 2, string Difficulty = "standard",
    int[]? Detected = null, string? Password = null);
