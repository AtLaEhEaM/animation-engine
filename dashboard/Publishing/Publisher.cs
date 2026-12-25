using System.Collections.Concurrent;
using System.Text.Json;

namespace AnimationEngine.Dashboard.Publishing;

/// <summary>
/// Sends videos to the sites and remembers how it went. Every site is its own piece of work: it fails, stops and is
/// tried again alone. Nothing is ever sent without a request from the page, also not after a restart.
/// </summary>
public sealed class Publisher : IHostedService
{
    private readonly Accounts accounts;
    private readonly ISecretStore secrets;
    private readonly string folder;
    private readonly TimeSpan second;
    private readonly ILogger<Publisher> log;
    private readonly ConcurrentDictionary<string, Post> posts = new();
    private readonly Dictionary<(string Post, string Site), Work> running = [];
    private readonly Lock gate = new();
    private bool closing;

    private sealed class Work
    {
        public readonly CancellationTokenSource Stop = new();
        public bool Committed;
        public Task Task = Task.CompletedTask;
    }

    /// <param name="second">How long a second of waiting lasts. Tests shorten it.</param>
    public Publisher(Accounts accounts, ISecretStore secrets, string folder, TimeSpan second, ILogger<Publisher> log)
    {
        (this.accounts, this.secrets, this.folder, this.second, this.log) = (accounts, secrets, folder, second, log);
        Directory.CreateDirectory(folder);
        foreach (var file in Directory.EnumerateFiles(folder, "*.json"))
        {
            try
            {
                var post = JsonSerializer.Deserialize<Post>(File.ReadAllBytes(file))!;
                foreach (var outcome in post.Sites.Values.Where(o => State.IsActive(o.State)))
                    (outcome.State, outcome.Message) = (State.Interrupted, "The dashboard was closed while this was being sent.");
                posts[post.Id] = post;
            }
            catch (JsonException error)
            {
                log.LogWarning("Cannot read {File}: {Reason}", file, error.Message);
            }
        }
    }

    public IReadOnlyList<Post> Posts => [.. posts.Values.OrderByDescending(p => p.Created)];
    public Post Find(string id) => posts.GetValueOrDefault(id) ?? throw new RefusedException("There is no such post.");

    /// <param name="id">Made by the page when it opens the form, so pressing Publish twice is still one post.</param>
    /// <param name="again">The person knows that a site already has this video.</param>
    public async Task<Post> Publish(string id, Video video, Details details, IReadOnlyList<string> sites, bool again, CancellationToken stop)
    {
        if (!Guid.TryParseExact(id, "D", out _)) throw new RefusedException("The request has no valid ID.");
        if (posts.TryGetValue(id, out var same)) return same;
        if (sites.Count == 0) throw new RefusedException("Choose at least one site.");
        var chosen = sites.Distinct().Select(accounts.Site).ToList();
        var names = chosen.ToDictionary(s => s.Id, s => accounts.Current(s.Id) ?? throw new RefusedException($"{s.Name} is not connected."));
        var problems = chosen.SelectMany(s => s.Problems(video, details)).ToList();
        if (problems.Count > 0) throw new RefusedException(string.Join(" ", problems));
        var hash = await Videos.Hash(video.Path, stop);
        lock (gate)
        {
            if (posts.TryGetValue(id, out same)) return same;
            var twice = chosen.Where(s => posts.Values.Any(p => p.VideoHash == hash && p.Sites.TryGetValue(s.Id, out var o) && o.AccountId == names[s.Id].Id && State.MayBeOnline(o.State))).Select(s => s.Name).ToList();
            if (twice.Count > 0 && !again) throw new RefusedException($"This video was already sent to {string.Join(" and ", twice)}. Sending it again makes a second copy there.", alreadySent: true);
            var post = new Post
            {
                Id = id, Created = DateTimeOffset.UtcNow, Video = video, VideoHash = hash, Details = details,
                Sites = chosen.ToDictionary(s => s.Id, s => new Outcome { Account = names[s.Id].Name, AccountId = names[s.Id].Id, Updated = DateTimeOffset.UtcNow }),
            };
            Save(post);
            posts[id] = post;
            foreach (var site in chosen) Start(post, site, (s, job) => s.Publish(job));
            return post;
        }
    }

    /// <summary>Goes on with one site. The others are left alone.</summary>
    /// <param name="fresh">Forget what was sent before. The person has looked and it is not there.</param>
    public Post Retry(string id, string site, bool fresh)
    {
        lock (gate)
        {
            var (post, outcome) = (Find(id), OutcomeOf(id, site));
            if (!State.CanRetry(outcome.State) || running.ContainsKey((id, site))) throw new RefusedException("There is nothing to try again.");
            var file = new FileInfo(post.Video.Path);
            if (!file.Exists || file.Length != post.Video.Bytes || file.LastWriteTimeUtc != post.Video.Changed.UtcDateTime)
                throw new RefusedException("The video file has changed or is gone since. Publish it as a new post.");
            CheckAccount(site, outcome);
            if (fresh) secrets.Delete(MemoName(id, site));
            Start(post, accounts.Site(site), (s, job) => s.Publish(job));
            return post;
        }
    }

    /// <summary>Looks whether the person has finished a video that waits for them at the site.</summary>
    public Post Check(string id, string site)
    {
        lock (gate)
        {
            var (post, outcome) = (Find(id), OutcomeOf(id, site));
            if (outcome.State != State.NeedsYou || running.ContainsKey((id, site)) || accounts.Current(site)?.Id != outcome.AccountId) return post;
            Start(post, accounts.Site(site), (s, job) => s.Check(job), quietly: true);
            return post;
        }
    }

