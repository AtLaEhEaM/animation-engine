#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace ae {

// One command of SVG path data: M and L use 2 numbers, Q 4, C 6 and Z none.
struct PathCommand {
    char kind;
    double v[6];
};

// Parses absolute M, L, C, Q and Z commands. On failure returns nothing and says why in `problem`.
std::optional<std::vector<PathCommand>> parse_svg_path(std::string_view text, std::string& problem);

}  // namespace ae
