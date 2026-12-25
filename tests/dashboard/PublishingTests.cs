using System.Collections.Concurrent;
using System.Net;
using System.Net.Http.Json;
using System.Text.Json.Nodes;
using AnimationEngine.Dashboard.Publishing;
using AnimationEngine.Dashboard.Shell;
using Microsoft.AspNetCore.Builder;
using Microsoft.AspNetCore.Hosting;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;
using Xunit;

namespace AnimationEngine.Dashboard.Tests;

public sealed class MemorySecretStore : ISecretStore
{
    public readonly ConcurrentDictionary<string, string> All = new();
    public string? Read(string name) => All.GetValueOrDefault(name);
    public void Write(string name, string value) => All[name] = value;
    public void Delete(string name) => All.TryRemove(name, out _);
}

public sealed class PublishingTests : IAsyncLifetime
{
    private static readonly string[] All = ["youtube", "instagram", "tiktok"];
    private static readonly Details Words = new("Pointers in 50 seconds", "What an address is. #programming", "public", false, true);
    private readonly StandIns sites = StandIns.Start();
    private readonly MemorySecretStore secrets = new();
    private readonly string folder = Directory.CreateTempSubdirectory("publishing").FullName;
    private readonly Web web = new();
    private Accounts accounts = null!;
    private Publisher publisher = null!;
    private Video video = null!;

    public Task InitializeAsync()
    {
        accounts = new(sites.Sites(web), secrets, "http://localhost:8791");
        publisher = Open();
        video = MakeVideo("video.mp4", 700_000);
        return Task.CompletedTask;
    }

    public async Task DisposeAsync()
    {
        await publisher.StopAsync(default);
        await sites.DisposeAsync();
        web.Dispose();
        Directory.Delete(folder, true);
    }

    private Publisher Open() => new(accounts, secrets, Path.Combine(folder, "posts"), TimeSpan.FromMilliseconds(5), LoggerFactory.Create(_ => { }).CreateLogger<Publisher>());

    private Video MakeVideo(string name, int bytes)
    {
        var path = Path.Combine(folder, name);
        var content = new byte[bytes];
        new Random(bytes).NextBytes(content);
        File.WriteAllBytes(path, content);
        return new(path, bytes, File.GetLastWriteTimeUtc(path), 52, 1080, 1920, 30, "h264", "aac");
    }

    private async Task Connect(params string[] ids)
    {
        foreach (var id in ids)
        {
            accounts.SetUp(id, "the-app-id", StandIns.Secret, false);
            await ComeBack(id, await Visit(accounts.BeginSignIn(id)));
        }
    }

    /// <summary>Opens the site's sign-in as a browser would, and gives the address that it sends the browser to.</summary>
    private static async Task<Uri> Visit(string address)
    {
        using var browser = new HttpClient(new HttpClientHandler { AllowAutoRedirect = false });
        return (await browser.GetAsync(address)).Headers.Location!;
    }

    private Task ComeBack(string id, Uri address)
    {
        Assert.Equal($"http://localhost:8791/api/publish/callback/{id}", address.GetLeftPart(UriPartial.Path));
        var query = System.Web.HttpUtility.ParseQueryString(address.Query);
        return accounts.FinishSignIn(id, query["state"], query["code"], query["error"], default);
    }

    private Task<Post> Publish(string[]? to = null, bool again = false, string? id = null) =>
        publisher.Publish(id ?? Guid.NewGuid().ToString(), video, Words, to ?? All, again, default);

    private async Task Finish(Post post, Publisher? by = null)
    {
        for (var wait = 0; wait < 2000 && All.Any((by ?? publisher).IsBusy); wait++) await Task.Delay(10);
        Assert.DoesNotContain(post.Sites.Values, o => State.IsActive(o.State));
    }

