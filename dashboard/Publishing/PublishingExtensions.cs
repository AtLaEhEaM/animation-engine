using System.Text.Json;
using System.Text.Json.Nodes;
using AnimationEngine.Dashboard.Shell;

namespace AnimationEngine.Dashboard.Publishing;

public static class PublishingExtensions
{
    public sealed record SetupRequest(string Id, string? Secret, bool SecureCallback);
    public sealed record FinishRequest(string Address);
    public sealed record ChooseRequest(string Id);
    public sealed record FileRequest(string Path);
    public sealed record PublishRequest(string Id, string Video, List<string> Sites, Details Details, bool Again);

    public static void AddPublishing(this IServiceCollection services)
    {
        services.AddSingleton<Web>();
        services.AddSingleton<Site>(s => new YouTube(s.GetRequiredService<Web>()));
        services.AddSingleton<Site>(s => new Instagram(s.GetRequiredService<Web>()));
        services.AddSingleton<Site>(s => new TikTok(s.GetRequiredService<Web>()));
        services.AddSingleton<ISecretStore>(s => OperatingSystem.IsWindows() ? new WindowsSecretStore(Path.Combine(Folder(s), "keys")) : new NoSecretStore());
        services.AddSingleton<Videos>();
        services.AddSingleton(s => new Accounts(s.GetServices<Site>(), s.GetRequiredService<ISecretStore>(), $"http://localhost:{s.GetRequiredService<EngineHome>().Port}"));
        services.AddSingleton(s => new Publisher(s.GetRequiredService<Accounts>(), s.GetRequiredService<ISecretStore>(), Path.Combine(Folder(s), "posts"), TimeSpan.FromSeconds(1), s.GetRequiredService<ILogger<Publisher>>()));
        services.AddHostedService(s => s.GetRequiredService<Publisher>());
    }

    private static string Folder(IServiceProvider services) => Path.Combine(services.GetRequiredService<EngineHome>().Settings, "publishing");

