using System.Diagnostics;
using System.Text.Json.Nodes;

namespace AnimationEngine.Dashboard.Shell;

/// <summary>Something the person can be told, such as what the engine said about a wrong project.</summary>
public sealed class EngineProblem(string message) : Exception(message);

/// <summary>
/// One "animator serve" process for the dashboard's own small pictures. It starts when it is first needed and again if it
/// has died, sees only the scratch folder, and draws on the CPU so that it never gets in the way of a video on the graphics card.
/// </summary>
public sealed class Animator(EngineHome home, ILogger<Animator> log) : IDisposable
{
    private static readonly TimeSpan Patience = TimeSpan.FromSeconds(30);
    private readonly SemaphoreSlim _one = new(1);
    private Process? _process;
    private long _lastId;

    /// <summary>Lets <paramref name="work"/> use the engine alone, so that nobody else changes the scratch files meanwhile.</summary>
    public async Task<T> UseAsync<T>(Func<Func<string, JsonObject, Task<JsonNode>>, Task<T>> work, CancellationToken cancel)
    {
        await _one.WaitAsync(cancel);
        try
        {
            return await work(CallAsync);
        }
        finally
        {
            _one.Release();
        }
    }

    private async Task<JsonNode> CallAsync(string method, JsonObject parameters)
    {
        var process = Running();
        var id = ++_lastId;
        var request = new JsonObject { ["jsonrpc"] = "2.0", ["id"] = id, ["method"] = method, ["params"] = parameters };
        try
        {
            using var limit = new CancellationTokenSource(Patience);
            await process.StandardInput.WriteLineAsync(request.ToJsonString().AsMemory(), limit.Token);
            await process.StandardInput.FlushAsync(limit.Token);
            while (await process.StandardOutput.ReadLineAsync(limit.Token) is { } line)
            {
                var answer = JsonNode.Parse(line)!;
                if (answer["id"]?.GetValue<long>() != id) continue;
                if (answer["error"] is { } refused) throw new EngineProblem(refused["message"]!.GetValue<string>());
                var result = answer["result"]!;
                if (result["ok"]!.GetValue<bool>()) return result["data"]!;
                throw new EngineProblem(string.Join(" ", result["errors"]!.AsArray().Select(each => each!["message"]!.GetValue<string>())));
            }
        }
        catch (Exception problem) when (problem is IOException or OperationCanceledException)
        {
            log.LogWarning("The engine did not answer: {Problem}", problem.Message);
        }
        Stop();  // The next call starts a new one.
        throw new EngineProblem("The engine stopped unexpectedly. Try again.");
    }

    private Process Running()
    {
        if (_process is { HasExited: false }) return _process;
        Stop();
        if (!File.Exists(home.Animator)) throw new EngineProblem($"The engine is missing: {home.Animator}. Build it as README.md says, or use the packaged version.");
        Directory.CreateDirectory(home.Scratch);
        var start = new ProcessStartInfo(home.Animator)
        {
            WorkingDirectory = home.Scratch,
            RedirectStandardInput = true,
            RedirectStandardOutput = true,
            UseShellExecute = false,
            CreateNoWindow = true,
            StandardInputEncoding = new System.Text.UTF8Encoding(false),
            StandardOutputEncoding = System.Text.Encoding.UTF8,
        };
        foreach (var word in new[] { "--home", home.Folder, "--workspace", home.Scratch, "--renderer", "cpu", "serve" }) start.ArgumentList.Add(word);
        return _process = Process.Start(start) ?? throw new EngineProblem("The engine could not be started.");
    }

    private void Stop()
    {
        if (_process is null) return;
        try
        {
            if (!_process.HasExited) _process.Kill();
        }
        catch (InvalidOperationException)
        {
            // It ended by itself in the meantime.
        }
        _process.Dispose();
        _process = null;
    }

    public void Dispose() => Stop();
}
