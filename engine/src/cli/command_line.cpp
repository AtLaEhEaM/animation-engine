#include "cli/command_line.h"

namespace ae {
namespace {

const char* about_group(const std::string& word) {
    static const std::map<std::string, const char*> all = {{"schema", "File formats"}, {"scene", "Environments, and pictures of a project"}, {"character", "What characters can do"}, {"assets", "The library of pictures and sounds"},
                                                           {"project", "Make, check and pack project folders"}, {"timeline", "Work with a project's timeline"}, {"audio", "Work with a project's sound"}, {"render", "Make videos"}};
    return all.at(word);
}

// Numbers are parsed here and checked with everything else against the operation's schema. What does not
// look like a number stays text, so that the check names it.
Json typed(const std::string& text, const std::string& type) {
    if (type != "integer" && type != "number") return text;
    const Json value = Json::parse(text, nullptr, false);
    return value.is_number() ? value : Json(text);
}

}  // namespace

CommandLine::CommandLine(CLI::App& app) {
    std::map<std::string, CLI::App*> groups;
    for (const Operation& operation : operations()) {
        CLI::App* parent = &app;
        if (operation.command.size() > 1) {
            CLI::App*& group = groups[operation.command[0]];
            if (!group) group = app.add_subcommand(operation.command[0], about_group(operation.command[0]))->require_subcommand(1);
            parent = group;
        }
        Command& command = commands_.emplace_back(Command{&operation, parent->add_subcommand(operation.command.back(), operation.description), {}});
        for (const Parameter& each : operation.params) {
            std::string about = each.schema["description"].get<std::string>();
            if (each.schema.contains("enum")) {
                about += " One of:";
                for (const Json& value : each.schema["enum"]) about += " " + value.get<std::string>();
                about += ".";
            }
            if (each.schema.contains("default")) about += " Default: " + (each.schema["default"].is_string() ? each.schema["default"].get<std::string>() : each.schema["default"].dump()) + ".";
            command.app->add_option(each.cli, command.values[each.name], about)->required(each.required);
        }
    }
}

const Operation* CommandLine::chosen() const {
    for (const Command& command : commands_)
        if (command.app->parsed()) return command.operation;
    return nullptr;
}

Json CommandLine::params() const {
    Json out = Json::object();
    for (const Command& command : commands_) {
        if (!command.app->parsed()) continue;
        for (const Parameter& each : command.operation->params)
            if (command.app->count(each.cli) > 0) out[each.name] = typed(command.values.at(each.name), each.schema["type"].get<std::string>());
    }
    return out;
}

CLI::App* CommandLine::subcommand(const std::string& operation) const {
    for (const Command& command : commands_)
        if (command.operation->name == operation) return command.app;
    return nullptr;
}

}  // namespace ae
