#pragma once

#include <memory>
#include <optional>
#include <string_view>

#include <blend2d/blend2d.h>

#include "compile/scene.h"

namespace ae {

// Everything a frame is made of. The painter in renderer.cpp draws through this and never asks what is
// behind it, so a new thing to draw works on both backends (SPEC.md section 12.1).
//
// Each call takes the matrix from its own coordinates to pixels. Nothing else carries over between calls
// except the clips and layers that are open. Colours are not premultiplied.
class Canvas {
public:
    virtual ~Canvas() = default;

    virtual void fill(const BLMatrix2D& at, const BLPath& path, BLRgba32 color) = 0;
    virtual void fill(const BLMatrix2D& at, const BLRect& rect, BLRgba32 color) = 0;
    virtual void fill(const BLMatrix2D& at, const BLRoundRect& rect, BLRgba32 color) = 0;
    // Caps and joins are round.
    virtual void stroke(const BLMatrix2D& at, const BLPath& path, double width, BLRgba32 color) = 0;
    // One line of UTF-8, with its baseline starting at `origin`.
    virtual void text(const BLMatrix2D& at, const BLPoint& origin, const BLFont& font, std::string_view line, BLRgba32 color) = 0;
    // Part of an image from Resources, which must outlive the canvas. `tint` multiplies its colours.
    virtual void image(const BLMatrix2D& at, const BLRect& target, const BLImage& image, const BLRectI& area, std::optional<Color> tint) = 0;
    // An image made for this frame only, stretched over a rectangle of pixels.
    virtual void soft_image(const BLRect& target, const BLImage& image) = 0;

    // `at` must not rotate. For a turned rectangle, draw on a layer and end it with its four corners.
    virtual void push_clip(const BLMatrix2D& at, const BLRect& rect) = 0;
    virtual void pop_clip() = 0;

    // Draws on the side, on a transparent layer without clips, until the layer ends. Then the layer is drawn
    // once, faded or cut to an outline given in pixels.
    virtual void begin_layer() = 0;
    virtual void end_layer(double opacity) = 0;
    virtual void end_layer(const BLPoint (&corners)[4]) = 0;
    virtual void end_layer(const BLPath& outline) = 0;

    // Whether what follows is only behind the things that a picture is about. True at first.
    virtual void scenery(bool) {}
};

// Draws at once, on the CPU, into `target`. Call finish() before using the image.
class CpuCanvas : public Canvas {
public:
    CpuCanvas(BLImage& target, BLRgba32 background);
    ~CpuCanvas() override;
    void finish();

    void fill(const BLMatrix2D& at, const BLPath& path, BLRgba32 color) override;
    void fill(const BLMatrix2D& at, const BLRect& rect, BLRgba32 color) override;
    void fill(const BLMatrix2D& at, const BLRoundRect& rect, BLRgba32 color) override;
    void stroke(const BLMatrix2D& at, const BLPath& path, double width, BLRgba32 color) override;
    void text(const BLMatrix2D& at, const BLPoint& origin, const BLFont& font, std::string_view line, BLRgba32 color) override;
    void image(const BLMatrix2D& at, const BLRect& target, const BLImage& image, const BLRectI& area, std::optional<Color> tint) override;
    void soft_image(const BLRect& target, const BLImage& image) override;
    void push_clip(const BLMatrix2D& at, const BLRect& rect) override;
    void pop_clip() override;
    void begin_layer() override;
    void end_layer(double opacity) override;
    void end_layer(const BLPoint (&corners)[4]) override;
    void end_layer(const BLPath& outline) override;

private:
    struct Surface;
    BLContext& on(const BLMatrix2D& at);
    BLImage take_layer();

    std::vector<std::unique_ptr<Surface>> surfaces_;
};

}  // namespace ae
