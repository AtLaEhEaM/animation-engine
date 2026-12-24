#pragma once

#include <cstddef>
#include <span>

namespace ae {

struct EmbeddedFile {
    const char* name;
    const unsigned char* data;
    std::size_t size;
};

// Defined in a source file generated from schemas/ at build time.
extern const std::span<const EmbeddedFile> kEmbeddedSchemas;

}  // namespace ae
