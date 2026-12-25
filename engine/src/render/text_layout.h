#pragma once

#include <string>
#include <string_view>
#include <vector>

#include <blend2d/blend2d.h>

#include "compile/scene.h"

namespace ae {

struct TextLine {
    std::string text;
    double width = 0.0;
};

// Lines of a text block, broken at newlines and, if max_width is set, between words. A single word wider
// than max_width keeps its own line and sticks out.
struct TextLayout {
    std::vector<TextLine> lines;
    double width = 0.0;  // max_width if set, otherwise the widest line.
    double height = 0.0;
};

// The outlines of one line of UTF-8, with its baseline starting at 0, 0.
BLPath letter_outlines(const BLFont& font, std::string_view line);
double measure(const BLFont& font, const std::string& text);
// How many characters of the layout to show for a `reveal` from 0 to 1.
std::size_t shown_characters(const TextLayout& layout, double reveal);
// The length in bytes of the first `left` characters of a line, which are taken off `left`.
std::size_t bytes_of_characters(const std::string& line, std::size_t& left);
TextLayout lay_out(const BLFont& font, const TextData& text);

}  // namespace ae
