#include "core/font_metrics.h"

#include <algorithm>
#include <string>

namespace ae {
namespace {

// Big-endian numbers of a file. Reading outside it gives 0.
class Bytes {
public:
    explicit Bytes(std::span<const std::byte> data) : data_(data) {}
    std::uint32_t u8(std::size_t at) const { return at < data_.size() ? std::to_integer<std::uint32_t>(data_[at]) : 0; }
    std::uint32_t u16(std::size_t at) const { return u8(at) << 8 | u8(at + 1); }
    std::uint32_t u32(std::size_t at) const { return u16(at) << 16 | u16(at + 2); }

    std::size_t table(std::string_view name) const {
        const std::uint32_t count = u16(4);
        for (std::uint32_t i = 0; i < count; ++i) {
            const std::size_t entry = 12 + 16 * static_cast<std::size_t>(i);
            std::string tag;
            for (std::size_t c = 0; c < 4; ++c) tag += static_cast<char>(u8(entry + c));
            if (tag == name) return u32(entry + 8);
        }
        return 0;
    }

private:
    std::span<const std::byte> data_;
};

constexpr std::uint32_t kLastCodePoint = 0x10FFFF;

// Glyph numbers by character, from a table of format 12, which all bundled fonts have.
std::map<std::uint32_t, std::uint32_t> glyphs(const Bytes& file, std::size_t cmap) {
    std::map<std::uint32_t, std::uint32_t> out;
    for (std::uint32_t i = 0; i < file.u16(cmap + 2); ++i) {
        const std::size_t table = cmap + file.u32(cmap + 4 + 8 * static_cast<std::size_t>(i) + 4);
        if (file.u16(table) != 12) continue;
        const std::uint32_t groups = std::min<std::uint32_t>(file.u32(table + 12), 0xFFFF);
        for (std::uint32_t g = 0; g < groups; ++g) {
            const std::size_t group = table + 16 + 12 * static_cast<std::size_t>(g);
            const std::uint32_t first = file.u32(group);
            const std::uint32_t last = std::min(file.u32(group + 4), kLastCodePoint);
            const std::uint32_t glyph = file.u32(group + 8);
            for (std::uint32_t c = first; c <= last && c - first < 0xFFFF; ++c) out.emplace(c, glyph + (c - first));
        }
        break;
    }
    return out;
}

}  // namespace

std::vector<std::uint32_t> code_points(std::string_view text) {
    std::vector<std::uint32_t> out;
    for (const char c : text) {
        const auto byte = static_cast<unsigned char>(c);
        if (byte < 0x80) out.push_back(byte);
        else if (byte >= 0xF0) out.push_back(byte & 0x07u);
        else if (byte >= 0xE0) out.push_back(byte & 0x0Fu);
        else if (byte >= 0xC0) out.push_back(byte & 0x1Fu);
        else if (!out.empty()) out.back() = out.back() << 6 | (byte & 0x3Fu);
    }
    return out;
}

std::optional<FontMetrics> FontMetrics::read(std::span<const std::byte> data) {
    const Bytes file(data);
    const std::size_t head = file.table("head");
    const std::size_t hhea = file.table("hhea");
    const std::size_t hmtx = file.table("hmtx");
    const std::size_t cmap = file.table("cmap");
    const double em = file.u16(head + 18);
    const std::uint32_t count = file.u16(hhea + 34);
    if (head == 0 || hhea == 0 || hmtx == 0 || cmap == 0 || em < 1.0 || count == 0) return std::nullopt;
    FontMetrics out;
    // Glyphs past the last width share it.
    for (const auto& [character, glyph] : glyphs(file, cmap)) out.widths_.emplace(character, file.u16(hmtx + 4 * static_cast<std::size_t>(std::min(glyph, count - 1))) / em);
    if (out.widths_.empty()) return std::nullopt;
    return out;
}

double FontMetrics::width(std::uint32_t code_point) const {
    const auto found = widths_.find(code_point);
    return found == widths_.end() ? 0.5 : found->second;
}

double FontMetrics::width(std::string_view text) const {
    double out = 0.0;
    for (const std::uint32_t c : code_points(text)) out += width(c);
    return out;
}

}  // namespace ae
