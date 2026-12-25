#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace ae {

namespace fs = std::filesystem;

// Paths are UTF-8 with forward slashes everywhere outside these two functions.
fs::path path_from_utf8(std::string_view text);
std::string path_to_utf8(const fs::path& path);

std::optional<std::vector<std::byte>> read_file(const fs::path& path);
std::string_view as_text(std::span<const std::byte> bytes);
// Writes to a temporary file beside the target and renames it, so a crash never leaves half a file.
bool write_file_atomic(const fs::path& path, std::span<const std::byte> bytes);

// The running program itself.
fs::path executable_path();

// The full path with links followed, also if the end of it does not exist yet. Empty if that fails.
fs::path real_path(const fs::path& path);
// True if `path`, after following links, is `root` or inside it.
bool is_inside(const fs::path& root, const fs::path& path);
// True if any part of the path is a name Windows reserves for devices, such as NUL or com1.txt.
bool has_reserved_name(std::string_view relative_path);

}  // namespace ae
