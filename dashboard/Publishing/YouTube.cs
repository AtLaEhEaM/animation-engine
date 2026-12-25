using System.Buffers.Text;
using System.Net;
using System.Text;
using System.Text.Json.Nodes;

namespace AnimationEngine.Dashboard.Publishing;

/// <summary>YouTube Data API v3, with its resumable upload.</summary>
public sealed class YouTube(Web web, YouTube.Addresses? addresses = null) : Site(web)
{
    public sealed record Addresses(string SignIn = "https://accounts.google.com/o/oauth2/v2/auth", string Tokens = "https://oauth2.googleapis.com", string Api = "https://www.googleapis.com");

    private const string UploadScope = "https://www.googleapis.com/auth/youtube.upload", ReadScope = "https://www.googleapis.com/auth/youtube.readonly";
    private readonly Addresses at = addresses ?? new();

    public override string Id => "youtube";
    public override string Name => "YouTube";

    public override string SignInAddress(AppKeys app, string callback, string state, string verifier) => Query(at.SignIn,
        ("client_id", app.Id), ("redirect_uri", callback), ("response_type", "code"), ("scope", $"{UploadScope} {ReadScope}"), ("state", state),
        ("code_challenge", Base64Url.EncodeToString(Sha256(verifier))), ("code_challenge_method", "S256"), ("access_type", "offline"), ("prompt", "consent"));

    public override async Task<IReadOnlyList<Account>> FinishSignIn(AppKeys app, string callback, string code, string verifier, CancellationToken stop)
    {
        var answer = await Web.PostForm(at.Tokens + "/token", new()
        {
            ["client_id"] = app.Id, ["client_secret"] = app.Secret, ["code"] = code, ["code_verifier"] = verifier,
            ["grant_type"] = "authorization_code", ["redirect_uri"] = callback,
        }, null, stop);
        if (!answer.Ok) throw TokenProblem(answer);
        var scopes = Text(answer.Body["scope"]).Split(' ');
        if (!scopes.Contains(UploadScope) || !scopes.Contains(ReadScope))
            throw new SiteException("Google signed you in, but the boxes for YouTube were not ticked. Connect again and tick both.");
        var token = Required(answer.Body["access_token"]);
        var channels = await Web.Get(Query(at.Api + "/youtube/v3/channels", ("part", "snippet"), ("mine", "true")), token, stop);
        if (!channels.Ok) throw Problem(channels);
        if (channels.Body["items"]?[0] is not { } channel) throw new SiteException("This Google account has no YouTube channel. Create one on YouTube, then connect again.");
        var id = Required(channel["id"]);
        return [new(id, Text(channel["snippet"]?["title"]), token, Required(answer.Body["refresh_token"]), Expiry(answer), Link: $"https://www.youtube.com/channel/{id}")];
    }

    public override async Task<Account> Refresh(AppKeys app, Account account, CancellationToken stop)
    {
        var answer = await Web.PostForm(at.Tokens + "/token", new()
        {
            ["client_id"] = app.Id, ["client_secret"] = app.Secret, ["grant_type"] = "refresh_token", ["refresh_token"] = account.RefreshToken ?? "",
        }, null, stop);
        if (!answer.Ok) throw TokenProblem(answer);
        return account with { AccessToken = Required(answer.Body["access_token"]), RefreshToken = answer.Body["refresh_token"]?.ToString() ?? account.RefreshToken, Expires = Expiry(answer) };
    }

    public override async Task Revoke(AppKeys app, Account account, CancellationToken stop) =>
        await Web.PostForm(at.Tokens + "/revoke", new() { ["token"] = account.RefreshToken ?? account.AccessToken }, null, stop);

