using System.Security.Cryptography;
using System.Text;
using System.Text.Json.Nodes;
using AnimationEngine.Dashboard.Publishing;
using Microsoft.AspNetCore.Builder;
using Microsoft.AspNetCore.Hosting;
using Microsoft.AspNetCore.Hosting.Server;
using Microsoft.AspNetCore.Hosting.Server.Features;
using Microsoft.AspNetCore.Http;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;

namespace AnimationEngine.Dashboard.Tests;

/// <summary>
/// Google, Meta and TikTok on this computer. They check requests as the sites' documentation describes, and tests can
/// make them misbehave. They are only as true to the real sites as that documentation.
/// </summary>
public sealed class StandIns : IAsyncDisposable
{
    public const string Secret = "the-app-secret", Code = "one-time-code";
    private readonly WebApplication app;
    public string Address { get; }

    /// <summary>What went online, by site.</summary>
    public readonly List<string> Online = [];
    public readonly List<string> Complaints = [];
    public readonly List<string> Requests = [];
    public byte[] YouTubeGot = [], InstagramGot = [], TikTokGot = [];
    public JsonNode? YouTubeDetails;
    public Dictionary<string, string> Reel = [];

    // How they misbehave.
    public int YouTubeDropsAfter = -1;
    public bool YouTubeLosesAnswer, YouTubeForgets, YouTubeRefuses;
    public int InstagramBrokenUploads;
    public bool InstagramLosesAnswer, InstagramRejectsVideo;
    public int InstagramPages = 1;
    public string TikTokStatus = "SEND_TO_USER_INBOX";
    public int TikTokBusy;
    public bool TikTokInboxFull;
    public string TikTokScopes = "user.info.basic,video.upload";
    public TimeSpan UploadDelay;
    public int Refreshes;

    private string? challengeGoogle, challengeTikTok;
    private long expected;
    private int tikTokKey = 1;
    private string container = "";
    private int containers;

    private StandIns(ILogger? _ = null)
    {
        var builder = WebApplication.CreateBuilder();
        builder.Logging.ClearProviders();
        builder.WebHost.UseUrls("http://127.0.0.1:0").ConfigureKestrel(server => server.Limits.MaxRequestBodySize = null);
        app = builder.Build();
        app.Use((context, next) =>
        {
            lock (Requests) Requests.Add($"{context.Request.Method} {context.Request.Path}");
            return next();
        });
        Google();
        Meta();
        TikTok();
        app.StartAsync().GetAwaiter().GetResult();
        Address = app.Services.GetRequiredService<IServer>().Features.Get<IServerAddressesFeature>()!.Addresses.First();
    }

    public static StandIns Start() => new();

    public Site[] Sites(Web web) =>
    [
        new YouTube(web, new(Address + "/google/signin", Address + "/google", Address)),
        new Instagram(web, new(Address + "/meta/signin", Address + "/graph", Address)),
        new Publishing.TikTok(web, new(Address + "/tiktok/signin", Address + "/tiktok")),
    ];

    private void Check(bool fine, string complaint)
    {
        if (!fine) lock (Complaints) Complaints.Add(complaint);
    }

    /// <summary>The person agrees at once, and the browser goes back.</summary>
    private void SignIn(string path, string id, Action<IQueryCollection> look) => app.MapGet(path, (HttpRequest request) =>
    {
        look(request.Query);
        Check(request.Query[id] == "the-app-id", "wrong app ID at sign-in");
        return Results.Redirect($"{request.Query["redirect_uri"]}?code={Code}&state={request.Query["state"]}");
    });

    private static string Bearer(HttpRequest request) => request.Headers.Authorization.ToString();
    private static byte[] Hash(string text) => SHA256.HashData(Encoding.ASCII.GetBytes(text));

    private async Task<byte[]> Body(HttpRequest request, int dropAfter = -1)
    {
        var all = new MemoryStream();
        var buffer = new byte[65536];
        for (int read; (read = await request.Body.ReadAsync(buffer)) > 0;)
        {
            all.Write(buffer, 0, read);
            if (UploadDelay > TimeSpan.Zero) await Task.Delay(UploadDelay);
            if (dropAfter >= 0 && all.Length >= dropAfter) return all.ToArray()[..dropAfter];
        }
        return all.ToArray();
    }

