#include "compile/project.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <set>
#include <tuple>

#include "compile/catalog.h"
#include "compile/svg_path.h"
#include "core/hash.h"

namespace ae {
namespace {

constexpr int kMaxParentDepth = 32;

struct WavInfo {
    double duration_ms = 0.0;
    std::span<const std::byte> samples;
};

std::optional<WavInfo> read_wav(std::span<const std::byte> bytes) {
    const auto u32 = [&](std::size_t at) {
        std::uint32_t out = 0;
        for (std::size_t i = 0; i < 4; ++i) out |= std::to_integer<std::uint32_t>(bytes[at + i]) << (8 * i);
        return out;
    };
    const auto tag = [&](std::size_t at, const char* name) { return std::memcmp(bytes.data() + at, name, 4) == 0; };
    if (bytes.size() < 12 || !tag(0, "RIFF") || !tag(8, "WAVE")) return std::nullopt;
    std::uint32_t bytes_per_second = 0;
    for (std::size_t at = 12; at + 8 <= bytes.size();) {
        const std::size_t size = u32(at + 4);
        const std::size_t body = at + 8;
        if (tag(at, "fmt ") && size >= 16 && body + 16 <= bytes.size()) bytes_per_second = u32(body + 8);
        if (tag(at, "data")) {
            if (bytes_per_second == 0 || size > bytes.size() - body) return std::nullopt;
            return WavInfo{static_cast<double>(size) * 1000.0 / bytes_per_second, bytes.subspan(body, size)};
        }
        if (size > bytes.size() - body) return std::nullopt;
        at = body + size + (size & 1);
    }
    return std::nullopt;
}

// A shot, clip or audio item, wherever it is in the timeline.
struct Item {
    const Json* value;
    std::string pointer;
    std::int64_t length_ms;
};

std::int64_t whole(const Json& value) { return static_cast<std::int64_t>(value.get<double>()); }

class MeaningChecker {
public:
    MeaningChecker(const ProjectFiles& files, const Library& library, Diagnostics& diagnostics)
        : files_(files), library_(library), diagnostics_(diagnostics), project_(files.project.value()), timeline_(files.timeline.value()) {}

    void run(ValidProject& out) {
        check_stages();
        check_assets();
        check_objects();
        check_presets();
        read_alignments();
        collect_items();
        resolve_times();
        // Every later check needs all times. Reporting guesses on top of a broken reference would mislead.
        if (start_.size() == items_.size()) {
            check_coverage();
            check_clips();
            check_audio();
        }
        out.start_ms = std::move(start_);
        for (const auto& [id, item] : items_) out.length_ms.emplace(id, item.length_ms);
        out.clips = std::move(primitives_);
        out.events = std::move(events_);
    }

private:
    Diagnostic in_project(std::string pointer, std::string code, std::string message) const {
        return files_.project.at(std::move(pointer), std::move(code), std::move(message));
    }
    Diagnostic in_timeline(std::string pointer, std::string code, std::string message) const {
        return files_.timeline.at(std::move(pointer), std::move(code), std::move(message));
    }
    void add(Diagnostic diagnostic) { diagnostics_.add(std::move(diagnostic)); }
    void add_unknown(Diagnostic diagnostic, const std::string& wanted, const std::vector<std::string>& known) {
        suggest(diagnostic, wanted, known);
        diagnostics_.add(std::move(diagnostic));
    }
    template <typename Map>
    static std::vector<std::string> keys(const Map& map) {
        std::vector<std::string> out;
        for (const auto& [key, unused] : map) out.push_back(key);
        return out;
    }
    static std::vector<std::string> ids(const Json& list, const char* field = "id") {
        std::vector<std::string> out;
        for (const Json& item : list) out.push_back(item[field].get<std::string>());
        return out;
    }

    // ---- Names ----

    void check_stages() {
        const Json& stages = project_["stages"];
        for (std::size_t i = 0; i < stages.size(); ++i) {
            const std::string at = "/stages/" + std::to_string(i);
            const auto id = stages[i]["id"].get<std::string>();
            const auto name = stages[i]["environment"].get<std::string>();
            const auto environment = library_.environments().find(name);
            if (environment == library_.environments().end()) {
                add_unknown(in_project(at + "/environment", "E_REF_UNKNOWN", "There is no environment called \"" + name + "\"."), name,
                            keys(library_.environments()));
                stages_.emplace(id, nullptr);
                continue;
            }
            if (!stages_.emplace(id, &environment->second).second)
                add(in_project(at + "/id", "E_ID_DUPLICATE", "Another stage is already called \"" + id + "\"."));
            if (stages[i].contains("variant")) {
                const Json& variants = environment->second["variants"];
                if (std::find(variants.begin(), variants.end(), stages[i]["variant"]) == variants.end()) {
                    Diagnostic problem = in_project(at + "/variant", "E_REF_UNKNOWN", "The environment has no such variant.");
                    problem.allowed_values = variants;
                    add(std::move(problem));
                }
            }
            for (const Json& object : environment->second["objects"]) environment_objects_.emplace(object["id"].get<std::string>(), &object);
        }
        if (timeline_["project_id"] != project_["id"])
            add(in_timeline("/project_id", "E_REF_UNKNOWN", "The project's ID is " + project_["id"].dump() + ". This timeline belongs to another project."));
    }

    void check_objects() {
        const Json& objects = project_["objects"];
        for (std::size_t i = 0; i < objects.size(); ++i) {
            const auto id = objects[i]["id"].get<std::string>();
            const std::string at = "/objects/" + std::to_string(i) + "/id";
            if (id == "camera")
                add(in_project(at, "E_ID_DUPLICATE", "\"camera\" is reserved for the camera."));
            else if (environment_objects_.contains(id))
                add(in_project(at, "E_ID_DUPLICATE", "The environment already has an object called \"" + id + "\"."));
            else if (!objects_.emplace(id, i).second)
                add(in_project(at, "E_ID_DUPLICATE", "Another object is already called \"" + id + "\"."));
        }
        for (std::size_t i = 0; i < objects.size(); ++i) check_object(objects[i], "/objects/" + std::to_string(i));
        for (std::size_t i = 0; i < objects.size(); ++i) check_parent_chain(i);
    }