    public override IEnumerable<string> Problems(Video video, Details details)
    {
        if (string.IsNullOrWhiteSpace(details.Title)) yield return "YouTube needs a title.";
        if (details.Title.Trim().Length > 100) yield return "YouTube allows at most 100 characters in the title.";
        if (Encoding.UTF8.GetByteCount(details.Description) > 5000) yield return "YouTube allows at most 5,000 characters in the description.";
        if ((details.Title + details.Description).AsSpan().ContainsAny('<', '>')) yield return "YouTube does not allow < or > in the title or description.";
        if (details.Visibility is not ("public" or "unlisted" or "private")) yield return "Choose who can see the video on YouTube.";
        if (details.MadeForKids == null) yield return "YouTube wants to know whether the video is made for kids.";
    }

    public override async Task Publish(Sending job)
    {
        var video = job["video"] is { } known ? known : await Upload(job);
        await WaitUntilReady(job, video);
    }

    private async Task<string> Upload(Sending job)
    {
        var size = job.Video.Bytes;
        var resuming = job["session"] != null;
        for (var attempt = 0; ; attempt++)
        {
            try
            {
                long from = 0;
                if (resuming)
                {
                    var status = new HttpRequestMessage(HttpMethod.Put, SameHost(job["session"]!, at.Api)) { Content = new ByteArrayContent([]) };
                    status.Content.Headers.ContentRange = new(size) { Unit = "bytes" };
                    var where = await Web.Send(status, job.Account.AccessToken, job.Stop);
                    if (where.Ok) return Finished(job, where);
                    if (where.Status is HttpStatusCode.NotFound or HttpStatusCode.Gone)
                    {
                        if (job.Committed) throw new SiteException("The whole video was sent, but YouTube never confirmed it. Look at your channel before you send it again.", unsure: true);
                        (job["session"], resuming) = (null, false);
                    }
                    else if (where.Status == HttpStatusCode.PermanentRedirect) from = Received(where);
                    else if (!where.Temporary) throw Refused(job, where);
                    else throw new HttpRequestException("YouTube is busy.");
                }
                job["session"] ??= await Begin(job);
                var request = new HttpRequestMessage(HttpMethod.Put, SameHost(job["session"]!, at.Api))
                {
                    Content = new FilePart(job.Video.Path, from, size - from, "video/mp4", job.Uploaded, job.Commit),
                };
                if (from > 0) request.Content.Headers.ContentRange = new(from, size - 1, size);
                resuming = true;
                var answer = await Web.Send(request, job.Account.AccessToken, job.Stop, Timeout.InfiniteTimeSpan);
                if (answer.Ok) return Finished(job, answer);
                if (!answer.Temporary && answer.Status is not (HttpStatusCode.PermanentRedirect or HttpStatusCode.NotFound)) throw Refused(job, answer);
            }
            catch (HttpRequestException) when (attempt < 5) { }
            if (attempt >= 5) throw new HttpRequestException("YouTube did not take the video.");
            await job.Pause(1 << attempt, job.Stop);
        }
    }

    private async Task<string> Begin(Sending job)
    {
        var details = job.Details;
        var request = new HttpRequestMessage(HttpMethod.Post, at.Api + "/upload/youtube/v3/videos?uploadType=resumable&part=snippet,status")
        {
            Content = new StringContent(new JsonObject
            {
                ["snippet"] = new JsonObject { ["title"] = details.Title.Trim(), ["description"] = details.Description.Trim() },
                ["status"] = new JsonObject { ["privacyStatus"] = details.Visibility, ["selfDeclaredMadeForKids"] = details.MadeForKids, ["containsSyntheticMedia"] = details.MadeWithAi },
            }.ToJsonString(), Encoding.UTF8, "application/json"),
        };
        request.Headers.Add("X-Upload-Content-Length", job.Video.Bytes.ToString());
        request.Headers.Add("X-Upload-Content-Type", "video/mp4");
        var answer = await Web.Send(request, job.Account.AccessToken, job.Stop);
        if (answer.Temporary) throw new HttpRequestException("YouTube is busy.");
        if (!answer.Ok) throw Problem(answer);
        return SameHost(answer.Headers.Location?.ToString() ?? "", at.Api);
    }

