// What the operations share: opening projects, and turning problems into exit codes.
#pragma once

#include "registry/operations.h"

namespace ae {

const char* access_name(Access access);

Outcome& fail(Outcome& outcome, int exit_code, const std::string& code, const std::string& message);
// The same, naming the closest of the known names.
Outcome& fail_unknown(Outcome& outcome, const std::string& what, const std::string& wanted, const std::vector<std::string>& known);
int exit_code_for(const Diagnostics& diagnostics);

// The engine's read-only files, or nothing with the reasons in `outcome`.
std::optional<Library> open_library(const Session& session, Outcome& outcome);
// A folder that exists inside the workspace.
std::optional<fs::path> existing_folder(const Session& session, const std::string& name, Outcome& outcome);
// Where a new project may be made: a folder that is not there yet, or is empty.
std::optional<fs::path> new_folder(const Session& session, const std::string& name, Outcome& outcome);

struct CheckedProject {
    Library library;
    ValidProject valid;
};
// Loads and validates a project.
std::optional<CheckedProject> check_project(const Session& session, const std::string& folder_name, Outcome& outcome);

Json output_of(const char* kind, const std::string& path, std::span<const std::byte> bytes);
bool write_json(const fs::path& path, const Json& value);
std::string blend2d_name();
const char* build_id();

// ---- Operations, by file ----

// discovery.cpp
Outcome run_info(const Session& session, const Json& params);
Outcome run_capabilities(const Session& session, const Json& params);
Outcome run_schema_export(const Session& session, const Json& params);
Outcome run_scene_list(const Session& session, const Json& params);
Outcome run_character_actions(const Session& session, const Json& params);
Outcome run_assets_list(const Session& session, const Json& params);
Outcome run_assets_inspect(const Session& session, const Json& params);
// projects.cpp
Outcome run_project_create(const Session& session, const Json& params);
Outcome run_project_inspect(const Session& session, const Json& params);
Outcome run_project_migrate(const Session& session, const Json& params);
Outcome run_project_package(const Session& session, const Json& params);
Outcome run_timeline_validate(const Session& session, const Json& params);

// Names of the starting points in templates/projects, with what each is for.
std::map<std::string, std::string> project_templates(const Session& session);
// The graphics card, if there is a real one, otherwise what the CPU draws with.
Json describe_backend();

}  // namespace ae