    std::vector<std::string> known_targets() const {
        std::vector<std::string> out = keys(objects_);
        for (const std::string& id : keys(environment_objects_)) out.push_back(id);
        out.emplace_back("camera");
        return out;
    }

    void check_object(const Json& object, const std::string& at) {
        const auto type = object["type"].get<std::string>();
        if (object.contains("parent")) check_parent(object, at + "/parent");
        if (object.contains("stages")) check_placement(object, at);
        if (object.contains("transform")) check_values(object["transform"], type, at + "/transform");
        check_values(object, type, at);

        if (type == "sprite") check_sprite(object, at);
        if (type == "text" && !library_.theme()["text_styles"].contains(object["style"].get<std::string>()))
            add_unknown(in_project(at + "/style", "E_REF_UNKNOWN", "The theme has no text style called " + object["style"].dump() + "."),
                        object["style"].get<std::string>(), field_names(library_.theme()["text_styles"]));
        if (type == "shape" && object.contains("path")) {
            std::string problem;
            if (!parse_svg_path(object["path"].get<std::string>(), problem)) add(in_project(at + "/path", "E_VALUE_TYPE", problem + "."));
        }
        if (type == "component" && !catalog::find_component(object["component"].get<std::string>())) {
            const auto name = object["component"].get<std::string>();
            add_unknown(in_project(at + "/component", "E_COMPONENT_UNKNOWN", "There is no component called \"" + name + "\"."), name,
                        ids_of(catalog::components()));
        }
        if (type == "character") check_character(object, at);
    }

    template <typename Entry>
    static std::vector<std::string> ids_of(const std::vector<Entry>& entries) {
        std::vector<std::string> out;
        for (const Entry& entry : entries) out.push_back(entry.id);
        return out;
    }
    static std::vector<std::string> field_names(const Json& object) {
        std::vector<std::string> out;
        for (const auto& [name, unused] : object.items()) out.push_back(name);
        return out;
    }

    void check_character(const Json& object, const std::string& at) {
        const auto name = object["character"].get<std::string>();
        const catalog::Character* character = catalog::find_character(name);
        if (!character) {
            add_unknown(in_project(at + "/character", "E_REF_UNKNOWN", "There is no character called \"" + name + "\"."), name,
                        ids_of(catalog::characters()));
            return;
        }
        if (object.contains("expression")) {
            const auto expression = object["expression"].get<std::string>();
            if (std::find(character->expressions.begin(), character->expressions.end(), expression) == character->expressions.end())
                add_unknown(in_project(at + "/expression", "E_REF_UNKNOWN", name + " has no expression called \"" + expression + "\"."), expression,
                            character->expressions);
        }
        if (object.contains("mood") && name != "octopus")
            add(in_project(at + "/mood", "E_PROPERTY_UNKNOWN", "Only the octopus has a mood."));
    }

    // Checks the plain values of an object or its transform that share a name with a property. The schema
    // already covers their types; what is left is numbers too large for the renderer.
    void check_values(const Json& holder, const std::string& type, const std::string& at) {
        for (const catalog::Property& property : catalog::properties(type, "")) {
            if (!holder.contains(property.path) || property.type == catalog::ValueType::choice) continue;
            bool out_of_range = false;
            const std::string problem = catalog::value_problem(property, holder[property.path], out_of_range);
            if (!problem.empty()) add(in_project(at + "/" + property.path, out_of_range ? "E_VALUE_RANGE" : "E_VALUE_TYPE", problem));
        }
    }

    void check_parent(const Json& object, const std::string& at) {
        const auto [name, part] = split_ref(object["parent"].get<std::string>());
        if (const auto environment = environment_objects_.find(name); environment != environment_objects_.end()) {
            if (part != "screen" || !environment->second->contains("screen"))
                add(in_project(at, "E_REF_UNKNOWN",
                               environment->second->contains("screen")
                                   ? "To put something on \"" + name + "\", use the parent \"" + name + "#screen\"."
                                   : "\"" + name + "\" belongs to the environment and has no screen, so it cannot be a parent."));
            return;
        }
        const auto found = objects_.find(name);
        if (found == objects_.end()) {
            add_unknown(in_project(at, "E_REF_UNKNOWN", "No object is called \"" + name + "\"."), name, keys(objects_));
        } else if (!part.empty()) {
            const auto type = project_["objects"][found->second]["type"].get<std::string>();
            if (type != "character" && type != "component")
                add(in_project(at, "E_REF_UNKNOWN", "\"" + name + "\" is a " + type + " and has no parts."));
        }
    }

    void check_placement(const Json& object, const std::string& at) {
        const auto id = object["id"].get<std::string>();
        for (std::size_t i = 0; i < object["stages"].size(); ++i) {
            const auto stage = object["stages"][i].get<std::string>();
            const auto found = stages_.find(stage);
            if (found == stages_.end()) {
                add_unknown(in_project(at + "/stages/" + std::to_string(i), "E_REF_UNKNOWN", "There is no stage called \"" + stage + "\"."), stage, keys(stages_));
                continue;
            }
            if (!found->second) continue;
            const std::vector<std::string> layers = ids((*found->second)["layers"]);
            const std::string layer = default_layer(object);
            if (std::find(layers.begin(), layers.end(), layer) == layers.end())
                add_unknown(in_project(at + "/layer", "E_REF_UNKNOWN", "Stage \"" + stage + "\" has no layer called \"" + layer + "\"."), layer, layers);
            if (object.contains("transform") && object["transform"].contains("mark")) {
                const auto mark = object["transform"]["mark"].get<std::string>();
                const std::vector<std::string> marks = ids((*found->second)["marks"]);
                if (std::find(marks.begin(), marks.end(), mark) == marks.end())
                    add_unknown(in_project(at + "/transform/mark", "E_REF_UNKNOWN", "Stage \"" + stage + "\" has no mark called \"" + mark + "\"."), mark, marks);
            }
        }
    }

