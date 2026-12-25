#include "core/zip.h"

#include <array>
#include <cstdint>

namespace ae {
namespace {

std::uint32_t crc32(std::span<const std::byte> bytes) {
    static const std::array<std::uint32_t, 256> table = [] {
        std::array<std::uint32_t, 256> out{};
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t value = i;
            for (int bit = 0; bit < 8; ++bit) value = (value >> 1) ^ ((value & 1u) ? 0xEDB88320u : 0u);
            out[i] = value;
        }
        return out;
    }();
    std::uint32_t crc = 0xFFFFFFFFu;
    for (const std::byte byte : bytes) crc = (crc >> 8) ^ table[(crc ^ std::to_integer<std::uint32_t>(byte)) & 0xFFu];
    return ~crc;
}

class Writer {
public:
    explicit Writer(std::vector<std::byte>& out) : out_(out) {}
    void u16(std::uint32_t value) {
        out_.push_back(static_cast<std::byte>(value & 0xFFu));
        out_.push_back(static_cast<std::byte>((value >> 8) & 0xFFu));
    }
    void u32(std::uint32_t value) {
        u16(value & 0xFFFFu);
        u16(value >> 16);
    }
    void text(const std::string& value) {
        for (const char c : value) out_.push_back(static_cast<std::byte>(c));
    }

private:
    std::vector<std::byte>& out_;
};

// What the header of a file and its line in the directory have in common.
void describe(Writer& to, std::uint32_t crc, std::uint32_t size, std::size_t name) {
    constexpr std::uint32_t kUtf8 = 1u << 11;
    constexpr std::uint32_t kFirstOfJanuary1980 = (1u << 5) | 1u;
    to.u16(20);  // Version 2.0 can read it.
    to.u16(kUtf8);
    to.u16(0);  // Stored.
    to.u16(0);
    to.u16(kFirstOfJanuary1980);
    to.u32(crc);
    to.u32(size);
    to.u32(size);
    to.u16(static_cast<std::uint32_t>(name));
    to.u16(0);
}

}  // namespace

std::optional<std::vector<std::byte>> make_zip(const std::vector<ZipEntry>& entries) {
    std::uint64_t total = 22;
    for (const ZipEntry& entry : entries) total += entry.bytes.size() + 2 * entry.name.size() + 76;
    if (total > 0xFFFFFFFEull || entries.size() > 0xFFFEu) return std::nullopt;

    std::vector<std::byte> out;
    std::vector<std::byte> directory;
    out.reserve(static_cast<std::size_t>(total));
    Writer file(out);
    Writer line(directory);
    for (const ZipEntry& entry : entries) {
        const auto start = static_cast<std::uint32_t>(out.size());
        const auto size = static_cast<std::uint32_t>(entry.bytes.size());
        const std::uint32_t crc = crc32(entry.bytes);
        file.u32(0x04034B50u);
        describe(file, crc, size, entry.name.size());
        file.text(entry.name);
        out.insert(out.end(), entry.bytes.begin(), entry.bytes.end());

        line.u32(0x02014B50u);
        line.u16(20);
        describe(line, crc, size, entry.name.size());
        line.u16(0);  // No comment, first disk, no attributes.
        line.u16(0);
        line.u16(0);
        line.u32(0);
        line.u32(start);
        line.text(entry.name);
    }
    const auto start = static_cast<std::uint32_t>(out.size());
    out.insert(out.end(), directory.begin(), directory.end());
    file.u32(0x06054B50u);
    file.u32(0);
    file.u16(static_cast<std::uint32_t>(entries.size()));
    file.u16(static_cast<std::uint32_t>(entries.size()));
    file.u32(static_cast<std::uint32_t>(directory.size()));
    file.u32(start);
    file.u16(0);
    return out;
}

}  // namespace ae