    [Fact]
    public async Task One_press_reaches_all_three_sites_with_the_whole_file()
    {
        await Connect(All);
        var post = await Publish();
        await Finish(post);
        Assert.Empty(sites.Complaints);
        var file = await File.ReadAllBytesAsync(video.Path);
        Assert.Equal(file, sites.YouTubeGot);
        Assert.Equal(file, sites.InstagramGot);
        Assert.Equal(file, sites.TikTokGot);
        Assert.Equal((State.Published, "https://youtu.be/abc123", "Balthazar Explains"), (post.Sites["youtube"].State, post.Sites["youtube"].Link, post.Sites["youtube"].Account));
        Assert.Equal((State.Published, "https://www.instagram.com/reel/xyz/"), (post.Sites["instagram"].State, post.Sites["instagram"].Link));
        Assert.Equal(State.NeedsYou, post.Sites["tiktok"].State);
        Assert.Equal("Pointers in 50 seconds", sites.YouTubeDetails!["snippet"]!["title"]!.ToString());
        Assert.False(sites.YouTubeDetails["status"]!["selfDeclaredMadeForKids"]!.GetValue<bool>());
        Assert.Equal("Pointers in 50 seconds\n\nWhat an address is. #programming", sites.Reel["caption"]);
        Assert.Equal("true", sites.Reel["is_ai_generated"]);

        sites.TikTokStatus = "PUBLISH_COMPLETE"; // The person posts it from the app.
        publisher.Check(post.Id, "tiktok");
        await Finish(post);
        Assert.Equal(State.Published, post.Sites["tiktok"].State);
    }

    [Fact]
    public async Task A_failure_is_shown_alone_and_trying_again_leaves_the_others_alone()
    {
        await Connect(All);
        sites.YouTubeRefuses = true;
        var post = await Publish();
        await Finish(post);
        Assert.Equal((State.Failed, State.Published, State.NeedsYou), (post.Sites["youtube"].State, post.Sites["instagram"].State, post.Sites["tiktok"].State));
        Assert.Contains("daily limit", post.Sites["youtube"].Message);
        sites.YouTubeRefuses = false;
        Assert.Throws<RefusedException>(() => publisher.Retry(post.Id, "instagram", false));
        publisher.Retry(post.Id, "youtube", false);
        await Finish(post);
        Assert.Equal(State.Published, post.Sites["youtube"].State);
        Assert.Equal(["instagram", "tiktok", "youtube"], sites.Online.Order());
        Assert.Empty(sites.Complaints);
    }

    [Fact]
    public async Task YouTube_goes_on_where_the_connection_broke()
    {
        await Connect("youtube");
        sites.YouTubeDropsAfter = 300_000;
        var post = await Publish(["youtube"]);
        await Finish(post);
        Assert.Equal(State.Published, post.Sites["youtube"].State);
        Assert.Equal(await File.ReadAllBytesAsync(video.Path), sites.YouTubeGot);
        Assert.Single(sites.Requests, r => r == "POST /upload/youtube/v3/videos");
        Assert.Empty(sites.Complaints);
    }

    [Fact]
    public async Task A_lost_answer_never_makes_a_second_copy()
    {
        await Connect(All);
        (sites.YouTubeLosesAnswer, sites.InstagramLosesAnswer) = (true, true);
        var post = await Publish(["youtube", "instagram"]);
        await Finish(post);
        Assert.All(post.Sites.Values, o => Assert.Equal(State.Published, o.State));
        Assert.Single(sites.Requests, r => r == "POST /upload/youtube/v3/videos");
        Assert.Single(sites.Requests, r => r.EndsWith("/media_publish"));
        Assert.Empty(sites.Complaints);
    }

    [Fact]
    public async Task What_cannot_be_confirmed_is_not_sent_again_by_itself()
    {
        await Connect("youtube");
        var post = await Publish(["youtube"]);
        await Finish(post);
        // As if the dashboard had closed right after the last byte, and YouTube has forgotten the upload since.
        var outcome = post.Sites["youtube"];
        outcome.State = State.Interrupted;
        secrets.Write($"sending-{post.Id}-youtube", new Dictionary<string, string> { ["session"] = sites.Address + "/upload/session", ["committed"] = "yes" });
        sites.YouTubeForgets = true;
        publisher.Retry(post.Id, "youtube", false);
        await Finish(post);
        Assert.Equal(State.Unsure, outcome.State);
        Assert.Single(sites.Requests, r => r == "POST /upload/youtube/v3/videos");
        sites.YouTubeForgets = false;
        publisher.Retry(post.Id, "youtube", fresh: true); // The person looked: it is not there.
        await Finish(post);
        Assert.Equal(State.Published, outcome.State);
    }

