using System.Collections.Concurrent;
using System.Diagnostics;
using System.Globalization;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using AnimationEngine.Dashboard.Shell;

namespace AnimationEngine.Dashboard.Publishing;

/// <summary>Finished videos: those in the "final" folders of projects, and any file the person names.</summary>
public sealed class Videos(EngineHome home)
{
    private readonly ConcurrentDictionary<string, string> paths = new();
    private readonly ConcurrentDictionary<(string, DateTime), Video> known = new();
    private readonly string probe = FindProbe(home.Folder);

    public static string IdOf(string path) => Convert.ToHexStringLower(SHA256.HashData(Encoding.UTF8.GetBytes(path)))[..16];

    public async Task<IReadOnlyList<Video>> List(CancellationToken stop)
    {
        var everywhere = new EnumerationOptions { RecurseSubdirectories = true, MaxRecursionDepth = 3, IgnoreInaccessible = true };
        foreach (var root in new[] { "jobs", "examples" }.Select(name => Path.Combine(home.Folder, name)).Where(Directory.Exists))
            foreach (var file in Directory.EnumerateFiles(root, "*.mp4", everywhere))
                if (Path.GetFileName(Path.GetDirectoryName(file)) == "final") paths.TryAdd(IdOf(file), file);
        var found = new ConcurrentBag<Video>();
        await Parallel.ForEachAsync(paths.Values.Where(File.Exists), new ParallelOptions { MaxDegreeOfParallelism = 4, CancellationToken = stop }, async (path, token) =>
        {
            try
            {
                found.Add(await Look(path, token));
            }
            catch (RefusedException) { } // Unfinished or broken files are not on offer.
        });
        return [.. found.OrderByDescending(v => v.Changed)];
    }

    public async Task<Video> Add(string typed, CancellationToken stop)
    {
        var path = typed.Trim().Trim('"');
        if (!Path.IsPathFullyQualified(path)) throw new RefusedException("Give the file's full path, such as C:\\Videos\\lesson.mp4.");
        path = Path.GetFullPath(path);
        if (!Path.GetExtension(path).Equals(".mp4", StringComparison.OrdinalIgnoreCase)) throw new RefusedException("Only MP4 files can be published.");
        if (!File.Exists(path)) throw new RefusedException("There is no file at that path.");
        var video = await Look(path, stop);
        paths[IdOf(path)] = path;
        return video;
    }

    public string? PathOf(string id) => paths.TryGetValue(id, out var path) && File.Exists(path) ? path : null;

    public async Task<Video> Look(string path, CancellationToken stop)
    {
        var file = new FileInfo(path);
        if (known.TryGetValue((path, file.LastWriteTimeUtc), out var before) && before.Bytes == file.Length) return before;
        var start = new ProcessStartInfo(probe) { RedirectStandardOutput = true, RedirectStandardError = true, UseShellExecute = false, CreateNoWindow = true };
        foreach (var argument in new[] { "-v", "error", "-show_streams", "-show_format", "-of", "json", path }) start.ArgumentList.Add(argument);
        JsonNode? facts;
        try
        {
            using var process = Process.Start(start)!;
            var errors = process.StandardError.ReadToEndAsync(stop);
            var text = await process.StandardOutput.ReadToEndAsync(stop);
            await errors;
            await process.WaitForExitAsync(stop);
            facts = JsonNode.Parse(text);
        }
        catch (System.ComponentModel.Win32Exception)
        {
            throw new RefusedException("FFprobe is missing. Run: python tools/get_ffmpeg.py");
        }
        catch (JsonException)
        {
            facts = null;
        }
        var streams = facts?["streams"]?.AsArray() ?? [];
        var picture = streams.FirstOrDefault(s => s?["codec_type"]?.ToString() == "video") ?? throw new RefusedException("This file is not a finished video.");
        var rate = (picture["avg_frame_rate"]?.ToString() ?? "0/1").Split('/').Select(n => double.Parse(n, CultureInfo.InvariantCulture)).ToArray();
        var video = new Video(path, file.Length, file.LastWriteTimeUtc, double.Parse(facts!["format"]?["duration"]?.ToString() ?? "0", CultureInfo.InvariantCulture),
            picture["width"]!.GetValue<int>(), picture["height"]!.GetValue<int>(), rate is [var up, var down and > 0] ? up / down : 0,
            picture["codec_name"]?.ToString() ?? "", streams.FirstOrDefault(s => s?["codec_type"]?.ToString() == "audio")?["codec_name"]?.ToString());
        return known[(path, file.LastWriteTimeUtc)] = video;
    }

    public static async Task<string> Hash(string path, CancellationToken stop)
    {
        await using var file = File.OpenRead(path);
        return Convert.ToHexStringLower(await SHA256.HashDataAsync(file, stop));
    }

    private static string FindProbe(string home)
    {
        var config = Path.Combine(home, "config.json");
        var named = File.Exists(config) ? JsonNode.Parse(File.ReadAllText(config))?["paths"]?["ffprobe"]?.ToString() : null;
        var file = Path.GetFullPath(named ?? "tools/ffmpeg/bin/ffprobe.exe", home);
        return File.Exists(file) ? file : "ffprobe";
    }
}
