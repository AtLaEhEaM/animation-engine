#pragma once

#include <memory>
#include <string>
#include <vector>

#include <blend2d/blend2d.h>

#include "compile/scene.h"
#include "render/gpu_canvas.h"
#include "render/gpu_device.h"
#include "render/resources.h"

namespace ae {

// Draws frames of a compiled project. A frame depends only on the project and the frame number, so any
// number of threads may call render() on one Renderer, in any order.
//
// Without a GPU, Blend2D draws on the CPU. A Renderer never changes its backend, because the two differ by
// a shade here and there: if the GPU fails, render() throws GpuError and the whole job has to start again.
class Renderer {
public:
    Renderer(std::shared_ptr<const CompiledProject> project, std::shared_ptr<const Resources> resources, std::shared_ptr<GpuDevice> gpu = nullptr)
        : project_(std::move(project)), resources_(std::move(resources)), gpu_(gpu ? std::make_shared<GpuSession>(std::move(gpu)) : nullptr) {}

    // The whole canvas, scaled to `width` x `height` pixels, as opaque 32-bit BGRX.
    BLImage render(std::int64_t frame, int width, int height) const;

    // The same frame as data for the GPU, whether there is one or not.
    GpuFrame record(std::int64_t frame, int width, int height) const;

    // Equal for two frames only if everything drawn in them is equal, whoever draws. Much faster than drawing.
    // Filters are left out, so that a picture in which nothing happens is found although its strokes move.
    std::string content_hash(std::int64_t frame, int width, int height) const;

    const CompiledProject& project() const { return *project_; }
    // Null when the CPU draws.
    const GpuDevice* gpu() const { return gpu_ ? &gpu_->device() : nullptr; }

private:
    void draw(Canvas& canvas, std::int64_t frame, int width, int height) const;
    void draw_shot(Canvas& canvas, const Shot& shot, Ticks time, double closer, int width, int height) const;
    BLRgba32 background() const { return BLRgba32(project_->background.argb | 0xFF000000u); }

    std::shared_ptr<const CompiledProject> project_;
    std::shared_ptr<const Resources> resources_;
    std::shared_ptr<GpuSession> gpu_;
};

// The pixels alone, without padding between rows, and a hash of them.
std::vector<std::byte> frame_pixels(const BLImage& image);
std::string frame_hash(const BLImage& image);
std::vector<std::byte> encode_png(const BLImage& image);

}  // namespace ae
