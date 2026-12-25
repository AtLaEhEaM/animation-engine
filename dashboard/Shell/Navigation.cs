namespace AnimationEngine.Dashboard.Shell;

/// <summary>A link at the top of every page.</summary>
public sealed record NavigationItem(string Path, string Title);

public static class Navigation
{
    // A new page adds its line here.
    public static readonly IReadOnlyList<NavigationItem> Items =
    [
        new("/characters", "Characters"),
        new("/publish", "Publish"),
    ];
}
