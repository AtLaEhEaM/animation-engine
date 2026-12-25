using System.Collections.Concurrent;
using System.Security.Cryptography;

namespace AnimationEngine.Dashboard.Publishing;

/// <summary>The keys of the person's developer apps, and who is signed in where.</summary>
public sealed class Accounts(IEnumerable<Site> sites, ISecretStore secrets, string address)
{
    private sealed record Attempt(string Site, string Verifier, string Callback, DateTimeOffset Started);

    private static readonly TimeSpan Patience = TimeSpan.FromMinutes(15);
    private readonly ConcurrentDictionary<string, Attempt> attempts = new();
    private readonly ConcurrentDictionary<string, IReadOnlyList<Account>> choices = new();
    private readonly ConcurrentDictionary<string, SemaphoreSlim> locks = new();

    public IReadOnlyList<Site> Sites { get; } = [.. sites];
    public Site Site(string id) => Sites.FirstOrDefault(s => s.Id == id) ?? throw new RefusedException("There is no such site.");

    public AppKeys? App(string site) => secrets.Read<AppKeys>("app-" + site);
    public Account? Current(string site) => secrets.Read<Account>("account-" + site);
    public IReadOnlyList<Account> Choices(string site) => choices.GetValueOrDefault(site) ?? [];
    public string Callback(string site, bool secure) => $"{(secure ? address.Replace("http://", "https://") : address)}/api/publish/callback/{site}";

    public void SetUp(string site, string id, string? secret, bool secureCallback)
    {
        var before = App(Site(site).Id);
        id = id.Trim();
        // The page never gets the secret back, so an empty field means "as before".
        secret = string.IsNullOrWhiteSpace(secret) ? before?.Id == id ? before.Secret : null : secret.Trim();
        if (id == "" || secret == null) throw new RefusedException("Fill in both fields.");
        if (before != null && before.Id != id) Forget(site); // A sign-in belongs to the app it was made with.
        secrets.Write("app-" + site, new AppKeys(id, secret, secureCallback));
    }

    /// <summary>The site's own sign-in page, where the browser goes next.</summary>
    public string BeginSignIn(string site)
    {
        var app = App(Site(site).Id) ?? throw new RefusedException("Finish the setup first.");
        foreach (var (old, attempt) in attempts)
            if (attempt.Site == site || DateTimeOffset.UtcNow - attempt.Started > Patience) attempts.TryRemove(old, out _);
        var state = RandomNumberGenerator.GetHexString(48, lowercase: true);
        var verifier = RandomNumberGenerator.GetHexString(64, lowercase: true);
        var callback = Callback(site, app.SecureCallback);
        attempts[state] = new(site, verifier, callback, DateTimeOffset.UtcNow);
        return Site(site).SignInAddress(app, callback, state, verifier);
    }

    /// <summary>The site sent the browser back. Only an answer to a sign-in that was started here counts, and only once.</summary>
    public async Task FinishSignIn(string site, string? state, string? code, string? error, CancellationToken stop)
    {
        if (state == null || !attempts.TryRemove(state, out var attempt) || attempt.Site != site || DateTimeOffset.UtcNow - attempt.Started > Patience)
            throw new RefusedException("This sign-in was not started here, or it took too long. Press Connect again.");
        if (string.IsNullOrEmpty(code)) throw new RefusedException(error is null or "access_denied" ? $"You did not allow it, so {Site(site).Name} is not connected." : $"{Site(site).Name} ended the sign-in: {error}");
        var app = App(site) ?? throw new RefusedException("Finish the setup first.");
        var found = await Site(site).FinishSignIn(app, attempt.Callback, code, attempt.Verifier, stop);
        choices.TryRemove(site, out _);
        if (found.Count == 1) secrets.Write("account-" + site, found[0]);
        else choices[site] = found;
    }

    public void Choose(string site, string id)
    {
        secrets.Write("account-" + site, Choices(site).FirstOrDefault(a => a.Id == id) ?? throw new RefusedException("Connect again to choose an account."));
        choices.TryRemove(site, out _);
    }

    /// <summary>Forgets the sign-in here, and asks the site to end it too. False if the site could not be asked.</summary>
    public async Task<bool> Disconnect(string site, CancellationToken stop)
    {
        var (app, account) = (App(Site(site).Id), Current(site));
        Forget(site);
        if (app == null || account == null) return true;
        try
        {
            await Site(site).Revoke(app, account, stop);
            return true;
        }
        catch (HttpRequestException)
        {
            return false;
        }
    }

    private void Forget(string site)
    {
        secrets.Delete("account-" + site);
        choices.TryRemove(site, out _);
    }

    /// <summary>The account with a key that is still valid for a while.</summary>
    public async Task<Account> Fresh(string site, CancellationToken stop)
    {
        var gate = locks.GetOrAdd(site, _ => new(1)); // A second renewal at once would use up TikTok's key twice.
        await gate.WaitAsync(stop);
        try
        {
            var account = Current(site) ?? throw new SiteException($"{Site(site).Name} is not connected.", signInAgain: true);
            if (account.Expires is not { } end || end - DateTimeOffset.UtcNow > TimeSpan.FromMinutes(10)) return account;
            account = await Site(site).Refresh(App(site) ?? throw new SiteException($"{Site(site).Name} is not set up.", signInAgain: true), account, stop);
            secrets.Write("account-" + site, account);
            return account;
        }
        finally
        {
            gate.Release();
        }
    }
}
