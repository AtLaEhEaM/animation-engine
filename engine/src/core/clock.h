// The time of day, for reports and logs. Nothing that decides how a frame looks may use it.
#pragma once

#include <chrono>
#include <string>

namespace ae {

// Such as "2026-12-25T06:30:00Z".
std::string utc_timestamp(std::chrono::system_clock::time_point time = std::chrono::system_clock::now());

}  // namespace ae
