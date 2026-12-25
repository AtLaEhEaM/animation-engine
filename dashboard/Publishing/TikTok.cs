using System.Text.Json.Nodes;

namespace AnimationEngine.Dashboard.Publishing;

/// <summary>
/// TikTok's Content Posting API, handing the video to the person's TikTok inbox. Posting directly is left out on
/// purpose: TikTok keeps such posts private until it has audited the app, and it does not accept apps for one's own account.
/// </summary>
public sealed class TikTok(Web web, TikTok.Addresses? addresses = null) : Site(web)
{
    public sealed record Addresses(string SignIn = "https://www.tiktok.com/v2/auth/authorize/", string Api = "https://open.tiktokapis.com/v2");

    private const long Megabyte = 1_000_000, WholeUpTo = 64 * Megabyte, Chunk = 32 * Megabyte;
    private const string Inbox = "In your TikTok inbox. Open TikTok, tap the notification, paste the caption and post it.";
    private readonly Addresses at = addresses ?? new();

    public override string Id => "tiktok";
    public override string Name => "TikTok";

    // TikTok wants the challenge in hexadecimal, unlike the standard.
    public override string SignInAddress(AppKeys app, string callback, string state, string verifier) => Query(at.SignIn,
        ("client_key", app.Id), ("scope", "user.info.basic,video.upload"), ("response_type", "code"), ("redirect_uri", callback), ("state", state),
        ("code_challenge", Convert.ToHexStringLower(Sha256(verifier))), ("code_challenge_method", "S256"));

    public override async Task<IReadOnlyList<Account>> FinishSignIn(AppKeys app, string callback, string code, string verifier, CancellationToken stop)
    {
        var account = await Token(app, new() { ["grant_type"] = "authorization_code", ["code"] = code, ["redirect_uri"] = callback, ["code_verifier"] = verifier }, stop);
        var user = await Web.Get(Query(at.Api + "/user/info/", ("fields", "open_id,display_name")), account.AccessToken, stop);
        if (!Fine(user)) throw Problem(user);
        return [account with { Name = Text(user.Body["data"]?["user"]?["display_name"]) }];
    }

    public override async Task<Account> Refresh(AppKeys app, Account account, CancellationToken stop) =>
        await Token(app, new() { ["grant_type"] = "refresh_token", ["refresh_token"] = account.RefreshToken ?? "" }, stop) with { Name = account.Name };

    private async Task<Account> Token(AppKeys app, Dictionary<string, string> fields, CancellationToken stop)
    {
        (fields["client_key"], fields["client_secret"]) = (app.Id, app.Secret);
        var answer = await Web.PostForm(at.Api + "/oauth/token/", fields, null, stop);
        if (answer.Temporary) throw new HttpRequestException("TikTok is busy.");
        if (!answer.Ok || Text(answer.Body["access_token"]) == "")
        {
            var error = Text(answer.Body["error"]);
            if (error == "invalid_grant") throw new SiteException("Your TikTok sign-in is no longer valid. Connect it again.", signInAgain: true);
            throw new SiteException(error == "invalid_client" ? "TikTok does not know this client key and secret. Check them in the TikTok setup." : $"TikTok refused the sign-in: {Text(answer.Body["error_description"])}");
        }
        if (!Text(answer.Body["scope"]).Split(',').Contains("video.upload"))
            throw new SiteException("TikTok signed you in, but without permission to send videos. Connect again and leave that permission on.", signInAgain: true);
        return new(Required(answer.Body["open_id"]), "", Required(answer.Body["access_token"]), Required(answer.Body["refresh_token"]),
            DateTimeOffset.UtcNow.AddSeconds(answer.Body["expires_in"]?.GetValue<double>() ?? 3600));
    }

    public override async Task Revoke(AppKeys app, Account account, CancellationToken stop) =>
        await Web.PostForm(at.Api + "/oauth/revoke/", new() { ["client_key"] = app.Id, ["client_secret"] = app.Secret, ["token"] = account.AccessToken }, null, stop);

    public override IEnumerable<string> Problems(Video video, Details details)
    {
        if (details.Caption.Length > 2200) yield return "TikTok allows at most 2,200 characters in the caption (title and description together).";
        if (video.Seconds > 600) yield return "TikTok takes videos up to 10 minutes this way.";
        if (video.Bytes > 4_000_000_000) yield return "TikTok takes files up to 4 GB.";
        if (video.FramesPerSecond is < 23 or > 60) yield return "TikTok takes 23 to 60 frames per second.";
        if (Math.Min(video.Width, video.Height) < 360 || Math.Max(video.Width, video.Height) > 4096) yield return "TikTok takes pictures from 360 to 4096 pixels on each side.";
    }

