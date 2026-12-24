// Loading and validation. Pass one checks the files against the JSON Schemas; pass two checks meaning:
// that names exist, values fit their properties, times resolve and media files are what they claim.
#pragma once

#include <map>
#include <optional>
#include <string>

#include "compile/library.h"
#include "core/json_doc.h"

namespace ae {

struct ProjectFiles {
    fs::path folder;
    JsonDoc project;
    JsonDoc timeline;
};

// A project that passed both passes.
struct ValidProject {
    ProjectFiles files;
    // Start of every shot, clip and audio item in milliseconds, with references resolved.
    std::map<std::string, std::int64_t> start_ms;
};

// Reads <folder>/project.json and the timeline it names, and runs pass one.
std::optional<ProjectFiles> load_project(const fs::path& folder, const Library& library, Diagnostics& diagnostics);
// Pass one for documents already in memory.
bool check_structure(const ProjectFiles& files, const Library& library, Diagnostics& diagnostics);
// Pass two.
std::optional<ValidProject> check_meaning(ProjectFiles files, const Library& library, Diagnostics& diagnostics);

// Both passes.
std::optional<ValidProject> validate_project(const fs::path& folder, const Library& library, Diagnostics& diagnostics);

// The layer an object is drawn on when it does not name one.
std::string default_layer(const Json& object);
// Splits "main_monitor#screen" into its object and part. The part is empty if there is none.
std::pair<std::string, std::string> split_ref(const std::string& ref);

}  // namespace ae