    private void Google()
    {
        SignIn("/google/signin", "client_id", query =>
        {
            challengeGoogle = query["code_challenge"];
            Check(query["code_challenge_method"] == "S256" && query["access_type"] == "offline", "Google sign-in");
        });
        app.MapPost("/google/token", async (HttpRequest request) =>
        {
            var form = await request.ReadFormAsync();
            if (form["client_secret"] != Secret) return Results.Json(new { error = "invalid_client" }, statusCode: 401);
            if (form["grant_type"] == "refresh_token")
            {
                Refreshes++;
                return form["refresh_token"] == "google-refresh" ? Results.Json(new { access_token = "google-access", expires_in = 3600 }) : Results.Json(new { error = "invalid_grant" }, statusCode: 400);
            }
            Check(form["code"] == Code && Convert.ToBase64String(Hash(form["code_verifier"]!)).TrimEnd('=').Replace('+', '-').Replace('/', '_') == challengeGoogle, "Google code or verifier");
            return Results.Json(new { access_token = "google-access", refresh_token = "google-refresh", expires_in = 3600, scope = "https://www.googleapis.com/auth/youtube.upload https://www.googleapis.com/auth/youtube.readonly" });
        });
        app.MapPost("/google/revoke", () => Results.Ok());
        app.MapGet("/youtube/v3/channels", (HttpRequest request) =>
        {
            Check(Bearer(request) == "Bearer google-access", "channels without key");
            return Results.Json(new { items = new[] { new { id = "UC1", snippet = new { title = "Balthazar Explains" } } } });
        });
        app.MapPost("/upload/youtube/v3/videos", async (HttpRequest request) =>
        {
            if (YouTubeRefuses) return Results.Json(new { error = new { code = 403, message = "quota", errors = new[] { new { reason = "quotaExceeded" } } } }, statusCode: 403);
            YouTubeDetails = await JsonNode.ParseAsync(request.Body);
            expected = long.Parse(request.Headers["X-Upload-Content-Length"]!);
            YouTubeGot = [];
            request.HttpContext.Response.Headers.Location = $"{Address}/upload/session";
            return Results.Ok();
        });
        app.MapPut("/upload/session", async (HttpContext context) =>
        {
            var (request, response) = (context.Request, context.Response);
            if (YouTubeForgets) { response.StatusCode = 404; return; }
            var range = request.Headers.ContentRange.ToString();
            if (!range.StartsWith("bytes */"))
            {
                var from = range == "" ? 0 : long.Parse(range[6..].Split('-')[0]);
                Check(from == YouTubeGot.Length && request.ContentLength == expected - from, "YouTube got the wrong part");
                var drop = YouTubeDropsAfter;
                YouTubeDropsAfter = -1;
                YouTubeGot = [.. YouTubeGot, .. await Body(request, drop)];
                if (drop >= 0) { context.Abort(); return; }
            }
            if (YouTubeGot.Length < expected)
            {
                response.StatusCode = 308;
                if (YouTubeGot.Length > 0) response.Headers.Range = $"bytes=0-{YouTubeGot.Length - 1}";
                return;
            }
            lock (Online) if (!Online.Contains("youtube")) Online.Add("youtube");
            if (YouTubeLosesAnswer) { YouTubeLosesAnswer = false; context.Abort(); return; }
            await response.WriteAsJsonAsync(new { id = "abc123" });
        });
        app.MapGet("/youtube/v3/videos", () => Results.Json(new { items = new[] { new { status = new { uploadStatus = "processed", privacyStatus = YouTubeDetails!["status"]!["privacyStatus"]!.ToString() } } } }));
    }

    private void Meta()
    {
        SignIn("/meta/signin", "client_id", query => Check(query["scope"].ToString().Contains("instagram_content_publish"), "Meta scopes"));
        app.MapGet("/graph/oauth/access_token", (HttpRequest request) =>
        {
            var query = request.Query;
            if (query["client_secret"] != Secret) return Results.Json(new { error = new { message = "Error validating client secret." } }, statusCode: 400);
            if (query["grant_type"] == "fb_exchange_token") return query["fb_exchange_token"] == "meta-short" ? Results.Json(new { access_token = "meta-person" }) : Results.BadRequest();
            Check(query["code"] == Code, "Meta code");
            return Results.Json(new { access_token = "meta-short" });
        });
        app.MapGet("/graph/me/accounts", (HttpRequest request) =>
        {
            Check(Bearer(request) == "Bearer meta-person", "pages without key");
            var pages = Enumerable.Range(1, InstagramPages).Select(n => (object)new { name = "Page " + n, access_token = "meta-page-" + n, instagram_business_account = new { id = "1784" + n, username = "balthazar" + n } });
            return Results.Json(new { data = pages.Append(new { name = "A page without Instagram", access_token = "x" }) });
        });
        app.MapDelete("/graph/me/permissions", () => Results.Json(new { success = true }));
        app.MapPost("/graph/{user}/media", async (HttpRequest request) =>
        {
            Reel = (await request.ReadFormAsync()).ToDictionary(f => f.Key, f => f.Value.ToString());
            Check(Bearer(request) == "Bearer meta-page-1", "Reel without key");
            var id = $"900{++containers}";
            container = "IN_PROGRESS";
            return Results.Json(new { id, uri = $"{Address}/ig-api-upload/v27.0/{id}" });
        });
        app.MapPost("/ig-api-upload/v27.0/{id}", async (HttpRequest request) =>
        {
            Check(request.Headers.Authorization == "OAuth meta-page-1" && request.Headers["offset"] == "0", "Reel upload headers");
            var got = await Body(request);
            if (InstagramBrokenUploads-- > 0) return Results.Json(new { debug_info = new { retriable = true, message = "Try later" } }, statusCode: 500);
            Check(long.Parse(request.Headers["file_size"]!) == got.Length, "Reel size");
            InstagramGot = got;
            container = InstagramRejectsVideo ? "ERROR" : "FINISHED";
            return Results.Json(new { success = true });
        });
        app.MapGet("/graph/{id}", (string id) => id == "777" ? Results.Json(new { permalink = "https://www.instagram.com/reel/xyz/" }) : Results.Json(new { status_code = container, status = container == "ERROR" ? "Unsupported format." : "" }));
        app.MapPost("/graph/{user}/media_publish", async (HttpContext context) =>
        {
            Check(container == "FINISHED", "published too early or twice");
            container = "PUBLISHED";
            lock (Online) Online.Add("instagram");
            if (InstagramLosesAnswer) { context.Abort(); return; }
            await context.Response.WriteAsJsonAsync(new { id = "777" });
        });
    }

