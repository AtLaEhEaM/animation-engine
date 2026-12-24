#include "render/text_layout.h"

#include <algorithm>

namespace ae {

double measure(const BLFont& font, const std::string& text) {
    if (text.empty()) return 0.0;
    BLGlyphBuffer buffer;
    buffer.set_utf8_text(text.data(), text.size());
    BLTextMetrics metrics{};
    font.get_text_metrics(buffer, metrics);
    return metrics.advance.x;
}

TextLayout lay_out(const BLFont& font, const TextData& text) {
    TextLayout out;
    const auto add_line = [&](std::string line) {
        const double width = measure(font, line);
        out.lines.push_back({std::move(line), width});
    };

    std::string paragraph;
    const auto finish_paragraph = [&] {
        if (text.max_width <= 0.0 || measure(font, paragraph) <= text.max_width) {
            add_line(std::move(paragraph));
        } else {
            std::string line;
            for (std::size_t at = 0; at <= paragraph.size();) {
                const std::size_t space = std::min(paragraph.find(' ', at), paragraph.size());
                const std::string word = paragraph.substr(at, space - at);
                const std::string longer = line.empty() ? word : line + " " + word;
                if (!line.empty() && measure(font, longer) > text.max_width) {
                    add_line(std::move(line));
                    line = word;
                } else {
                    line = longer;
                }
                at = space + 1;
            }
            add_line(std::move(line));
        }
        paragraph.clear();
    };
    for (const char c : text.text) {
        if (c == '\n') finish_paragraph();
        else if (c == '\t') paragraph += "    ";
        else if (c != '\r') paragraph += c;
    }
    finish_paragraph();

    for (const TextLine& line : out.lines) out.width = std::max(out.width, line.width);
    if (text.max_width > 0.0) out.width = text.max_width;
    out.height = static_cast<double>(out.lines.size()) * text.line_height;
    return out;
}

}  // namespace ae
