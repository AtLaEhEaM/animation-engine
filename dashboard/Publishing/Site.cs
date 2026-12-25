using System.Security.Cryptography;
using System.Text;
using System.Text.Json.Nodes;

namespace AnimationEngine.Dashboard.Publishing;

/// <summary>One site: how to sign in there and how to hand it a video, using only its official interface.</summary>
public abstract class Site(Web web)
{
    protected Web Web => web;
    public abstract string Id { get; }
    public abstract string Name { get; }

    public abstract string SignInAddress(AppKeys app, string callback, string state, string verifier);
    /// <summary>The accounts that the person allowed. More than one means that they have to pick.</summary>
    public abstract Task<IReadOnlyList<Account>> FinishSignIn(AppKeys app, string callback, string code, string verifier, CancellationToken stop);
    public virtual Task<Account> Refresh(AppKeys app, Account account, CancellationToken stop) =>
        throw new SiteException($"Your {Name} sign-in has run out. Connect it again.", signInAgain: true);
    /// <summary>Takes back this program's access at the site.</summary>
    public abstract Task Revoke(AppKeys app, Account account, CancellationToken stop);

    /// <summary>What the site would refuse, found before anything is sent.</summary>
    public abstract IEnumerable<string> Problems(Video video, Details details);
    public abstract Task Publish(Sending job);
    /// <summary>For a video that the person has to finish at the site: whether they did.</summary>
    public virtual Task Check(Sending job) => Task.CompletedTask;

    protected static string Query(string address, params (string Name, string Value)[] fields) =>
        address + "?" + string.Join("&", fields.Select(f => $"{f.Name}={Uri.EscapeDataString(f.Value)}"));

    protected static byte[] Sha256(string text) => SHA256.HashData(Encoding.ASCII.GetBytes(text));

    protected static string Text(JsonNode? node) => node?.ToString() ?? "";

    protected string Required(JsonNode? node) => Text(node) is { Length: > 0 } text ? text : throw new SiteException($"{Name} gave an answer that this program does not understand.");

    /// <summary>Keys go only to the site itself, even if an answer names another address.</summary>
    protected string SameHost(string address, string expected) =>
        Uri.TryCreate(address, UriKind.Absolute, out var uri) && Uri.TryCreate(expected, UriKind.Absolute, out var own) && uri.Scheme == own.Scheme && uri.Authority == own.Authority
            ? address : throw new SiteException($"{Name} named an unexpected address for the upload, so nothing was sent.");
}

/// <summary>One video on its way to one site.</summary>
public sealed class Sending
{
    public required Video Video { get; init; }
    public required Details Details { get; init; }
    public required Account Account { get; init; }
    public required CancellationToken Stop { get; init; }
    /// <summary>What a later attempt needs to go on instead of sending the video twice. Kept with the keys.</summary>
    public required IDictionary<string, string> Memo { get; init; }
    public required Action SaveMemo { get; init; }
    public required Action<string, double, string, string?> Report { get; init; }
    /// <summary>Called right before the step that puts the video online. Throws if the person pressed Stop first.</summary>
    public required Action Commit { get; init; }
    public required Func<double, CancellationToken, Task> Pause { get; init; }

    public string? this[string name]
    {
        get => Memo.TryGetValue(name, out var value) ? value : null;
        set
        {
            if (value == null) Memo.Remove(name);
            else Memo[name] = value;
            SaveMemo();
        }
    }

    public bool Committed => Memo.ContainsKey("committed");

    public void Uploaded(long bytes) => Report(State.Uploading, (double)bytes / Video.Bytes, "Sending the video", null);
}
