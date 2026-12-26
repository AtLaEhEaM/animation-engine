namespace AnimationEngine.Dashboard.Publishing;

/// <summary>What the person got from a site's developer page. It lets this program ask for sign-in there.</summary>
public sealed record AppKeys(string Id, string Secret, bool SecureCallback = false);

/// <summary>A signed-in account. Never leaves the server: pages see only its name.</summary>
public sealed record Account(string Id, string Name, string AccessToken, string? RefreshToken = null, DateTimeOffset? Expires = null, string? OwnerToken = null, string? Link = null);

public sealed record Video(string Path, long Bytes, DateTimeOffset Changed, double Seconds, int Width, int Height, double FramesPerSecond, string Picture, string? Sound);

/// <summary>What the person wrote for the video. YouTube's law on children's content makes MadeForKids their own answer.</summary>
public sealed record Details(string Title, string Description, string Visibility, bool? MadeForKids, bool MadeWithAi)
{
    /// <summary>The text for sites that have one caption instead of a title and a description.</summary>
    public string Caption => string.IsNullOrWhiteSpace(Description) ? Title.Trim() : $"{Title.Trim()}\n\n{Description.Trim()}";
}

public static class State
{
    public const string Waiting = "waiting", Uploading = "uploading", Processing = "processing";
    /// <summary>The site has the video, and the person has to finish it there.</summary>
    public const string NeedsYou = "needs_you";
    public const string Published = "published", Failed = "failed", Stopped = "stopped";
    /// <summary>The dashboard closed while it was sending.</summary>
    public const string Interrupted = "interrupted";
    /// <summary>Everything was sent, but the site never answered, so it may be online.</summary>
    public const string Unsure = "unsure";

    public static bool IsActive(string state) => state is Waiting or Uploading or Processing;
    public static bool CanRetry(string state) => state is Failed or Stopped or Interrupted or Unsure;
    public static bool MayBeOnline(string state) => IsActive(state) || state is NeedsYou or Published or Unsure or Interrupted;
}

/// <summary>How it went on one site. Each site has its own, so one failure neither hides nor repeats the others.</summary>
public sealed class Outcome
{
    public string State { get; set; } = Publishing.State.Waiting;
    public double Progress { get; set; }
    public string Message { get; set; } = "";
    public string? Link { get; set; }
    public string Account { get; set; } = "";
    public string AccountId { get; set; } = "";
    public bool SignInAgain { get; set; }
    public DateTimeOffset Updated { get; set; }
}

public sealed class Post
{
    public required string Id { get; init; }
    public required DateTimeOffset Created { get; init; }
    public required Video Video { get; init; }
    public required string VideoHash { get; init; }
    public required Details Details { get; init; }
    public required Dictionary<string, Outcome> Sites { get; init; }
}

/// <summary>A failure whose message is written for the person.</summary>
/// <param name="SignInAgain">Only signing in again helps.</param>
/// <param name="StartOver">What was sent so far is of no use, so a retry begins from nothing.</param>
/// <param name="Unsure">The video may be online.</param>
public sealed class SiteException(string message, bool signInAgain = false, bool startOver = false, bool unsure = false) : Exception(message)
{
    public bool SignInAgain => signInAgain;
    public bool StartOver => startOver;
    public bool Unsure => unsure;
}

/// <summary>A request that cannot be done, with the reason for the person.</summary>
public sealed class RefusedException(string message, bool alreadySent = false) : Exception(message)
{
    public bool AlreadySent => alreadySent;
}