    void check_parent_chain(std::size_t index) {
        const Json& objects = project_["objects"];
        const std::string at = "/objects/" + std::to_string(index) + "/parent";
        if (objects[index].contains("transform") && objects[index]["transform"].contains("mark") && objects[index].contains("parent"))
            add(in_project("/objects/" + std::to_string(index) + "/transform/mark", "E_REF_UNKNOWN",
                           "Marks are places in a stage. An object with a parent needs a \"position\" relative to that parent."));
        std::size_t current = index;
        for (int depth = 0; objects[current].contains("parent"); ++depth) {
            const auto found = objects_.find(split_ref(objects[current]["parent"].get<std::string>()).first);
            if (found == objects_.end()) return;
            current = found->second;
            if (current == index) return add(in_project(at, "E_PARENT_CYCLE", "This object is its own ancestor."));
            if (depth >= kMaxParentDepth) return add(in_project(at, "E_PARENT_CYCLE", "Parents are nested more than 32 deep."));
        }
    }

    // ---- Assets ----

    void check_assets() {
        const Json& pins = project_["assets"];
        for (std::size_t i = 0; i < pins.size(); ++i) {
            const std::string at = "/assets/" + std::to_string(i);
            const auto id = pins[i]["id"].get<std::string>();
            const auto found = library_.assets().find(id);
            if (found == library_.assets().end()) {
                add_unknown(in_project(at + "/id", "E_ASSET_UNKNOWN", "The asset library has no \"" + id + "\"."), id, keys(library_.assets()));
                continue;
            }
            const double wanted = pins[i]["version"].get<double>();
            const auto version = wanted <= 1'000'000 ? found->second.find(static_cast<int>(wanted)) : found->second.end();
            if (version == found->second.end()) {
                Diagnostic problem = in_project(at + "/version", "E_ASSET_UNKNOWN", "\"" + id + "\" has no version " + pins[i]["version"].dump() + ".");
                problem.allowed_values = Json::array();
                for (const auto& [number, unused] : found->second) problem.allowed_values.push_back(number);
                add(std::move(problem));
                continue;
            }
            if (!pinned_.emplace(id, &version->second).second) {
                add(in_project(at + "/id", "E_ID_DUPLICATE", "\"" + id + "\" is pinned twice."));
                continue;
            }
            if (version->second.entry["status"] == "deprecated")
                add(in_project(at, "W_ASSET_DEPRECATED", "This version of \"" + id + "\" is deprecated."));
            const auto path = version->second.entry["path"].get<std::string>();
            if (has_reserved_name(path) || !is_inside(library_.assets_folder(), version->second.file)) {
                add(in_project(at, "E_PATH_FORBIDDEN", "The file of \"" + id + "\" is outside the asset library."));
            } else if (const auto bytes = read_file(version->second.file); !bytes) {
                add(in_project(at, "E_ASSET_MISSING", "The file \"" + path + "\" of \"" + id + "\" is missing."));
            } else if (version->second.entry["sha256"].get<std::string>() != sha256_hex(*bytes)) {
                add(in_project(at, "E_ASSET_HASH", "The file \"" + path + "\" has changed since \"" + id + "\" was approved."));
            }
        }
        const Json& sounds = project_["audio_mix"]["event_sounds"];
        for (const auto& [event, id] : sounds.items())
            check_asset_use(files_.project, "/audio_mix/event_sounds/" + pointer_escape(event), id.get<std::string>(), {"audio_sfx"});
    }

    const AssetVersion* check_asset_use(const JsonDoc& doc, const std::string& at, const std::string& id, const std::set<std::string>& types) {
        const auto found = pinned_.find(id);
        if (found == pinned_.end()) {
            // Without this test, one wrong pin would be reported again at every use.
            const std::vector<std::string> pins = ids(project_["assets"]);
            if (std::find(pins.begin(), pins.end(), id) == pins.end())
                add_unknown(doc.at(at, "E_ASSET_UNKNOWN", "\"" + id + "\" is not in the project's \"assets\" list."), id, pins);
            return nullptr;
        }
        const auto type = found->second->entry["type"].get<std::string>();
        if (!types.contains(type)) {
            add(doc.at(at, "E_ASSET_FORMAT", "\"" + id + "\" is of type " + type + ", which cannot be used here."));
            return nullptr;
        }
        return found->second;
    }

    double frame_count_of(const Json& sprite) const {
        const auto asset = pinned_.find(sprite["asset"].get<std::string>());
        return asset != pinned_.end() && asset->second->entry.contains("frames") ? asset->second->entry["frames"]["count"].get<double>() : 1.0;
    }

    void check_sprite(const Json& object, const std::string& at) {
        const AssetVersion* asset = check_asset_use(files_.project, at + "/asset", object["asset"].get<std::string>(), {"sprite", "sprite_sheet", "background"});
        if (!asset || !object.contains("frame")) return;
        const double count = frame_count_of(object);
        if (object["frame"].get<double>() >= count)
            add(in_project(at + "/frame", "E_VALUE_RANGE", "The asset has " + Json(count).dump() + " frame(s), numbered from 0."));
    }

    void check_presets() {
        if (!project_.contains("animation_presets")) return;
        const Json& presets = project_["animation_presets"];
        for (std::size_t i = 0; i < presets.size(); ++i) {
            const std::string at = "/animation_presets/" + std::to_string(i);
            if (!presets_.emplace(presets[i]["id"].get<std::string>(), &presets[i]).second)
                add(in_project(at + "/id", "E_ID_DUPLICATE", "Another preset already has this ID."));
            const Json& clips = presets[i]["clips"];
            for (std::size_t j = 0; j < clips.size(); ++j) {
                const std::string clip = at + "/clips/" + std::to_string(j);
                if (clips[j]["offset_ms"].get<double>() + clips[j]["duration_ms"].get<double>() > presets[i]["duration_ms"].get<double>())
                    add(in_project(clip, "E_CLIP_OUT_OF_RANGE", "This clip ends after the preset does."));
                check_easing(files_.project, clips[j], clip);
            }
        }
    }

    // ---- Times ----

    void read_alignments() {
        const Json& lines = timeline_["audio"]["dialogue"];
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const std::string at = "/audio/dialogue/" + std::to_string(i) + "/alignment";
            const auto path = lines[i]["alignment"].get<std::string>();
            const auto bytes = read_project_file(path, at);
            if (!bytes) continue;
            if (auto doc = JsonDoc::parse(as_text(*bytes), path, diagnostics_); doc && library_.schemas().validate(*doc, "alignment", diagnostics_))
                alignments_.emplace(lines[i]["id"].get<std::string>(), std::move(*doc));
        }
    }

