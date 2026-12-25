// Runs another program with a list of arguments, never through a shell.
#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "core/files.h"

namespace ae {

class Process {
public:
    // Starts `program`. What it prints goes to the two files, so it can never block on a full pipe. Without
    // `with_input` its input is empty. Gives nothing, with the reason in `why_not`, if it does not start.
    static std::optional<Process> start(const fs::path& program, const std::vector<std::string>& arguments, const fs::path& output, const fs::path& errors, bool with_input, std::string& why_not);
    ~Process();  // Stops the program if it still runs.
    Process(Process&&) noexcept;
    Process& operator=(Process&&) noexcept;

    // Writes to the program's input. False if the program no longer reads it.
    bool write(std::span<const std::byte> bytes);
    // Ends the input, waits, and returns the exit code (-1 if the program was stopped from outside).
    int finish();

private:
    struct State;
    explicit Process(std::unique_ptr<State> state);
    std::unique_ptr<State> state_;
};

int own_process_id();
bool process_is_running(int id);

}  // namespace ae