    /// <summary>YouTube ended this upload for good, so nothing of it is online. After a new sign-in it can still go on.</summary>
    private static SiteException Refused(Sending job, Answer answer)
    {
        var problem = Problem(answer);
        if (!problem.SignInAgain) (job["session"], job["committed"]) = (null, null);
        return problem;
    }

    private static long Received(Answer answer) =>
        answer.Headers.TryGetValues("Range", out var values) && long.TryParse(values.First().Split('-').Last(), out var last) ? last + 1 : 0;

    private string Finished(Sending job, Answer answer)
    {
        var id = Required(answer.Body["id"]);
        job["video"] = id;
        return id;
    }

    /// <summary>YouTube has the video from here on. A trouble with looking at it is not a trouble with the video.</summary>
    private async Task WaitUntilReady(Sending job, string video)
    {
        var link = $"https://youtu.be/{video}";
        for (var look = 0; look < 60; look++)
        {
            job.Report(State.Processing, 1, "YouTube is preparing the video", link);
            Answer? answer = null;
            try
            {
                answer = await Web.Get(Query(at.Api + "/youtube/v3/videos", ("part", "status"), ("id", video)), job.Account.AccessToken, CancellationToken.None);
            }
            catch (HttpRequestException) { }
            if (answer is { Ok: true })
            {
                var status = answer.Body["items"]?.AsArray().FirstOrDefault()?["status"];
                switch (Text(status?["uploadStatus"]))
                {
                    case "processed":
                        var seen = Text(status!["privacyStatus"]);
                        job.Report(State.Published, 1, seen == job.Details.Visibility ? $"Online, {seen}" : $"YouTube made it {seen}, although you chose {job.Details.Visibility}. You can change that in YouTube Studio.", link);
                        return;
                    case "failed":
                        throw new SiteException($"YouTube could not use the video ({Text(status!["failureReason"])}).", startOver: true);
                    case "rejected":
                        throw new SiteException($"YouTube rejected the video ({Text(status!["rejectionReason"])}). Details are in YouTube Studio.", startOver: true);
                    case "deleted":
                        throw new SiteException("The video was deleted on YouTube.", startOver: true);
                }
            }
            else if (answer is { Temporary: false }) break;
            await job.Pause(10, CancellationToken.None);
        }
        job.Report(State.Published, 1, "Sent. YouTube is still preparing it, so look again in a while.", link);
    }

    private static DateTimeOffset Expiry(Answer answer) => DateTimeOffset.UtcNow.AddSeconds(answer.Body["expires_in"]?.GetValue<double>() ?? 3600);

    private static SiteException TokenProblem(Answer answer) => Text(answer.Body["error"]) switch
    {
        "invalid_grant" => new("Your YouTube sign-in is no longer valid. Connect it again.", signInAgain: true),
        "invalid_client" or "unauthorized_client" => new("Google does not know this client ID and secret. Check them in the YouTube setup."),
        var other => new("Google refused the sign-in: " + (Text(answer.Body["error_description"]) is { Length: > 0 } why ? why : other)),
    };

    private static SiteException Problem(Answer answer)
    {
        var error = answer.Body["error"];
        var reason = Text(error?["errors"]?[0]?["reason"]);
        if (answer.Status == HttpStatusCode.Unauthorized && reason != "youtubeSignupRequired") return new("YouTube no longer accepts your sign-in. Connect it again.", signInAgain: true);
        return reason switch
        {
            "youtubeSignupRequired" => new("This Google account has no YouTube channel. Create one on YouTube first."),
            "accessNotConfigured" or "SERVICE_DISABLED" => new("The YouTube Data API is not switched on in your Google Cloud project. Enable it there and try again in a few minutes."),
            "quotaExceeded" or "rateLimitExceeded" => new("Google's daily limit for your project is used up. It resets at midnight Pacific time."),
            "uploadLimitExceeded" => new("YouTube says this channel has uploaded too many videos today. Try again tomorrow."),
            _ => new("YouTube refused the video: " + (Text(error?["message"]) is { Length: > 0 } why ? why : $"error {(int)answer.Status}")),
        };
    }
}
