using System.Diagnostics;
using System.Net;
using System.Text;
using System.Text.Json;
using Microsoft.AspNetCore.Hosting.Server;
using Microsoft.AspNetCore.Hosting.Server.Features;

if (args.Length != 1 || !ushort.TryParse(args[0], out var port)) return 2;
var worker = Path.GetFullPath(Path.Combine(AppContext.BaseDirectory, "..", "gams_mcp.exe"));
if (!File.Exists(worker)) { Console.Error.WriteLine($"Missing {worker}"); return 1; }

var builder = WebApplication.CreateSlimBuilder();
builder.Configuration.Sources.Clear();
builder.Logging.ClearProviders();
builder.WebHost.ConfigureKestrel(options => {
    options.Limits.MaxRequestBodySize = 128 * 1024;
    options.Listen(IPAddress.Loopback, port);
});
var app = builder.Build();
using var slots = new SemaphoreSlim(4);
var versions = new[] { "2025-11-25", "2025-06-18", "2025-03-26" };

app.Map("/mcp", async (HttpContext ctx) => {
    var req = ctx.Request;
    var res = ctx.Response;
    var portNumber = ctx.Connection.LocalPort;
    var origin = portNumber == 80 ? "http://127.0.0.1" : $"http://127.0.0.1:{portNumber}";
    if (req.Host.Host != "127.0.0.1" || (req.Host.Port ?? 80) != portNumber ||
        (req.Headers.ContainsKey("Origin") && req.Headers.Origin.ToString() != origin)) {
        res.StatusCode = 403;
        return;
    }
    if (!HttpMethods.IsPost(req.Method)) {
        res.Headers.Allow = "POST";
        res.StatusCode = 405;
        return;
    }
    if (req.Headers.TryGetValue("MCP-Protocol-Version", out var version) && !versions.Contains(version.ToString())) {
        res.StatusCode = 400;
        return;
    }
    if (!req.HasJsonContentType()) { res.StatusCode = 415; return; }
    JsonDocument packet;
    try { packet = await JsonDocument.ParseAsync(req.Body, cancellationToken: ctx.RequestAborted); }
    catch (JsonException) { res.StatusCode = 400; return; }
    using (packet) {
        var msg = packet.RootElement;
        if (msg.ValueKind != JsonValueKind.Object || !msg.TryGetProperty("jsonrpc", out var rpc) ||
            rpc.ValueKind != JsonValueKind.String || rpc.GetString() != "2.0") { res.StatusCode = 400; return; }
        if (!msg.TryGetProperty("method", out var method)) {
            res.StatusCode = msg.TryGetProperty("id", out _) && (msg.TryGetProperty("result", out _) || msg.TryGetProperty("error", out _)) ? 202 : 400;
            return;
        }
        if (method.ValueKind != JsonValueKind.String) { res.StatusCode = 400; return; }
        if (!msg.TryGetProperty("id", out _)) { res.StatusCode = 202; return; }
        if (!slots.Wait(0)) { res.Headers.RetryAfter = "1"; res.StatusCode = 503; return; }
        try {
            using var deadline = CancellationTokenSource.CreateLinkedTokenSource(ctx.RequestAborted, app.Lifetime.ApplicationStopping);
            deadline.CancelAfter(TimeSpan.FromMinutes(3));
            var result = await RunWorker(worker, msg, deadline.Token);
            res.ContentType = "application/json";
            await res.WriteAsync(result, ctx.RequestAborted);
        } catch (OperationCanceledException) { if (!res.HasStarted) res.StatusCode = 504; }
        catch (Exception e) {
            Console.Error.WriteLine(e.Message);
            if (!res.HasStarted) res.StatusCode = 502;
        } finally { slots.Release(); }
    }
});

await app.StartAsync();
var address = app.Services.GetRequiredService<IServer>().Features.Get<IServerAddressesFeature>()!.Addresses.Single();
Console.WriteLine($"{address}/mcp");
Console.Out.Flush();
// The editor owns this pipe. Closing the editor (including a crash) releases the listener.
_ = Task.Run(() => { Console.In.ReadLine(); app.Lifetime.StopApplication(); });
await app.WaitForShutdownAsync();
return 0;

static async Task<string> RunWorker(string executable, JsonElement message, CancellationToken token) {
    var info = new ProcessStartInfo(executable) {
        UseShellExecute = false, RedirectStandardInput = true, RedirectStandardOutput = true,
        StandardInputEncoding = new UTF8Encoding(false), StandardOutputEncoding = Encoding.UTF8,
        CreateNoWindow = true
    };
    using var process = Process.Start(info) ?? throw new IOException("Could not start MCP worker");
    try {
        // Each HTTP request is stateless. Initialize this private stdio worker before forwarding.
        await process.StandardInput.WriteLineAsync("""{"jsonrpc":"2.0","id":0,"method":"initialize","params":{"protocolVersion":"2025-11-25"}}""");
        await process.StandardInput.WriteLineAsync(JsonSerializer.Serialize(message));
        process.StandardInput.Close();
        await process.StandardOutput.ReadLineAsync(token);
        var result = await process.StandardOutput.ReadLineAsync(token);
        await process.WaitForExitAsync(token);
        if (process.ExitCode != 0 || string.IsNullOrEmpty(result)) throw new IOException("MCP worker failed");
        return result;
    } finally {
        if (!process.HasExited) process.Kill(entireProcessTree: true);
    }
}
