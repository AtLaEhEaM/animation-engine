#pragma once

#include <set>
#include <string>

#include "compile/project.h"
#include "render/renderer.h"

namespace ae::test {

inline const fs::path kRoot = AE_SOURCE_DIR;

inline Json read_json(const fs::path& path) {
    const auto bytes = read_file(path);
    if (!bytes) throw std::runtime_error("cannot read " + path_to_utf8(path));
    return Json::parse(as_text(*bytes));
}

inline const Library& library() {
    static const Library loaded = [] {
        Diagnostics diagnostics;
        auto library = Library::load(kRoot, {}, diagnostics);
        if (!library) throw std::runtime_error(diagnostics.errors().front().message);
        return std::move(*library);
    }();
    return loaded;
}

// Runs both validation passes on documents in memory, with media read from `folder`.
inline std::optional<ValidProject> check(Json project, Json timeline, const fs::path& folder, Diagnostics& diagnostics) {
    ProjectFiles files{folder, JsonDoc::from_value(std::move(project), "project.json"), JsonDoc::from_value(std::move(timeline), "timeline/timeline.json")};
    if (!check_structure(files, library(), diagnostics)) return std::nullopt;
    return check_meaning(std::move(files), library(), diagnostics);
}

inline std::set<std::string> error_codes(const Diagnostics& diagnostics) {
    std::set<std::string> out;
    for (const Diagnostic& error : diagnostics.errors()) out.insert(error.code);
    return out;
}

inline Renderer renderer_for(Json project, Json timeline, const fs::path& folder = kRoot / "examples/studio_frame", std::shared_ptr<GpuDevice> gpu = nullptr) {
    Diagnostics diagnostics;
    const auto valid = check(std::move(project), std::move(timeline), folder, diagnostics);
    if (!valid) throw std::runtime_error(diagnostics.errors().front().code + ": " + diagnostics.errors().front().message);
    auto compiled = compile_project(*valid, library());
    auto resources = Resources::load(*compiled, *valid, diagnostics);
    if (!resources) throw std::runtime_error(diagnostics.errors().front().code + ": " + diagnostics.errors().front().message);
    return Renderer(std::move(compiled), std::move(resources), std::move(gpu));
}

inline Renderer open_example(const std::string& name, std::shared_ptr<GpuDevice> gpu = nullptr) {
    const fs::path folder = kRoot / "examples" / name;
    return renderer_for(read_json(folder / "project.json"), read_json(folder / "timeline/timeline.json"), folder, std::move(gpu));
}

// At the size the project is made for.
inline BLImage full_size(const Renderer& renderer, std::int64_t frame) { return renderer.render(frame, static_cast<int>(renderer.project().width), static_cast<int>(renderer.project().height)); }

inline Json studio_project() { return read_json(kRoot / "examples/studio_frame/project.json"); }
inline Json studio_timeline() { return read_json(kRoot / "examples/studio_frame/timeline/timeline.json"); }

}  // namespace ae::test
