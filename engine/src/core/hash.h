#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace ae {

std::string sha256_hex(std::span<const std::byte> data);
// Fast 128-bit hash (XXH3) for comparing frames. Not for security.
std::string xxh128_hex(std::span<const std::byte> data);

// Randomness without state: the same inputs always give the same number, from 0 up to but not including 1.
double noise(std::uint64_t seed, std::string_view object, std::string_view stream, std::uint64_t index);

}  // namespace ae
