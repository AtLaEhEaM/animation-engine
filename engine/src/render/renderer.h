#pragma once

#include <memory>
#include <string>
#include <vector>

#include <blend2d/blend2d.h>

#include "compile/scene.h"
#include "render/resources.h"

namespace ae {

// Draws frames of a compiled project. A frame depends only on the project and the frame number, so any
// number of threads may call render() on one Renderer, in any order.
class Renderer {
public:
    Renderer(std::shared_ptr<const CompiledProject> project, std::shared_ptr<const Resources> resources)
        : project_(std::move(project)), resources_(std::move(resources)) {}

    // The whole canvas, scaled to `width` x `height` pixels, as opaque 32-bit BGRX.
    BLImage render(std::int64_t frame, int width, int height) const;

    const CompiledProject& project() const { return *project_; }

private:
    std::shared_ptr<const CompiledProject> project_;
    std::shared_ptr<const Resources> resources_;
};

// Hash of the pixels alone, without padding between rows.
std::string frame_hash(const BLImage& image);
std::vector<std::byte> encode_png(const BLImage& image);

}  // namespace ae