    public override async Task Publish(Sending job)
    {
        if (!job.Committed) await Upload(job);
        for (var look = 0; look < 60; look++)
        {
            job.Report(State.Processing, 1, "TikTok is checking the video", null);
            if (await Look(job)) return;
            await job.Pause(10, CancellationToken.None);
        }
        throw new SiteException("TikTok has the video but has not said that it arrived in your inbox. Look in TikTok before you send it again.", unsure: true);
    }

    public override async Task Check(Sending job) => await Look(job);

    private async Task Upload(Sending job)
    {
        var size = job.Video.Bytes;
        var chunk = size <= WholeUpTo ? size : Chunk;
        var count = size / chunk; // Rounded down, so the last chunk takes the rest.
        var begun = await Web.PostJson(at.Api + "/post/publish/inbox/video/init/", new JsonObject
        {
            ["source_info"] = new JsonObject { ["source"] = "FILE_UPLOAD", ["video_size"] = size, ["chunk_size"] = chunk, ["total_chunk_count"] = count },
        }, job.Account.AccessToken, job.Stop);
        if (!Fine(begun)) throw Problem(begun);
        job["publish_id"] = Required(begun.Body["data"]?["publish_id"]);
        var address = Required(begun.Body["data"]?["upload_url"]); // On another host of TikTok's. It gets the video but no keys.
        for (long index = 0; index < count; index++)
        {
            var from = index * chunk;
            var length = index == count - 1 ? size - from : chunk;
            for (var attempt = 0; ; attempt++)
            {
                try
                {
                    var request = new HttpRequestMessage(HttpMethod.Put, address)
                    {
                        Content = new FilePart(job.Video.Path, from, length, "video/mp4", job.Uploaded, index == count - 1 ? job.Commit : null),
                    };
                    request.Content.Headers.ContentRange = new(from, from + length - 1, size);
                    var answer = await Web.Send(request, null, job.Stop, Timeout.InfiniteTimeSpan);
                    if (answer.Ok) break;
                    if ((int)answer.Status == 416) break; // TikTok already has this chunk; its status tells the rest.
                    if (!answer.Temporary)
                    {
                        job["committed"] = null;
                        throw new SiteException($"TikTok refused the video (error {(int)answer.Status}).", startOver: true);
                    }
                }
                catch (HttpRequestException) when (attempt < 4) { }
                if (attempt >= 4) throw new HttpRequestException("TikTok did not take the video.");
                await job.Pause(1 << attempt, job.Stop);
            }
        }
    }

    /// <summary>Asks TikTok how far it is, and reports it. True once TikTok is done.</summary>
    private async Task<bool> Look(Sending job)
    {
        Answer answer;
        try
        {
            answer = await Web.PostJson(at.Api + "/post/publish/status/fetch/", new JsonObject { ["publish_id"] = job["publish_id"] }, job.Account.AccessToken, CancellationToken.None);
        }
        catch (HttpRequestException)
        {
            return false;
        }
        if (!Fine(answer)) return answer.Temporary ? false : throw new SiteException(Problem(answer).Message, unsure: true);
        var data = answer.Body["data"];
        switch (Text(data?["status"]))
        {
            case "SEND_TO_USER_INBOX":
                job.Report(State.NeedsYou, 1, Inbox, null);
                return true;
            case "PUBLISH_COMPLETE":
                job.Report(State.Published, 1, "Posted from your TikTok app", null);
                return true;
            case "FAILED":
                var reason = Text(data?["fail_reason"]);
                throw new SiteException(reason switch
                {
                    "publish_cancelled" => "The video was discarded in TikTok.",
                    "spam_risk_too_many_posts" => "TikTok's limit for posts in 24 hours is reached. Try again tomorrow.",
                    "auth_removed" => "TikTok access was removed. Connect it again.",
                    _ => $"TikTok could not use the video ({reason}).",
                }, signInAgain: reason == "auth_removed", startOver: true);
            default:
                return false;
        }
    }

    private static bool Fine(Answer answer) => answer.Ok && Text(answer.Body["error"]?["code"]) is "ok" or "";

    private static SiteException Problem(Answer answer) => Text(answer.Body["error"]?["code"]) switch
    {
        "access_token_invalid" => new("TikTok no longer accepts your sign-in. Connect it again.", signInAgain: true),
        "scope_not_authorized" => new("TikTok did not get permission to receive videos. Connect again and leave that permission on.", signInAgain: true),
        "spam_risk_too_many_pending_share" => new("Five videos are already waiting in your TikTok inbox, which is TikTok's limit for 24 hours. Post or discard them first."),
        "spam_risk_user_banned_from_posting" => new("TikTok does not let this account post at the moment."),
        "rate_limit_exceeded" => new("TikTok asks to wait a minute before trying again."),
        var code => new("TikTok refused the request: " + (Text(answer.Body["error"]?["message"]) is { Length: > 0 } why ? why : code != "" ? code : $"error {(int)answer.Status}")),
    };
}