    std::optional<std::vector<std::byte>> read_project_file(const std::string& path, const std::string& at) {
        const fs::path full = files_.folder / path_from_utf8(path);
        if (has_reserved_name(path) || !is_inside(files_.folder, full)) {
            add(in_timeline(at, "E_PATH_FORBIDDEN", "\"" + path + "\" leads outside the project folder."));
            return std::nullopt;
        }
        auto bytes = read_file(full);
        if (!bytes) add(in_timeline(at, "E_ASSET_MISSING", "The file \"" + path + "\" does not exist."));
        return bytes;
    }

    void collect_items() {
        const auto collect = [&](const Json& list, const std::string& base) {
            for (std::size_t i = 0; i < list.size(); ++i) {
                const std::string at = base + std::to_string(i);
                std::int64_t length = 0;
                if (list[i].contains("keys")) length = whole(list[i]["keys"].back()["offset_ms"]);
                else if (list[i].contains("duration_ms")) length = whole(list[i]["duration_ms"]);
                else if (list[i].value("type", "") == "preset") length = preset_length(list[i]);
                const auto id = list[i]["id"].get<std::string>();
                if (!items_.emplace(id, Item{&list[i], at, length}).second)
                    add(in_timeline(at + "/id", "E_ID_DUPLICATE", "Another timeline item is already called \"" + id + "\"."));
            }
        };
        collect(timeline_["shots"], "/shots/");
        collect(timeline_["clips"], "/clips/");
        collect(timeline_["audio"]["dialogue"], "/audio/dialogue/");
        collect(timeline_["audio"]["sfx"], "/audio/sfx/");
        collect(timeline_["audio"]["music"], "/audio/music/");
    }

    std::int64_t preset_length(const Json& clip) const {
        const auto preset = presets_.find(clip["preset"].get<std::string>());
        if (preset == presets_.end()) return 0;
        const double scale = clip.contains("time_scale") ? clip["time_scale"].get<double>() : 1.0;
        return static_cast<std::int64_t>(std::min((*preset->second)["duration_ms"].get<double>(), 1.0e9) * scale);
    }

    // Each item depends on at most one other, so references form chains. Follow a chain to a known time,
    // then fill in the times on the way back.
    void resolve_times() {
        std::set<std::string> broken;
        for (const auto& [first, unused] : items_) {
            std::vector<std::string> chain;
            std::set<std::string> on_chain;
            std::string id = first;
            bool ok = true;
            while (!start_.contains(id)) {
                const Item& item = items_.at(id);
                if (item.value->contains("start_ms")) {
                    start_[id] = whole((*item.value)["start_ms"]);
                    break;
                }
                if (broken.contains(id)) {
                    ok = false;
                    break;
                }
                if (!on_chain.insert(id).second) {
                    add(in_timeline(item.pointer + "/start_ref", "E_TIME_REF_CYCLE", "\"" + id + "\" waits for itself through its start_ref."));
                    ok = false;
                    break;
                }
                chain.push_back(id);
                const auto next = (*item.value)["start_ref"]["ref"].get<std::string>();
                if (!items_.contains(next)) {
                    add_unknown(in_timeline(item.pointer + "/start_ref/ref", "E_REF_UNKNOWN", "No timeline item is called \"" + next + "\"."), next, keys(items_));
                    ok = false;
                    break;
                }
                id = next;
            }
            for (auto link = chain.rbegin(); link != chain.rend(); ++link)
                if (!ok || !(ok = resolve_one(*link))) broken.insert(*link);
        }
    }

    bool resolve_one(const std::string& id) {
        const Item& item = items_.at(id);
        const Json& ref = (*item.value)["start_ref"];
        const auto other = ref["ref"].get<std::string>();
        const bool from_start = ref["edge"] == "start";
        std::int64_t time = start_.at(other);
        if (ref.contains("word")) {
            const std::string at = item.pointer + "/start_ref/word";
            const auto alignment = alignments_.find(other);
            if (alignment == alignments_.end()) {
                // If the line exists, its unreadable alignment has already been reported.
                if (!items_.at(other).value->contains("alignment"))
                    add(in_timeline(at, "E_REF_UNKNOWN", "\"" + other + "\" is not a dialogue line, so it has no words."));
                return false;
            }
            const Json& words = alignment->second.value()["words"];
            if (ref["word"].get<double>() >= static_cast<double>(words.size())) {
                add(in_timeline(at, "E_REF_UNKNOWN",
                                "\"" + other + "\" has " + std::to_string(words.size()) + " words, numbered from 0. There is no word " + ref["word"].dump() + "."));
                return false;
            }
            time += whole(words[static_cast<std::size_t>(whole(ref["word"]))][from_start ? "start_ms" : "end_ms"]);
        } else if (!from_start) {
            time += items_.at(other).length_ms;
        }
        if (ref.contains("offset_ms")) time += whole(ref["offset_ms"]);
        start_[id] = time;
        return true;
    }

    std::int64_t total() const { return whole(timeline_["duration_ms"]); }

