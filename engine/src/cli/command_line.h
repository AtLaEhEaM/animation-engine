// Turns the registry's operations into subcommands with options.
#pragma once

#include <deque>
#include <map>
#include <string>

#include <CLI/CLI.hpp>

#include "registry/operations.h"

namespace ae {

class CommandLine {
public:
    explicit CommandLine(CLI::App& app);

    // After parsing: the operation that was asked for, or null, and its parameters as they were typed.
    const Operation* chosen() const;
    Json params() const;
    // The subcommand of an operation, for options that only the command line has.
    CLI::App* subcommand(const std::string& operation) const;

private:
    struct Command {
        const Operation* operation;
        CLI::App* app;
        std::map<std::string, std::string> values;
    };
    std::deque<Command> commands_;  // Options point into it, so it must not move its items.
};

}  // namespace ae
