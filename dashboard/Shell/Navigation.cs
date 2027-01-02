namespace AnimationEngine.Dashboard.Shell;

/// <summary>A link at the top of every page.</summary>
public sealed record NavigationItem(string Path, string Title);

public static class Navigation
{
    // A new page adds its line here.
    public static readonly IReadOnlyList<NavigationItem> Items =
    [
        new("/videos", "Videos"),
        new("/new", "New video"),
        new("/characters", "Characters"),
        new("/assets", "Library"),
        new("/publish", "Publish"),
        new("/prompts", "System prompts"),
        new("/settings", "Settings"),
    ];
}
