#pragma once

#include <cstdint>
#include <string>

#include "registry/operations.h"

namespace ae {

// Shows a project in a window until it is closed. `outcome` receives the reason if it cannot start.
// Left/Right step one frame, with Shift one second; Home/End jump; R reloads the files; Esc closes.
void show_preview_window(const Session& session, const std::string& folder, std::int64_t at_ms, Outcome& outcome);

}  // namespace ae
