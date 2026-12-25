using System.Diagnostics;
using AnimationEngine.Dashboard.Characters;
using AnimationEngine.Dashboard.Production;
using AnimationEngine.Dashboard.Publishing;
using AnimationEngine.Dashboard.Shell;
using Microsoft.Extensions.FileProviders;

var home = EngineHome.Find();
var address = $"http://localhost:{home.Port}";
var builder = WebApplication.CreateBuilder(new WebApplicationOptions
{
    Args = args,
    // The pages' files lie beside the program, wherever it was started from.
    ContentRootPath = Directory.Exists(Path.Combine(AppContext.BaseDirectory, "wwwroot")) ? AppContext.BaseDirectory : Path.Combine(home.Folder, "dashboard"),
});
builder.WebHost.UseUrls();  // Only the address below, whatever the environment says.
builder.WebHost.ConfigureKestrel(server => server.ListenLocalhost(home.Port));
builder.Logging.AddFilter("Microsoft.AspNetCore", LogLevel.Warning).AddFilter("Microsoft.Hosting.Lifetime", LogLevel.Warning);
builder.Services.AddSingleton(home);
builder.Services.AddRazorPages();
// Every part of the dashboard adds its services here ...
builder.Services.AddCharacters();
builder.Services.AddPublishing();
builder.Services.AddProduction();

var app = builder.Build();
app.UseLocalOnly(home.Port);
app.UseStaticFiles();
app.UseStaticFiles(new StaticFileOptions { RequestPath = "/fonts", FileProvider = new PhysicalFileProvider(Path.Combine(home.Folder, "assets", "fonts")) });
app.MapRazorPages();
app.MapGet("/", () => Results.Redirect(Navigation.Items[0].Path));
// ... and its routes here.
app.MapCharacters();
app.MapPublishing();
app.MapProduction();

try
{
    await app.StartAsync();
}
catch (IOException)
{
    // Started twice: show the one that runs.
    if (args.Contains("--open") && await IsDashboardAsync(address))
    {
        OpenBrowser(address);
        return 0;
    }
    Console.Error.WriteLine($"{address} is already in use. The dashboard may be running already: open that address. If another program uses it, set dashboard.port in config.json.");
    return 1;
}
Console.WriteLine($"The dashboard is at {address}. Close this window to stop it.");
if (args.Contains("--open"))
{
    // A double-click on start-dashboard.cmd should be all it takes.
    await StartVideoServiceAsync(app.Services.GetRequiredService<VideoService>());
    OpenBrowser(address);
}
await app.WaitForShutdownAsync();
return 0;

static async Task StartVideoServiceAsync(VideoService service)
{
    if (await service.RunsAsync()) return;
    try
    {
        service.Start();
    }
    catch (System.ComponentModel.Win32Exception)
    {
        // The pages say that it does not run, and offer to start it.
    }
}

static void OpenBrowser(string address)
{
    try
    {
        Process.Start(new ProcessStartInfo(address) { UseShellExecute = true });
    }
    catch (System.ComponentModel.Win32Exception)
    {
        Console.WriteLine("No browser could be opened. Open the address yourself.");
    }
}

static async Task<bool> IsDashboardAsync(string address)
{
    using var client = new HttpClient { Timeout = TimeSpan.FromSeconds(3) };
    try
    {
        return (await client.GetStringAsync(address)).Contains("Animation Engine", StringComparison.Ordinal);
    }
    catch (Exception problem) when (problem is HttpRequestException or TaskCanceledException)
    {
        return false;
    }
}
