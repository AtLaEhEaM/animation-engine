#pragma once

#include <cstddef>
#include <span>
#include <string>

namespace ae {

std::string sha256_hex(std::span<const std::byte> data);
// Fast 128-bit hash (XXH3) for comparing frames. Not for security.
std::string xxh128_hex(std::span<const std::byte> data);

}  // namespace ae
