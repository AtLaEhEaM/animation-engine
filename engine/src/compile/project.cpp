#include "compile/project.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <set>
#include <tuple>

#include "compile/catalog.h"
#include "compile/scene.h"
#include "compile/svg_path.h"
#include "compile/tracks.h"
#include "core/hash.h"
#include "rig/outfit.h"

namespace ae {
namespace {

constexpr int kMaxParentDepth = 32;
// Natural speeds of a character, in world units per second.
constexpr double kSlowest = 150.0;
constexpr double kFastest = 1400.0;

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
        : files_(files), library_(library), diagnostics_(diagnostics), project_(files.project.value()), timeline_(files.timeline.value()),
          theme_(library.theme_in(project_.value("colors", Json::object()))), look_(std::make_shared<const Theme>(Theme::from(theme_, library.look()->fonts))) {}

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
            check_channels();
            check_audio();
            build_components();
            // Distances need every value before them to be right.
            if (diagnostics_.ok()) finish_actions();
        }
        out.theme = theme_;
        out.look = look_;
        out.start_ms = std::move(start_);
        for (const auto& [id, item] : items_) out.length_ms.emplace(id, item.length_ms);
        out.clips = std::move(primitives_);
        out.actions = std::move(actions_);
        out.speech = std::move(speech_);
        out.events = std::move(events_);
        out.components = std::move(components_);
        out.rigs = std::move(rigs_);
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

    bool portrait() const { return project_["canvas"]["height"].get<double>() > project_["canvas"]["width"].get<double>(); }