    [Fact]
    public async Task Instagram_sends_again_after_a_broken_upload_and_explains_a_rejected_video()
    {
        await Connect("instagram");
        sites.InstagramBrokenUploads = 1;
        var post = await Publish(["instagram"]);
        await Finish(post);
        Assert.Equal(State.Published, post.Sites["instagram"].State);
        sites.InstagramRejectsVideo = true;
        var second = await Publish(["instagram"], again: true);
        await Finish(second);
        Assert.Equal((State.Failed, "Instagram could not use the video. Unsupported format."), (second.Sites["instagram"].State, second.Sites["instagram"].Message));
        Assert.Single(sites.Online);
        Assert.Empty(sites.Complaints);
    }

    [Fact]
    public async Task TikTok_gets_large_files_in_chunks_and_survives_a_busy_moment()
    {
        await Connect("tiktok");
        video = MakeVideo("large.mp4", 70_000_001);
        sites.TikTokBusy = 1;
        var post = await Publish(["tiktok"]);
        await Finish(post);
        Assert.Equal(State.NeedsYou, post.Sites["tiktok"].State);
        Assert.Equal(await File.ReadAllBytesAsync(video.Path), sites.TikTokGot);
        Assert.Empty(sites.Complaints);
    }

    [Fact]
    public async Task TikTok_problems_are_explained()
    {
        await Connect("tiktok");
        sites.TikTokInboxFull = true;
        var post = await Publish(["tiktok"]);
        await Finish(post);
        Assert.Contains("Five videos", post.Sites["tiktok"].Message);
        (sites.TikTokInboxFull, sites.TikTokStatus) = (false, "FAILED");
        publisher.Retry(post.Id, "tiktok", false);
        await Finish(post);
        Assert.Contains("frame_rate_check_failed", post.Sites["tiktok"].Message);
        sites.TikTokStatus = "PROCESSING_UPLOAD";
        publisher.Retry(post.Id, "tiktok", false);
        await Finish(post);
        Assert.Equal(State.Unsure, post.Sites["tiktok"].State);
    }

    [Fact]
    public async Task Pressing_twice_is_one_post_and_the_same_video_needs_a_second_yes()
    {
        await Connect(All);
        var id = Guid.NewGuid().ToString();
        var both = await Task.WhenAll(Publish(id: id), Publish(id: id));
        Assert.Same(both[0], both[1]);
        await Finish(both[0]);
        var refused = await Assert.ThrowsAsync<RefusedException>(() => Publish());
        Assert.True(refused.AlreadySent);
        Assert.Equal(3, sites.Online.Count);
    }

    [Fact]
    public async Task Stop_ends_an_upload_before_anything_is_online()
    {
        await Connect(All);
        sites.UploadDelay = TimeSpan.FromMilliseconds(100);
        video = MakeVideo("slow.mp4", 20_000_000); // More than the connection holds on its own.
        var post = await Publish();
        while (post.Sites.Values.Any(o => o.State == State.Waiting)) await Task.Delay(5);
        foreach (var site in All) publisher.Stop(post.Id, site);
        await Finish(post);
        Assert.All(post.Sites.Values, o => Assert.Equal(State.Stopped, o.State));
        Assert.Empty(sites.Online);
    }

    [Fact]
    public async Task After_a_restart_nothing_is_sent_until_the_person_says_so()
    {
        await Connect("youtube");
        sites.UploadDelay = TimeSpan.FromMilliseconds(100);
        video = MakeVideo("slow.mp4", 20_000_000);
        var post = await Publish(["youtube"]);
        while (post.Sites["youtube"].State != State.Uploading) await Task.Delay(5);
        await publisher.StopAsync(default);
        await Finish(post);
        sites.UploadDelay = TimeSpan.Zero;
        await using var _ = new Closing(publisher = Open());
        post = publisher.Find(post.Id);
        Assert.Equal(State.Interrupted, post.Sites["youtube"].State);
        await Task.Delay(100);
        Assert.Empty(sites.Online);
        publisher.Retry(post.Id, "youtube", false);
        await Finish(post);
        Assert.Equal(State.Published, post.Sites["youtube"].State);
        Assert.Single(sites.Requests, r => r == "POST /upload/youtube/v3/videos");
    }

