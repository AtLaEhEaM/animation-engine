using System.Runtime.Versioning;
using System.Security.Cryptography;
using System.Text;
using System.Text.Json;

namespace AnimationEngine.Dashboard.Publishing;

public interface ISecretStore
{
    string? Read(string name);
    void Write(string name, string value);
    void Delete(string name);
}

public static class SecretStoreExtensions
{
    public static T? Read<T>(this ISecretStore store, string name) where T : class =>
        store.Read(name) is { } text ? JsonSerializer.Deserialize<T>(text) : null;

    public static void Write<T>(this ISecretStore store, string name, T value) where T : class =>
        store.Write(name, JsonSerializer.Serialize(value));
}

/// <summary>Files encrypted by Windows (DPAPI) so that only this Windows user on this PC can read them.</summary>
[SupportedOSPlatform("windows")]
public sealed class WindowsSecretStore(string folder) : ISecretStore
{
    private static readonly byte[] Purpose = "AnimationEngine.Publishing"u8.ToArray();
    private string FileOf(string name) => Path.Combine(folder, name + ".bin");

    public string? Read(string name)
    {
        var file = FileOf(name);
        if (!File.Exists(file)) return null;
        try
        {
            return Encoding.UTF8.GetString(ProtectedData.Unprotect(File.ReadAllBytes(file), Purpose, DataProtectionScope.CurrentUser));
        }
        catch (CryptographicException)
        {
            return null; // Copied from another PC or user: the same as never set up.
        }
    }

    public void Write(string name, string value)
    {
        Directory.CreateDirectory(folder);
        AtomicFile.Write(FileOf(name), ProtectedData.Protect(Encoding.UTF8.GetBytes(value), Purpose, DataProtectionScope.CurrentUser));
    }

    public void Delete(string name) => File.Delete(FileOf(name));
}

/// <summary>For systems without a protected store that we support: refuses, rather than keep keys as plain text.</summary>
public sealed class NoSecretStore : ISecretStore
{
    public string? Read(string name) => null;
    public void Write(string name, string value) => throw new RefusedException("Connecting accounts works only on Windows, where the keys can be stored encrypted.");
    public void Delete(string name) { }
}

public static class AtomicFile
{
    public static void Write(string path, byte[] content)
    {
        var draft = path + ".new";
        File.WriteAllBytes(draft, content);
        File.Move(draft, path, overwrite: true);
    }
}
