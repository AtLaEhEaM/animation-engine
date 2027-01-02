using System.Diagnostics;
using System.Net.Http.Headers;
using System.Net.Sockets;
using AnimationEngine.Dashboard.Shell;

namespace AnimationEngine.Dashboard.Production;

/// <summary>
/// The way to the orchestrator, the program that makes the videos (SPEC.md section 13.4). The dashboard only passes on
/// what its pages ask and adds the key, which no page ever sees. The orchestrator runs by itself, so closing the
/// dashboard does not stop a video.
/// </summary>
public sealed class VideoService(EngineHome home, IHostApplicationLifetime life, ILogger<VideoService> log) : IDisposable
{
    private static readonly string[] RequestHeaders = ["Range", "If-Range", "If-None-Match", "If-Modified-Since", "Last-Event-ID", "Accept"];
    // The service's policy for files goes along: text that a model wrote must never run as a page here.
    private static readonly string[] AnswerHeaders = ["Content-Type", "Content-Length", "Content-Range", "Accept-Ranges", "ETag", "Last-Modified", "Cache-Control", "Content-Security-Policy"];

    // Some answers take long: live events never end, and an image model needs a minute.
    private readonly HttpClient _http = new(new SocketsHttpHandler { UseProxy = false, AllowAutoRedirect = false, ConnectTimeout = TimeSpan.FromSeconds(3) })
    {
        BaseAddress = new Uri($"http://127.0.0.1:{home.ServicePort}"),
        Timeout = Timeout.InfiniteTimeSpan,
    };

    /// <summary>Sends a page's request on to the service, and the answer back as it comes in.</summary>
    public async Task ForwardAsync(HttpContext context, PathString path)
    {
        var (asked, answer) = (context.Request, context.Response);
        using var stop = CancellationTokenSource.CreateLinkedTokenSource(context.RequestAborted, life.ApplicationStopping);
        using var request = new HttpRequestMessage(new HttpMethod(asked.Method), "/api/v1" + path.ToUriComponent() + asked.QueryString.ToUriComponent());
        foreach (var name in RequestHeaders)
            if (asked.Headers.TryGetValue(name, out var value)) request.Headers.TryAddWithoutValidation(name, value.AsEnumerable());
        if (!HttpMethods.IsGet(asked.Method) && !HttpMethods.IsHead(asked.Method))
        {
            if (File.Exists(home.ServiceKey)) request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", (await File.ReadAllTextAsync(home.ServiceKey, stop.Token)).Trim());
            request.Content = new StreamContent(asked.Body);
            if (asked.ContentType is { } type) request.Content.Headers.TryAddWithoutValidation("Content-Type", type);
            if (asked.ContentLength is { } length) request.Content.Headers.ContentLength = length;
        }
        try
        {
            using var got = await _http.SendAsync(request, HttpCompletionOption.ResponseHeadersRead, stop.Token);
            answer.StatusCode = (int)got.StatusCode;
            foreach (var name in AnswerHeaders)
                if (got.Headers.TryGetValues(name, out var values) || got.Content.Headers.TryGetValues(name, out values)) answer.Headers[name] = values.ToArray();
            await answer.StartAsync(stop.Token);
            await got.Content.CopyToAsync(answer.Body, stop.Token);
        }
        catch (OperationCanceledException)
        {
            // The page was closed, or the dashboard is.
        }
        catch (Exception problem) when (problem is HttpRequestException or IOException)
        {
            if (answer.HasStarted)
            {
                context.Abort();  // So that the page notices that something is missing.
                return;
            }
            answer.Clear();
            answer.StatusCode = StatusCodes.Status503ServiceUnavailable;
            var silent = problem is HttpRequestException { InnerException: SocketException or OperationCanceledException };
            if (!silent) log.LogWarning("The video service did not answer: {Problem}", problem.Message);
            await answer.WriteAsJsonAsync(new { ok = false, offline = true, errors = new[] { new { message = "The video service is not running." } } });
        }
    }

    public async Task<bool> RunsAsync()
    {
        using var limit = new CancellationTokenSource(TimeSpan.FromSeconds(3));
        try
        {
            using var got = await _http.GetAsync("/api/v1/jobs?limit=1", limit.Token);
            return true;
        }
        catch (Exception problem) when (problem is HttpRequestException or OperationCanceledException)
        {
            return false;
        }
    }

    /// <summary>
    /// Starts the service in a window of its own, or on Linux without one: then it writes to database/video_service.log.
    /// If it runs already, the second one ends by itself.
    /// </summary>
    public void Start()
    {
        var start = OperatingSystem.IsWindows()
            ? new ProcessStartInfo(Path.Combine(home.Folder, "start-video-service.cmd")) { UseShellExecute = true }
            : new ProcessStartInfo("setsid", ["-f", Path.Combine(home.Folder, "start-video-service.sh"), "--quiet"]);
        start.WorkingDirectory = home.Folder;
        using var process = Process.Start(start);
    }

    public void Dispose() => _http.Dispose();
}
