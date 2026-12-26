using System.Text.Json;

namespace AnimationEngine.Dashboard.Shell;

/// <summary>The engine's folder and what its config.json says about this computer.</summary>
public sealed class EngineHome
{
    public const int DefaultPort = 8791;

    public string Folder { get; }
    public int Port { get; }
    public string Animator { get; }

    /// <summary>Where the video service answers, on this computer.</summary>
    public int ServicePort { get; } = 8090;

    /// <summary>The key that the video service made for programs of this user.</summary>
    public string ServiceKey { get; }

    /// <summary>What the person chose in the dashboard. Git ignores it.</summary>
    public string Settings => Path.Combine(Folder, "settings");

    /// <summary>Scratch projects of the dashboard. They may be deleted at any time.</summary>
    public string Scratch => Path.Combine(Folder, "jobs", ".dashboard");

    private EngineHome(string folder)
    {
        Folder = folder;
        Port = DefaultPort;
        Animator = Path.Combine(folder, "engine", "bin", OperatingSystem.IsWindows() ? "animator.exe" : "animator");
        ServiceKey = Path.Combine(folder, "database", "api_token");
        var file = Path.Combine(folder, "config.json");
        if (!File.Exists(file)) return;
        using var config = JsonDocument.Parse(File.ReadAllText(file));
        if (config.RootElement.TryGetProperty("dashboard", out var dashboard) && dashboard.TryGetProperty("port", out var port)) Port = port.GetInt32();
        if (config.RootElement.TryGetProperty("orchestrator", out var service) && service.TryGetProperty("port", out var servicePort)) ServicePort = servicePort.GetInt32();
        if (!config.RootElement.TryGetProperty("paths", out var paths)) return;
        if (paths.TryGetProperty("engine", out var engine)) Animator = ProgramAt(folder, engine.GetString()!);
        if (paths.TryGetProperty("database", out var database)) ServiceKey = Path.Combine(Path.GetDirectoryName(Path.GetFullPath(database.GetString()!, folder))!, "api_token");
    }

    /// <summary>The example config names Windows programs, so .exe is optional elsewhere.</summary>
    private static string ProgramAt(string folder, string path)
    {
        var full = Path.GetFullPath(path, folder);
        return !OperatingSystem.IsWindows() && full.EndsWith(".exe", StringComparison.Ordinal) ? full[..^4] : full;
    }

    /// <summary>Walks up from the program, then from the current folder, to the folder that holds templates/theme.json.</summary>
    public static EngineHome Find()
    {
        foreach (var start in new[] { AppContext.BaseDirectory, Directory.GetCurrentDirectory() })
            for (var folder = new DirectoryInfo(start); folder is not null; folder = folder.Parent)
                if (File.Exists(Path.Combine(folder.FullName, "templates", "theme.json")))
                    return new EngineHome(folder.FullName);
        throw new InvalidOperationException("The dashboard must be inside the animation engine's folder, the one that contains \"templates\".");
    }
}
