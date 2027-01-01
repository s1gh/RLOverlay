using System.IO.Pipelines;
using System.Net.WebSockets;
using System.Text;

// Exercise the server's real WebSocket frames without opening a network port.
var hub = new Hub(Environment.GetEnvironmentVariable("DATA_DIR")!, Environment.GetEnvironmentVariable("BINGO_TEST_PASSWORD"));
hub.Expire();
if (args is ["--check-limits"]) {
    for (int i = 0; i < 30; i++)
        if (!hub.AllowConnection("first")) throw new Exception("Early per-address limit");
    if (hub.AllowConnection("first")) throw new Exception("Missing per-address limit");
    for (int i = 0; i < 90; i++)
        if (!hub.AllowConnection("other-" + i)) throw new Exception("Shared budget exhausted early");
    if (hub.AllowConnection("last")) throw new Exception("Missing global limit");
    Console.WriteLine("PASS independent address and global connection limits");
    return;
}
var clients = new Dictionary<string, WebSocket>();
Console.WriteLine("ready");
while (await Console.In.ReadLineAsync() is string input) {
    var parts = input.Split(' ', 2);
    if (!clients.TryGetValue(parts[0], out var client)) {
        var inbound = new Pipe();
        var outbound = new Pipe();
        var server = WebSocket.CreateFromStream(new Duplex(inbound, outbound), true, null, Timeout.InfiniteTimeSpan);
        client = WebSocket.CreateFromStream(new Duplex(outbound, inbound), false, null, Timeout.InfiniteTimeSpan);
        clients.Add(parts[0], client);
        _ = Watch(hub.Run(server, CancellationToken.None, "test"));
        _ = Watch(Read(parts[0], client));
    }
    await client.SendAsync(Encoding.UTF8.GetBytes(parts[1]).AsMemory(), WebSocketMessageType.Text, true, CancellationToken.None);
}

static async Task Watch(Task task) { try { await task; } catch(Exception e) { Console.Error.WriteLine(e); } }
static async Task Read(string id, WebSocket client)
{
    var buffer = new byte[65536];
    while (true) {
        var frame = await client.ReceiveAsync(buffer.AsMemory(), CancellationToken.None);
        if (frame.MessageType == WebSocketMessageType.Close) return;
        Console.WriteLine(id + " " + Encoding.UTF8.GetString(buffer, 0, frame.Count));
    }
}

class Duplex(Pipe input, Pipe output) : Stream
{
    readonly Stream reader = input.Reader.AsStream();
    readonly Stream writer = output.Writer.AsStream();
    public override bool CanRead => true;
    public override bool CanWrite => true;
    public override bool CanSeek => false;
    public override long Position { get => throw new NotSupportedException(); set => throw new NotSupportedException(); }
    public override long Length => throw new NotSupportedException();
    public override void SetLength(long value) => throw new NotSupportedException();
    public override long Seek(long offset, SeekOrigin origin) => throw new NotSupportedException();
    public override void Flush() => writer.Flush();
    public override int Read(byte[] b,int offset,int count) => reader.Read(b,offset,count);
    public override void Write(byte[] b,int offset,int count) => writer.Write(b,offset,count);
    public override ValueTask<int> ReadAsync(Memory<byte> b,CancellationToken ct = default) => reader.ReadAsync(b,ct);
    public override ValueTask WriteAsync(ReadOnlyMemory<byte> b,CancellationToken ct = default) => writer.WriteAsync(b,ct);
}

