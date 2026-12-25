// Values that change over time. A track holds every change to one property of one object, sorted, so its
// value at any time is found directly, without looking at earlier frames (SPEC.md section 6.3).
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "compile/catalog.h"
#include "core/easing.h"
#include "core/time.h"

namespace ae {

struct Vec2 {
    double x = 0.0;
    double y = 0.0;
    bool operator==(const Vec2&) const = default;
};

struct Color {
    std::uint32_t argb = 0xFF000000u;
    bool operator==(const Color&) const = default;
};
// Accepts #RRGGBB and #RRGGBBAA. The text must already be valid.
Color parse_color(const std::string& text);

using Value = std::variant<double, Vec2, Color, bool, std::string, std::vector<Vec2>>;

enum class Mix { linear, oklab, shortest_angle, discrete };

// Both values must hold the same type, and lists of points the same number of points.
// Progress outside 0..1, from an easing that overshoots, continues past the ends.
Value mix(Mix how, const Value& from, const Value& to, double progress);

struct Segment {
    Ticks start = 0;
    Ticks end = 0;
    Value from;
    Value to;  // Also the value after the end, until the next segment.
    Easing easing;
    Mix mix = Mix::linear;
};

struct Track {
    std::string property;
    std::vector<Segment> segments;  // Sorted by start; they may touch but not overlap.

    // What an easing that overshoots may not go beyond.
    double minimum = -catalog::kMaxMagnitude;
    double maximum = catalog::kMaxMagnitude;

    // Nothing before the first segment, when the object's own value still applies.
    std::optional<Value> at(Ticks time) const;
};

// The parts of a clip's JSON. All of it must already be valid.
Value parse_value(const Json& value, catalog::ValueType type);
Easing parse_easing(const Json& easing);
Mix parse_mix(const std::string& interpolation, const catalog::Property& property);

}  // namespace ae
