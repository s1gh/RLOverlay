using System.Net.WebSockets;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Threading.Channels;


class Peer(WebSocket socket)
{
    public string? Code;
    public int Id;
    public readonly Channel<byte[]> Out = Channel.CreateBounded<byte[]>(16);
    public void Stop() => socket.Abort();
    public void Push(object value)
    {
        if (!Out.Writer.TryWrite(JsonSerializer.SerializeToUtf8Bytes(value, JsonSerializerOptions.Web))) Stop();
    }
    public async Task Send()
    {
        try {
            await foreach (var bytes in Out.Reader.ReadAllAsync()) {
                using var timeout = new CancellationTokenSource(TimeSpan.FromSeconds(5));
                await socket.SendAsync(bytes.AsMemory(), WebSocketMessageType.Text, true, timeout.Token);
            }
        } catch (Exception e) when (e is WebSocketException or OperationCanceledException) { Stop(); }
    }
}

class Hub
{
    readonly string directory;
    readonly Dictionary<string,Room> rooms = [];
    readonly Dictionary<(string,int),Peer> clients = [];
    readonly object gate = new();

    public async Task Run(WebSocket socket, CancellationToken aborted)
    {
        var peer = new Peer(socket);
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
                    if (length == bytes.Length) return;
                    frame = await socket.ReceiveAsync(bytes.AsMemory(length), deadline.Token);
                    if (frame.MessageType != WebSocketMessageType.Text) return;
                    length += frame.Count;
                } while (!frame.EndOfMessage);
                if (Environment.TickCount64 - reset >= 10000) { reset = Environment.TickCount64; count = 0; }
                if (++count > 50) return;
                var request = JsonSerializer.Deserialize<Request>(bytes.AsSpan(0, length), JsonSerializerOptions.Web);
                if (request is null) return;
                Process(peer, request);
                if (peer.Code != null) deadline.CancelAfter(Timeout.Infinite);
            }
        } catch (Exception e) when (e is WebSocketException or OperationCanceledException or JsonException) {
            // Malformed messages and lost connections end only this session.
        } finally {
            Leave(peer);
            peer.Out.Writer.TryComplete();
            await sender;
            if (socket.State == WebSocketState.CloseReceived)
                await socket.CloseOutputAsync(WebSocketCloseStatus.NormalClosure, "", CancellationToken.None);
        }
    }

    public Hub(string path)
    {
        directory = Directory.CreateDirectory(path).FullName;
        foreach (var file in Directory.EnumerateFiles(directory, "*.room")) {
            var room = JsonSerializer.Deserialize<Room>(File.ReadAllBytes(file))!;
            rooms.Add(room.Code, room);
        }
    }

    string FileName(string code) => Path.Combine(directory, code + ".room");
    public void Expire()
    {
        lock (gate) {
            foreach (var room in rooms.Values.Where(r => r.Updated < DateTime.UtcNow.AddDays(-1)).ToArray()) {
                if (clients.Keys.Any(k => k.Item1 == room.Code)) continue;
                try {
                    File.Delete(FileName(room.Code));
                    rooms.Remove(room.Code);
                } catch (IOException e) { Console.Error.WriteLine(e.Message); }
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
                if (r.Seq == seq && seq > 0) { p.Push(new { type = "ack", seq }); return; }
                if (r.Seq != seq + 1) throw new InvalidOperationException("bad_sequence");
                var next = Copy(current);
                next.Apply(p.Id, r);
                next.Players[p.Id].Sequence++;
                Save(next);
                p.Push(new { type = "ack", seq = r.Seq });
                Broadcast(next);
            } catch (InvalidOperationException e) {
                p.Push(new { type = "error", error = e.Message });
            }
        }
    }
}


