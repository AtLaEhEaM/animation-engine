// Every operation the engine offers, registered once. The command line, the JSON-RPC API (rpc/serve.h), the
// capability manifest and, through it, the MCP tools and the reference documentation all come from this list.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "compile/library.h"
#include "core/diagnostics.h"
#include "render/renderer.h"

namespace ae {

enum class Access { read, write_project, render };

inline constexpr const char* kApiVersion = "1.0";

struct Session {
    fs::path home;                 // Where templates/ is.
    fs::path assets;               // Empty means home/assets.
    std::optional<fs::path> workspace;  // Projects must be inside. Without one, each project is its own workspace.
    std::string renderer = "auto";  // Who draws: "gpu", "cpu", or "auto" for the GPU if there is a real one.
    // A program of the user's choice, so it belongs to whoever starts the engine and is never a parameter.
    std::string ffmpeg;
    std::function<void(const Json&)> log;  // Called with progress, if set.
    // Called once a render has an ID and can be inspected and cancelled, if set.
    std::function<void(const std::string& render_id, const std::string& project_id)> render_started;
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

struct Parameter {
    std::string name;
    std::string cli;  // "--at" for an option, or "dir" for something named by its place.
    Json schema;      // With a description, and a default if there is one.
    bool required = false;
};

struct Operation {
    std::string name;
    std::vector<std::string> command;  // The words after "animator".
    std::string mcp_tool;              // Empty if it is not offered through MCP.
    Access access;
    std::string description;
    std::vector<Parameter> params;
    Json result;   // A JSON Schema of the data.
    Json example;  // Parameters. A test runs it on a project called "my_video".
    std::function<Outcome(const Session&, const Json& params)> run;
    bool renders_video = false;  // Takes long, so the API answers before it is finished.

    std::string cli() const;  // As one would type it.
    Json params_schema() const;
};

// Exit codes of SPEC.md section 10.2.
enum Exit : int { ok = 0, internal_error = 1, bad_usage = 2, invalid = 3, not_found = 4, render_failed = 5, file_error = 6, tool_failed = 7, not_permitted = 8, cancelled = 9 };

const std::vector<Operation>& operations();

const Operation* find_operation(const std::string& name);

// Checks the parameters, fills in the defaults, runs one operation and wraps the outcome in the envelope of result.schema.json.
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

// Opens the graphics card on this thread, which must be the main one, and keeps it open as long as the result
// lives. Null if there is none or the session does not want it.
std::shared_ptr<GpuDevice> keep_graphics_open(const Session& session);

const char* engine_version();

}  // namespace ae
