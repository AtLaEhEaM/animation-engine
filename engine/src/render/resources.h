#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include <blend2d/blend2d.h>

#include "compile/scene.h"
#include "render/grey.h"

namespace ae {

// Decoded fonts and images. Read-only after loading, so all render threads share it.
class Resources {
public:
    // Reports fonts and images that cannot be read, and characters no font can draw.
    static std::shared_ptr<const Resources> load(const CompiledProject& project, const ValidProject& valid, Diagnostics& diagnostics);

    const BLFontFace& font(const std::string& id) const { return fonts_.at(id); }
    // Level 0 is the artwork; each further level is half the size of the one before.
    const std::vector<BLImage>& image(const std::string& id) const { return images_.at(id); }

    // A hash of the pixels of an image from here.
    const std::string& identity(const BLImage* image) const { return identities_.at(image); }
    // How `image`, one of those above, looks to the "grey_world" effect with this ID.
    const BLImage& greyed(const std::string& effect, const BLImage& image) const { return greyed_.at({effect, &image}); }

private:
    std::map<std::string, BLFontFace> fonts_;
    std::map<std::string, std::vector<BLImage>> images_;
    std::map<const BLImage*, std::string> identities_;
    std::map<std::pair<std::string, const BLImage*>, BLImage> greyed_;
};

// Half the size, each pixel the average of a 2 x 2 block. Odd edges repeat their last row or column.
BLImage half_size(const BLImage& image);

}  // namespace ae