    private void TikTok()
    {
        SignIn("/tiktok/signin", "client_key", query => challengeTikTok = query["code_challenge"]);
        app.MapPost("/tiktok/oauth/token/", async (HttpRequest request) =>
        {
            var form = await request.ReadFormAsync();
            if (form["client_secret"] != Secret) return Results.Json(new { error = "invalid_client", error_description = "x" }, statusCode: 401);
            if (form["grant_type"] == "refresh_token")
            {
                Refreshes++;
                if (form["refresh_token"] != "tiktok-refresh-" + tikTokKey) return Results.Json(new { error = "invalid_grant" }, statusCode: 400);
                tikTokKey++;
            }
            else Check(form["code"] == Code && Convert.ToHexStringLower(Hash(form["code_verifier"]!)) == challengeTikTok, "TikTok code or verifier");
            return Results.Json(new { access_token = "tiktok-access-" + tikTokKey, refresh_token = "tiktok-refresh-" + tikTokKey, expires_in = 86400, open_id = "me", scope = TikTokScopes });
        });
        app.MapPost("/tiktok/oauth/revoke/", () => Results.Ok());
        app.MapGet("/tiktok/user/info/", () => Results.Json(new { data = new { user = new { open_id = "me", display_name = "Balthazar" } }, error = new { code = "ok" } }));
        app.MapPost("/tiktok/post/publish/inbox/video/init/", async (HttpRequest request) =>
        {
            Check(Bearer(request) == "Bearer tiktok-access-" + tikTokKey, "TikTok key");
            if (TikTokInboxFull) return Results.Json(new { error = new { code = "spam_risk_too_many_pending_share", message = "x" } }, statusCode: 403);
            var source = (await JsonNode.ParseAsync(request.Body))!["source_info"]!;
            long size = source["video_size"]!.GetValue<long>(), chunk = source["chunk_size"]!.GetValue<long>(), count = source["total_chunk_count"]!.GetValue<long>();
            Check(count == size / chunk && (size <= 64_000_000 ? chunk == size : chunk is >= 5_000_000 and <= 64_000_000), "TikTok chunks");
            (expected, TikTokGot) = (size, []);
            return Results.Json(new { data = new { publish_id = "p1", upload_url = $"{Address}/tiktok-upload?key=1" }, error = new { code = "ok" } });
        });
        app.MapPut("/tiktok-upload", async (HttpRequest request) =>
        {
            Check(request.Headers.Authorization.Count == 0, "TikTok's upload address got a key");
            var got = await Body(request);
            if (TikTokBusy-- > 0) return Results.StatusCode(503);
            var from = TikTokGot.Length;
            Check(request.Headers.ContentRange == $"bytes {from}-{from + got.Length - 1}/{expected}", "TikTok range");
            TikTokGot = [.. TikTokGot, .. got];
            if (TikTokGot.Length < expected) return Results.StatusCode(206);
            lock (Online) Online.Add("tiktok");
            return Results.StatusCode(201);
        });
        app.MapPost("/tiktok/post/publish/status/fetch/", () => Results.Json(new { data = new { status = TikTokStatus, fail_reason = TikTokStatus == "FAILED" ? "frame_rate_check_failed" : "" }, error = new { code = "ok" } }));
    }

    public ValueTask DisposeAsync() => app.DisposeAsync();
}
