// Time is a whole number of ticks. One tick divides milliseconds, all supported frame rates and
// audio sample rates exactly, so nothing drifts (SPEC.md decision D4).
#pragma once

#include <cstdint>

namespace ae {

using Ticks = std::int64_t;

inline constexpr Ticks kTicksPerSecond = 705'600'000;
inline constexpr Ticks kTicksPerMs = kTicksPerSecond / 1000;

constexpr Ticks ticks_from_ms(std::int64_t ms) { return ms * kTicksPerMs; }

struct FrameRate {
    std::int64_t num = 30;
    std::int64_t den = 1;
};

// Frame n is sampled at exactly n * den / num seconds.
constexpr Ticks frame_time(std::int64_t frame, FrameRate fps) { return frame * fps.den * kTicksPerSecond / fps.num; }

constexpr std::int64_t frame_count(std::int64_t duration_ms, FrameRate fps) {
    const std::int64_t per = fps.den * 1000;
    return (duration_ms * fps.num + per - 1) / per;
}

// The last frame sampled at or before the given time.
constexpr std::int64_t frame_at(std::int64_t ms, FrameRate fps) { return ms * fps.num / (fps.den * 1000); }

}  // namespace ae