    void check_coverage() {
        const Json& limits = project_["export"];
        if (total() < whole(limits["min_duration_ms"]) || total() > whole(limits["max_duration_ms"]))
            add(in_timeline("/duration_ms", "E_DURATION_LIMIT",
                            "The video must last between " + limits["min_duration_ms"].dump() + " and " + limits["max_duration_ms"].dump() + " ms, as set in the project's \"export\"."));

        std::int64_t expected = 0;
        std::set<std::string> chunk_ids;
        const Json& chunks = timeline_["chunks"];
        for (std::size_t i = 0; i < chunks.size(); ++i) {
            const std::string at = "/chunks/" + std::to_string(i);
            if (!chunk_ids.insert(chunks[i]["id"].get<std::string>()).second) add(in_timeline(at + "/id", "E_ID_DUPLICATE", "Another chunk already has this ID."));
            if (whole(chunks[i]["start_ms"]) != expected)
                add(in_timeline(at + "/start_ms", "E_CHUNK_COVERAGE", "This chunk must start at " + std::to_string(expected) + ", where the previous one ends."));
            if (whole(chunks[i]["end_ms"]) <= whole(chunks[i]["start_ms"]))
                add(in_timeline(at + "/end_ms", "E_CHUNK_COVERAGE", "A chunk must end after it starts."));
            expected = whole(chunks[i]["end_ms"]);
        }
        if (expected != total())
            add(in_timeline("/chunks/" + std::to_string(chunks.size() - 1) + "/end_ms", "E_CHUNK_COVERAGE", "The last chunk must end at " + std::to_string(total()) + ", the end of the timeline."));

        std::int64_t previous = -1;
        const Json& shots = timeline_["shots"];
        for (std::size_t i = 0; i < shots.size(); ++i) {
            const std::string at = "/shots/" + std::to_string(i);
            const std::int64_t begin = start_.at(shots[i]["id"].get<std::string>());
            std::string problem;
            if (i == 0 && begin != 0) problem = "The first shot must start at 0.";
            else if (i > 0 && begin <= previous) problem = "This shot must start after the one before it, which starts at " + std::to_string(previous) + ".";
            else if (begin >= total()) problem = "This shot starts after the timeline ends.";
            if (!problem.empty()) {
                Diagnostic diagnostic = in_timeline(at + (shots[i].contains("start_ms") ? "/start_ms" : "/start_ref"), "E_SHOT_COVERAGE", problem);
                diagnostic.time_ms = begin;
                add(std::move(diagnostic));
            }
            previous = begin;
            check_shot(shots[i], at);
        }
    }

    void check_shot(const Json& shot, const std::string& at) {
        const auto name = shot["stage"].get<std::string>();
        const auto stage = stages_.find(name);
        if (stage == stages_.end()) {
            add_unknown(in_timeline(at + "/stage", "E_REF_UNKNOWN", "There is no stage called \"" + name + "\"."), name, keys(stages_));
        } else if (stage->second) {
            const std::vector<std::string> presets = ids((*stage->second)["framings"], "preset");
            const auto preset = shot["preset"].get<std::string>();
            const auto found = std::find(presets.begin(), presets.end(), preset);
            if (found == presets.end()) {
                Diagnostic problem = in_timeline(at + "/preset", "E_PRESET_STAGE_MISMATCH", "Stage \"" + name + "\" has no camera preset called \"" + preset + "\".");
                problem.allowed_values = presets;
                add(std::move(problem));
            } else if ((*stage->second)["framings"][static_cast<std::size_t>(found - presets.begin())].contains("subject_anchor") && !shot.contains("subject")) {
                add(in_timeline(at, "E_PARAMS", "The preset \"" + preset + "\" needs a \"subject\", such as \"balthazar\"."));
            }
        }
        if (shot.contains("subject")) check_target(shot["subject"].get<std::string>(), at + "/subject");
    }

    bool check_target(const std::string& ref, const std::string& at) {
        const std::string name = split_ref(ref).first;
        if (name == "camera" || objects_.contains(name) || environment_objects_.contains(name)) return true;
        add_unknown(in_timeline(at, "E_REF_UNKNOWN", "No object is called \"" + name + "\"."), name, known_targets());
        return false;
    }

    // ---- Clips ----

    struct Span {
        std::int64_t begin;
        std::int64_t end;
        std::string pointer;
        std::string id;
        std::string property;
    };

    void check_clips() {
        // Clips that write the same property, or a property and its .x or .y, must not overlap.
        // Presets count through their parts.
        std::map<std::pair<std::string, std::string>, std::vector<Span>> writers;
        const Json& clips = timeline_["clips"];
        for (std::size_t i = 0; i < clips.size(); ++i) {
            const Json& clip = clips[i];
            const std::string at = "/clips/" + std::to_string(i);
            const auto id = clip["id"].get<std::string>();
            const std::int64_t begin = start_.at(id);
            const std::int64_t end = begin + items_.at(id).length_ms;
            if (begin < 0 || end > total()) {
                Diagnostic problem = in_timeline(at, "E_CLIP_OUT_OF_RANGE",
                                                 "This clip runs from " + std::to_string(begin) + " to " + std::to_string(end) + " ms. The timeline runs from 0 to " + std::to_string(total()) + ".");
                problem.time_ms = begin;
                add(std::move(problem));
            }
            const auto type = clip["type"].get<std::string>();
            if (type == "effect") {
                check_effect(clip, at);
            }
            if (clip.contains("on_complete")) events_.push_back({clip["on_complete"].get<std::string>(), end, id});
            if (!clip.contains("target")) continue;
            const auto target = clip["target"].get<std::string>();
            if (!check_target(target, at + "/target")) continue;
            if (target == "camera") check_camera_clip(begin, end, at);
            if (type == "action") check_action(clip, at);
            const std::size_t first = primitives_.size();
            if (type == "preset") expand_preset(clip, begin, at);
            if (type == "tween" || type == "keyframes" || type == "set") {
                check_easing(files_.timeline, clip, at);
                if (const auto found = find_property(target, clip["property"].get<std::string>(), at + "/property")) check_clip_values(clip, *found, at);
                primitives_.push_back(primitive(clip, begin, end, at));
            }
            for (std::size_t j = first; j < primitives_.size(); ++j) {
                const PrimitiveClip& part = primitives_[j];
                const std::string& property = part.property;
                const std::string base = property.ends_with(".x") || property.ends_with(".y") ? property.substr(0, property.size() - 2) : property;
                writers[{target, base}].push_back({part.start_ms, part.end_ms, at, part.id, property});
            }
        }
        for (auto& [key, spans] : writers) check_overlaps(spans);
        // Clips that share an instant keep the order of the file, so the later one in it wins.
        std::stable_sort(primitives_.begin(), primitives_.end(), [](const PrimitiveClip& a, const PrimitiveClip& b) {
            return std::pair(a.start_ms, a.end_ms) < std::pair(b.start_ms, b.end_ms);
        });
        std::stable_sort(events_.begin(), events_.end(), [](const Event& a, const Event& b) { return std::tie(a.time_ms, a.clip_id) < std::tie(b.time_ms, b.clip_id); });
    }