    public void Stop(string id, string site)
    {
        lock (gate)
        {
            if (!running.TryGetValue((id, site), out var work)) return;
            if (work.Committed) throw new RefusedException($"Too late to stop: {accounts.Site(site).Name} already has the whole video.");
            work.Stop.Cancel();
        }
    }

    public bool IsBusy(string site)
    {
        lock (gate) return running.Keys.Any(k => k.Site == site);
    }

    private Outcome OutcomeOf(string id, string site) => Find(id).Sites.GetValueOrDefault(site) ?? throw new RefusedException("This video was not meant for that site.");

    private void CheckAccount(string site, Outcome outcome)
    {
        var now = accounts.Current(site) ?? throw new RefusedException($"Connect {accounts.Site(site).Name} first.");
        if (now.Id != outcome.AccountId) throw new RefusedException($"This was going to {outcome.Account}, but {now.Name} is connected now. Publish it as a new post.");
    }

    private static string MemoName(string post, string site) => $"sending-{post}-{site}";

    private void Start(Post post, Site site, Func<Site, Sending, Task> what, bool quietly = false)
    {
        var work = running[(post.Id, site.Id)] = new();
        if (!quietly) Report(post, site.Id, State.Waiting, 0, "", null);
        work.Task = Task.Run(() => Run(post, site, what, work, quietly));
    }

    private async Task Run(Post post, Site site, Func<Site, Sending, Task> what, Work work, bool quietly)
    {
        var memoName = MemoName(post.Id, site.Id);
        var memo = secrets.Read<Dictionary<string, string>>(memoName) ?? [];
        work.Committed = memo.ContainsKey("committed");
        try
        {
            await what(site, new()
            {
                Video = post.Video, Details = post.Details, Account = await accounts.Fresh(site.Id, work.Stop.Token), Stop = work.Stop.Token, Memo = memo,
                SaveMemo = () => secrets.Write(memoName, memo),
                Report = (state, progress, message, link) => Report(post, site.Id, state, progress, message, link),
                Pause = (seconds, stop) => Task.Delay(second * seconds, stop),
                Commit = () =>
                {
                    lock (gate)
                    {
                        work.Stop.Token.ThrowIfCancellationRequested();
                        work.Committed = true;
                        memo["committed"] = "yes";
                        secrets.Write(memoName, memo);
                    }
                },
            });
            if (post.Sites[site.Id].State == State.Published) secrets.Delete(memoName);
        }
        catch (Exception) when (work.Stop.IsCancellationRequested)
        {
            if (closing) Report(post, site.Id, State.Interrupted, 0, "The dashboard was closed while this was being sent.", null);
            else
            {
                secrets.Delete(memoName);
                Report(post, site.Id, State.Stopped, 0, $"Stopped before {site.Name} had the whole video, so nothing went out.", null);
            }
        }
        catch (Exception) when (quietly) { } // The video is with the person. Not being able to look changes nothing.
        catch (Exception error)
        {
            var problem = error as SiteException ?? error.InnerException as SiteException;
            if (problem is { StartOver: true }) secrets.Delete(memoName);
            var committed = memo.ContainsKey("committed");
            if (problem != null) Report(post, site.Id, problem.Unsure ? State.Unsure : State.Failed, 0, problem.Message, null, problem.SignInAgain);
            else if (error is HttpRequestException && committed)
                Report(post, site.Id, State.Unsure, 0, $"Everything was sent, but the connection to {site.Name} broke before it answered. Press Check again.", null);
            else if (error is HttpRequestException)
                Report(post, site.Id, State.Failed, 0, $"Could not reach {site.Name}. Check your internet connection and try again.", null);
            else
            {
                log.LogError("Sending to {Site} failed: {Type}", site.Name, error.GetType().Name); // Without the message, which could hold keys.
                Report(post, site.Id, committed ? State.Unsure : State.Failed, 0, error is IOException ? "The video file could not be read." : "Something unexpected went wrong in this program.", null);
            }
        }
        finally
        {
            lock (gate) running.Remove((post.Id, site.Id));
        }
    }

    private void Report(Post post, string site, string state, double progress, string message, string? link, bool signInAgain = false)
    {
        var outcome = post.Sites[site];
        lock (gate)
        {
            var changed = outcome.State != state || outcome.Message != message;
            (outcome.State, outcome.Progress, outcome.Message, outcome.Link, outcome.SignInAgain, outcome.Updated) = (state, progress, message, link ?? outcome.Link, signInAgain, DateTimeOffset.UtcNow);
            if (changed) Save(post);
        }
    }

    private void Save(Post post) => AtomicFile.Write(Path.Combine(folder, post.Id + ".json"), JsonSerializer.SerializeToUtf8Bytes(post));

    public Task StartAsync(CancellationToken stop) => Task.CompletedTask;

    public async Task StopAsync(CancellationToken stop)
    {
        Task[] tasks;
        lock (gate)
        {
            closing = true;
            foreach (var work in running.Values.Where(w => !w.Committed)) work.Stop.Cancel();
            tasks = [.. running.Values.Where(w => !w.Committed).Select(w => w.Task)];
        }
        await Task.WhenAny(Task.WhenAll(tasks), Task.Delay(TimeSpan.FromSeconds(5), CancellationToken.None));
    }
}
