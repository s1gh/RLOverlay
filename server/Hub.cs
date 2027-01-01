using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Logging.Abstractions;
using System.Diagnostics;
using System.Net.WebSockets;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Threading.Channels;


class Peer(WebSocket socket, string address, ILogger log)
{
    public readonly string Connection = Guid.NewGuid().ToString("N")[..12];
    public string? RoomId;
    public readonly string Address = address;
    public string? Code;
    public int Id;
    public readonly Channel<byte[]> Out = Channel.CreateBounded<byte[]>(16);
    public void Stop() => socket.Abort();
    public void Push(object value)
    {
        if (Out.Writer.TryWrite(JsonSerializer.SerializeToUtf8Bytes(value, JsonSerializerOptions.Web))) return;
        log.LogWarning("Send queue full connection={Connection} room={Room}", Connection, RoomId);
        Stop();
    }
    public async Task Send()
    {
        try {
            await foreach (var bytes in Out.Reader.ReadAllAsync()) {
                using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(5));
                await socket.SendAsync(bytes.AsMemory(), WebSocketMessageType.Text, true, timeout.Token);
            }
        } catch (Exception e) when (e is WebSocketException or OperationCanceledException) {
            log.LogWarning("Send failed connection={Connection} room={Room} error={Error}",
                Connection, RoomId, e.GetType().Name);
            Stop();
        }
    }
}

class Hub
{
    readonly ILogger log;
    readonly string directory;
    readonly Dictionary<string,Room> rooms = [];
    readonly Dictionary<(string,int),Peer> clients = [];
    readonly object gate = new();

    readonly byte[]? passwordHash;
    sealed class Budget(long now)
    {
        public readonly long Start = now;
        public int Connections, Creates, Failures;
        public bool Expired(long now) => now - Start >= 60000;
    }
    readonly Dictionary<string,Budget> budgets = [];

    // All budget access is serialized by gate. Retain counters across reconnects.
    Budget ForAddress(string address)
    {
        var now = Environment.TickCount64;
        if (!budgets.TryGetValue(address, out var budget) || budget.Expired(now))
            budgets[address] = budget = new Budget(now);
        return budget;
    }

    Budget global = new(Environment.TickCount64);
    public bool AllowConnection(string address)
    {
        lock (gate) {
            long now = Environment.TickCount64;
            if (global.Expired(now)) global = new Budget(now);
            // Bound new address entries and charge the global limit only for accepted attempts.
            if (global.Connections >= 120 || ForAddress(address).Connections >= 30) return false;
            global.Connections++;
            budgets[address].Connections++;
            return true;
        }
    }

    public async Task Run(WebSocket socket, CancellationToken aborted, string address)
    {
        var peer = new Peer(socket, address, log);
        var elapsed = Stopwatch.StartNew();
        log.LogInformation("Connected connection={Connection}", peer.Connection);
        var reason = "closed";
        int received = 0;
        var sender = peer.Send();
        try {
            var bytes = new byte[4096];
            var reset = Environment.TickCount64;
            int count = 0;
            using var deadline = CancellationTokenSource.CreateLinkedTokenSource(aborted);
            deadline.CancelAfter(TimeSpan.FromSeconds(15));
            while (socket.State == WebSocketState.Open) {
                int length = 0;
                ValueWebSocketReceiveResult frame;
                do {
                    if (length == bytes.Length) { reason = "message_too_large"; return; }
                    frame = await socket.ReceiveAsync(bytes.AsMemory(length), deadline.Token);
                    if (frame.MessageType == WebSocketMessageType.Close) return;
                    if (frame.MessageType != WebSocketMessageType.Text) { reason = "non_text"; return; }
                    length += frame.Count;
                } while (!frame.EndOfMessage);
                if (Environment.TickCount64 - reset >= 10000) { reset = Environment.TickCount64; count = 0; }
                if (++count > 50) { reason = "message_limit"; return; }
                received++;
                var request = JsonSerializer.Deserialize<Request>(bytes.AsSpan(0, length), JsonSerializerOptions.Web);
                if (request is null) { reason = "empty_request"; return; }
                Process(peer, request);
                if (peer.Code != null) deadline.CancelAfter(Timeout.Infinite);
            }
        } catch (JsonException) {
            reason = "invalid_json";
        } catch (OperationCanceledException) {
            reason = aborted.IsCancellationRequested ? "aborted" : "entry_timeout";
        } catch (WebSocketException e) {
            reason = e.WebSocketErrorCode.ToString();
        } catch (Exception e) {
            reason = "server_error";
            // Exception messages can include filenames containing invitation codes.
            log.LogError("Session failed connection={Connection} room={Room} error={Error} method={Method} hresult={HResult}",
                peer.Connection, peer.RoomId, e.GetType().Name, e.TargetSite?.Name, e.HResult);
        } finally {
            Leave(peer);
            peer.Out.Writer.TryComplete();
            await sender;
            if (socket.State == WebSocketState.CloseReceived) {
                try { await socket.CloseOutputAsync(WebSocketCloseStatus.NormalClosure, "", aborted); }
                catch (Exception e) when (e is WebSocketException or OperationCanceledException) { reason = "close_interrupted"; }
            }
            log.Log(reason == "closed" ? LogLevel.Information : LogLevel.Warning,
                "Disconnected connection={Connection} room={Room} reason={Reason} received={Received} elapsedMs={Elapsed}",
                peer.Connection, peer.RoomId, reason, received, elapsed.ElapsedMilliseconds);
        }
    }

