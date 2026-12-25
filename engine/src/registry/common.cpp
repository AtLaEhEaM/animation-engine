#include "registry/common.h"

#include <algorithm>

#include "build_id.h"
#include "core/hash.h"

namespace ae {

const char* access_name(Access access) {
    switch (access) {
        case Access::read: return "read";
        case Access::write_project: return "write_project";
        case Access::render: return "render";
    }
    return "";
}

Outcome& fail(Outcome& outcome, int exit_code, const std::string& code, const std::string& message) {
    outcome.exit_code = exit_code;
    outcome.diagnostics.add(code, message);
    return outcome;
}

Outcome& fail_unknown(Outcome& outcome, const std::string& what, const std::string& wanted, const std::vector<std::string>& known) {
    outcome.exit_code = Exit::not_found;
    Diagnostic problem;
    problem.code = "E_REF_UNKNOWN";
    problem.message = "There is no " + what + " called \"" + wanted + "\".";
    suggest(problem, wanted, known);
    outcome.diagnostics.add(std::move(problem));
    return outcome;
}

int exit_code_for(const Diagnostics& diagnostics) {
    const auto all = [&](std::string_view code) {
        return std::all_of(diagnostics.errors().begin(), diagnostics.errors().end(), [&](const Diagnostic& d) { return d.code == code; });
    };
    return all("E_IO") ? Exit::file_error : all("E_PATH_FORBIDDEN") ? Exit::not_permitted : Exit::invalid;
}

std::optional<Library> open_library(const Session& session, Outcome& outcome) {
    auto library = Library::load(session.home, session.assets, outcome.diagnostics);
    if (!library) outcome.exit_code = exit_code_for(outcome.diagnostics);
    return library;
}

std::optional<fs::path> existing_folder(const Session& session, const std::string& name, Outcome& outcome) {
    const fs::path folder = path_from_utf8(name);
    std::error_code error;
    if (session.workspace && !is_inside(*session.workspace, folder)) fail(outcome, Exit::not_permitted, "E_PATH_FORBIDDEN", "\"" + name + "\" is outside the workspace.");
    else if (!fs::is_directory(folder, error)) fail(outcome, Exit::not_found, "E_IO", "There is no folder called \"" + name + "\".");
    else return folder;
    return std::nullopt;
}

namespace {

// Whether `folder` is in the engine's own folder, but not in its "jobs".
bool in_engine_folder(const fs::path& home, const fs::path& folder) {
    if (!is_inside(home, folder)) return false;
    std::error_code error;
    const fs::path inner = fs::weakly_canonical(folder, error).lexically_relative(fs::canonical(home, error));
    return inner.empty() || *inner.begin() != "jobs";
}

}  // namespace

std::optional<fs::path> new_folder(const Session& session, const std::string& name, Outcome& outcome) {
    const fs::path folder = path_from_utf8(name);
    std::error_code error;
    if (session.workspace && !is_inside(*session.workspace, folder)) fail(outcome, Exit::not_permitted, "E_PATH_FORBIDDEN", "\"" + name + "\" is outside the workspace.");
    else if (has_reserved_name(path_to_utf8(folder))) fail(outcome, Exit::not_permitted, "E_PATH_FORBIDDEN", "\"" + name + "\" has a name that Windows reserves for devices.");
    // Making a video never changes the engine.
    else if (in_engine_folder(session.home, folder))
        fail(outcome, Exit::not_permitted, "E_PATH_FORBIDDEN", "Inside the engine's own folder, projects belong in \"jobs\". Use \"jobs/" + path_to_utf8(folder.filename()) + "\" there, or a folder elsewhere.");
    else if (fs::exists(folder, error) && !(fs::is_directory(folder, error) && fs::is_empty(folder, error))) fail(outcome, Exit::file_error, "E_IO", "\"" + name + "\" already exists. Choose another name; nothing was changed.");
    else return folder;
    return std::nullopt;
}

std::optional<CheckedProject> check_project(const Session& session, const std::string& folder_name, Outcome& outcome) {
    const auto folder = existing_folder(session, folder_name, outcome);
    if (!folder) return std::nullopt;
    auto library = open_library(session, outcome);
    if (!library) return std::nullopt;
    auto valid = validate_project(*folder, *library, outcome.diagnostics);
    if (!valid) {
        outcome.exit_code = exit_code_for(outcome.diagnostics);
        return std::nullopt;
    }
    outcome.project_id = valid->files.project.value()["id"].get<std::string>();
    return CheckedProject{std::move(*library), std::move(*valid)};
}

Json output_of(const char* kind, const std::string& path, std::span<const std::byte> bytes) { return {{"kind", kind}, {"path", path}, {"bytes", bytes.size()}, {"sha256", sha256_hex(bytes)}}; }

bool write_json(const fs::path& path, const Json& value) {
    const std::string text = value.dump(2) + "\n";
    return write_file_atomic(path, std::as_bytes(std::span(text)));
}

std::string blend2d_name() {
    BLRuntimeBuildInfo build{};
    BLRuntime::query_build_info(&build);
    return "Blend2D " + std::to_string(build.major_version) + "." + std::to_string(build.minor_version) + "." + std::to_string(build.patch_version);
}

const char* build_id() { return AE_BUILD_ID; }

}  // namespace ae
