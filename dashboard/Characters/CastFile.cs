using System.Text.Json;
using System.Text.Json.Nodes;
using AnimationEngine.Dashboard.Shell;

namespace AnimationEngine.Dashboard.Characters;

/// <summary>settings/cast.json: how the characters look and sound in new videos. Its format is schemas/cast.schema.json.</summary>
public sealed class CastFile(EngineHome home)
{
    private readonly string _path = Path.Combine(home.Settings, "cast.json");
    private readonly Lock _writing = new();

    /// <summary>What was saved for a character, or an empty object.</summary>
    public JsonObject Of(string character) => Read()["characters"]![character]?.DeepClone().AsObject() ?? [];

    public void Save(string character, JsonObject choice)
    {
        lock (_writing)
        {
            var cast = Read();
            cast["characters"]![character] = choice.DeepClone();
            Directory.CreateDirectory(home.Settings);
            // Renamed when complete, so that a crash never leaves half a file.
            var draft = _path + ".new";
            File.WriteAllText(draft, cast.ToJsonString(new JsonSerializerOptions { WriteIndented = true }) + "\n");
            File.Move(draft, _path, overwrite: true);
        }
    }

    private JsonObject Read()
    {
        if (!File.Exists(_path)) return new JsonObject { ["schema_version"] = "1.0", ["kind"] = "cast", ["characters"] = new JsonObject() };
        try
        {
            if (JsonNode.Parse(File.ReadAllText(_path)) is JsonObject cast && cast["characters"] is JsonObject) return cast;
        }
        catch (JsonException)
        {
            // Reported below.
        }
        throw new EngineProblem("settings/cast.json is damaged. Repair it, or delete it to start again from the standard looks.");
    }
}