    public Hub(string path, string? password, ILogger? logger = null)
    {
        log = logger ?? NullLogger.Instance;
        if (password != null) {
            if (string.IsNullOrWhiteSpace(password) || password.Length is < 16 or > 128)
                throw new InvalidOperationException("BINGO_PASSWORD must be 16–128 characters.");
            passwordHash = SHA256.HashData(Encoding.UTF8.GetBytes(password));
        }
        directory = Directory.CreateDirectory(path).FullName;
        foreach (var file in Directory.EnumerateFiles(directory, "*.room")) {
            var room = JsonSerializer.Deserialize<Room>(File.ReadAllBytes(file))!;
            rooms.Add(room.Code, room);
        }
        log.LogInformation("Storage loaded rooms={Rooms}", rooms.Count);
    }

    string FileName(string code) => Path.Combine(directory, code + ".room");
    public void Expire()
    {
        lock (gate) {
            long tick = Environment.TickCount64;
            foreach (var key in budgets.Where(pair => pair.Value.Expired(tick)).Select(pair => pair.Key).ToArray())
                budgets.Remove(key);
            var now = DateTime.UtcNow;
            foreach (var room in rooms.Values.ToArray()) {
                var lifetime = room.Card.Length == 0 ? TimeSpan.FromMinutes(15)
                    : room.Winner != null ? TimeSpan.FromHours(1) : TimeSpan.FromDays(1);
                if (now - room.Updated < lifetime) continue;
                if (clients.Keys.Any(k => k.Item1 == room.Code)) continue;
                try {
                    File.Delete(FileName(room.Code));
                    rooms.Remove(room.Code);
                    log.LogInformation("Expired room={Room} idleMinutes={Idle} remaining={Remaining}",
                        room.LogId, (int)(now - room.Updated).TotalMinutes, rooms.Count);
                } catch (Exception e) when (e is IOException or UnauthorizedAccessException) {
                    log.LogError("Cleanup failed room={Room} error={Error} hresult={HResult}",
                        room.LogId, e.GetType().Name, e.HResult);
                }
            }
        }
    }

    void Save(Room room)
    {
        room.Revision++;
        room.Updated = DateTime.UtcNow;
        var path = FileName(room.Code);
        File.WriteAllBytes(path + ".tmp", JsonSerializer.SerializeToUtf8Bytes(room));
        File.Move(path + ".tmp", path, true);
        rooms[room.Code] = room;
    }

    void Broadcast(Room room)
    {
        var peers = clients.Values.Where(p => p.Code == room.Code).ToList();
        var state = room.Snapshot(peers.Select(p => p.Id).ToHashSet());
        foreach (var p in peers) p.Push(state);
    }

    public void Leave(Peer p)
    {
        lock (gate) {
            if (p.Code != null && clients.GetValueOrDefault((p.Code,p.Id)) == p) {
                clients.Remove((p.Code,p.Id));
                Broadcast(rooms[p.Code]);
            }
        }
    }

