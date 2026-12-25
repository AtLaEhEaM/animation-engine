// The widths of a font's characters, read straight from the font file, so that layouts can be computed
// without a renderer and come out the same everywhere.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace ae {

// The characters of a UTF-8 text.
std::vector<std::uint32_t> code_points(std::string_view text);

class FontMetrics {
public:
    // Reads a TrueType or OpenType file. Nothing if it is damaged or has no Unicode table.
    static std::optional<FontMetrics> read(std::span<const std::byte> file);

    // The width of a text at size 1, without kerning. A character the font lacks counts as half a unit.
    double width(std::string_view text) const;
    double width(std::uint32_t code_point) const;

private:
    std::map<std::uint32_t, double> widths_;
};

}  // namespace ae
