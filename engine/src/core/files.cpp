#include "core/files.h"

#include <algorithm>
#include <cctype>
#include <fstream>

#ifdef _WIN32
#include <windows.h>

#include <chrono>
#include <thread>
#endif

namespace ae {

fs::path path_from_utf8(std::string_view text) { return fs::path(std::u8string(text.begin(), text.end())); }

std::string path_to_utf8(const fs::path& path) {
    const std::u8string text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}

std::optional<std::vector<std::byte>> read_file(const fs::path& path) {
    std::error_code error;
    if (!fs::is_regular_file(path, error)) return std::nullopt;
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) return std::nullopt;
    const std::streamoff size = in.tellg();
    if (size < 0) return std::nullopt;
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(bytes.data()), size);
    if (!in) return std::nullopt;
    return bytes;
}

std::string_view as_text(std::span<const std::byte> bytes) {
    return {reinterpret_cast<const char*>(bytes.data()), bytes.size()};
}

bool write_file_atomic(const fs::path& path, std::span<const std::byte> bytes) {
    std::error_code error;
    fs::create_directories(path.parent_path(), error);
    fs::path temporary = path;
    temporary += ".tmp";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        out.flush();
        if (!out) {
            out.close();
            fs::remove(temporary, error);
            return false;
        }
    }
    fs::rename(temporary, path, error);
#ifdef _WIN32
    // Windows refuses while another program has the old file open, which is usually over in a moment.
    for (int wait_ms = 5; error && wait_ms <= 80; wait_ms *= 2) {
        std::this_thread::sleep_for(std::chrono::milliseconds(wait_ms));
        fs::rename(temporary, path, error);
    }
#endif
    if (error) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        return false;
    }
    return true;
}

fs::path executable_path() {
#ifdef _WIN32
    std::wstring name(32768, L'\0');
    name.resize(GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size())));
    return fs::path(name);
#else
    std::error_code error;
    return fs::read_symlink("/proc/self/exe", error);
#endif
}

fs::path real_path(const fs::path& path) {
    std::error_code error;
    // Made absolute first, because weakly_canonical leaves a relative path alone if nothing of it exists.
    const fs::path full = fs::absolute(path, error);
    if (error) return {};
    fs::path out = fs::weakly_canonical(full, error);
    return error ? fs::path() : out;
}

bool is_inside(const fs::path& root, const fs::path& path) {
    std::error_code error;
    const fs::path real_root = fs::canonical(root, error);
    if (error) return false;
    const fs::path real = real_path(path);
    const auto [root_end, unused] = std::mismatch(real_root.begin(), real_root.end(), real.begin(), real.end());
    return root_end == real_root.end();
}

bool has_reserved_name(std::string_view relative_path) {
    while (!relative_path.empty()) {
        const auto slash = relative_path.find('/');
        std::string_view part = relative_path.substr(0, slash);
        relative_path = slash == std::string_view::npos ? std::string_view() : relative_path.substr(slash + 1);
        part = part.substr(0, part.find('.'));
        std::string name;
        for (const char c : part) name += static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        if (name == "CON" || name == "PRN" || name == "AUX" || name == "NUL") return true;
        if (name.size() == 4 && (name.starts_with("COM") || name.starts_with("LPT")) && name[3] >= '1' && name[3] <= '9') return true;
    }
    return false;
}

}  // namespace ae
