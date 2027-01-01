using System.Security.Cryptography;

record Square(string Label, string Stat, int Target, bool SingleMatch = false);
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
    public int Sequence { get; set; }
}

class Room
{
    public required string Code { get; init; }
    public required string Mode { get; init; }
    public List<Member> Players { get; init; } = [];
    public Square[] Card { get; set; } = [];
    public Dictionary<int,int> Owners { get; init; } = [];
    public long Revision { get; set; }
    public DateTime Updated { get; set; }
    public string? Winner { get; set; }

    static Square[] Deal(bool lockout)
    {
        Square[] pool = [
            new("Score 3 goals", "goals", 3), new("Hat trick", "goals", 3, true),
            new("Score 10 goals", "goals", 10), new("Get an assist", "assists", 1),
            new("2 assists in a match", "assists", 2, true), new("5 assists", "assists", 5),
            new("3 saves in a match", "saves", 3, true), new("Make 7 saves", "saves", 7),
            new("Take 12 shots", "shots", 12), new("5 shots in a match", "shots", 5, true),
            new("Get a demo", "demos", 1), new("2 demos in a match", "demos", 2, true),
            new("Get 5 demos", "demos", 5), new("500 points in a match", "score", 500, true),
            new("Earn 1500 points", "score", 1500), new("Win twice", "wins", 2),
            new("Win in overtime", "otWins", 1),
            new("Rule 1", "manual", 1), new("Double tap", "manual", 1),
            new("Fake an opponent", "manual", 1), new("Bump goal", "manual", 1),
            new("Spot matching cars", "manual", 1), new("See a triple commit", "manual", 1),
            new("See an open net miss", "manual", 1), new("Score from the wall", "manual", 1)
        ];
        RandomNumberGenerator.Shuffle(pool.AsSpan());
        if (!lockout) pool[12] = new("Free", "free", 1);
        return pool;
    }

    int Progress(int player, int index)
    {
        var square = Card[index];
        IEnumerable<Member> team = Mode == "coop" ? Players : new[] { Players[player] };
        if (square.Stat == "free") return 1;
        if (square.Stat == "manual") return team.Any(m => m.Claims.Contains(index)) ? 1 : 0;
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
        type = "state", Code, Mode, Revision, Card, Owners, Winner,
        players = Players.Select((m, id) => new {
            id, m.Name, connected = online.Contains(id), progress = Board(id), m.Claims
        }).ToArray()
    };

    public void Apply(int player, Request r)
    {
        var member = Players[player];
        if (Winner != null) throw new InvalidOperationException("finished");
        if (r.Type == "start") {
            if (player != 0 || Card.Length != 0 || Players.Count < 2)
                throw new InvalidOperationException("cannot_start");
            Card = Deal(Mode == "lockout");
            return;
        }
        if (Card.Length == 0) throw new InvalidOperationException("waiting");
        if (r.Type == "manual" && r.Index is int i && i >= 0 && i < Card.Length &&
            Card[i].Stat == "manual" && r.Checked is bool mark) {
            if (mark) {
                if (Owners.ContainsKey(i) || Progress(player, i) != 0)
                    throw new InvalidOperationException("claimed");
                member.Claims.Add(i);
            } else {
                if (!member.Claims.Remove(i)) throw new InvalidOperationException("not_yours");
                Owners.Remove(i);
            }
        } else if (r.Type == "stats" && r.Match is { Length: > 0 and <= 80 } match &&
                   r.Stats is Stats stats && stats.Valid()) {
            if (member.Matches.TryGetValue(match, out var old)) {
                if (!stats.Includes(old)) throw new InvalidOperationException("stale_stats");
            } else if (member.Matches.Count >= 200) throw new InvalidOperationException("match_limit");
            member.Matches[match] = stats;
        } else throw new InvalidOperationException("invalid_action");

        var board = Board(player);
        bool Done(int n) => board[n] == Card[n].Target;
        if (Mode == "lockout") {
            for (int n = 0; n < 25; n++) if (Done(n)) Owners.TryAdd(n, player);
            if (Owners.Values.Count(p => p == player) >= 13) Winner = member.Name;
            return;
        }
        var line = Enumerable.Range(0, 5);
        if (line.Any(row => line.All(col => Done(row * 5 + col)) || line.All(col => Done(col * 5 + row))) ||
            line.All(n => Done(n * 6)) || line.All(n => Done(4 + n * 4)))
            Winner = Mode == "coop" ? "team" : member.Name;
    }
}

record Request(string Type, string? Name = null, string? Mode = null, string? Code = null,
    string? Token = null, int? Seq = null, string? Match = null, Stats? Stats = null,
    int? Index = null, bool? Checked = null);
