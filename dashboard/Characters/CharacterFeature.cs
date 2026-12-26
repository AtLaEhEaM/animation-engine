using System.Text.Json;
using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using AnimationEngine.Dashboard.Shell;
using Microsoft.AspNetCore.StaticFiles;
using Microsoft.Extensions.FileProviders;

namespace AnimationEngine.Dashboard.Characters;

/// <summary>The Characters page: puts both characters together from parts and picks their voices.</summary>
public static partial class CharacterFeature
{
    private static readonly string[] Ids = ["balthazar", "octopus"];
    private static readonly string[] Moods = ["purple", "red", "yellow", "green"];

    public sealed record PreviewRequest(JsonObject? Look, string? Pose, string? Mood);
    public sealed record SaveRequest(JsonObject? Look, string? Voice);

    [GeneratedRegex("^[a-z]{2}_[a-z]+$")]
    private static partial Regex VoiceId();

    public static void AddCharacters(this IServiceCollection services)
    {
        services.AddSingleton<Animator>();
        services.AddSingleton<CastFile>();
    }

    public static void MapCharacters(this WebApplication app)
    {
        var home = app.Services.GetRequiredService<EngineHome>();
        var types = new FileExtensionContentTypeProvider();
        types.Mappings[".ogg"] = "audio/ogg";
        app.UseStaticFiles(new StaticFileOptions { RequestPath = "/voices", FileProvider = new PhysicalFileProvider(Path.Combine(home.Folder, "assets", "voices")), ContentTypeProvider = types });

        var api = app.MapGroup("/api/characters").AddEndpointFilter(async (context, next) =>
        {
            if (context.HttpContext.GetRouteValue("id") is string id && !Ids.Contains(id)) return Results.NotFound(new { message = $"There is no character called \"{id}\"." });
            try
            {
                return await next(context);
            }
            catch (EngineProblem problem)
            {
                return Results.UnprocessableEntity(new { message = problem.Message });
            }
        });
        api.MapGet("", async (CastFile cast) =>
        {
            var voices = await Template(home, "voices.json");
            var acting = await CanAct(home);
            var all = new JsonArray();
            foreach (var id in Ids)
            {
                var saved = cast.Of(id);
                var wardrobe = await Template(home, "wardrobes", id + ".json");
                var offer = voices["characters"]![id]!;
                if (!acting) offer["voices"] = new JsonArray([.. offer["voices"]!.AsArray().Where(voice => !Acts(voice!)).Select(voice => voice!.DeepClone())]);
                all.Add(new JsonObject
                {
                    ["id"] = id,
                    ["look"] = (saved["look"] ?? wardrobe["default"])!.DeepClone(),
                    ["voice"] = (saved["voice"]?["id"] ?? offer["default"])!.DeepClone(),
                    ["wardrobe"] = wardrobe,
                    ["rig"] = await Template(home, "characters", id + ".json"),
                    ["voices"] = offer.DeepClone(),
                    ["poses"] = new JsonArray([.. PreviewScene.PosesOf(id).Select(pose => JsonValue.Create(pose))]),
                    ["moods"] = new JsonArray([.. (id == "octopus" ? Moods : []).Select(mood => JsonValue.Create(mood))]),
                });
            }
            return Results.Json(new JsonObject { ["characters"] = all });
        });
        api.MapPost("/{id}/preview", async (string id, PreviewRequest request, Animator animator, CancellationToken cancel) =>
            Results.Bytes(await Draw(home, animator, id, request.Look ?? [], request.Pose, request.Mood, cancel), "image/png"));
        api.MapPut("/{id}", async (string id, SaveRequest request, Animator animator, CastFile cast, CancellationToken cancel) =>
        {
            var look = request.Look ?? [];
            await Draw(home, animator, id, look, null, null, cancel);  // The engine refuses what it does not know.
            var choice = new JsonObject { ["look"] = look.DeepClone() };
            if (request.Voice is { } wanted)
            {
                var offered = (await Template(home, "voices.json"))["characters"]![id]!["voices"]!.AsArray().FirstOrDefault(voice => voice!["id"]!.GetValue<string>() == wanted);
                if (offered is null || !VoiceId().IsMatch(wanted)) throw new EngineProblem("This voice is not on offer.");
                choice["voice"] = new JsonObject { ["id"] = wanted, ["speed"] = offered["speed"]!.DeepClone() };
            }
            cast.Save(id, choice);
            return Results.NoContent();
        });
    }

    /// <summary>Voices that follow directions such as "whisper". They need a model of their own, named in config.json.</summary>
    private static bool Acts(JsonNode voice) => voice["id"]!.GetValue<string>().StartsWith("qw_", StringComparison.Ordinal);

    private static async Task<bool> CanAct(EngineHome home)
    {
        var path = Path.Combine(home.Folder, "config.json");
        if (!File.Exists(path)) return false;
        try
        {
            return !string.IsNullOrWhiteSpace(JsonNode.Parse(await File.ReadAllTextAsync(path))?["tts"]?["expressive"]?["model"]?.GetValue<string>());
        }
        catch (Exception problem) when (problem is System.Text.Json.JsonException or IOException or InvalidOperationException)
        {
            return false;  // The video service says what is wrong with the file.
        }
    }

    private static async Task<JsonNode> Template(EngineHome home, params string[] path) =>
        JsonNode.Parse(await File.ReadAllTextAsync(Path.Combine([home.Folder, "templates", .. path])))!;

    private static Task<byte[]> Draw(EngineHome home, Animator animator, string id, JsonObject look, string? pose, string? mood, CancellationToken cancel)
    {
        var poses = PreviewScene.PosesOf(id).ToArray();
        var (project, timeline) = PreviewScene.Make(id, look, poses.Contains(pose) ? pose! : poses[0], Moods.Contains(mood) ? mood! : Moods[0]);
        return animator.UseAsync(async call =>
        {
            cancel.ThrowIfCancellationRequested();  // Someone clicked on while this waited for its turn.
            var folder = Path.Combine(home.Scratch, "character_preview");
            Directory.CreateDirectory(folder);
            await File.WriteAllTextAsync(Path.Combine(folder, "project.json"), project.ToJsonString(), CancellationToken.None);
            await File.WriteAllTextAsync(Path.Combine(folder, "timeline.json"), timeline.ToJsonString(), CancellationToken.None);
            await call("scene.preview", new JsonObject { ["project"] = "character_preview", ["at_ms"] = PreviewScene.At, ["out"] = "previews/now.png" });
            return await File.ReadAllBytesAsync(Path.Combine(folder, "previews", "now.png"), CancellationToken.None);
        }, cancel);
    }
}