    static PrimitiveClip primitive(const Json& clip, std::int64_t begin, std::int64_t end, const std::string& at) {
        PrimitiveClip out;
        out.id = out.clip_id = clip["id"].get<std::string>();
        out.pointer = at;
        out.target = clip["target"].get<std::string>();
        out.property = clip["property"].get<std::string>();
        out.start_ms = begin;
        out.end_ms = end;
        out.interpolation = clip.value("interpolation", "auto");
        if (clip["type"] == "set") {
            out.keys.push_back({begin, clip["value"]});
        } else if (clip["type"] == "tween") {
            out.kind = PrimitiveClip::Kind::tween;
            out.keys = tween_keys(clip, begin, end);
        } else {
            out.kind = PrimitiveClip::Kind::keyframes;
            for (const Json& key : clip["keys"]) out.keys.push_back({begin + whole(key["offset_ms"]), key["value"], key.contains("easing") ? key["easing"] : Json("linear")});
        }
        return out;
    }

    static std::vector<PrimitiveClip::Key> tween_keys(const Json& clip, std::int64_t begin, std::int64_t end) {
        PrimitiveClip::Key first{begin, std::nullopt, clip.contains("easing") ? clip["easing"] : Json("linear")};
        if (clip.contains("from")) first.value = clip["from"];
        return {first, {end, clip["to"]}};
    }

    void check_overlaps(std::vector<Span>& spans) {
        std::stable_sort(spans.begin(), spans.end(), [](const Span& a, const Span& b) { return std::pair(a.begin, a.end) < std::pair(b.begin, b.end); });
        for (std::size_t i = 0; i < spans.size(); ++i) {
            for (std::size_t j = i; j-- > 0;) {
                const Span& earlier = spans[j];
                const Span& later = spans[i];
                const bool same = earlier.property == later.property || earlier.property.size() != later.property.size();
                if (!same || later.begin >= earlier.end) continue;
                Diagnostic problem = in_timeline(later.pointer, "E_CLIP_OVERLAP",
                                                 "\"" + later.id + "\" starts at " + std::to_string(later.begin) + " ms, while \"" + earlier.id + "\" still controls \"" +
                                                     later.property + "\" until " + std::to_string(earlier.end) + " ms.");
                problem.time_ms = later.begin;
                add(std::move(problem));
                break;
            }
        }
    }

    void check_effect(const Json& clip, const std::string& at) {
        const auto name = clip["effect"].get<std::string>();
        const auto& all = catalog::effects();
        const auto effect = std::find_if(all.begin(), all.end(), [&](const catalog::Effect& each) { return each.id == name; });
        if (effect == all.end()) return add_unknown(in_timeline(at + "/effect", "E_REF_UNKNOWN", "There is no effect called \"" + name + "\"."), name, ids_of(all));
        if (effect->needs_target && (!clip.contains("target") || clip["target"] == "camera"))
            add(in_timeline(at, "E_PARAMS", "\"" + name + "\" needs an object as its \"target\"."));
        if (!clip.contains("params")) return;
        std::vector<std::string> names;
        for (const catalog::Property& param : effect->params) names.push_back(param.path);
        for (const auto& [key, value] : clip["params"].items()) {
            const std::string where = at + "/params/" + pointer_escape(key);
            const auto param = std::find_if(effect->params.begin(), effect->params.end(), [&](const catalog::Property& each) { return each.path == key; });
            bool out_of_range = false;
            if (param == effect->params.end()) add_unknown(in_timeline(where, "E_PARAMS", "\"" + name + "\" has no parameter called \"" + key + "\"."), key, names);
            else if (const std::string problem = catalog::value_problem(*param, value, out_of_range); !problem.empty()) add(in_timeline(where, "E_PARAMS", problem));
        }
    }

    void check_camera_clip(std::int64_t begin, std::int64_t end, const std::string& at) {
        for (const Json& shot : timeline_["shots"]) {
            const std::int64_t cut = start_.at(shot["id"].get<std::string>());
            if (begin < cut && cut < end) {
                Diagnostic problem = in_timeline(at, "E_CAMERA_CROSSES_SHOT", "This camera clip continues past the start of shot " + shot["id"].dump() + " at " + std::to_string(cut) + " ms.");
                problem.time_ms = cut;
                return add(std::move(problem));
            }
        }
    }

    // The object a target names, or null for the camera and for objects of the environment.
    const Json* object_of(const std::string& target) const {
        const auto found = objects_.find(split_ref(target).first);
        return found == objects_.end() ? nullptr : &project_["objects"][found->second];
    }

    void check_action(const Json& clip, const std::string& at) {
        const auto target = clip["target"].get<std::string>();
        const auto action = clip["action"].get<std::string>();
        const Json* object = object_of(target);
        const std::vector<std::string>* known = nullptr;
        if (target == "camera") {
            known = &catalog::camera_actions();
        } else if (object && (*object)["type"] == "character") {
            if (const auto* character = catalog::find_character((*object)["character"].get<std::string>())) known = &character->actions;
            else return;  // Reported with the object.
        } else if (object && (*object)["type"] == "component") {
            const auto* component = catalog::find_component((*object)["component"].get<std::string>());
            if (!component || component->actions.empty()) return;
            known = &component->actions;
        }
        if (!known)
            add(in_timeline(at + "/target", "E_ACTION_UNKNOWN", "Only characters, components and the camera have actions. Use a tween for \"" + target + "\"."));
        else if (std::find(known->begin(), known->end(), action) == known->end())
            add_unknown(in_timeline(at + "/action", "E_ACTION_UNKNOWN", "\"" + target + "\" has no action called \"" + action + "\"."), action, *known);
    }

