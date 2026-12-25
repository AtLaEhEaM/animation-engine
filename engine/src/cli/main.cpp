#include <iostream>
#include <sstream>

#include <CLI/CLI.hpp>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif

#include "cli/preview_window.h"
#include "registry/operations.h"

namespace {

using namespace ae;

fs::path executable_folder() {
#ifdef _WIN32
    std::wstring name(32768, L'\0');
    name.resize(GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size())));
    return fs::path(name).parent_path();
#else
    std::error_code error;
    return fs::read_symlink("/proc/self/exe", error).parent_path();
#endif
}

void print_human(std::ostream& out, const Json& envelope) {
    for (const char* list : {"errors", "warnings"}) {
        if (!envelope.contains(list)) continue;
        for (const Json& item : envelope[list]) {
            out << item["code"].get<std::string>();
            if (item.contains("file")) out << "  " << item["file"].get<std::string>();
            if (item.contains("line")) out << ":" << item["line"] << ":" << item["column"];
            out << "\n    " << item["message"].get<std::string>();
            if (item.contains("suggestion")) out << " " << item["suggestion"].get<std::string>();
            out << "\n";
        }
    }
    if (!envelope["ok"].get<bool>()) {
        out << "Failed with " << envelope["errors"].size() << " error(s).\n";
        return;
    }
    for (const Json& file : envelope["outputs"]) out << "Wrote " << file["path"].get<std::string>() << "\n";
    out << envelope["data"].dump(2) << "\nOK\n";
}

int finish(const Result& result, bool human) {
    if (human) print_human(std::cout, result.envelope);
    else std::cout << result.envelope.dump(2, ' ', false, Json::error_handler_t::replace) << "\n";
    std::cout.flush();
    return result.exit_code;
}

int run(int argc, char** argv) {
    CLI::App app{"Animation Engine " + std::string(engine_version()) + ". Prints one JSON document; --human prints text instead."};
    argv = app.ensure_utf8(argv);
    app.fallthrough();
    app.require_subcommand(1);

    bool human = false;
    std::string home, assets, workspace, allow, project, out, profile = "final", renderer = "auto";
    std::int64_t at_ms = 0;
    bool window = false;
    app.add_flag("--human", human, "Print readable text instead of JSON");
    app.add_option("--home", home, "Folder that holds templates/ and assets/ (default: found from the program's own location)");
    app.add_option("--assets", assets, "Asset library to use instead of <home>/assets");
    app.add_option("--workspace", workspace, "Refuse projects outside this folder");
    app.add_option("--allow", allow, "Comma-separated access classes: read, write_project, render (default: all three)");

    app.add_option("--renderer", renderer, "Who draws: gpu, cpu, or auto, which is the GPU if there is one (default)");

    CLI::App* info = app.add_subcommand("info", "Show version, folders, environments and operations");
    CLI::App* gpu_check = app.add_subcommand("gpu-check", "Compare the GPU with the CPU: looks, repeatability and speed");
    gpu_check->add_option("dir", project, "Project folder")->required();
    CLI::App* project_group = app.add_subcommand("project", "Work with a project folder")->require_subcommand(1);
    CLI::App* validate = project_group->add_subcommand("validate", "Check a project and report every problem");
    validate->add_option("dir", project, "Project folder")->required();
    CLI::App* timeline_group = app.add_subcommand("timeline", "Work with a project's timeline")->require_subcommand(1);
    CLI::App* resolve = timeline_group->add_subcommand("resolve", "Print the final time of every shot, clip, audio item and event");
    resolve->add_option("dir", project, "Project folder")->required();
    CLI::App* scene_group = app.add_subcommand("scene", "Look at scenes")->require_subcommand(1);
    CLI::App* preview = scene_group->add_subcommand("preview", "Draw one moment of a project as a PNG");
    preview->add_option("dir", project, "Project folder")->required();
    preview->add_option("--at", at_ms, "Time in milliseconds");
    preview->add_option("--profile", profile, "draft (640x360), preview (960x540) or final (1920x1080). Vertical projects are turned: 1080x1920");
    preview->add_option("--out", out, "PNG path inside the project folder (default: previews/frame_<ms>.png)");
    preview->add_flag("--window", window, "Open a window instead of writing a file. Arrow keys move in time, R reloads, Esc closes");

    try {
        app.parse(argc, argv);
    } catch (const CLI::CallForHelp&) {
        std::cout << app.help();
        return 0;
    } catch (const CLI::ParseError& error) {
        return finish(usage_error(error.what()), human);
    }

    Session session;
    if (!home.empty()) {
        session.home = path_from_utf8(home);
    } else if (const auto found = Library::find_home(executable_folder())) {
        session.home = *found;
    } else {
        return finish(usage_error("Cannot find the engine's templates folder. Pass --home <folder>."), human);
    }
    if (!assets.empty()) session.assets = path_from_utf8(assets);
    if (!workspace.empty()) session.workspace = path_from_utf8(workspace);
    if (renderer != "auto" && renderer != "gpu" && renderer != "cpu") return finish(usage_error("The renderer must be auto, gpu or cpu."), human);
    session.renderer = renderer;
    if (app.count("--allow") > 0) {
        session.allowed.clear();
        std::istringstream names(allow);
        for (std::string name; std::getline(names, name, ',');) {
            if (name == "read") session.allowed.push_back(Access::read);
            else if (name == "write_project") session.allowed.push_back(Access::write_project);
            else if (name == "render") session.allowed.push_back(Access::render);
            else return finish(usage_error("There is no access class called \"" + name + "\"."), human);
        }
    }

    if (info->parsed()) return finish(run_operation(session, "engine.info", Json::object()), human);
    if (gpu_check->parsed()) return finish(run_operation(session, "engine.gpu_check", {{"project", project}}), human);
    if (validate->parsed()) return finish(run_operation(session, "project.validate", {{"project", project}}), human);
    if (resolve->parsed()) return finish(run_operation(session, "timeline.resolve", {{"project", project}}), human);
    if (window) {
        return finish(run_custom(session, "scene.preview", [&](Outcome& outcome) { show_preview_window(session, project, at_ms, outcome); }), human);
    }
    Json params = {{"project", project}, {"at_ms", at_ms}, {"profile", profile}};
    if (!out.empty()) params["out"] = out;
    return finish(run_operation(session, "scene.preview", params), human);
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);  // Plain \n, so output is the same on every system.
    SetConsoleOutputCP(CP_UTF8);
#endif
    try {
        return run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << Json{{"level", "error"}, {"message", error.what()}}.dump() << "\n";
        return Exit::internal_error;
    }
}