    private sealed class Closing(Publisher publisher) : IAsyncDisposable
    {
        public async ValueTask DisposeAsync() => await publisher.StopAsync(default);
    }

    [Fact]
    public async Task Problems_are_found_before_anything_is_sent()
    {
        await Connect(All);
        var before = sites.Requests.Count;
        var words = Words with { Title = new string('a', 101), MadeForKids = null };
        var refused = await Assert.ThrowsAsync<RefusedException>(() => publisher.Publish(Guid.NewGuid().ToString(), video with { Seconds = 1000 }, words, All, false, default));
        foreach (var part in new[] { "100 characters", "made for kids", "15 minutes", "10 minutes" }) Assert.Contains(part, refused.Message);
        Assert.Equal(before, sites.Requests.Count);
    }

    [Fact]
    public async Task A_sign_in_counts_once_and_only_if_it_was_started_here()
    {
        accounts.SetUp("youtube", "the-app-id", StandIns.Secret, false);
        await Assert.ThrowsAsync<RefusedException>(() => accounts.FinishSignIn("youtube", "made-up", StandIns.Code, null, default));
        var back = await Visit(accounts.BeginSignIn("youtube"));
        var state = System.Web.HttpUtility.ParseQueryString(back.Query)["state"];
        await Assert.ThrowsAsync<RefusedException>(() => accounts.FinishSignIn("tiktok", state, StandIns.Code, null, default));
        Assert.Null(accounts.Current("youtube"));
        back = await Visit(accounts.BeginSignIn("youtube"));
        await ComeBack("youtube", back);
        Assert.NotNull(accounts.Current("youtube"));
        await Assert.ThrowsAsync<RefusedException>(() => ComeBack("youtube", back));
    }

    [Fact]
    public async Task Sign_in_problems_are_explained()
    {
        accounts.SetUp("youtube", "the-app-id", "wrong", false);
        var wrong = await Assert.ThrowsAsync<SiteException>(async () => await ComeBack("youtube", await Visit(accounts.BeginSignIn("youtube"))));
        Assert.Contains("client ID and secret", wrong.Message);
        sites.TikTokScopes = "user.info.basic";
        await Assert.ThrowsAsync<SiteException>(() => Connect("tiktok"));
        sites.InstagramPages = 0;
        var none = await Assert.ThrowsAsync<SiteException>(() => Connect("instagram"));
        Assert.Contains("Business or Creator", none.Message);
        Assert.All(All, site => Assert.Null(accounts.Current(site)));
    }

    [Fact]
    public async Task With_several_Instagram_accounts_the_person_chooses()
    {
        sites.InstagramPages = 2;
        await Connect("instagram");
        Assert.Null(accounts.Current("instagram"));
        Assert.Equal(["@balthazar1", "@balthazar2"], accounts.Choices("instagram").Select(a => a.Name));
        accounts.Choose("instagram", "17842");
        Assert.Equal("@balthazar2", accounts.Current("instagram")!.Name);
    }

    [Fact]
    public async Task Old_keys_are_renewed_once_and_the_new_ones_are_kept()
    {
        await Connect("tiktok");
        secrets.Write("account-tiktok", accounts.Current("tiktok")! with { Expires = DateTimeOffset.UtcNow });
        var fresh = await Task.WhenAll(accounts.Fresh("tiktok", default), accounts.Fresh("tiktok", default));
        Assert.All(fresh, a => Assert.Equal("tiktok-access-2", a.AccessToken));
        Assert.Equal(1, sites.Refreshes);
        Assert.Equal(("tiktok-refresh-2", "Balthazar"), (accounts.Current("tiktok")!.RefreshToken, accounts.Current("tiktok")!.Name));
        secrets.Write("account-tiktok", accounts.Current("tiktok")! with { Expires = DateTimeOffset.UtcNow, RefreshToken = "old" });
        var post = await Publish(["tiktok"]);
        await Finish(post);
        Assert.True(post.Sites["tiktok"].SignInAgain);
    }