    void check_stages() {
        if (project_["canvas"]["width"].get<double>() == project_["canvas"]["height"].get<double>())
            add(in_project("/canvas", "E_VALUE_RANGE", "The picture is either 1920 x 1080 or, for a vertical video, 1080 x 1920."));
        const Json& stages = project_["stages"];
        for (std::size_t i = 0; i < stages.size(); ++i) {
            const std::string at = "/stages/" + std::to_string(i);
            const auto id = stages[i]["id"].get<std::string>();
            const auto name = stages[i]["environment"].get<std::string>();
            const auto environment = library_.environments(portrait()).find(name);
            if (environment == library_.environments(portrait()).end()) {
                add_unknown(in_project(at + "/environment", "E_REF_UNKNOWN", "There is no environment called \"" + name + "\"."), name,
                            keys(library_.environments(portrait())));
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
        // Other objects may hang on what a character wears.
        for (std::size_t i = 0; i < objects.size(); ++i)
            if (objects[i]["type"] == "character") put_on_look(objects[i], "/objects/" + std::to_string(i) + "/look");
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
        } else if (type == "component") {
            check_component(object, at);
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

    void put_on_look(const Json& object, const std::string& at) {
        const auto name = object["character"].get<std::string>();
        const auto standard = library_.rigs().find(name);
        if (standard == library_.rigs().end()) return;  // Reported by check_character.
        std::shared_ptr<const Rig> rig = standard->second;
        if (object.contains("look")) {
            bool known = true;
            check_look(library_.wardrobes().at(name), object["look"], [&](const LookProblem& problem) {
                known = false;
                add_unknown(in_project(at + problem.pointer, "E_REF_UNKNOWN", problem.message), problem.wanted, problem.known);
            });
            if (known) rig = library_.dressed(name, object["look"], diagnostics_);
        }
        if (rig) rigs_.emplace(object["id"].get<std::string>(), std::move(rig));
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
            if (type == "component" && project_["objects"][found->second]["component"] == "diagram.connector")
                add(in_project(at, "E_REF_UNKNOWN", "Nothing can hang on a part of a connector, because the connector may itself lead to it."));
            else check_place(files_.project, name, part, at);
        }
    }

    // ---- Technical visuals ----

    const ComponentType* component_type_of(const std::string& name) const {
        const Json* object = object_of(name);
        return object && (*object)["type"] == "component" ? find_component_type((*object)["component"].get<std::string>()) : nullptr;
    }

    // Moves a problem found inside a value to the place of that value in its file.
    static Diagnostic relocated(const Diagnostic& problem, const JsonDoc& doc, const std::string& base) {
        Diagnostic out = doc.at(base + problem.pointer.value_or(""), problem.code, problem.message);
        out.allowed_values = problem.allowed_values;
        out.suggestion = problem.suggestion;
        return out;
    }

    void check_component(const Json& object, const std::string& at) {
        const auto id = object["id"].get<std::string>();
        const ComponentType* type = find_component_type(object["component"].get<std::string>());
        if (!type) return;  // Comes in a later phase, so nothing is known about it.
        Json props = object["props"];
        std::vector<Diagnostic> problems;
        if (!check_component_values(type->id, "", props, problems)) {
            for (const Diagnostic& problem : problems) add(relocated(problem, files_.project, at + "/props"));
            broken_components_.insert(id);
            return;
        }
        for (const std::string& ref : type->refs) {
            if (!props[ref].is_string()) continue;
            const std::string where = at + "/props/" + ref;
            const auto name = props[ref].get<std::string>();
            const std::string other = split_ref(name).first;
            const Json* found = object_of(other);
            if (other == "camera" || (found && (*found)["type"] == "component" && (*found)["component"] == type->id))
                add(in_project(where, "E_REF_UNKNOWN", "A connector joins objects, parts of them or points, not \"" + other + "\"."));
            else if (check_target(files_.project, name, where) && !share_stage(object, other))
                add(in_project(where, "E_REF_UNKNOWN", "\"" + other + "\" is never on the same stage as \"" + id + "\"."));
        }
        component_props_.emplace(id, std::move(props));
    }

    // The stages an object appears on, directly or through its parents.
    std::set<std::string> stages_of(const std::string& name) const {
        std::set<std::string> out;
        std::string current = name;
        for (int depth = 0; depth <= kMaxParentDepth + 1; ++depth) {
            if (environment_objects_.contains(current)) {
                for (const auto& [stage, environment] : stages_)
                    if (environment)
                        for (const Json& each : (*environment)["objects"])
                            if (each["id"] == current) out.insert(stage);
                break;
            }
            const Json* object = object_of(current);
            if (!object) break;
            if (object->contains("stages")) {
                for (const Json& stage : (*object)["stages"]) out.insert(stage.get<std::string>());
                break;
            }
            current = split_ref((*object)["parent"].get<std::string>()).first;
        }
        return out;
    }
    bool share_stage(const Json& object, const std::string& other) const {
        const std::set<std::string> mine = stages_of(object["id"].get<std::string>());
        const std::set<std::string> theirs = stages_of(other);
        return mine.empty() || theirs.empty() || std::any_of(mine.begin(), mine.end(), [&](const std::string& each) { return theirs.contains(each); });
    }

    void check_component_action(const Json& clip, const ComponentType& type, std::int64_t begin, std::int64_t end, const std::string& at) {
        const auto target = clip["target"].get<std::string>();
        const auto name = clip["action"].get<std::string>();
        const auto [object, part] = split_ref(target);
        const auto action = std::find_if(type.actions.begin(), type.actions.end(), [&](const ComponentActionType& each) { return each.id == name; });
        Json params = clip.value("params", Json::object());
        std::vector<Diagnostic> problems;
        const bool known = action != type.actions.end();
        if (!known) add_unknown(in_timeline(at + "/action", "E_ACTION_UNKNOWN", "\"" + object + "\" has no action called \"" + name + "\"."), name, ids_of(type.actions));
        else if (!part.empty()) add(in_timeline(at + "/target", "E_ACTION_UNKNOWN", "Actions belong to the whole component. Use the target \"" + object + "\"."));
        if (!known || !part.empty() || !check_component_values(type.id, name, params, problems)) {
            for (const Diagnostic& problem : problems) add(relocated(problem, files_.timeline, clip.contains("params") ? at + "/params" : at));
            // Playing the other actions without this one would report problems that are not there.
            broken_components_.insert(object);
            return;
        }
        ComponentAction out{clip["id"].get<std::string>(), at, name, std::move(params), ticks_from_ms(begin), ticks_from_ms(end)};
        if (name == "reveal_lines") {
            const int from = int_of(out.params["from"]);
            const int count = std::max(1, (out.params.contains("to") ? int_of(out.params["to"]) : from) - from + 1);
            for (int i = 0; i < count; ++i)
                events_.push_back({"line_revealed", stagger(out, static_cast<std::size_t>(i), static_cast<std::size_t>(count)).start / kTicksPerMs, out.id});
        }
        component_actions_[object].push_back(std::move(out));
    }

    // Plays every component through once. This finds actions that make no sense when they happen.
    void build_components() {
        for (auto& [id, props] : component_props_) {
            // An ID that is already taken has been reported, and names something else.
            if (broken_components_.contains(id) || !objects_.contains(id) || !component_type_of(id)) continue;
            std::vector<ComponentAction> actions = std::move(component_actions_[id]);
            std::stable_sort(actions.begin(), actions.end(), [](const ComponentAction& a, const ComponentAction& b) { return std::pair(a.start, a.end) < std::pair(b.start, b.end); });
            bool ok = true;
            const std::string where = "/objects/" + std::to_string(objects_.at(id)) + "/props";
            const ComponentPlan plan{props, actions, *look_, [&](const ComponentProblem& problem) {
                ok = false;
                Diagnostic out = problem.action ? in_timeline(problem.action->pointer, problem.code, problem.message) : in_project(where, problem.code, problem.message);
                if (problem.action) out.time_ms = problem.action->start / kTicksPerMs;
                if (!problem.known.empty()) suggest(out, problem.wanted, problem.known);
                add(std::move(out));
            }};
            auto component = component_type_of(id)->make(plan);
            if (ok) components_.emplace(id, std::make_shared<const PlacedComponent>(look_, std::move(actions), std::move(component), !component_type_of(id)->refs.empty()));
        }
        for (const PlaceToCheck& each : places_to_check_) {
            const auto component = components_.find(each.object);
            if (component == components_.end()) continue;  // Has problems of its own.
            const auto& parts = component->second->parts();
            if (!std::binary_search(parts.begin(), parts.end(), each.part))
                add_unknown(each.doc->at(each.at, "E_REF_UNKNOWN", "\"" + each.object + "\" has no part called \"" + each.part + "\"."), each.part, parts);
        }
    }

    // The rig of a character object, or of the object of a reference to a part. Null for anything else.
    const Rig* rig_of(const std::string& name) const {
        const auto rig = rigs_.find(split_ref(name).first);
        return rig == rigs_.end() ? nullptr : rig->second.get();
    }

    // The parts of a component depend on its actions, so they are looked up when those are known.
    bool check_place(const JsonDoc& doc, const std::string& name, const std::string& part, const std::string& at) {
        if (!part.empty() && component_type_of(name)) places_to_check_.push_back({&doc, at, name, part});
        const Rig* rig = part.empty() ? nullptr : rig_of(name);
        if (!rig || rig->anchors.contains(part)) return true;
        add_unknown(doc.at(at, "E_REF_UNKNOWN", "\"" + name + "\" has no part called \"" + part + "\"."), part, rig->places());
        return false;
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
            const std::int64_t end = i + 1 < shots.size() ? start_.at(shots[i + 1]["id"].get<std::string>()) : total();
            if (problem.empty() && shots[i].contains("transition_in") && whole(shots[i]["transition_in"]["duration_ms"]) > end - begin)
                add(in_timeline(at + "/transition_in/duration_ms", "E_SHOT_COVERAGE", "The transition must end before this shot does, after " + std::to_string(end - begin) + " ms."));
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

    bool check_target(const std::string& ref, const std::string& at) { return check_target(files_.timeline, ref, at); }
    bool check_target(const JsonDoc& doc, const std::string& ref, const std::string& at) {
        const auto [name, part] = split_ref(ref);
        if (name == "camera" || environment_objects_.contains(name)) return true;
        if (objects_.contains(name)) return check_place(doc, name, part, at);
        add_unknown(doc.at(at, "E_REF_UNKNOWN", "No object is called \"" + name + "\"."), name, known_targets());
        return false;
    }

    // ---- Clips ----

    struct Span {
        std::int64_t begin;
        std::int64_t end;
        std::string pointer;
        std::string id;
        std::string property;
        bool action = false;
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
            const std::size_t first = primitives_.size();
            if (type == "action") check_action(clip, begin, end, at);
            if (type == "preset") expand_preset(clip, begin, at);
            if (type == "tween" || type == "keyframes" || type == "set") {
                check_easing(files_.timeline, clip, at);
                if (const auto found = find_property(target, clip["property"].get<std::string>(), at + "/property")) check_clip_values(clip, *found, at);
                primitives_.push_back(primitive(clip, begin, end, at));
            }
            if (type == "action" && target == "camera") {
                const auto& all = catalog::camera_actions();
                const auto action = std::find_if(all.begin(), all.end(), [&](const catalog::Action& each) { return each.id == clip["action"].get<std::string>(); });
                if (action != all.end())
                    for (const std::string& property : action->channels) writers[{target, property}].push_back({begin, end, at, id, property});
            }
            for (std::size_t j = first; j < primitives_.size(); ++j) {
                const PrimitiveClip& part = primitives_[j];
                const std::string& property = part.property;
                const std::string base = property.ends_with(".x") || property.ends_with(".y") ? property.substr(0, property.size() - 2) : property;
                writers[{target, base}].push_back({part.start_ms, part.end_ms, at, part.id, property, type == "action"});
            }
        }
        for (auto& [key, spans] : writers) check_overlaps(spans);
        // Clips that share an instant keep the order of the file, so the later one in it wins.
        std::stable_sort(primitives_.begin(), primitives_.end(), [](const PrimitiveClip& a, const PrimitiveClip& b) {
            return std::pair(a.start_ms, a.end_ms) < std::pair(b.start_ms, b.end_ms);
        });
        sort_events();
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
                if (earlier.action && later.action) continue;  // Their channels conflict, which says more.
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
        for (const catalog::Param& param : effect->params) names.push_back(param.property.path);
        for (const auto& [key, value] : clip["params"].items()) {
            const std::string where = at + "/params/" + pointer_escape(key);
            const auto param = std::find_if(effect->params.begin(), effect->params.end(), [&](const catalog::Param& each) { return each.property.path == key; });
            bool out_of_range = false;
            if (param == effect->params.end()) add_unknown(in_timeline(where, "E_PARAMS", "\"" + name + "\" has no parameter called \"" + key + "\"."), key, names);
            else if (const std::string problem = catalog::value_problem(param->property, value, out_of_range); !problem.empty()) add(in_timeline(where, "E_PARAMS", problem));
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

    void check_action(const Json& clip, std::int64_t begin, std::int64_t end, const std::string& at) {
        const auto target = clip["target"].get<std::string>();
        const auto action = clip["action"].get<std::string>();
        const Json* object = object_of(target);
        const std::vector<std::string>* known = nullptr;
        if (target == "camera") {
            return check_camera_action(clip, begin, end, at);
        } else if (object && (*object)["type"] == "character") {
            const auto* character = catalog::find_character((*object)["character"].get<std::string>());
            if (!character) return;  // Reported with the object.
            return check_character_action(clip, *object, *character, begin, end, at);
        } else if (object && (*object)["type"] == "component") {
            if (const ComponentType* type = component_type_of(split_ref(target).first)) return check_component_action(clip, *type, begin, end, at);
            const auto* component = catalog::find_component((*object)["component"].get<std::string>());
            if (!component || component->actions.empty()) return;
            known = &component->actions;
        }
        if (!known)
            add(in_timeline(at + "/target", "E_ACTION_UNKNOWN", "Only characters, components and the camera have actions. Use a tween for \"" + target + "\"."));
        else if (std::find(known->begin(), known->end(), action) == known->end())
            add_unknown(in_timeline(at + "/action", "E_ACTION_UNKNOWN", "\"" + target + "\" has no action called \"" + action + "\"."), action, *known);
    }

    void check_camera_action(const Json& clip, std::int64_t begin, std::int64_t end, const std::string& at) {
        const auto name = clip["action"].get<std::string>();
        const auto& all = catalog::camera_actions();
        const auto action = std::find_if(all.begin(), all.end(), [&](const catalog::Action& each) { return each.id == name; });
        if (action == all.end()) return add_unknown(in_timeline(at + "/action", "E_ACTION_UNKNOWN", "The camera has no action called \"" + name + "\"."), name, ids_of(all));
        ActionClip out;
        out.id = clip["id"].get<std::string>();
        out.pointer = at;
        out.target = "camera";
        out.action = name;
        out.start_ms = begin;
        out.end_ms = end;
        out.params = clip.value("params", Json::object());
        if (!check_params(out.params, *action, Json::object(), at)) return;
        for (const char* param : {"at", "target"}) {
            if (!out.params.contains(param) || !out.params[param].is_string()) continue;
            const std::string where = at + "/params/" + param;
            const std::string object = split_ref(out.params[param].get<std::string>()).first;
            if (object == "camera") return add(in_timeline(where, "E_PARAMS", "The camera cannot look at itself."));
            const std::string stage = stage_at(begin);
            const std::set<std::string> places = stages_of(object);
            if (!stage.empty() && !places.empty() && !places.contains(stage))
                return add(in_timeline(where, "E_REF_UNKNOWN", "\"" + object + "\" is not on the stage \"" + stage + "\", which this shot shows."));
        }
        actions_.push_back(std::move(out));
    }

    // The stage of the shot that is on at a time.
    std::string stage_at(std::int64_t time) const {
        std::string out;
        for (const Json& shot : timeline_["shots"])
            if (start_.at(shot["id"].get<std::string>()) <= time) out = shot["stage"].get<std::string>();
        return out;
    }

    void check_character_action(const Json& clip, const Json& object, const catalog::Character& character, std::int64_t begin, std::int64_t end, const std::string& at) {
        const auto name = clip["action"].get<std::string>();
        const auto target = clip["target"].get<std::string>();
        const catalog::Action* action = catalog::find_action(character, name);
        if (!action) return add_unknown(in_timeline(at + "/action", "E_ACTION_UNKNOWN", "\"" + target + "\" has no action called \"" + name + "\"."), name, ids_of(character.actions));
        if (target.find('#') != std::string::npos) return add(in_timeline(at + "/target", "E_ACTION_UNKNOWN", "Actions belong to the whole character. Use the target \"" + split_ref(target).first + "\"."));

        ActionClip out;
        out.id = clip["id"].get<std::string>();
        out.pointer = at;
        out.target = target;
        out.action = name;
        out.start_ms = begin;
        out.end_ms = end;
        out.blend_in_ms = clip.contains("blend_in_ms") ? whole(clip["blend_in_ms"]) : std::min(action->blend_ms, (end - begin) / 2);
        out.blend_out_ms = clip.contains("blend_out_ms") ? whole(clip["blend_out_ms"]) : action->blend_ms;
        out.params = clip.value("params", Json::object());
        if (!check_params(out.params, *action, object, at)) return;

        const auto resolve = [&](const std::vector<std::string>& names) {
            std::vector<std::string> channels;
            for (const std::string& channel : names) {
                if (channel == "arm" && out.params["arm"] == "both") channels.insert(channels.end(), {"arm_left", "arm_right"});
                else if (channel == "arm") channels.push_back("arm_" + out.params["arm"].get<std::string>());
                else if (channel == "tentacle") channels.push_back("tentacle_" + std::to_string(whole(out.params["tentacle"])));
                else channels.push_back(channel);
            }
            return channels;
        };
        out.channels = resolve(action->channels);
        out.spare_channels = resolve(action->spare_channels);
        expand_action(out, object);
        actions_.push_back(std::move(out));
    }

    // Checks the parameters of an action and fills in the defaults.
    bool check_params(Json& params, const catalog::Action& action, const Json& object, const std::string& at) {
        bool ok = true;
        const auto problem = [&](Diagnostic diagnostic) {
            ok = false;
            add(std::move(diagnostic));
        };
        std::vector<std::string> names;
        for (const catalog::Param& param : action.params) names.push_back(param.property.path);
        for (const auto& [key, unused] : params.items()) {
            if (std::find(names.begin(), names.end(), key) != names.end()) continue;
            Diagnostic diagnostic = in_timeline(at + "/params/" + pointer_escape(key), "E_PARAMS", "\"" + action.id + "\" has no parameter called \"" + key + "\".");
            suggest(diagnostic, key, names);
            problem(std::move(diagnostic));
        }
        for (const catalog::Param& param : action.params) {
            const std::string& key = param.property.path;
            const std::string where = at + "/params/" + key;
            if (!params.contains(key)) {
                if (param.required) problem(in_timeline(at, "E_PARAMS", "\"" + action.id + "\" needs the parameter \"" + key + "\"."));
                else if (!param.fallback.is_null()) params[key] = param.fallback;
                continue;
            }
            const Json& value = params[key];
            const bool point = param.names == catalog::Param::Names::place && value.is_array();
            bool out_of_range = false;
            const std::string wrong = catalog::value_problem(point ? catalog::Property{key, catalog::ValueType::vec2, {}, {}, {}} : param.property, value, out_of_range);
            if (!wrong.empty()) {
                Diagnostic diagnostic = in_timeline(where, "E_PARAMS", wrong);
                if (param.property.type == catalog::ValueType::choice && value.is_string()) suggest(diagnostic, value.get<std::string>(), param.property.choices);
                problem(std::move(diagnostic));
                continue;
            }
            if (param.whole && value.get<double>() != std::floor(value.get<double>())) {
                problem(in_timeline(where, "E_PARAMS", "\"" + key + "\" must be a whole number."));
                continue;
            }
            if (param.names == catalog::Param::Names::nothing || point) continue;
            const auto name = value.get<std::string>();
            if (param.names == catalog::Param::Names::place && !check_target(name, where)) ok = false;
            if (param.names == catalog::Param::Names::mark && !find_mark(object, name, where)) ok = false;
            if (param.names == catalog::Param::Names::line && !check_line(object, name, where)) ok = false;
        }
        if (std::find(names.begin(), names.end(), "mark") != names.end()) {
            const bool needed = action.id.ends_with("_to");
            if (params.contains("mark") && params.contains("position")) problem(in_timeline(at + "/params", "E_PARAMS", "Give either \"mark\" or \"position\", not both."));
            else if (needed && !params.contains("mark") && !params.contains("position")) problem(in_timeline(at, "E_PARAMS", "\"" + action.id + "\" needs a \"mark\" or a \"position\" to go to."));
        }
        return ok;
    }

    // Marks belong to stages. The mark must be on all of the character's stages; the first one gives the place.
    std::optional<Json> find_mark(const Json& object, const std::string& name, const std::string& at) {
        std::optional<Json> out;
        if (!object.contains("stages")) {
            add(in_timeline(at, "E_REF_UNKNOWN", "Marks are places in a stage. A character with a parent needs a \"position\" relative to that parent."));
            return out;
        }
        for (const Json& stage : object["stages"]) {
            const auto found = stages_.find(stage.get<std::string>());
            if (found == stages_.end() || !found->second) return std::nullopt;  // Reported with the object.
            const Json& marks = (*found->second)["marks"];
            const auto mark = std::find_if(marks.begin(), marks.end(), [&](const Json& each) { return each["id"] == name; });
            if (mark == marks.end()) {
                add_unknown(in_timeline(at, "E_REF_UNKNOWN", "Stage " + stage.dump() + " has no mark called \"" + name + "\"."), name, ids(marks));
                return std::nullopt;
            }
            if (!out) out = (*mark)["position"];
        }
        return out;
    }

    bool check_line(const Json& object, const std::string& name, const std::string& at) {
        const Json& lines = timeline_["audio"]["dialogue"];
        const auto line = std::find_if(lines.begin(), lines.end(), [&](const Json& each) { return each["id"] == name; });
        if (line == lines.end()) {
            add_unknown(in_timeline(at, "E_REF_UNKNOWN", "No dialogue line is called \"" + name + "\"."), name, ids(lines));
            return false;
        }
        const Json& speaker = (*line)["speaker"];
        const Json* known = object_of(speaker.get<std::string>());
        if (speaker == object["id"] || !known || (*known)["type"] != "character") return true;  // A wrong speaker is reported with the line.
        add(in_timeline(at, "E_PARAMS", "\"" + name + "\" is spoken by " + speaker.dump() + ", not by " + object["id"].dump() + "."));
        return false;
    }

    // The clips on plain properties that an action stands for.
    void expand_action(ActionClip& action, const Json& object) {
        const auto part = [&](const char* name, const char* property, std::int64_t end, Json to, Json easing) {
            PrimitiveClip out;
            out.id = action.id + "/" + name;
            out.clip_id = action.id;
            out.pointer = action.pointer;
            out.kind = PrimitiveClip::Kind::tween;
            out.target = action.target;
            out.property = property;
            out.start_ms = action.start_ms;
            out.end_ms = end;
            out.keys = {{action.start_ms, std::nullopt, std::move(easing)}, {end, std::move(to)}};
            primitives_.push_back(std::move(out));
        };
        if (action.action == "express") {
            part("expression", "face.expression", action.end_ms, action.params["expression"], "smooth_step");
            part("intensity", "face.intensity", action.end_ms, action.params["intensity"], "smooth_step");
        }
        if (action.action == "set_mood") {
            const Rig* rig = rig_of(action.target);
            char text[8];
            std::snprintf(text, sizeof text, "#%06X", static_cast<unsigned>(rig->moods.at(action.params["mood"].get<std::string>()).base.argb & 0xFFFFFFu));
            part("color", "mood.color", action.end_ms, text, "smooth_step");
        }
        const bool mark = action.params.contains("mark");
        if (!mark && !action.params.contains("position")) return;
        // Sitting down and leaning take the last part of the clip.
        const std::int64_t length = action.end_ms - action.start_ms;
        action.travel_ms = action.action.ends_with("_to") ? length : std::max<std::int64_t>(1, std::min<std::int64_t>(length / 2, 900));
        const Json easing = action.action == "float_to" ? Json("smooth_step") : Json{{"cubic_bezier", {0.3, 0.1, 0.65, 1.0}}};
        action.easing = parse_easing(easing);
        const Json to = mark ? *find_mark(object, action.params["mark"].get<std::string>(), action.pointer + "/params/mark") : action.params["position"];
        action.to = {to[0].get<double>(), to[1].get<double>()};
        part("position", "position", action.start_ms + action.travel_ms, to, easing);
    }

    void check_channels() {
        std::stable_sort(actions_.begin(), actions_.end(), [](const ActionClip& a, const ActionClip& b) { return std::pair(a.start_ms, a.end_ms) < std::pair(b.start_ms, b.end_ms); });
        for (std::size_t i = 0; i < actions_.size(); ++i)
            for (std::size_t j = i; j-- > 0;) {
                const ActionClip& earlier = actions_[j];
                const ActionClip& later = actions_[i];
                if (earlier.target != later.target || later.start_ms >= earlier.end_ms) continue;
                std::string shared;
                for (const std::string& channel : later.channels)
                    if (std::find(earlier.channels.begin(), earlier.channels.end(), channel) != earlier.channels.end()) shared += (shared.empty() ? "\"" : ", \"") + channel + "\"";
                if (shared.empty()) continue;
                Diagnostic problem = in_timeline(later.pointer, "E_CHANNEL_CONFLICT",
                                                 "\"" + later.id + "\" (" + later.action + ") starts at " + std::to_string(later.start_ms) + " ms, while \"" + earlier.id + "\" (" + earlier.action +
                                                     ") still uses " + shared + " until " + std::to_string(earlier.end_ms) + " ms.");
                problem.time_ms = later.start_ms;
                if (later.params.contains("arm") || later.params.contains("tentacle")) problem.suggestion = "Move it, or choose another " + std::string(later.params.contains("arm") ? "arm." : "tentacle.");
                add(std::move(problem));
                break;
            }
    }

    // Fills in where travelling actions start, how many steps they take, and when things happen on the way.
    void finish_actions() {
        std::map<std::string, std::pair<Track, Track>> paths;
        for (ActionClip& action : actions_) {
            const auto event = [&](const char* name, double part) {
                events_.push_back({name, action.start_ms + static_cast<std::int64_t>(part * static_cast<double>(action.end_ms - action.start_ms)), action.id});
            };
            if (action.action == "jump") event("landed", kLanding);
            const bool runs = action.action == "run_to" || action.action == "run";
            const double contact = runs ? 0.2 : 0.0;  // When in a step the foot lands, as in Poser::gait.
            const double full = runs ? kRunStride : kWalkStride;
            if (action.action == "walk" || action.action == "run") {
                const double steps = action.params["speed"].get<double>() * static_cast<double>(action.end_ms - action.start_ms) / 1000.0 / full;
                for (double step = contact > 0.0 ? contact : 1.0; step <= steps; step += 1.0) event("footstep", step / steps);
            }
            if (action.travel_ms == 0) continue;

            const Json& object = *object_of(action.target);
            auto path = paths.find(action.target);
            if (path == paths.end()) {
                const Vec2 own = start_position(object, object.contains("stages") ? *stages_.at(object["stages"][0].get<std::string>()) : Json{{"marks", Json::array()}});
                std::vector<const PrimitiveClip*> mine;
                for (const PrimitiveClip& clip : primitives_)
                    if (clip.target == action.target) mine.push_back(&clip);
                std::set<std::string> unused;
                const auto axis = [&](const char* name, double value) { return make_track({name, catalog::ValueType::number, {}, {}, {}}, Value(value), mine, unused); };
                path = paths.emplace(action.target, std::pair(axis("position.x", own.x), axis("position.y", own.y))).first;
            }
            const Ticks start = ticks_from_ms(action.start_ms);
            action.from = {std::get<double>(*path->second.first.at(start)), std::get<double>(*path->second.second.at(start))};
            const double x = action.to.x - action.from.x;
            const double y = action.to.y - action.from.y;
            const double distance = std::sqrt(x * x + y * y);
            const double speed = distance * 1000.0 / static_cast<double>(action.travel_ms);
            if (action.action == "float_to") {
                if (speed > kFastest) warn_speed(action, distance, speed);
                continue;
            }
            const bool settles = action.action == "sit" || action.action == "lean";
            if (distance < 1.0) {
                if (!settles) warn_speed(action, distance, speed);
                continue;
            }
            if (speed > kFastest || (speed < kSlowest && !settles)) warn_speed(action, distance, speed);
            action.steps = std::min(std::max(1.0, std::floor(distance / full + 0.5)), 1000.0);
            action.stride = distance / action.steps;
            for (double step = contact > 0.0 ? contact : 1.0; step <= action.steps; step += 1.0) {
                // The first millisecond at which that much of the way is done.
                std::int64_t low = 0;
                std::int64_t high = action.travel_ms;
                while (low < high) {
                    const std::int64_t middle = (low + high) / 2;
                    if (ease(action.easing, static_cast<double>(middle) / static_cast<double>(action.travel_ms)) * action.steps >= step) high = middle;
                    else low = middle + 1;
                }
                events_.push_back({"footstep", action.start_ms + low, action.id});
            }
        }
        sort_events();
    }

    void warn_speed(const ActionClip& action, double distance, double speed) {
        Diagnostic problem = in_timeline(action.pointer, "W_UNNATURAL_SPEED",
                                         "\"" + action.id + "\" covers " + std::to_string(static_cast<std::int64_t>(distance)) + " units at " + std::to_string(static_cast<std::int64_t>(speed)) +
                                             " units per second. Between 150 and 1400 looks natural.");
        problem.time_ms = action.start_ms;
        add(std::move(problem));
    }

    void sort_events() {
        std::stable_sort(events_.begin(), events_.end(), [](const Event& a, const Event& b) { return std::tie(a.time_ms, a.clip_id) < std::tie(b.time_ms, b.clip_id); });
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

    std::optional<catalog::Property> find_property(const std::string& target, const std::string& path, const std::string& at) {
        if (const std::string part = split_ref(target).second; !part.empty()) {
            const Rig* rig = rig_of(target);
            if (component_type_of(split_ref(target).first)) add(in_timeline(at, "E_PROPERTY_UNKNOWN", "Parts of a component have no properties. Use the component's actions."));
            if (!rig) return std::nullopt;
            if (rig->find_part(part) >= 0 && path == "rotation") return catalog::Property{path, catalog::ValueType::angle, {}, {}, {}};
            add(in_timeline(at, "E_PROPERTY_UNKNOWN", rig->find_part(part) >= 0 ? "The only property of a character's part is \"rotation\"." : "\"" + part + "\" is a place on the character, not a part that can move."));
            return std::nullopt;
        }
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
        add_unknown(in_timeline(at, "E_PROPERTY_UNKNOWN", "\"" + target + "\" has no property called \"" + path + "\"."), path, names);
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
            if (const auto alignment = alignments_.find(id); wav && alignment != alignments_.end()) {
                Speech speech = read_speech(alignment->second.value());
                speech.loudness = loudness(*wav);
                speech_.emplace(id, std::move(speech));
            }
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
    const Json theme_;
    const std::shared_ptr<const Theme> look_;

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
    std::vector<ActionClip> actions_;
    std::map<std::string, Speech> speech_;

    struct PlaceToCheck {
        const JsonDoc* doc;
        std::string at;
        std::string object;
        std::string part;
    };
    std::map<std::string, Json> component_props_;  // Valid, with defaults.
    std::map<std::string, std::vector<ComponentAction>> component_actions_;
    std::set<std::string> broken_components_;  // Those with a problem already reported.
    std::vector<PlaceToCheck> places_to_check_;
    std::map<std::string, std::shared_ptr<const PlacedComponent>> components_;
    std::map<std::string, std::shared_ptr<const Rig>> rigs_;  // By object.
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
    ValidProject out{std::move(files), {}, {}, {}, {}, {}, {}, {}, {}, {}, {}};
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
