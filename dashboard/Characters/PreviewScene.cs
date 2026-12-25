using System.Text.Json.Nodes;

namespace AnimationEngine.Dashboard.Characters;

/// <summary>A small project with one character in one pose, which the engine draws like any video.</summary>
public static class PreviewScene
{
    private const int Moment = 1000;

    private sealed record Doing(string Action, string? Name = null, string? Value = null);

    private static readonly Dictionary<string, Dictionary<string, Doing[]>> Poses = new()
    {
        ["balthazar"] = new()
        {
            ["standing"] = [],
            ["talking"] = [new("gesture"), new("express", "expression", "excited")],
            ["pointing"] = [new("point", "at", "sign"), new("look_at", "at", "sign")],
            ["waving"] = [new("wave", "arm", "left"), new("express", "expression", "smug")],
            ["walking"] = [new("walk")],
            ["surprised"] = [new("react", "kind", "surprised"), new("express", "expression", "surprised")],
        },
        ["octopus"] = new()
        {
            ["floating"] = [],
            ["pointing"] = [new("point", "at", "sign"), new("look_at", "at", "sign")],
            ["waving"] = [new("wave"), new("express", "expression", "happy")],
            ["thinking"] = [new("think"), new("express", "expression", "focused")],
            ["delighted"] = [new("react", "kind", "delighted"), new("express", "expression", "excited")],
            ["shocked"] = [new("react", "kind", "surprised"), new("express", "expression", "shocked")],
        },
    };

    public static IEnumerable<string> PosesOf(string character) => Poses[character].Keys;

    public static int At => Moment;

    public static (JsonObject Project, JsonObject Timeline) Make(string character, JsonObject look, string pose, string mood)
    {
        var person = character == "balthazar";
        var actor = new JsonObject
        {
            ["id"] = "actor", ["type"] = "character", ["character"] = character, ["look"] = look.DeepClone(), ["stages"] = new JsonArray("stage"), ["facing"] = "right",
            // The page shows the middle of the picture, 1080 by 1350.
            ["transform"] = new JsonObject { ["position"] = person ? new JsonArray(540, 1530) : new JsonArray(540, 1010), ["scale"] = person ? new JsonArray(1.42, 1.42) : new JsonArray(1.95, 1.95) },
        };
        if (!person) actor["mood"] = mood;
        var project = new JsonObject
        {
            ["schema_version"] = "1.0", ["kind"] = "project", ["id"] = "character_preview", ["title"] = "Character preview", ["seed"] = 7,
            ["canvas"] = new JsonObject { ["width"] = 1080, ["height"] = 1920, ["fps"] = new JsonObject { ["num"] = 30, ["den"] = 1 }, ["background"] = "#C9B896" },
            ["stages"] = new JsonArray(new JsonObject { ["id"] = "stage", ["environment"] = "concept_stage" }),
            ["assets"] = new JsonArray(),
            ["objects"] = new JsonArray(
                Shape("wall", "rect", 540, 960, 1080, 1920, "#C9B896", -30),
                Shape("light", "ellipse", 540, 960, 1010, 1240, "#DDD0BA", -29),
                Shape("floor", "rect", 540, 1690, 1080, 460, "#B7A583", -28),
                // What he points at, out of sight.
                new JsonObject { ["id"] = "sign", ["type"] = "group", ["stages"] = new JsonArray("stage"), ["transform"] = new JsonObject { ["position"] = new JsonArray(1500, 700) } },
                actor),
            ["audio_mix"] = new JsonObject { ["sample_rate"] = 48000, ["loudness_lufs"] = -14, ["true_peak_db"] = -1, ["duck_db"] = -14, ["duck_attack_ms"] = 120, ["duck_release_ms"] = 400, ["event_sounds"] = new JsonObject() },
            ["timeline"] = "timeline.json",
            ["export"] = new JsonObject { ["profile"] = "preview", ["min_duration_ms"] = 1000, ["max_duration_ms"] = 60000, ["subtitles"] = false },
        };
        var clips = new JsonArray();
        foreach (var doing in Poses[character][pose])
            clips.Add(new JsonObject
            {
                ["id"] = "do_" + doing.Action, ["type"] = "action", ["target"] = "actor", ["action"] = doing.Action, ["start_ms"] = 0, ["duration_ms"] = doing.Action == "express" ? 250 : 2400,
                ["params"] = doing.Name is null ? new JsonObject() : new JsonObject { [doing.Name] = doing.Value },
            });
        var timeline = new JsonObject
        {
            ["schema_version"] = "1.0", ["kind"] = "timeline", ["project_id"] = "character_preview", ["duration_ms"] = 3000,
            ["chunks"] = new JsonArray(new JsonObject { ["id"] = "chunk_01", ["start_ms"] = 0, ["end_ms"] = 3000 }),
            ["shots"] = new JsonArray(new JsonObject { ["id"] = "shot_01", ["stage"] = "stage", ["preset"] = "concept_stage", ["start_ms"] = 0 }),
            ["clips"] = clips,
            ["audio"] = new JsonObject { ["dialogue"] = new JsonArray(), ["sfx"] = new JsonArray(), ["music"] = new JsonArray() },
        };
        return (project, timeline);
    }

    private static JsonObject Shape(string id, string shape, int x, int y, int width, int height, string fill, int z) => new()
    {
        ["id"] = id, ["type"] = "shape", ["shape"] = shape, ["stages"] = new JsonArray("stage"), ["z"] = z, ["size"] = new JsonArray(width, height), ["fill"] = fill,
        ["transform"] = new JsonObject { ["position"] = new JsonArray(x, y) },
    };
}
