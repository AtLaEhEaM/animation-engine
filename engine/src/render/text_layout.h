#pragma once

#include <string>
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

double measure(const BLFont& font, const std::string& text);
TextLayout lay_out(const BLFont& font, const TextData& text);

}  // namespace ae
