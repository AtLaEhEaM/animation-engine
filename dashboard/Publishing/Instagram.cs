using System.Text.Json.Nodes;

namespace AnimationEngine.Dashboard.Publishing;

/// <summary>
/// Reels through the Instagram API with Facebook Login. Meta offers the upload of a file from a PC only there: the other
/// sign-in (Instagram Login) wants a video that is already on a public web server.
/// </summary>
public sealed class Instagram(Web web, Instagram.Addresses? addresses = null) : Site(web)
{
    public sealed record Addresses(string SignIn = "https://www.facebook.com/v27.0/dialog/oauth", string Api = "https://graph.facebook.com/v27.0", string Upload = "https://rupload.facebook.com");

    private const string Scopes = "instagram_basic,instagram_content_publish,pages_show_list,pages_read_engagement,business_management";
    private readonly Addresses at = addresses ?? new();

    public override string Id => "instagram";
    public override string Name => "Instagram";

    public override string SignInAddress(AppKeys app, string callback, string state, string verifier) =>
        Query(at.SignIn, ("client_id", app.Id), ("redirect_uri", callback), ("response_type", "code"), ("scope", Scopes), ("state", state));

    public override async Task<IReadOnlyList<Account>> FinishSignIn(AppKeys app, string callback, string code, string verifier, CancellationToken stop)
    {
        var first = await Token(stop, ("client_id", app.Id), ("client_secret", app.Secret), ("redirect_uri", callback), ("code", code));
        var person = await Token(stop, ("grant_type", "fb_exchange_token"), ("client_id", app.Id), ("client_secret", app.Secret), ("fb_exchange_token", first));
        var pages = await Web.Get(Query(at.Api + "/me/accounts", ("fields", "name,access_token,instagram_business_account{id,username}"), ("limit", "100")), person, stop);
        if (!pages.Ok) throw Problem(pages);
        var found = new List<Account>();
        foreach (var page in pages.Body["data"]?.AsArray() ?? [])
        {
            if (page?["instagram_business_account"] is not { } account) continue;
            var name = Text(account["username"]);
            found.Add(new(Required(account["id"]), "@" + name, Required(page["access_token"]), OwnerToken: person, Link: $"https://www.instagram.com/{name}/"));
        }
        if (found.Count == 0)
            throw new SiteException("Facebook signed you in, but none of the Pages you allowed has an Instagram Business or Creator account linked to it. Link them in Instagram's settings, then connect again and tick the Page.");
        return found;
    }

    private async Task<string> Token(CancellationToken stop, params (string, string)[] fields)
    {
        var answer = await Web.Get(Query(at.Api + "/oauth/access_token", fields), null, stop);
        return answer.Ok ? Required(answer.Body["access_token"]) : throw new SiteException($"Meta refused the sign-in: {Text(answer.Body["error"]?["message"])}");
    }

    public override async Task Revoke(AppKeys app, Account account, CancellationToken stop) =>
        await Web.Send(new(HttpMethod.Delete, at.Api + "/me/permissions"), account.OwnerToken, stop);

    public override IEnumerable<string> Problems(Video video, Details details)
    {
        if (details.Caption.Length > 2200) yield return "Instagram allows at most 2,200 characters in the caption (title and description together).";
        if (details.Caption.Count(c => c == '#') > 30) yield return "Instagram allows at most 30 hashtags.";
        if (video.Seconds is < 3 or > 900) yield return "Instagram takes Reels from 3 seconds to 15 minutes.";
        if (video.Bytes > 300_000_000) yield return "Instagram takes files up to 300 MB.";
        if (video.Width > 1920) yield return "Instagram takes videos up to 1920 pixels wide.";
        if (video.FramesPerSecond is < 23 or > 60) yield return "Instagram takes 23 to 60 frames per second.";
        if (video.Picture is not ("h264" or "hevc")) yield return "Instagram takes only H.264 and HEVC video.";
    }

    public override async Task Publish(Sending job)
    {
        if (job.Committed && await WasPublished(job)) return;
        if (job["container"] == null || !job.Memo.ContainsKey("uploaded")) await Upload(job);
        await WaitUntilReady(job);
        job.Commit();
        try
        {
            // Not stoppable: the answer to this one request decides whether the Reel is online.
            var answer = await Web.PostForm($"{at.Api}/{job.Account.Id}/media_publish", new() { ["creation_id"] = job["container"]! }, job.Account.AccessToken, CancellationToken.None);
            if (answer.Ok)
            {
                job.Report(State.Published, 1, "Online as a Reel", await Permalink(job, Required(answer.Body["id"])));
                return;
            }
            if (!answer.Temporary)
            {
                job["committed"] = null;
                throw Problem(answer);
            }
        }
        catch (HttpRequestException) { }
        await job.Pause(5, CancellationToken.None);
        if (!await WasPublished(job)) throw new SiteException("Instagram did not publish the Reel this time. Try again; the video is already there.");
    }

