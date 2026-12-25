// Writes ZIP archives without compression. What goes in is mostly video and sound, which would not shrink.
#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace ae {

struct ZipEntry {
    std::string name;  // UTF-8, with forward slashes.
    std::vector<std::byte> bytes;
};

// The same entries always give the same archive: files have no time. Nothing if it would be over 4 GB.
std::optional<std::vector<std::byte>> make_zip(const std::vector<ZipEntry>& entries);

}  // namespace ae