    // Checks a preset against its target and turns it into one primitive clip per part.
    void expand_preset(const Json& clip, std::int64_t begin, const std::string& at) {
        const auto name = clip["preset"].get<std::string>();
        const auto preset = presets_.find(name);
        if (preset == presets_.end()) {
            add_unknown(in_timeline(at + "/preset", "E_REF_UNKNOWN", "The project has no animation preset called \"" + name + "\"."), name, keys(presets_));
            return;
        }
        const auto target = clip["target"].get<std::string>();
        const double scale = clip.contains("time_scale") ? clip["time_scale"].get<double>() : 1.0;
        const auto scaled = [&](double offset) { return begin + static_cast<std::int64_t>(offset * scale); };
        const Json& parts = (*preset->second)["clips"];
        for (std::size_t i = 0; i < parts.size(); ++i) {
            const Json& part = parts[i];
            PrimitiveClip out;
            out.clip_id = clip["id"].get<std::string>();
            out.id = out.clip_id + "/" + std::to_string(i);
            out.pointer = at;
            out.kind = PrimitiveClip::Kind::tween;
            out.target = target;
            out.property = part["property"].get<std::string>();
            out.start_ms = scaled(part["offset_ms"].get<double>());
            out.end_ms = scaled(part["offset_ms"].get<double>() + part["duration_ms"].get<double>());
            out.interpolation = part.value("interpolation", "auto");
            out.keys = tween_keys(part, out.start_ms, out.end_ms);
            if (const auto property = find_property(target, out.property, at + "/preset")) {
                check_value(*property, part["to"], at + "/preset");
                if (part.contains("from")) check_value(*property, part["from"], at + "/preset");
                check_interpolation(out.interpolation, *property, at + "/preset");
            }
            primitives_.push_back(std::move(out));
        }
    }

    // Nothing is returned, and nothing reported, for parts and components: their properties arrive with
    // rigs (Phase 3) and components (Phase 4).
    std::optional<catalog::Property> find_property(const std::string& target, const std::string& path, const std::string& at) {
        if (!split_ref(target).second.empty()) return std::nullopt;
        const Json* object = object_of(target);
        const std::vector<catalog::Property> all = object ? catalog::properties_of(*object) : catalog::properties(target == "camera" ? "camera" : "group", "");
        std::vector<std::string> names;
        for (catalog::Property property : all) {
            names.push_back(property.path);
            if (property.path != path) continue;
            if (path == "points") property.point_count = (*object)["points"].size();
            if (path == "frame") property.maximum = frame_count_of(*object) - 1.0;
            return property;
        }
        if (!object || (*object)["type"] != "component") add_unknown(in_timeline(at, "E_PROPERTY_UNKNOWN", "\"" + target + "\" has no property called \"" + path + "\"."), path, names);
        return std::nullopt;
    }

    void check_value(const catalog::Property& property, const Json& value, const std::string& at) {
        bool out_of_range = false;
        const std::string problem = catalog::value_problem(property, value, out_of_range);
        if (problem.empty()) return;
        Diagnostic diagnostic = in_timeline(at, out_of_range ? "E_VALUE_RANGE" : "E_VALUE_TYPE", problem);
        if (property.type == catalog::ValueType::choice && value.is_string()) suggest(diagnostic, value.get<std::string>(), property.choices);
        add(std::move(diagnostic));
    }

    void check_clip_values(const Json& clip, const catalog::Property& property, const std::string& at) {
        for (const char* field : {"from", "to", "value"})
            if (clip.contains(field)) check_value(property, clip[field], at + "/" + field);
        if (clip.contains("keys")) {
            const Json& points = clip["keys"];
            for (std::size_t i = 0; i < points.size(); ++i) {
                const std::string key = at + "/keys/" + std::to_string(i);
                check_value(property, points[i]["value"], key + "/value");
                if (i > 0 && points[i]["offset_ms"].get<double>() <= points[i - 1]["offset_ms"].get<double>())
                    add(in_timeline(key + "/offset_ms", "E_VALUE_RANGE", "Each key must come after the one before it."));
            }
        }
        check_interpolation(clip.value("interpolation", "auto"), property, at + "/interpolation");
    }

    void check_interpolation(const std::string& mix, const catalog::Property& property, const std::string& at) {
        const bool fits = mix == "auto" || mix == "discrete" || (mix == "oklab" && property.type == catalog::ValueType::color) ||
                          (mix == "shortest_angle" && property.type == catalog::ValueType::angle) ||
                          (mix == "linear" && property.type != catalog::ValueType::string && property.type != catalog::ValueType::choice &&
                           property.type != catalog::ValueType::boolean);
        if (!fits) add(in_timeline(at, "E_VALUE_TYPE", "\"" + mix + "\" does not work for \"" + property.path + "\". Use \"auto\"."));
    }

    void check_easing(const JsonDoc& doc, const Json& clip, const std::string& at) {
        const auto check = [&](const Json& holder, const std::string& where) {
            if (!holder.contains("easing") || !holder["easing"].is_object()) return;
            const Json& curve = holder["easing"]["cubic_bezier"];
            for (const std::size_t i : {std::size_t{0}, std::size_t{2}})
                if (curve[i].get<double>() < 0.0 || curve[i].get<double>() > 1.0)
                    add(doc.at(where + "/easing/cubic_bezier/" + std::to_string(i), "E_VALUE_RANGE", "x1 and x2 must be between 0 and 1."));
            for (const std::size_t i : {std::size_t{1}, std::size_t{3}})
                if (curve[i].get<double>() < -10.0 || curve[i].get<double>() > 10.0)
                    add(doc.at(where + "/easing/cubic_bezier/" + std::to_string(i), "E_VALUE_RANGE", "y1 and y2 must be between -10 and 10."));
        };
        check(clip, at);
        if (clip.contains("keys"))
            for (std::size_t i = 0; i < clip["keys"].size(); ++i) check(clip["keys"][i], at + "/keys/" + std::to_string(i));
    }

    // ---- Audio ----

