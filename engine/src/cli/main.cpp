#include <iostream>
#include <sstream>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#include <windows.h>
#endif

#include "cli/command_line.h"
#include "cli/preview_window.h"
#include "registry/operations.h"
#include "rpc/serve.h"

namespace {

using namespace ae;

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
    CLI::App app{"Animation Engine " + std::string(engine_version()) + ". Prints one JSON document; --human prints text instead. Start with \"animator info\"."};
    argv = app.ensure_utf8(argv);
    app.fallthrough();
    app.require_subcommand(1);

    bool human = false;
    bool window = false;
    std::string home, assets, workspace, allow, ffmpeg, renderer = "auto";
    app.add_flag("--human", human, "Print readable text instead of JSON");
    app.add_option("--home", home, "Folder that holds templates/ and assets/ (default: found from the program's own location)");
    app.add_option("--assets", assets, "Asset library to use instead of <home>/assets");
    app.add_option("--workspace", workspace, "Refuse projects outside this folder");
    app.add_option("--allow", allow, "Comma-separated access classes: read, write_project, render (default: all three)");
    app.add_option("--renderer", renderer, "Who draws: gpu, cpu, or auto, which is the GPU if there is one (default)");
    app.add_option("--ffmpeg", ffmpeg, "The FFmpeg program (default: tools/ffmpeg/bin in the engine's folder, then the PATH)");

    const CommandLine commands(app);
    commands.subcommand("scene.preview")->add_flag("--window", window, "Open a window instead of writing a file. Arrow keys move in time, R reloads, Esc closes");
    const CLI::App* serving = app.add_subcommand("serve", "Read JSON-RPC 2.0 requests from standard input, one per line, until it ends");

    try {
        app.parse(argc, argv);
    } catch (const CLI::CallForHelp&) {
        // Of the subcommand it was asked for.
        const CLI::App* asked = &app;
        while (!asked->get_subcommands().empty()) asked = asked->get_subcommands().front();
        std::cout << asked->help();
        return 0;
    } catch (const CLI::ParseError& error) {
        return finish(usage_error(error.what()), human);
    }

    Session session;
    if (!home.empty()) {
        session.home = path_from_utf8(home);
    } else if (const auto found = Library::find_home(executable_path().parent_path())) {
        session.home = *found;
    } else {
        return finish(usage_error("Cannot find the engine's templates folder. Pass --home <folder>."), human);
    }
    if (!assets.empty()) session.assets = path_from_utf8(assets);
    if (!workspace.empty()) {
        session.workspace = path_from_utf8(workspace);
        std::error_code error;
        if (!fs::is_directory(*session.workspace, error)) return finish(usage_error("The workspace \"" + workspace + "\" is not a folder."), human);
    }
    if (renderer != "auto" && renderer != "gpu" && renderer != "cpu") return finish(usage_error("The renderer must be auto, gpu or cpu."), human);
    session.renderer = renderer;
    session.ffmpeg = ffmpeg;
    session.log = [](const Json& line) { std::cerr << line.dump(-1, ' ', false, Json::error_handler_t::replace) << std::endl; };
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

    if (serving->parsed()) return serve(session, std::cin, std::cout);
    const Operation* operation = commands.chosen();
    const Json params = commands.params();
    if (window)
        return finish(run_custom(session, operation->name, [&](Outcome& outcome) {
            const Json at = params.value("at_ms", Json(0));
            if (!at.is_number_integer()) {
                outcome.exit_code = Exit::bad_usage;
                outcome.diagnostics.add("E_PARAMS", "The time must be a whole number of milliseconds.");
                return;
            }
            show_preview_window(session, params["project"].get<std::string>(), at.get<std::int64_t>(), outcome);
        }), human);
    return finish(run_operation(session, operation->name, params), human);
}

}  // namespace

int main(int argc, char** argv) {
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);  // Plain \n, so output is the same on every system.
    _setmode(_fileno(stdin), _O_BINARY);
    SetConsoleOutputCP(CP_UTF8);
#endif
    try {
        return run(argc, argv);
    } catch (const std::exception& error) {
        std::cerr << Json{{"level", "error"}, {"message", error.what()}}.dump() << "\n";
        return Exit::internal_error;
    }
}