    [Fact]
    public async Task Disconnecting_forgets_the_account_and_tells_the_site()
    {
        await Connect(All);
        foreach (var site in All) Assert.True(await accounts.Disconnect(site, default));
        Assert.All(All, site => Assert.Null(accounts.Current(site)));
        foreach (var asked in new[] { "POST /google/revoke", "DELETE /graph/me/permissions", "POST /tiktok/oauth/revoke/" }) Assert.Contains(asked, sites.Requests);
    }

    [Fact]
    public void Windows_keeps_the_keys_encrypted()
    {
        if (!OperatingSystem.IsWindows()) return;
        var store = new WindowsSecretStore(Path.Combine(folder, "keys"));
        store.Write("account", "a very secret key");
        Assert.Equal("a very secret key", store.Read("account"));
        Assert.DoesNotContain("secret", File.ReadAllText(Path.Combine(folder, "keys", "account.bin")));
        store.Delete("account");
        Assert.Null(store.Read("account"));
        File.WriteAllText(Path.Combine(folder, "keys", "broken.bin"), "from another PC");
        Assert.Null(store.Read("broken"));
    }

    [Fact]
    public async Task The_page_s_address_works_and_never_gives_away_a_key()
    {
        var log = new ConcurrentQueue<string>();
        var builder = WebApplication.CreateBuilder();
        builder.Logging.ClearProviders().AddProvider(new Listener(log)).AddFilter("Microsoft.AspNetCore", LogLevel.Warning);
        builder.WebHost.UseUrls("http://127.0.0.1:18791");
        builder.Services.AddSingleton(EngineHome.Find());
        builder.Services.AddPublishing();
        builder.Services.AddSingleton(new Accounts(sites.Sites(web), secrets, "http://127.0.0.1:18791"));
        builder.Services.AddSingleton(s => new Publisher(s.GetRequiredService<Accounts>(), secrets, Path.Combine(folder, "served"), TimeSpan.FromMilliseconds(5), s.GetRequiredService<ILogger<Publisher>>()));
        await using var app = builder.Build();
        app.UseLocalOnly(18791);
        app.MapPublishing();
        await app.StartAsync();
        using var page = new HttpClient(new HttpClientHandler { AllowAutoRedirect = false }) { BaseAddress = new("http://127.0.0.1:18791/api/publish/") };
        Assert.Equal(HttpStatusCode.Forbidden, (await page.PostAsJsonAsync("sites/youtube/connect", new { })).StatusCode);
        page.DefaultRequestHeaders.Add("Origin", "http://127.0.0.1:18791");
        var answers = "";
        foreach (var site in All)
        {
            (await page.PostAsJsonAsync($"sites/{site}/setup", new { id = "the-app-id", secret = StandIns.Secret, secureCallback = false })).EnsureSuccessStatusCode();
            var start = await (await page.PostAsJsonAsync($"sites/{site}/connect", new { })).Content.ReadFromJsonAsync<JsonNode>();
            var back = await page.GetAsync(await Visit(start!["address"]!.ToString()));
            Assert.Equal("/publish", back.Headers.Location!.ToString());
        }
        var strange = await page.GetAsync("callback/youtube?state=x&code=y");
        Assert.StartsWith("/publish?trouble=", strange.Headers.Location!.ToString());
        answers += await page.GetStringAsync("sites") + await page.GetStringAsync("posts") + string.Join("\n", log);
        Assert.Contains("Balthazar Explains", answers);
        foreach (var key in new[] { StandIns.Secret, StandIns.Code, "google-access", "google-refresh", "meta-", "tiktok-access", "tiktok-refresh" }) Assert.DoesNotContain(key, answers);
        Assert.Equal(HttpStatusCode.BadRequest, (await page.PostAsJsonAsync("videos", new { path = Path.Combine(folder, "nothing.mp4") })).StatusCode);
    }

    private sealed class Listener(ConcurrentQueue<string> log) : ILoggerProvider, ILogger
    {
        public ILogger CreateLogger(string name) => this;
        public IDisposable? BeginScope<T>(T state) where T : notnull => null;
        public bool IsEnabled(LogLevel level) => true;
        public void Log<T>(LogLevel level, EventId id, T state, Exception? error, Func<T, Exception?, string> text) => log.Enqueue(text(state, error) + error);
        public void Dispose() { }
    }
}