    public static void MapPublishing(this IEndpointRouteBuilder app)
    {
        var api = app.MapGroup("/api/publish").AddEndpointFilter(async (context, next) =>
        {
            context.HttpContext.Response.Headers.CacheControl = "no-store";
            try
            {
                return await next(context);
            }
            catch (RefusedException error)
            {
                return Results.Json(new { error = error.Message, error.AlreadySent }, statusCode: error.AlreadySent ? 409 : 400);
            }
            catch (SiteException error)
            {
                return Results.Json(new { error = error.Message }, statusCode: 502);
            }
            catch (HttpRequestException)
            {
                return Results.Json(new { error = "The site could not be reached. Check your internet connection and try again." }, statusCode: 502);
            }
        });

        // Whatever a page can learn about an account: never a key.
        api.MapGet("/sites", (Accounts accounts) => accounts.Sites.Select(site =>
        {
            var (keys, account) = (accounts.App(site.Id), accounts.Current(site.Id));
            return new
            {
                site.Id, site.Name, AppId = keys?.Id, SecureCallback = keys?.SecureCallback ?? false,
                Callback = accounts.Callback(site.Id, false), SecureCallbackAddress = accounts.Callback(site.Id, true),
                Account = account == null ? null : new { account.Id, account.Name, account.Link },
                Choices = accounts.Choices(site.Id).Select(a => new { a.Id, a.Name }),
            };
        }));
        api.MapPost("/sites/{site}/setup", (string site, SetupRequest body, Accounts accounts, Publisher publisher) =>
        {
            RefuseWhileBusy(publisher, site);
            accounts.SetUp(site, body.Id, body.Secret, body.SecureCallback);
        });
        api.MapPost("/sites/{site}/connect", (string site, Accounts accounts) => new { Address = accounts.BeginSignIn(site) });
        api.MapPost("/sites/{site}/finish", async (string site, FinishRequest body, Accounts accounts, CancellationToken stop) =>
        {
            if (!Uri.TryCreate(body.Address.Trim(), UriKind.Absolute, out var address)) throw new RefusedException("Paste the whole address from the browser's address bar.");
            var query = System.Web.HttpUtility.ParseQueryString(address.Query);
            await accounts.FinishSignIn(site, query["state"], query["code"], query["error"], stop);
        });
        api.MapPost("/sites/{site}/choose", (string site, ChooseRequest body, Accounts accounts) => accounts.Choose(site, body.Id));
        api.MapPost("/sites/{site}/disconnect", async (string site, Accounts accounts, Publisher publisher, CancellationToken stop) =>
        {
            RefuseWhileBusy(publisher, site);
            return new { Revoked = await accounts.Disconnect(site, stop) };
        });

        // The sites send the browser here. It goes straight on to the page, so the code leaves the address bar.
        api.MapGet("/callback/{site}", async (string site, string? state, string? code, string? error, Accounts accounts, CancellationToken stop) =>
        {
            string? trouble = null;
            try
            {
                await accounts.FinishSignIn(site, state, code, error, stop);
            }
            catch (Exception problem) when (problem is RefusedException or SiteException)
            {
                trouble = problem.Message;
            }
            catch (HttpRequestException)
            {
                trouble = "The site could not be reached to finish the sign-in. Press Connect again.";
            }
            return Results.Redirect(trouble == null ? "/publish" : "/publish?trouble=" + Uri.EscapeDataString(trouble));
        });

        api.MapGet("/videos", async (Videos videos, CancellationToken stop) => (await videos.List(stop)).Select(Shown));
        api.MapPost("/videos", async (FileRequest body, Videos videos, CancellationToken stop) => Shown(await videos.Add(body.Path, stop)));
        api.MapGet("/videos/{id}/file", (string id, Videos videos) =>
            videos.PathOf(id) is { } path ? Results.File(path, "video/mp4", enableRangeProcessing: true) : Results.NotFound());

        api.MapGet("/posts", (Publisher publisher) => publisher.Posts.Take(50).Select(Shown));
        api.MapPost("/posts", async (PublishRequest body, Videos videos, Publisher publisher, CancellationToken stop) =>
        {
            var path = videos.PathOf(body.Video) ?? throw new RefusedException("The video file is gone.");
            return Shown(await publisher.Publish(body.Id, await videos.Look(path, stop), body.Details, body.Sites, body.Again, stop));
        });
        api.MapPost("/posts/{id}/{site}/retry", (string id, string site, bool? fresh, Publisher publisher) => Shown(publisher.Retry(id, site, fresh ?? false)));
        api.MapPost("/posts/{id}/{site}/check", (string id, string site, Publisher publisher) => Shown(publisher.Check(id, site)));
        api.MapPost("/posts/{id}/{site}/stop", (string id, string site, Publisher publisher) => publisher.Stop(id, site));
    }

    private static void RefuseWhileBusy(Publisher publisher, string site)
    {
        if (publisher.IsBusy(site)) throw new RefusedException("A video is being sent there. Wait until it is done.");
    }

    /// <summary>Finished videos of projects are all called video.mp4, so those go by the project's name.</summary>
    private static string NameOf(Video video)
    {
        var folder = Path.GetDirectoryName(video.Path)!;
        return Path.GetFileName(folder) == "final" ? Path.GetFileName(Path.GetDirectoryName(folder)!) : Path.GetFileNameWithoutExtension(video.Path);
    }

    /// <summary>What the script calls the video, if it has one.</summary>
    private static string? TitleOf(Video video)
    {
        var script = Path.Combine(Path.GetDirectoryName(Path.GetDirectoryName(video.Path)!) ?? "", "script", "script.json");
        try
        {
            return File.Exists(script) ? JsonNode.Parse(File.ReadAllText(script))?["title"]?.GetValue<string>() : null;
        }
        catch (Exception problem) when (problem is IOException or UnauthorizedAccessException or JsonException or InvalidOperationException)
        {
            return null;
        }
    }

    private static object Shown(Video video)
    {
        return new { Id = Videos.IdOf(video.Path), Name = NameOf(video), Title = TitleOf(video), video.Path, video.Bytes, video.Changed, video.Seconds, video.Width, video.Height };
    }

    private static object Shown(Post post) => new
    {
        post.Id, post.Created, post.Details.Title, post.Details.Caption, Video = NameOf(post.Video),
        Sites = post.Sites.Select(s => new { Site = s.Key, s.Value.State, s.Value.Progress, s.Value.Message, s.Value.Link, s.Value.Account, s.Value.SignInAgain }),
    };
}