    static string Hash(string key) => Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(key)));
    // Work on a copy. Only publish state after the atomic file replacement succeeds.
    static Room Copy(Room room) => JsonSerializer.Deserialize<Room>(JsonSerializer.SerializeToUtf8Bytes(room))!;

    void Enter(Peer peer, Request r)
    {
        var budget = ForAddress(peer.Address);
        if (budget.Failures >= 8) throw new InvalidOperationException("rate_limited");
        if (passwordHash != null && !CryptographicOperations.FixedTimeEquals(
            passwordHash, SHA256.HashData(Encoding.UTF8.GetBytes(r.Password ?? "")))) {
            budget.Failures++;
            throw new InvalidOperationException("invalid_password");
        }
        if (r.Type == "create" && ++budget.Creates > 10)
            throw new InvalidOperationException("rate_limited");
        try {
            Admit(peer, r);
        } catch (InvalidOperationException) {
            if (r.Type is "join" or "resume") budget.Failures++;
            throw;
        }
    }

    void Admit(Peer peer, Request r)
    {
        Room room;
        string token;
        int id;
        if (r.Type == "create" && r.Mode is "solo" or "coop" or "versus" or "lockout") {
            if (rooms.Count >= 1000) throw new InvalidOperationException("capacity");
            string code;
            do { code = RandomNumberGenerator.GetString("ABCDEFGHJKLMNPQRSTUVWXYZ23456789", 6); }
            while (rooms.ContainsKey(code));
            if (r.TeamSize is < 1 or > 3 || r.Difficulty is not ("casual" or "standard" or "challenging"))
                throw new InvalidOperationException("invalid_card_options");
            room = new Room { Code = code, Mode = r.Mode, TeamSize = r.TeamSize, Difficulty = r.Difficulty };
        } else if (r.Type is "join" or "resume" && rooms.TryGetValue(r.Code ?? "", out var existing))
            room = Copy(existing);
        else throw new InvalidOperationException("invalid_room");

        if (r.Type == "resume") {
            token = r.Token ?? "";
            var hash = Hash(token);
            id = room.Players.FindIndex(m => m.KeyHash == hash);
            if (id < 0) throw new InvalidOperationException("invalid_session");
        } else {
            int limit = room.Mode == "coop" ? 3 : 2;
            if (room.Card.Length != 0 || room.Players.Count >= limit)
                throw new InvalidOperationException("closed");
            var name = r.Name?.Trim();
            if (name is not { Length: > 0 and <= 24 } || name.Any(char.IsControl) ||
                room.Players.Any(m => string.Equals(m.Name, name, StringComparison.OrdinalIgnoreCase)))
                throw new InvalidOperationException("invalid_name");
            token = RandomNumberGenerator.GetHexString(64);
            id = room.Players.Count;
            room.Players.Add(new Member { Name = name, KeyHash = Hash(token) });
            // Deal before saving so a solo room is never open to joiners.
            if (room.Mode == "solo") room.Deal();
            Save(room);
        }
        peer.RoomId = room.LogId;
        log.LogInformation("Room access action={Action} connection={Connection} room={Room} mode={Mode} seat={Seat} players={Players} round={Round}",
            r.Type, peer.Connection, room.LogId, room.Mode, id + 1, room.Players.Count, room.Round);
        peer.Code = room.Code;
        peer.Id = id;
        if (clients.TryGetValue((room.Code,id), out var old)) old.Stop();
        clients[(room.Code,id)] = peer;
        peer.Push(new { type = "session", room.Code, id, token, seq = room.Players[id].Sequence });
        Broadcast(room);
    }

    public void Process(Peer p, Request r)
    {
        lock (gate) {
            try {
                if (p.Code == null) { Enter(p, r); return; }
                if (clients.GetValueOrDefault((p.Code,p.Id)) != p) return;
                var current = rooms[p.Code];
                int seq = current.Players[p.Id].Sequence;
                if (r.Seq == seq && seq > 0) {
                    log.LogDebug("Duplicate acknowledged connection={Connection} room={Room} seq={Seq}", p.Connection, p.RoomId, seq);
                    p.Push(new { type = "ack", seq });
                    return;
                }
                if (r.Seq != seq + 1) throw new InvalidOperationException("bad_sequence");
                var next = Copy(current);
                next.Apply(p.Id, r);
                next.Players[p.Id].Sequence++;
                Save(next);
                log.LogDebug("Action accepted connection={Connection} room={Room} action={Action} seq={Seq} revision={Revision}",
                    p.Connection, p.RoomId, r.Type, r.Seq, next.Revision);
                if (next.Round != current.Round)
                    log.LogInformation("Round started room={Room} round={Round} mode={Mode} players={Players}",
                        next.LogId, next.Round, next.Mode, next.Players.Count);
                if (next.Winner != null && current.Winner == null)
                    log.LogInformation("Round finished room={Room} round={Round} elapsedSeconds={Elapsed}",
                        next.LogId, next.Round, next.ElapsedSeconds);
                p.Push(new { type = "ack", seq = r.Seq });
                Broadcast(next);
            } catch (InvalidOperationException e) {
                // Unknown action names are arbitrary client input.
                string action = r.Type is "create" or "join" or "resume" or "start" or "rematch" or "stats" or "manual"
                    ? r.Type : "unknown";
                if (e.InnerException is Exception cause) {
                    log.LogError("Tile catalog failed connection={Connection} room={Room} error={Error} detail={Detail}",
                        p.Connection, p.RoomId, cause.GetType().Name, cause switch {
                            InvalidDataException => cause.Message,
                            JsonException json => $"line {json.LineNumber + 1}, byte {json.BytePositionInLine}",
                            _ => "Check BINGO_TILES and file permissions"
                        });
                }
                log.LogWarning("Request rejected connection={Connection} room={Room} action={Action} reason={Reason}",
                    p.Connection, p.RoomId, action, e.Message);
                p.Push(new { type = "error", error = e.Message });
            }
        }
    }
}


