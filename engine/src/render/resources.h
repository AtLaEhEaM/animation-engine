#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include <blend2d/blend2d.h>

#include "compile/scene.h"

namespace ae {

// Decoded fonts and images. Read-only after loading, so all render threads share it.
class Resources {
public:
    // Reports fonts and images that cannot be read, and characters no font can draw.
    static std::shared_ptr<const Resources> load(const CompiledProject& project, const ValidProject& valid, Diagnostics& diagnostics);

    const BLFontFace& font(const std::string& id) const { return fonts_.at(id); }
    // Level 0 is the artwork; each further level is half the size of the one before.
    const std::vector<BLImage>& image(const std::string& id) const { return images_.at(id); }

    // Names a picture for as long as its file stays the same, unlike its address.
    std::string identity(const BLImage* image) const;

private:
    std::map<std::string, BLFontFace> fonts_;
    std::map<std::string, std::vector<BLImage>> images_;
    std::map<std::string, std::string> image_files_;  // SHA-256 of each.
};

// Half the size, each pixel the average of a 2 x 2 block. Odd edges repeat their last row or column.
BLImage half_size(const BLImage& image);

}  // namespace ae
