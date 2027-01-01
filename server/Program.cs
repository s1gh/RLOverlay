using System.Net;
using Microsoft.Extensions.Logging.Console;
// dotnet run should read edits from the project, not a stale build output.
if (Environment.GetEnvironmentVariable("BINGO_TILES") == null && File.Exists("config/tiles.json"))
    Environment.SetEnvironmentVariable("BINGO_TILES", Path.GetFullPath("config/tiles.json"));
if (args is ["--check-tiles"] or ["--check-tiles", _]) {
    var path = args.Length == 2 ? args[1] : TileCatalog.PathName;
    try {
        Console.WriteLine($"{TileCatalog.Load(path).Length} enabled tiles in {path}");
    } catch (Exception e) {
        Console.Error.WriteLine($"{path}: {e.Message}");
        Environment.ExitCode = 1;
    }
    return;
}
var builder = WebApplication.CreateBuilder(args);
builder.Logging.ClearProviders();
builder.Logging.AddSimpleConsole(options => {
    options.SingleLine = true;
    options.ColorBehavior = LoggerColorBehavior.Disabled;
    options.UseUtcTimestamp = true;
    options.TimestampFormat = "yyyy-MM-dd HH:mm:ss.fff'Z' ";
});
// Request diagnostics may include URLs. Log only our own safe WebSocket metadata.
builder.Logging.AddFilter("Microsoft.AspNetCore", LogLevel.Warning);
using var app = builder.Build();
var log = app.Services.GetRequiredService<ILoggerFactory>().CreateLogger("Bingo");
var password = Environment.GetEnvironmentVariable("BINGO_PASSWORD");
if (password == null && Environment.GetEnvironmentVariable("BINGO_ALLOW_PUBLIC") != "true")
{
    log.LogCritical("Startup blocked. Set BINGO_PASSWORD or explicitly set BINGO_ALLOW_PUBLIC=true.");
    Environment.ExitCode = 1;
    return;
}
Hub hub;
try {
    hub = new Hub(Environment.GetEnvironmentVariable("DATA_DIR") ?? "data", password, log);
} catch (Exception ex) {
    log.LogCritical("Startup failed error={Error} hint={Hint}", ex.GetType().Name,
        ex is InvalidOperationException ? "Check BINGO_PASSWORD length (16–128 characters)" :
        "Check DATA_DIR permissions and saved room files");
    Environment.ExitCode = 1;
    return;
}
hub.Expire();
using var cleanup = new Timer(_ => hub.Expire(), null, TimeSpan.FromMinutes(1), TimeSpan.FromMinutes(1));
bool behindTunnel = Environment.GetEnvironmentVariable("BINGO_TRUST_CLOUDFLARE") == "true";
log.LogInformation("Server ready access={Access} addressSource={Source} cleanupSeconds=60",
    password == null ? "public" : "password", behindTunnel ? "Cloudflare" : "socket");
if (password == null) log.LogWarning("Public access enabled. Anyone can create rooms.");
app.Lifetime.ApplicationStopping.Register(() => log.LogInformation("Server stopping"));
using var slots = new SemaphoreSlim(256);
app.UseWebSockets(new WebSocketOptions {
    KeepAliveInterval = TimeSpan.FromSeconds(25), KeepAliveTimeout = TimeSpan.FromSeconds(15)
});
app.MapGet("/health", () => Results.Ok(new { status = "ok" }));
app.MapGet("/v1/ws", async (HttpContext ctx) => {
    void Reject(int status, string reason)
    {
        log.LogWarning("Handshake rejected status={Status} reason={Reason}", status, reason);
        ctx.Response.StatusCode = status;
    }
    if (!ctx.WebSockets.IsWebSocketRequest || ctx.Request.Headers.ContainsKey("Origin")) {
        Reject(400, "invalid_upgrade_or_origin");
        return;
    }
    IPAddress? ip = ctx.Connection.RemoteIpAddress;
    if (behindTunnel && !IPAddress.TryParse(ctx.Request.Headers["CF-Connecting-IP"].ToString(), out ip)) {
        Reject(400, "missing_or_invalid_cloudflare_ip");
        return;
    }
    if (ip == null) { Reject(400, "missing_client_address"); return; }
    string address = (ip.IsIPv4MappedToIPv6 ? ip.MapToIPv4() : ip).ToString();
    if (!hub.AllowConnection(address)) { Reject(429, "connection_limit"); return; }
    if (!slots.Wait(0)) { Reject(503, "socket_capacity"); return; }
    try {
        using var socket = await ctx.WebSockets.AcceptWebSocketAsync();
        await hub.Run(socket, ctx.RequestAborted, address);
    } finally { slots.Release(); }
});
app.Run();


