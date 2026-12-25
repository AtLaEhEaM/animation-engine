// Every operation the engine offers, registered once. The command line runs them from here; the JSON-RPC
// API and the capability manifest (Phase 6) will read the same list.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "compile/library.h"
#include "core/diagnostics.h"
#include "render/renderer.h"

namespace ae {

enum class Access { read, write_project, render };

struct Session {
    fs::path home;                 // Where templates/ is.
    fs::path assets;               // Empty means home/assets.
    std::optional<fs::path> workspace;  // Projects must be inside. Without one, each project is its own workspace.
    std::string renderer = "auto";  // Who draws: "gpu", "cpu", or "auto" for the GPU if there is a real one.
    std::function<void(const Json&)> log;  // Called with progress, if set.
    std::vector<Access> allowed = {Access::read, Access::write_project, Access::render};
};

struct Outcome {
    int exit_code = 0;
    std::string project_id;
    std::string render_id;
    Json data = Json::object();
    Json outputs = Json::array();
    Diagnostics diagnostics;
};

struct Operation {
    std::string name;
    std::string cli;
    Access access;
    std::string description;
    std::function<Outcome(const Session&, const Json& params)> run;
};

// Exit codes of SPEC.md section 10.2.
enum Exit : int { ok = 0, internal_error = 1, bad_usage = 2, invalid = 3, not_found = 4, render_failed = 5, file_error = 6, tool_failed = 7, not_permitted = 8, cancelled = 9 };

const std::vector<Operation>& operations();

// Runs one operation and wraps the outcome in the envelope of result.schema.json.
struct Result {
    int exit_code = 0;
    Json envelope;
};
Result run_operation(const Session& session, const std::string& name, const Json& params);
// The same, with permission checks and error handling, for an interactive form of an operation.
Result run_custom(const Session& session, const std::string& name, const std::function<void(Outcome&)>& body);
// The envelope for a command that never reached an operation, such as a misspelt one.
Result usage_error(const std::string& message);

// A project ready to draw, or nothing with the reasons in `outcome`. Used by the preview window too.
std::optional<Renderer> open_project(const Session& session, const std::string& folder, Outcome& outcome);

// Which backend draws for this renderer, for results and logs.
Json describe_renderer(const Renderer& renderer);

const char* engine_version();

}  // namespace ae