    private async Task Upload(Sending job)
    {
        for (var attempt = 0; ; attempt++)
        {
            job["container"] = null; // Meta has no way to continue a broken upload. Containers left behind expire unseen.
            try
            {
                var fields = new Dictionary<string, string> { ["media_type"] = "REELS", ["upload_type"] = "resumable", ["caption"] = job.Details.Caption, ["share_to_feed"] = "true" };
                if (job.Details.MadeWithAi) fields["is_ai_generated"] = "true";
                var made = await Web.PostForm($"{at.Api}/{job.Account.Id}/media", fields, job.Account.AccessToken, job.Stop);
                if (!made.Ok && !made.Temporary) throw Problem(made);
                if (made.Ok)
                {
                    var request = new HttpRequestMessage(HttpMethod.Post, SameHost(Required(made.Body["uri"]), at.Upload))
                    {
                        Content = new FilePart(job.Video.Path, 0, job.Video.Bytes, "application/octet-stream", job.Uploaded, null),
                    };
                    request.Headers.TryAddWithoutValidation("Authorization", "OAuth " + job.Account.AccessToken);
                    request.Headers.Add("offset", "0");
                    request.Headers.Add("file_size", job.Video.Bytes.ToString());
                    var sent = await Web.Send(request, null, job.Stop, Timeout.InfiniteTimeSpan);
                    if (sent.Ok && sent.Body["success"]?.GetValue<bool>() == true)
                    {
                        job["container"] = Required(made.Body["id"]);
                        job["uploaded"] = "yes";
                        return;
                    }
                    if (sent.Body["debug_info"]?["retriable"]?.GetValue<bool>() == false)
                        throw new SiteException($"Instagram refused the video: {Text(sent.Body["debug_info"]!["message"])}", startOver: true);
                }
            }
            catch (HttpRequestException) when (attempt < 2) { }
            if (attempt >= 2) throw new HttpRequestException("Instagram did not take the video.");
            await job.Pause(5 << attempt, job.Stop);
        }
    }

    private async Task WaitUntilReady(Sending job)
    {
        for (var look = 0; look < 60; look++)
        {
            job.Report(State.Processing, 1, "Instagram is checking the video", null);
            var (status, why) = await Status(job, job.Stop);
            if (status == "FINISHED") return;
            if (status is "ERROR" or "EXPIRED")
                throw new SiteException(status == "EXPIRED" ? "Instagram kept the video for 24 hours and then dropped it. Try again to send it anew." : $"Instagram could not use the video. {why}".Trim(), startOver: true);
            await job.Pause(10, job.Stop);
        }
        throw new SiteException("Instagram is taking unusually long to check the video. Try again in a while; it does not have to be sent again.");
    }

    private async Task<bool> WasPublished(Sending job)
    {
        for (var look = 0; look < 6; look++)
        {
            var (status, _) = await Status(job, CancellationToken.None);
            if (status == "PUBLISHED")
            {
                job.Report(State.Published, 1, "Online as a Reel", job.Account.Link);
                return true;
            }
            if (status is "FINISHED" or "ERROR" or "EXPIRED")
            {
                job["committed"] = null; // It certainly did not go out, so publishing it is safe.
                return false;
            }
            await job.Pause(10, CancellationToken.None);
        }
        throw new SiteException("Instagram did not say whether the Reel went online. Look at your profile before you send it again.", unsure: true);
    }

    /// <summary>The container's state, or nothing if Instagram cannot be asked right now.</summary>
    private async Task<(string Status, string Why)> Status(Sending job, CancellationToken stop)
    {
        try
        {
            var answer = await Web.Get(Query($"{at.Api}/{job["container"]}", ("fields", "status_code,status")), job.Account.AccessToken, stop);
            if (answer.Ok) return (Text(answer.Body["status_code"]), Text(answer.Body["status"]));
            if (!answer.Temporary && !job.Committed) throw Problem(answer);
        }
        catch (HttpRequestException) { }
        return ("", "");
    }

    private async Task<string?> Permalink(Sending job, string media)
    {
        try
        {
            var answer = await Web.Get(Query($"{at.Api}/{media}", ("fields", "permalink")), job.Account.AccessToken, CancellationToken.None);
            if (answer.Ok && Text(answer.Body["permalink"]) is { Length: > 0 } link) return link;
        }
        catch (HttpRequestException) { }
        return job.Account.Link;
    }

    private static SiteException Problem(Answer answer)
    {
        var error = answer.Body["error"];
        var why = Text(error?["error_user_msg"]) is { Length: > 0 } said ? said : Text(error?["message"]);
        return (Text(error?["code"]), Text(error?["error_subcode"])) switch
        {
            ("190", _) => new("Instagram no longer accepts your sign-in. Connect it again.", signInAgain: true),
            ("10" or "200", _) => new($"Your Meta app is not allowed to do this yet: {why}", signInAgain: true),
            (_, "2207042") => new("Instagram's limit for posts in 24 hours is reached. Try again tomorrow."),
            (_, "2207008" or "2207020") => new("Instagram no longer has the video. Try again to send it anew.", startOver: true),
            _ => new("Instagram refused the video: " + (why != "" ? why : $"error {(int)answer.Status}")),
        };
    }
}
