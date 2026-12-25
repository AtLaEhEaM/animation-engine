#include "render/text_layout.h"

#include <algorithm>
#include <stdexcept>

namespace ae {

double measure(const BLFont& font, const std::string& text) {
    if (text.empty()) return 0.0;
    BLGlyphBuffer buffer;
    buffer.set_utf8_text(text.data(), text.size());
    BLTextMetrics metrics{};
    font.get_text_metrics(buffer, metrics);
    return metrics.advance.x;
}

namespace {
// In UTF-8, every byte but the first of a character looks like 10xxxxxx.
bool starts_character(char c) { return (static_cast<unsigned char>(c) & 0xC0u) != 0x80u; }
}  // namespace

BLPath letter_outlines(const BLFont& font, std::string_view line) {
    BLGlyphBuffer glyphs;
    glyphs.set_utf8_text(line.data(), line.size());
    BLPath path;
    if (font.shape(glyphs) != BL_SUCCESS || font.get_glyph_run_outlines(glyphs.glyph_run(), path) != BL_SUCCESS)
        throw std::runtime_error("A text could not be drawn.");
    return path;
}

std::size_t shown_characters(const TextLayout& layout, double reveal) {
    std::size_t count = 0;
    for (const TextLine& line : layout.lines) count += static_cast<std::size_t>(std::count_if(line.text.begin(), line.text.end(), starts_character));
    // The small addition keeps 0.3 of 10 characters at 3 despite rounding.
    return static_cast<std::size_t>(std::clamp(reveal, 0.0, 1.0) * static_cast<double>(count) + 1.0e-9);
}

std::size_t bytes_of_characters(const std::string& line, std::size_t& left) {
    std::size_t at = 0;
    for (; at < line.size(); ++at) {
        if (!starts_character(line[at])) continue;
        if (left == 0) break;
        --left;
    }
    return at;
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
