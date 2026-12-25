// The operations that tell an agent what there is. The manifest is put together here from the registries, so
// it cannot fall behind them.
#include <algorithm>
#include <set>
#include <stdexcept>

#include "compile/catalog.h"
#include "core/codes.h"
#include "export/ffmpeg.h"
#include "registry/common.h"
#include "visuals/component.h"

namespace ae {
namespace {

Json described_property(const catalog::Property& property) {
    using enum catalog::ValueType;
    const auto type = [&] {
        switch (property.type) {
            case number: return "number";
            case angle: return "angle";
            case vec2: return "vec2";
            case color: return "color";
            case string: return "string";
            case boolean: return "boolean";
            case points: return "points";
            case choice: return "enum";
            case colors: break;  // Only a parameter of an effect.
        }
        throw std::logic_error("no property has this type");
    }();
    Json out = {{"path", property.path}, {"type", type}, {"animatable", true}, {"after_clip", "hold"}, {"description", property.description}};
    if (!property.fallback.is_null()) out["default"] = property.fallback;
    if (property.minimum) out["minimum"] = *property.minimum;
    if (property.maximum) out["maximum"] = *property.maximum;
    if (!property.choices.empty()) out["allowed_values"] = property.choices;
    if (!property.unit.empty()) out["unit"] = property.unit;
    return out;
}

Json described_properties(const std::vector<catalog::Property>& all) {
    Json out = Json::array();
    for (const catalog::Property& property : all) out.push_back(described_property(property));
    return out;
}

// A clip for timeline.json. `id` says what it does, so that several examples fit in one timeline.
Json example_clip(const std::string& target, const std::string& action, const Json& params, int duration_ms) {
    Json out = {{"id", target + "_" + action}, {"type", "action"}, {"target", target}, {"action", action}, {"start_ms", 0}, {"duration_ms", duration_ms}};
    if (!params.empty()) out["params"] = params;
    return out;
}

Json described_action(const catalog::Action& action, const std::string& target) {
    Json channels = Json::array();
    for (const auto* list : {&action.channels, &action.spare_channels})
        for (const std::string& channel : *list) channels.push_back(channel);
    Json params = catalog::schema_of(action.params);
    // One of the two says where to go.
    if (action.id.ends_with("_to") && params["properties"].contains("mark")) params["oneOf"] = {{{"required", {"mark"}}}, {{"required", {"position"}}}};
    return {{"name", action.id},
            {"applies_to", Json::array({target})},
            {"channels", std::move(channels)},
            {"params_schema", std::move(params)},
            {"events", action.events},
            {"description", action.description},
            {"example", example_clip(target, action.id, action.example, action.id == "express" || action.id == "set_mood" ? 250 : action.id == "run_to" ? 400 : 1000)}};
}

Json actions_of(const std::vector<catalog::Action>& actions, const std::string& target) {
    Json out = Json::array();
    for (const catalog::Action& action : actions) out.push_back(described_action(action, target));
    return out;
}

Json described_character(const catalog::Character& character, const Library& library) {
    const Rig& rig = *library.rigs().at(character.id);
    Json out = {{"id", character.id}, {"actions", Json::array()}, {"expressions", character.expressions}, {"moods", Json::array()}, {"anchors", Json::array()}, {"parts", Json::array()}, {"channels", Json::array()},
                {"properties", described_properties(catalog::properties("character", character.id))}};
    std::set<std::string> channels;
    for (const catalog::Action& action : character.actions) {
        out["actions"].push_back(action.id);
        for (const auto* list : {&action.channels, &action.spare_channels}) channels.insert(list->begin(), list->end());
    }
    // These two stand for the limb that a parameter names.
    if (channels.erase("arm") > 0) channels.insert({"arm_left", "arm_right"});
    if (channels.erase("tentacle") > 0)
        for (int i = 1; i <= 8; ++i) channels.insert("tentacle_" + std::to_string(i));
    out["channels"] = channels;
    for (const auto& [name, unused] : rig.moods) out["moods"].push_back(name);
    for (const auto& [name, unused] : rig.anchors) out["anchors"].push_back(name);
    for (const RigPart& part : rig.parts) out["parts"].push_back(part.id);
    const Json& wardrobe = library.wardrobes().at(character.id);
    Json slots = Json::array();
    Json example = Json::object();
    for (const Json& slot : wardrobe["slots"]) {
        Json items = Json::array();
        for (const Json& item : slot["items"]) items.push_back({{"id", item["id"]}, {"title", item["title"]}});
        const Json& last = items.back()["id"];
        if (slot["id"] == "arms") example["arms"] = {{"tentacle_1", last}, {"tentacle_6", items.front()["id"]}};
        else example[slot["id"].get<std::string>()] = last;
        slots.push_back({{"id", slot["id"]}, {"title", slot["title"]}, {"items", std::move(items)}});
    }
    out["wardrobe"] = {{"slots", std::move(slots)}, {"default", wardrobe["default"]}, {"example", std::move(example)}};
    return out;
}

Json described_component(const ComponentType& type) {
    Json out = {{"id", type.id},
                {"props_schema", type.props},
                {"parts", type.parts},
                {"anchors", Json::array()},
                {"properties", described_properties(catalog::properties("component", ""))},
                {"actions", Json::array()},
                {"events", Json::array()},
                {"description", type.description},
                {"example", {{"id", "it"}, {"type", "component"}, {"component", type.id}, {"stages", Json::array({"concept"})}, {"transform", {{"position", {960, 540}}}}, {"props", type.example}}}};
    std::set<std::string> events;
    for (const ComponentActionType& action : type.actions) {
        events.insert(action.events.begin(), action.events.end());
        out["actions"].push_back({{"name", action.id},
                                  {"applies_to", Json::array({type.id})},
                                  {"channels", Json::array()},
                                  {"params_schema", action.params},
                                  {"events", action.events},
                                  {"description", action.description},
                                  {"example", example_clip("it", action.id, action.example, 600)}});
    }
    out["events"] = events;
    return out;
}

Json object_types() {
    const Json on_stage = {{"stages", Json::array({"concept"})}, {"transform", {{"position", {960, 540}}}}};
    const auto example = [&](const char* type, Json more) {
        Json out = {{"id", std::string("my_") + type}, {"type", type}};
        out.update(on_stage);
        out.update(more);
        return out;
    };
    const auto entry = [&](const char* type, const char* description, Json more) {
        return Json{{"type", type}, {"description", description}, {"properties", described_properties(catalog::properties(type, ""))}, {"example", example(type, std::move(more))}};
    };
    Json out = {
        entry("sprite", "A picture from the asset library. The project must pin the asset under \"assets\".", {{"asset", "prop.memory_chip"}}),
        entry("shape", "A rect, ellipse, line, polyline or SVG path. Which properties it has depends on the kind.", {{"shape", "rect"}, {"size", {320, 180}}, {"corner_radius", 24}, {"fill", "#1A222D"}, {"stroke", "#5CC8FF"}}),
        entry("text", "Words in one of the text styles.", {{"text", "Hello"}, {"style", "title"}}),
        entry("group", "Draws nothing itself. Objects with it as \"parent\" move, turn and fade with it.", Json::object()),
        entry("character", "Balthazar or the octopus. See \"characters\" for more properties, and \"actions\" for what they can do.", {{"character", "octopus"}, {"mood", "purple"}}),
        entry("component", "A technical visual, such as code, a diagram or memory. See \"components\".", {{"component", "diagram.box"}, {"props", {{"label", "Server"}}}})};
    out.push_back({{"type", "camera"}, {"description", "Not an object of the project: every project has it, as the target \"camera\"."}, {"properties", described_properties(catalog::properties("camera", ""))}});
    return out;
}

Json named(const std::vector<catalog::Named>& all) {
    Json out = Json::array();
    for (const catalog::Named& each : all) out.push_back({{"id", each.id}, {"description", each.description}});
    return out;
}

Json described_operation(const Operation& operation) {
    Json out = {{"name", operation.name}, {"cli", operation.cli()}, {"access", access_name(operation.access)}, {"params_schema", operation.params_schema()}, {"result_schema", operation.result}, {"description", operation.description}, {"example", operation.example}};
    if (!operation.mcp_tool.empty()) out["mcp_tool"] = operation.mcp_tool;
    return out;
}

Json described_environment(const Json& environment) {
    Json out = {{"id", environment["id"]}, {"marks", Json::array()}, {"slots", Json::array()}, {"layers", Json::array()}, {"presets", Json::array()}};
    for (const Json& mark : environment["marks"]) out["marks"].push_back(mark["id"]);
    for (const Json& layer : environment["layers"]) out["layers"].push_back(layer["id"]);
    for (const Json& framing : environment["framings"]) out["presets"].push_back(framing["preset"]);
    for (const Json& object : environment["objects"])
        if (object.contains("screen")) out["slots"].push_back(object["id"].get<std::string>() + "#screen");
    return out;
}

Json manifest(const Library& library) {
    Json out = {{"schema_version", "1.0"},
                {"kind", "capabilities"},
                {"engine", {{"version", engine_version()}, {"build_id", build_id()}, {"renderer", "The graphics card through Direct3D 12 or Vulkan, otherwise " + blend2d_name() + " on the CPU"}, {"api_version", kApiVersion}}},
                {"schema_versions", Json::object()},
                {"operations", Json::array()},
                {"object_types", object_types()},
                {"characters", Json::array()},
                {"actions", actions_of(catalog::camera_actions(), "camera")},
                {"components", Json::array()},
                {"environments", Json::array()},
                {"easings", named(catalog::easings())},
                {"interpolations", named(catalog::interpolations())},
                {"transitions", named(catalog::transitions())},
                {"effects", Json::array()},
                {"text_styles", Json::array()},
                {"code_languages", find_component_type("code.window")->props["properties"]["language"]["enum"]},
                {"audio",
                 {{"decode_formats", {"wav", "ogg"}},
                  {"tracks", {"dialogue", "sfx", "music"}},
                  {"features", {"Music is turned down while anyone speaks (audio_mix.duck_db)", "The mix is brought to audio_mix.loudness_lufs, with a limiter at audio_mix.true_peak_db", "Action events play sounds (audio_mix.event_sounds)", "Subtitles are made from the word times"}}}},
                {"export_profiles", Json::array()},
                {"error_codes", Json::array()},
                {"assets", {{"manifest_revision", library.asset_revision()}, {"counts", Json::object()}}}};
    for (const auto& [kind, unused] : library.schemas().all())
        if (kind != "common") out["schema_versions"][kind] = {{"current", "1.0"}, {"readable", Json::array({"1.0"})}};
    for (const Operation& operation : operations()) out["operations"].push_back(described_operation(operation));
    for (const catalog::Character& character : catalog::characters()) {
        out["characters"].push_back(described_character(character, library));
        for (Json& action : actions_of(character.actions, character.id)) {
            // What two characters do in the same way is listed once.
            const auto same = std::find_if(out["actions"].begin(), out["actions"].end(), [&](const Json& other) { return other["name"] == action["name"] && other["params_schema"] == action["params_schema"] && other["channels"] == action["channels"]; });
            if (same == out["actions"].end()) out["actions"].push_back(std::move(action));
            else (*same)["applies_to"].push_back(character.id);
        }
    }
    for (const ComponentType& type : component_types()) out["components"].push_back(described_component(type));
    for (const auto& [id, environment] : library.environments()) out["environments"].push_back(described_environment(environment));
    for (const catalog::Effect& effect : catalog::effects()) {
        Json example = {{"id", "my_" + effect.id}, {"type", "effect"}, {"effect", effect.id}, {"start_ms", 0}, {"duration_ms", 1000}, {"params", effect.example}};
        if (effect.needs_target) example["target"] = "octopus";
        out["effects"].push_back({{"id", effect.id}, {"needs_target", effect.needs_target}, {"params_schema", catalog::schema_of(effect.params)}, {"description", effect.description}, {"example", std::move(example)}});
    }
    for (const auto& [id, style] : library.theme()["text_styles"].items())
        out["text_styles"].push_back({{"id", id}, {"description", "Font " + style["font"].get<std::string>() + ", size " + style["size"].dump() + ", colour " + library.theme()["colors"][style["color"].get<std::string>()].get<std::string>()}});
    for (const auto& [id, description] : {std::pair("draft", "A third of the size, for a quick look at the timing."), std::pair("preview", "Half the size, for checking before the final video."), std::pair("final", "The finished video. H.264 High, AAC sound.")}) {
        const PictureFormat format = format_of(*find_profile(id), 1920.0, 1080.0, {30, 1});
        out["export_profiles"].push_back({{"id", id}, {"width", format.width}, {"height", format.height}, {"description", std::string(description) + " Width and height change places for a vertical project."}});
    }
    for (const Code& code : codes()) out["error_codes"].push_back({{"code", code.code}, {"severity", code.code[0] == 'E' ? "error" : "warning"}, {"description", code.description}, {"suggestion", code.suggestion}});
    for (const auto& [id, versions] : library.assets()) {
        Json& count = out["assets"]["counts"][versions.rbegin()->second.entry["type"].get<std::string>()];
        count = count.is_null() ? 1 : count.get<int>() + 1;
    }
    return out;
}

// The name of one item of a section, whatever its field is called.
std::string name_of(const Json& item) {
    if (item.is_string()) return item.get<std::string>();
    for (const char* field : {"id", "name", "type", "code"})
        if (item.contains(field)) return item[field].get<std::string>();
    return "";
}

Json listed_asset(const std::string& id, const std::map<int, AssetVersion>& versions) {
    const Json& entry = versions.rbegin()->second.entry;
    Json out = {{"id", id}, {"version", versions.rbegin()->first}, {"type", entry["type"]}, {"status", entry["status"]}};
    for (const char* field : {"duration_ms", "tags", "width", "height", "scale", "frames"})
        if (entry.contains(field)) out[field] = entry[field];
    return out;
}

}  // namespace

Outcome run_info(const Session& session, const Json&) {
    Outcome out;
    const auto library = open_library(session, out);
    if (!library) return out;
    out.data["engine"] = {{"version", engine_version()}, {"build_id", build_id()}, {"renderer", describe_backend()}, {"api_version", kApiVersion}};
    out.data["home"] = path_to_utf8(library->home());
    out.data["assets_folder"] = path_to_utf8(library->assets_folder());
    if (session.workspace) out.data["workspace"] = path_to_utf8(real_path(*session.workspace));
    out.data["allowed"] = Json::array();
    for (const Access access : session.allowed) out.data["allowed"].push_back(access_name(access));
    out.data["environments"] = Json::array();
    for (const auto& [id, unused] : library->environments()) out.data["environments"].push_back(id);
    out.data["project_templates"] = project_templates(session);
    out.data["schemas"] = Json::array();
    for (const auto& [kind, unused] : library->schemas().all()) out.data["schemas"].push_back(kind);
    out.data["asset_count"] = library->assets().size();
    out.data["capability_sections"] = Json::object();
    const Json all = manifest(*library);  // Must live as long as the loop.
    for (const auto& [section, value] : all.items())
        if (value.is_array()) out.data["capability_sections"][section] = value.size();
    out.data["operations"] = Json::array();
    for (const Operation& operation : operations())
        out.data["operations"].push_back({{"name", operation.name}, {"cli", operation.cli()}, {"access", access_name(operation.access)}, {"description", operation.description}});
    return out;
}

Outcome run_capabilities(const Session& session, const Json& params) {
    Outcome out;
    const auto library = open_library(session, out);
    if (!library) return out;
    Json all = manifest(*library);
    const std::string section = params.value("section", "");
    const std::string id = params.value("id", "");
    if (section.empty()) {
        if (!id.empty()) return fail(out, Exit::bad_usage, "E_PARAMS", "\"id\" picks one item of a section, so \"section\" is needed too.");
        out.data = std::move(all);
        return out;
    }
    if (!all.contains(section)) {
        std::vector<std::string> known;
        for (const auto& [name, unused] : all.items()) known.push_back(name);
        return fail_unknown(out, "section", section, known);
    }
    Json value = std::move(all[section]);
    if (!id.empty()) {
        if (!value.is_array()) return fail(out, Exit::bad_usage, "E_PARAMS", "\"" + section + "\" is not a list, so \"id\" cannot pick from it.");
        std::vector<std::string> known;
        Json picked = Json::array();
        for (Json& item : value) {
            known.push_back(name_of(item));
            if (known.back() == id) picked.push_back(std::move(item));
        }
        if (picked.empty()) return fail_unknown(out, "item of \"" + section + "\"", id, known);
        value = std::move(picked);
    }
    out.data[section] = std::move(value);
    return out;
}

Outcome run_schema_export(const Session& session, const Json& params) {
    Outcome out;
    const auto library = open_library(session, out);
    if (!library) return out;
    const auto& all = library->schemas().all();
    const auto kind = params["kind"].get<std::string>();
    const auto found = all.find(kind);
    if (found == all.end()) {
        std::vector<std::string> known;
        for (const auto& [name, unused] : all) known.push_back(name);
        return fail_unknown(out, "schema", kind, known);
    }
    out.data = {{"kind", kind}, {"schema", found->second}};
    // Everything the schema refers to, so that the answer is complete by itself.
    if (kind != "common" && found->second.dump().find("common.schema.json") != std::string::npos) out.data["common"] = all.at("common");
    return out;
}

Outcome run_scene_list(const Session& session, const Json& params) {
    Outcome out;
    const auto library = open_library(session, out);
    if (!library) return out;
    const std::string wanted = params.value("id", "");
    if (!wanted.empty() && !library->environments().contains(wanted)) {
        std::vector<std::string> known;
        for (const auto& [id, unused] : library->environments()) known.push_back(id);
        return fail_unknown(out, "environment", wanted, known);
    }
    out.data["environments"] = Json::array();
    for (const auto& [id, environment] : library->environments()) {
        if (!wanted.empty() && id != wanted) continue;
        Json item = {{"id", id}, {"title", environment["title"]}, {"layers", Json::array()}, {"layouts", Json::object()}};
        for (const Json& layer : environment["layers"]) item["layers"].push_back(layer["id"]);
        for (const bool portrait : {false, true}) {
            const auto found = library->environments(portrait).find(id);
            if (found == library->environments(portrait).end()) continue;
            Json layout = {{"canvas", portrait ? Json{1080, 1920} : Json{1920, 1080}}, {"marks", Json::object()}, {"camera_presets", found->second["framings"]}, {"objects", Json::array()}};
            for (const Json& mark : found->second["marks"]) layout["marks"][mark["id"].get<std::string>()] = mark["position"];
            for (const Json& object : found->second["objects"]) {
                const Json& box = object["box"];
                Json each = {{"id", object["id"]}, {"layer", object["layer"]}, {"box", {box["x"], box["y"], box["width"], box["height"]}}};
                if (object.contains("screen")) {
                    each["slot"] = object["id"].get<std::string>() + "#screen";
                    each["slot_size"] = {object["screen"]["virtual_width"], object["screen"]["virtual_height"]};
                }
                layout["objects"].push_back(std::move(each));
            }
            item["layouts"][portrait ? "portrait" : "landscape"] = std::move(layout);
        }
        out.data["environments"].push_back(std::move(item));
    }
    return out;
}

Outcome run_character_actions(const Session& session, const Json& params) {
    Outcome out;
    const auto library = open_library(session, out);
    if (!library) return out;
    const auto id = params["character"].get<std::string>();
    const catalog::Character* character = catalog::find_character(id);
    if (!character) {
        std::vector<std::string> known;
        for (const catalog::Character& each : catalog::characters()) known.push_back(each.id);
        return fail_unknown(out, "character", id, known);
    }
    out.data = described_character(*character, *library);
    out.data["actions"] = actions_of(character->actions, id);
    return out;
}

Outcome run_assets_list(const Session& session, const Json& params) {
    Outcome out;
    const auto library = open_library(session, out);
    if (!library) return out;
    const std::string type = params.value("type", "");
    out.data["assets"] = Json::array();
    for (const auto& [id, versions] : library->assets())
        if (type.empty() || versions.rbegin()->second.entry["type"] == type) out.data["assets"].push_back(listed_asset(id, versions));
    return out;
}

Outcome run_assets_inspect(const Session& session, const Json& params) {
    Outcome out;
    const auto library = open_library(session, out);
    if (!library) return out;
    const auto id = params["asset"].get<std::string>();
    const auto found = library->assets().find(id);
    if (found == library->assets().end()) {
        std::vector<std::string> known;
        for (const auto& [name, unused] : library->assets()) known.push_back(name);
        return fail_unknown(out, "asset", id, known);
    }
    const auto& [version, latest] = *found->second.rbegin();
    out.data = {{"id", id}, {"pin", {{"id", id}, {"version", version}}}, {"file", path_to_utf8(latest.file)}, {"versions", Json::array()}};
    for (const auto& [unused, each] : found->second) out.data["versions"].push_back(each.entry);
    return out;
}

}  // namespace ae
