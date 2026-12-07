using System.Diagnostics;
using System.Net;
using System.Text.Json;

const string origin = "http://127.0.0.1:46831";
DirectoryInfo? hubDirectory = new DirectoryInfo(AppContext.BaseDirectory);
while (hubDirectory is not null && !File.Exists(Path.Combine(hubDirectory.FullName, "index.html")))
    hubDirectory = hubDirectory.Parent;
string hub = hubDirectory?.FullName ?? throw new InvalidOperationException("Agent Hub index.html was not found.");
string project = Path.GetFullPath(Environment.GetEnvironmentVariable("AGENTHUB_PROJECT")
    ?? Path.Combine(hub, "../SimulationDev_App"));
string collector = Path.Combine(project, "tools/token-collector/CollectTokens.cs");
string ledger = Path.Combine(project, "dashboard/tokens.json");
string dotnet = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles), "dotnet/dotnet.exe");
bool Developer() => File.Exists(collector) && File.Exists(Path.Combine(project, "LineSimulator.slnx"));

var builder = WebApplication.CreateSlimBuilder();
builder.Logging.ClearProviders();
builder.WebHost.ConfigureKestrel(o => o.Listen(IPAddress.Loopback, 46831));
var app = builder.Build();
using var gate = new SemaphoreSlim(1);
app.Use(async (ctx, next) => {
    if (ctx.Request.Host.Value != "127.0.0.1:46831") { ctx.Response.StatusCode = 403; return; }
    ctx.Response.Headers.CacheControl = "no-store";
    ctx.Response.Headers["X-Content-Type-Options"] = "nosniff";
    ctx.Response.Headers["Cross-Origin-Resource-Policy"] = "same-origin";
    ctx.Response.Headers["X-Frame-Options"] = "DENY";
    await next();
});
app.MapGet("/api/workspace", () => Results.Json(new { available = Developer() }));
app.MapGet("/api/tokens", () => Developer() && File.Exists(ledger)
    ? Results.File(ledger, "application/json") : Results.NotFound());
app.MapPost("/api/tokens", async (HttpContext ctx) => {
    if (ctx.Request.Headers.Origin != origin || ctx.Request.Headers["X-Hub-Action"] != "tokens")
        return Results.StatusCode(403);
    if (!Developer()) return Results.Text("Collector unavailable in this workspace.", statusCode: 404);
    if (!await gate.WaitAsync(0)) return Results.Text("A token update is already running.", statusCode: 409);
    string captureDirectory = Path.Combine(Path.GetDirectoryName(ledger)!, Guid.NewGuid().ToString("N"));
    string staging = Path.Combine(captureDirectory, "tokens.json");
    try {
        if (!File.Exists(dotnet)) return Results.Text("Install a .NET SDK supporting file-based apps to update usage.", statusCode: 503);
        var start = new ProcessStartInfo(dotnet) {
            UseShellExecute = false, CreateNoWindow = true, WorkingDirectory = project,
            RedirectStandardError = true, RedirectStandardOutput = true
        };
        foreach (var arg in new[] { "run", "--file", collector, "--", "--output", staging, "--project", project })
            start.ArgumentList.Add(arg);
        using var process = Process.Start(start)!;
        var stderr = process.StandardError.ReadToEndAsync();
        var stdout = process.StandardOutput.BaseStream.CopyToAsync(Stream.Null);
        using var timeout = new CancellationTokenSource(TimeSpan.FromMinutes(5));
        try { await process.WaitForExitAsync(timeout.Token); }
        catch (OperationCanceledException) {
            process.Kill(entireProcessTree: true);
            await process.WaitForExitAsync();
            return Results.Text("Token collection timed out. Previous snapshot retained.", statusCode: 504);
        }
        await stdout;
        if (process.ExitCode != 0) {
            string message = (await stderr).Contains("SDK", StringComparison.OrdinalIgnoreCase)
                ? "Check that a .NET 10 or newer SDK is installed."
                : "Check access to local session data and the task ledger.";
            return Results.Text("Collection failed. Previous snapshot retained. " + message, statusCode: 503);
        }
        string json = await File.ReadAllTextAsync(staging);
        using var document = JsonDocument.Parse(json);
        var data = document.RootElement;
        if (data.GetProperty("schemaVersion").GetInt32() != 1 ||
            !data.GetProperty("asOfUtc").TryGetDateTimeOffset(out _) ||
            !data.GetProperty("tokens").EnumerateArray().Any(r => r.GetProperty("total").ValueKind == JsonValueKind.Number))
            return Results.Text("No measured usage returned. Previous snapshot retained.", statusCode: 422);
        File.Move(staging, ledger, overwrite: true);
        return Results.Text(json, "application/json");
    }
    catch (Exception) { return Results.Text("Could not collect or save usage. Previous snapshot retained.", statusCode: 500); }
    finally {
        try { File.Delete(staging); if (Directory.Exists(captureDirectory)) Directory.Delete(captureDirectory); }
        catch (IOException) { /* The captured ledger is already settled. */ }
        finally { gate.Release(); }
    }
});
var files = new Dictionary<string,string> {
    ["index.html"]="text/html", ["management.js"]="text/javascript", ["dashboard.js"]="text/javascript",
    ["office.js"]="text/javascript", ["office-state.js"]="text/javascript", ["styles.css"]="text/css"
};
foreach (var (name, mime) in files)
    app.MapGet("/" + name, () => {
        string path = Path.Combine(hub, name);
        return File.Exists(path) ? Results.File(path, mime + "; charset=utf-8") : Results.NotFound();
    });
app.MapGet("/", () => Results.Redirect("/index.html"));
await app.RunAsync();
