using Microsoft.AspNetCore.RateLimiting;
var builder = WebApplication.CreateBuilder(args);
builder.Services.AddRateLimiter(options => options.AddFixedWindowLimiter("connect", limit => {
    limit.PermitLimit = 120;
    limit.Window = TimeSpan.FromMinutes(1);
}));
var app = builder.Build();
var hub = new Hub(Environment.GetEnvironmentVariable("DATA_DIR") ?? "data");
using var cleanup = new Timer(_ => hub.Expire(), null, TimeSpan.Zero, TimeSpan.FromMinutes(15));
using var slots = new SemaphoreSlim(256);
app.UseWebSockets(new WebSocketOptions {
    KeepAliveInterval = TimeSpan.FromSeconds(25), KeepAliveTimeout = TimeSpan.FromSeconds(15)
});
app.UseRateLimiter();
app.MapGet("/health", () => Results.Ok(new { status = "ok" }));
app.MapGet("/v1/ws", async (HttpContext ctx) => {
    if (!ctx.WebSockets.IsWebSocketRequest || ctx.Request.Headers.ContainsKey("Origin")) {
        ctx.Response.StatusCode = 400;
        return;
    }
    if (!slots.Wait(0)) { ctx.Response.StatusCode = 503; return; }
    try {
        using var socket = await ctx.WebSockets.AcceptWebSocketAsync();
        await hub.Run(socket, ctx.RequestAborted);
    } finally { slots.Release(); }
}).RequireRateLimiting("connect");
app.Run();