    void check_audio() {
        const Json& audio = timeline_["audio"];
        std::vector<Span> spans;
        for (std::size_t i = 0; i < audio["dialogue"].size(); ++i) {
            const Json& line = audio["dialogue"][i];
            const std::string at = "/audio/dialogue/" + std::to_string(i);
            const auto id = line["id"].get<std::string>();
            const std::int64_t begin = start_.at(id);
            spans.push_back({begin, begin + items_.at(id).length_ms, at, id, ""});
            if (begin < 0 || spans.back().end > total())
                add(in_timeline(at, "E_CLIP_OUT_OF_RANGE", "This line does not fit inside the timeline."));

            const Json* speaker = object_of(line["speaker"].get<std::string>());
            if (!speaker || (*speaker)["type"] != "character")
                add(in_timeline(at + "/speaker", "E_REF_UNKNOWN", "No character object is called " + line["speaker"].dump() + "."));

            const auto path = line["audio"].get<std::string>();
            const auto bytes = read_project_file(path, at + "/audio");
            if (!bytes) continue;
            const auto wav = read_wav(*bytes);
            if (!wav) {
                add(in_timeline(at + "/audio", "E_ASSET_FORMAT", "\"" + path + "\" is not a readable WAV file."));
                continue;
            }
            const double difference = wav->duration_ms - line["duration_ms"].get<double>();
            if (difference > 1.0 || difference < -1.0) {
                Diagnostic problem = in_timeline(at + "/duration_ms", "E_AUDIO_DURATION", "\"" + path + "\" lasts " + std::to_string(static_cast<std::int64_t>(wav->duration_ms + 0.5)) + " ms.");
                add(std::move(problem));
            }
            if (const auto alignment = alignments_.find(id); alignment != alignments_.end() && alignment->second.value()["audio_sha256"].get<std::string>() != sha256_hex(wav->samples))
                add(in_timeline(at + "/alignment", "E_ASSET_HASH", "The word times were made for a different recording. Align this line again."));
        }
        std::stable_sort(spans.begin(), spans.end(), [](const Span& a, const Span& b) { return a.begin < b.begin; });
        for (std::size_t i = 1; i < spans.size(); ++i)
            if (spans[i].begin < spans[i - 1].end) {
                Diagnostic problem = in_timeline(spans[i].pointer, "E_DIALOGUE_OVERLAP", "\"" + spans[i].id + "\" starts before \"" + spans[i - 1].id + "\" ends at " + std::to_string(spans[i - 1].end) + " ms.");
                problem.time_ms = spans[i].begin;
                add(std::move(problem));
            }
        for (std::size_t i = 0; i < audio["sfx"].size(); ++i)
            check_asset_use(files_.timeline, "/audio/sfx/" + std::to_string(i) + "/asset", audio["sfx"][i]["asset"].get<std::string>(), {"audio_sfx"});
        for (std::size_t i = 0; i < audio["music"].size(); ++i)
            check_asset_use(files_.timeline, "/audio/music/" + std::to_string(i) + "/asset", audio["music"][i]["asset"].get<std::string>(), {"audio_music"});
    }

    const ProjectFiles& files_;
    const Library& library_;
    Diagnostics& diagnostics_;
    const Json& project_;
    const Json& timeline_;

    std::map<std::string, const Json*> stages_;  // Null if the stage's environment is unknown.
    std::map<std::string, const Json*> environment_objects_;
    std::map<std::string, std::size_t> objects_;
    std::map<std::string, const AssetVersion*> pinned_;
    std::map<std::string, const Json*> presets_;
    std::map<std::string, JsonDoc> alignments_;
    std::map<std::string, Item> items_;
    std::map<std::string, std::int64_t> start_;
    std::vector<PrimitiveClip> primitives_;
    std::vector<Event> events_;
};

}  // namespace

std::pair<std::string, std::string> split_ref(const std::string& ref) {
    const auto hash = ref.find('#');
    return hash == std::string::npos ? std::pair(ref, std::string()) : std::pair(ref.substr(0, hash), ref.substr(hash + 1));
}

std::string default_layer(const Json& object) {
    if (object.contains("layer")) return object["layer"].get<std::string>();
    return object["type"] == "character" ? "characters_front" : "characters_back";
}

bool check_structure(const ProjectFiles& files, const Library& library, Diagnostics& diagnostics) {
    const bool project_ok = library.schemas().validate(files.project, "project", diagnostics);
    const bool timeline_ok = library.schemas().validate(files.timeline, "timeline", diagnostics);
    return project_ok && timeline_ok;
}

std::optional<ProjectFiles> load_project(const fs::path& folder, const Library& library, Diagnostics& diagnostics) {
    const auto project_bytes = read_file(folder / "project.json");
    if (!project_bytes) {
        diagnostics.add("E_IO", "There is no readable project.json in " + path_to_utf8(folder) + ".");
        return std::nullopt;
    }
    auto project = JsonDoc::parse(as_text(*project_bytes), "project.json", diagnostics);
    if (!project) return std::nullopt;
    if (!library.schemas().validate(*project, "project", diagnostics)) {
        // Still read the timeline if its path is usable, so one run reports the problems of both files.
        const Json& value = project->value();
        if (!value.is_object() || !value.contains("timeline") || !value["timeline"].is_string()) return std::nullopt;
    }
    const auto name = project->value()["timeline"].get<std::string>();
    const fs::path path = folder / path_from_utf8(name);
    if (has_reserved_name(name) || !is_inside(folder, path)) {
        if (diagnostics.ok()) diagnostics.add(project->at("/timeline", "E_PATH_FORBIDDEN", "The timeline must be inside the project folder."));
        return std::nullopt;
    }
    const auto timeline_bytes = read_file(path);
    if (!timeline_bytes) {
        diagnostics.add(project->at("/timeline", "E_IO", "Cannot read \"" + name + "\"."));
        return std::nullopt;
    }
    auto timeline = JsonDoc::parse(as_text(*timeline_bytes), name, diagnostics);
    if (!timeline) return std::nullopt;
    library.schemas().validate(*timeline, "timeline", diagnostics);
    if (!diagnostics.ok()) return std::nullopt;
    return ProjectFiles{folder, std::move(*project), std::move(*timeline)};
}

std::optional<ValidProject> check_meaning(ProjectFiles files, const Library& library, Diagnostics& diagnostics) {
    ValidProject out{std::move(files), {}, {}, {}, {}};
    MeaningChecker(out.files, library, diagnostics).run(out);
    if (!diagnostics.ok()) return std::nullopt;
    return out;
}

std::optional<ValidProject> validate_project(const fs::path& folder, const Library& library, Diagnostics& diagnostics) {
    auto files = load_project(folder, library, diagnostics);
    if (!files) return std::nullopt;
    return check_meaning(std::move(*files), library, diagnostics);
}

}  // namespace ae
