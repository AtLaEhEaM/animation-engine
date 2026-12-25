// The operations that make, look at, copy and pack project folders.
#include <algorithm>
#include <set>

#include "core/hash.h"
#include "core/zip.h"
#include "export/render_job.h"
#include "registry/common.h"
#include "rig/outfit.h"

namespace ae {
namespace {

// What the engine can make again, or keeps for itself.
bool is_product(const fs::path& relative) {
    const std::string first = path_to_utf8(*relative.begin());
    return first == ".animator" || first == "previews";
}

// "My video 2" becomes "my_video_2".
std::string id_from(const std::string& name) {
    std::string out;
    for (const char c : name) {
        const char lower = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        const bool good = (lower >= 'a' && lower <= 'z') || (lower >= '0' && lower <= '9');
        if (good) out += lower;
        else if (!out.empty() && out.back() != '_') out += '_';
    }
    while (!out.empty() && out.back() == '_') out.pop_back();
    if (out.empty() || out[0] < 'a') out = out.empty() ? "video" : "video_" + out;
    return out.substr(0, 64);
}

// The files of a project in a fixed order, without products and without links that lead out of it.
std::vector<fs::path> files_of(const fs::path& folder, Json& left_out) {
    std::vector<fs::path> out;
    std::error_code error;
    for (auto each = fs::recursive_directory_iterator(folder, error); !error && each != fs::recursive_directory_iterator(); each.increment(error)) {
        const fs::path relative = each->path().lexically_relative(folder);
        if (is_product(relative)) {
            each.disable_recursion_pending();
            continue;
        }
        std::error_code ignored;
        if (!each->is_regular_file(ignored)) continue;
        if (is_inside(folder, each->path())) out.push_back(relative);
        else left_out.push_back(path_to_utf8(relative));
    }
    std::sort(out.begin(), out.end(), [](const fs::path& a, const fs::path& b) { return path_to_utf8(a) < path_to_utf8(b); });
    return out;
}

std::optional<JsonDoc> read_doc(const fs::path& path, const std::string& name, Outcome& out) {
    const auto bytes = read_file(path);
    if (!bytes) {
        fail(out, Exit::file_error, "E_IO", "Cannot read \"" + name + "\".");
        return std::nullopt;
    }
    auto doc = JsonDoc::parse(as_text(*bytes), name, out.diagnostics);
    if (!doc) out.exit_code = Exit::invalid;
    return doc;
}

// Gives the characters the looks that the user chose in the dashboard, if there are any. The project gets a copy, so it
// stays as it is when the user chooses something else.
bool put_on_cast(const Session& session, Json& project, Outcome& out) {
    const std::string name = "settings/cast.json";
    std::error_code error;
    if (!fs::exists(session.home / path_from_utf8(name), error)) return true;
    const auto library = open_library(session, out);
    if (!library) return false;
    const auto cast = read_doc(session.home / path_from_utf8(name), name, out);
    if (!cast) return false;
    if (library->schemas().validate(*cast, "cast", out.diagnostics))
        for (Json& object : project["objects"]) {
            if (object["type"] != "character" || object.contains("look")) continue;
            const auto character = object["character"].get<std::string>();
            const Json look = cast->value()["characters"].value(character, Json::object()).value("look", Json());
            const auto wardrobe = library->wardrobes().find(character);
            if (look.is_null() || wardrobe == library->wardrobes().end()) continue;
            check_look(wardrobe->second, look, [&](const LookProblem& problem) {
                Diagnostic wrong = cast->at("/characters/" + character + "/look" + problem.pointer, "E_REF_UNKNOWN", problem.message);
                suggest(wrong, problem.wanted, problem.known);
                out.diagnostics.add(std::move(wrong));
            });
            object["look"] = look;
        }
    if (!out.diagnostics.ok()) out.exit_code = Exit::invalid;
    return out.diagnostics.ok();
}

// How a project's parts are described in a few words.
Json summary_of(const Json& object) {
    Json out = {{"id", object["id"]}, {"type", object["type"]}};
    for (const char* field : {"component", "character", "look", "shape", "asset", "text", "stages", "parent", "layer"})
        if (object.contains(field)) out[field] = object[field];
    return out;
}

}  // namespace

std::map<std::string, std::string> project_templates(const Session& session) {
    std::map<std::string, std::string> out;
    std::error_code error;
    for (const auto& entry : fs::directory_iterator(session.home / "templates" / "projects", error)) {
        const auto bytes = read_file(entry.path() / "project.json");
        if (!bytes) continue;
        const Json project = Json::parse(as_text(*bytes), nullptr, false);
        if (project.is_object()) out.emplace(path_to_utf8(entry.path().filename()), project.value("description", ""));
    }
    return out;
}

Outcome run_project_create(const Session& session, const Json& params) {
    Outcome out;
    const auto name = params["project"].get<std::string>();
    const auto wanted = params["template"].get<std::string>();
    std::vector<std::string> known;
    for (const auto& [each, unused] : project_templates(session)) known.push_back(each);
    if (std::find(known.begin(), known.end(), wanted) == known.end()) return fail_unknown(out, "project template", wanted, known);
    const auto folder = new_folder(session, name, out);
    if (!folder) return out;

    const fs::path full = real_path(*folder);
    const std::string id = params.contains("id") ? params["id"].get<std::string>() : id_from(path_to_utf8(full.filename()));
    const fs::path source = session.home / "templates" / "projects" / path_from_utf8(wanted);
    auto project = read_doc(source / "project.json", "project.json", out);
    if (!project) return out;
    const std::string timeline_name = project->value()["timeline"].get<std::string>();
    auto timeline = read_doc(source / path_from_utf8(timeline_name), timeline_name, out);
    if (!timeline) return out;

    Json made = project->value();
    made["id"] = id;
    made["title"] = params.contains("title") ? params["title"].get<std::string>() : id;
    made.erase("description");  // Was about the template.
    made["provenance"] = {{"created_by", "animator project create, template " + wanted}, {"engine_version", engine_version()}};
    if (!put_on_cast(session, made, out)) return out;
    Json times = timeline->value();
    times["project_id"] = id;
    // The project file comes last, so that a folder with one is complete.
    if (!write_json(*folder / path_from_utf8(timeline_name), times) || !write_json(*folder / "project.json", made)) return fail(out, Exit::file_error, "E_IO", "Cannot write to \"" + name + "\".");
    out.project_id = id;
    out.data = {{"project", path_to_utf8(full)}, {"template", wanted}, {"duration_ms", times["duration_ms"]}};
    for (const auto& [kind, file] : {std::pair("project", std::string("project.json")), std::pair("timeline", timeline_name)}) out.outputs.push_back(output_of(kind, file, *read_file(*folder / path_from_utf8(file))));
    return out;
}

Outcome run_project_inspect(const Session& session, const Json& params) {
    Outcome out;
    const auto folder = existing_folder(session, params["project"].get<std::string>(), out);
    if (!folder) return out;
    const auto library = open_library(session, out);
    if (!library) return out;
    auto files = load_project(*folder, *library, out.diagnostics);
    if (!files) {
        out.exit_code = exit_code_for(out.diagnostics);
        return out;
    }
    const Json project = files->project.value();
    const Json timeline = files->timeline.value();
    out.project_id = project["id"].get<std::string>();
    // A project with mistakes can still be looked at.
    Diagnostics problems;
    const auto valid = check_meaning(std::move(*files), *library, problems);

    std::map<std::string, int> clips;
    for (const Json& clip : timeline["clips"])
        if (clip.contains("target")) ++clips[split_ref(clip["target"].get<std::string>()).first];
    Json objects = Json::array();
    for (const Json& object : project["objects"]) {
        objects.push_back(summary_of(object));
        objects.back()["clips"] = clips[object["id"].get<std::string>()];
    }
    Json shots = Json::array();
    for (const Json& shot : timeline["shots"]) {
        shots.push_back({{"id", shot["id"]}, {"stage", shot["stage"]}, {"preset", shot["preset"]}});
        if (valid) shots.back()["start_ms"] = valid->start_ms.at(shot["id"].get<std::string>());
    }
    Json lines = Json::array();
    for (const Json& line : timeline["audio"]["dialogue"]) {
        lines.push_back({{"id", line["id"]}, {"speaker", line["speaker"]}, {"text", line["text"]}, {"duration_ms", line["duration_ms"]}});
        if (valid) lines.back()["start_ms"] = valid->start_ms.at(line["id"].get<std::string>());
    }
    out.data = {{"title", project["title"]},
                {"valid", valid.has_value()},
                {"error_count", problems.errors().size()},
                {"canvas", project["canvas"]},
                {"duration_ms", timeline["duration_ms"]},
                {"stages", project["stages"]},
                {"assets", project["assets"]},
                {"objects", std::move(objects)},
                {"chunks", timeline["chunks"]},
                {"shots", std::move(shots)},
                {"camera_clips", clips["camera"]},
                {"dialogue", std::move(lines)},
                {"sfx", timeline["audio"]["sfx"].size()},
                {"music", timeline["audio"]["music"].size()},
                {"files", Json::array()},
                {"renders", Json::array()}};
    Json left_out = Json::array();
    for (const fs::path& file : files_of(*folder, left_out)) out.data["files"].push_back(path_to_utf8(file));
    for (const std::string& id : list_renders(*folder))
        if (const auto state = inspect_render(*folder, id)) out.data["renders"].push_back({{"render_id", id}, {"profile", state->status.value("profile", "")}, {"state", state->status.value("state", "")}, {"running", state->running}});
    return out;
}

Outcome run_project_migrate(const Session& session, const Json& params) {
    Outcome out;
    const auto folder = existing_folder(session, params["project"].get<std::string>(), out);
    if (!folder) return out;
    const auto target_name = params["new_project"].get<std::string>();
    const auto target = new_folder(session, target_name, out);
    if (!target) return out;
    if (is_inside(*folder, *target)) return fail(out, Exit::not_permitted, "E_PATH_FORBIDDEN", "The new folder cannot be inside the old one.");
    const auto library = open_library(session, out);
    if (!library) return out;
    // There is only one major version so far. A file of another one is refused here, with the reason. The first
    // change that breaks old files adds its step between reading and writing.
    const auto files = load_project(*folder, *library, out.diagnostics);
    if (!files) {
        out.exit_code = exit_code_for(out.diagnostics);
        return out;
    }
    Json left_out = Json::array();
    for (const fs::path& file : files_of(*folder, left_out)) {
        const auto bytes = read_file(*folder / file);
        if (!bytes || !write_file_atomic(*target / file, *bytes)) return fail(out, Exit::file_error, "E_IO", "Cannot copy \"" + path_to_utf8(file) + "\".");
    }
    out.project_id = files->project.value()["id"].get<std::string>();
    out.data = {{"project", path_to_utf8(real_path(*target))}, {"from", files->project.value()["schema_version"]}, {"to", files->project.value()["schema_version"]}, {"steps", Json::array()}, {"left_out", left_out}};
    return out;
}

Outcome run_project_package(const Session& session, const Json& params) {
    Outcome out;
    const auto checked = check_project(session, params["project"].get<std::string>(), out);
    if (!checked) return out;
    const auto& [library, valid] = *checked;
    const fs::path& folder = valid.files.folder;
    const std::string name = "final/" + out.project_id + ".zip";
    std::vector<ZipEntry> entries;
    Json left_out = Json::array();
    const auto add = [&](const std::string& inside, const fs::path& file) {
        auto bytes = read_file(file);
        if (bytes) entries.push_back({inside, std::move(*bytes)});
        else fail(out, Exit::file_error, "E_IO", "Cannot read \"" + path_to_utf8(file) + "\".");
    };
    for (const fs::path& file : files_of(folder, left_out))
        if (path_to_utf8(file) != name) add(path_to_utf8(file), folder / file);

    // The assets as they are now, as a library of their own: "--assets library" draws the same video again.
    Json manifest = {{"schema_version", "1.0"}, {"kind", "asset_manifest"}, {"revision", library.asset_revision()}, {"assets", Json::array()}};
    for (const Json& pin : valid.files.project.value()["assets"]) {
        const AssetVersion& asset = library.assets().at(pin["id"].get<std::string>()).at(static_cast<int>(pin["version"].get<double>()));
        manifest["assets"].push_back(asset.entry);
        add("library/" + asset.entry["path"].get<std::string>(), asset.file);
    }
    for (const Json& font : library.theme()["fonts"]) add("library/" + font.get<std::string>(), library.assets_folder() / path_from_utf8(font.get<std::string>()));
    if (!out.diagnostics.ok()) return out;
    const auto add_json = [&](const std::string& inside, const Json& value) {
        const std::string text = value.dump(2) + "\n";
        const auto bytes = std::as_bytes(std::span(text));
        entries.push_back({inside, {bytes.begin(), bytes.end()}});
    };
    add_json("library/manifest.json", manifest);

    Json contents = {{"kind", "package"}, {"project_id", out.project_id}, {"engine_version", engine_version()}, {"build_id", build_id()}, {"files", Json::array()}};
    for (const ZipEntry& entry : entries) contents["files"].push_back({{"path", entry.name}, {"bytes", entry.bytes.size()}, {"sha256", sha256_hex(entry.bytes)}});
    add_json("package.json", contents);

    const auto zip = make_zip(entries);
    if (!zip) return fail(out, Exit::file_error, "E_IO", "The package would be larger than 4 GB.");
    if (!write_file_atomic(folder / name, *zip)) return fail(out, Exit::file_error, "E_IO", "Cannot write \"" + name + "\".");
    std::error_code error;
    out.data = {{"files", entries.size()}, {"has_video", fs::exists(folder / "final" / "video.mp4", error)}, {"left_out", left_out}};
    out.outputs.push_back(output_of("package", name, *zip));
    return out;
}

Outcome run_timeline_validate(const Session& session, const Json& params) {
    Outcome out;
    const auto name = params["file"].get<std::string>();
    const fs::path file = path_from_utf8(name);
    if (session.workspace && !is_inside(*session.workspace, file)) return fail(out, Exit::not_permitted, "E_PATH_FORBIDDEN", "\"" + name + "\" is outside the workspace.");
    std::error_code error;
    if (!fs::is_regular_file(file, error)) return fail(out, Exit::not_found, "E_IO", "There is no file called \"" + name + "\".");
    const auto library = open_library(session, out);
    if (!library) return out;
    auto timeline = read_doc(file, name, out);
    if (!timeline) return out;
    std::optional<fs::path> folder;
    std::optional<JsonDoc> project;
    if (params.contains("project")) {
        folder = existing_folder(session, params["project"].get<std::string>(), out);
        if (folder) project = read_doc(*folder / "project.json", "project.json", out);
        if (!project) return out;
    }
    library->schemas().validate(*timeline, "timeline", out.diagnostics);
    if (project) library->schemas().validate(*project, "project", out.diagnostics);
    if (project && out.diagnostics.ok()) {
        out.project_id = project->value()["id"].get<std::string>();
        check_meaning({*folder, std::move(*project), *timeline}, *library, out.diagnostics);
    }
    if (!out.diagnostics.ok()) {
        out.exit_code = exit_code_for(out.diagnostics);
        return out;
    }
    const Json& value = timeline->value();
    // Said openly, so nobody takes "valid" to cover more than it does.
    out.data = {{"valid", true}, {"checked", folder ? "structure and meaning" : "structure only; pass --project to check names, times and values too"}, {"duration_ms", value["duration_ms"]}, {"shots", value["shots"].size()}, {"clips", value["clips"].size()}};
    return out;
}

}  // namespace ae
