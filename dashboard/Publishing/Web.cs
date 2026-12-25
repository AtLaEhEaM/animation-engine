using System.Net;
using System.Net.Http.Headers;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace AnimationEngine.Dashboard.Publishing;

public sealed record Answer(HttpStatusCode Status, JsonNode Body, HttpResponseHeaders Headers)
{
    public bool Ok => (int)Status is >= 200 and < 300;
    public bool Temporary => (int)Status is 408 or 429 or >= 500;
}

/// <summary>
/// Requests to the sites. It has its own HttpClient because the usual factory logs addresses, and some of Meta's
/// contain keys. Redirects are not followed: YouTube answers 308 in the middle of an upload.
/// </summary>
public sealed class Web : IDisposable
{
    private static readonly TimeSpan Patience = TimeSpan.FromSeconds(60);
    private readonly HttpClient client = new(new SocketsHttpHandler { AllowAutoRedirect = false, UseCookies = false, ConnectTimeout = TimeSpan.FromSeconds(20) })
    {
        Timeout = Timeout.InfiniteTimeSpan,
    };

    public Task<Answer> Get(string address, string? token, CancellationToken stop) => Send(new(HttpMethod.Get, address), token, stop);

    public Task<Answer> PostForm(string address, Dictionary<string, string> fields, string? token, CancellationToken stop) =>
        Send(new(HttpMethod.Post, address) { Content = new FormUrlEncodedContent(fields) }, token, stop);

    public Task<Answer> PostJson(string address, JsonNode body, string? token, CancellationToken stop) =>
        Send(new(HttpMethod.Post, address) { Content = new StringContent(body.ToJsonString(), Encoding.UTF8, "application/json") }, token, stop);

    /// <param name="patience">How long to wait. Uploads have no limit of their own: they take as long as they take.</param>
    public async Task<Answer> Send(HttpRequestMessage request, string? token, CancellationToken stop, TimeSpan? patience = null)
    {
        using var limit = CancellationTokenSource.CreateLinkedTokenSource(stop);
        limit.CancelAfter(patience ?? Patience);
        if (token != null) request.Headers.Authorization = new("Bearer", token);
        using (request)
        {
            try
            {
                using var response = await client.SendAsync(request, limit.Token);
                return new(response.StatusCode, Parse(await response.Content.ReadAsStringAsync(limit.Token)), response.Headers);
            }
            catch (OperationCanceledException) when (!stop.IsCancellationRequested)
            {
                throw new HttpRequestException("No answer in time.");
            }
            catch (IOException)
            {
                throw new HttpRequestException("The connection was lost.");
            }
        }
    }

    private static JsonNode Parse(string text)
    {
        try
        {
            return JsonNode.Parse(text) as JsonObject ?? new JsonObject();
        }
        catch (JsonException)
        {
            return new JsonObject();
        }
    }

    public void Dispose() => client.Dispose();
}

/// <summary>Part of a video file as a request body. Counts what was sent and says when the last piece is about to go.</summary>
public sealed class FilePart : HttpContent
{
    private readonly string path;
    private readonly long from, count;
    private readonly Action<long> sent;
    private readonly Action? beforeLast;

    public FilePart(string path, long from, long count, string type, Action<long> sent, Action? beforeLast)
    {
        (this.path, this.from, this.count, this.sent, this.beforeLast) = (path, from, count, sent, beforeLast);
        Headers.ContentType = new(type);
    }

    protected override Task SerializeToStreamAsync(Stream stream, TransportContext? context) => SerializeToStreamAsync(stream, context, default);

    protected override async Task SerializeToStreamAsync(Stream stream, TransportContext? context, CancellationToken stop)
    {
        await using var file = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read, 1, useAsync: true);
        file.Position = from;
        var buffer = new byte[1 << 18];
        for (long left = count; left > 0;)
        {
            var read = await file.ReadAsync(buffer.AsMemory(0, (int)Math.Min(buffer.Length, left)), stop);
            if (read == 0) throw new SiteException("The video file became shorter while it was being sent.", startOver: true);
            left -= read;
            if (left == 0) beforeLast?.Invoke();
            await stream.WriteAsync(buffer.AsMemory(0, read), stop);
            sent(from + count - left);
        }
    }

    protected override bool TryComputeLength(out long length)
    {
        length = count;
        return true;
    }
}
