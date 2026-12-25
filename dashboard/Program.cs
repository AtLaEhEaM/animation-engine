using System.Diagnostics;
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
builder.Services.AddPublishing();

var app = builder.Build();
app.UseLocalOnly(home.Port);
app.UseStaticFiles();
app.UseStaticFiles(new StaticFileOptions { RequestPath = "/fonts", FileProvider = new PhysicalFileProvider(Path.Combine(home.Folder, "assets", "fonts")) });
app.MapRazorPages();
app.MapGet("/", () => Results.Redirect(Navigation.Items[0].Path));
// ... and its routes here.
app.MapPublishing();

try
{
    await app.StartAsync();
}
catch (IOException)
{
    Console.Error.WriteLine($"{address} is already in use. The dashboard may be running already: open that address. If another program uses it, set dashboard.port in config.json.");
    return 1;
}
Console.WriteLine($"The dashboard is at {address}. Close this window to stop it.");
if (args.Contains("--open")) Process.Start(new ProcessStartInfo(address) { UseShellExecute = true });
await app.WaitForShutdownAsync();
return 0;
