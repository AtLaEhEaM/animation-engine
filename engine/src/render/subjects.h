// Where the things are that a picture is about. Filters treat them in another way than what is behind them.
#pragma once

#include "render/canvas.h"

namespace ae {

// Draws the same shapes on another canvas, but the scenery in black, things in red and their letters in yellow. Images of
// things keep their own share of red, which is near enough.
class SubjectsCanvas : public Canvas {
public:
    explicit SubjectsCanvas(Canvas& inner) : inner_(inner) {}

    void fill(const BLMatrix2D& at, const BLPath& path, BLRgba32 color) override { inner_.fill(at, path, marked(color)); }
    void fill(const BLMatrix2D& at, const BLRect& rect, BLRgba32 color) override { inner_.fill(at, rect, marked(color)); }
    void fill(const BLMatrix2D& at, const BLRoundRect& rect, BLRgba32 color) override { inner_.fill(at, rect, marked(color)); }
    void stroke(const BLMatrix2D& at, const BLPath& path, double width, BLRgba32 color) override { inner_.stroke(at, path, width, marked(color)); }
    void text(const BLMatrix2D& at, const BLPoint& origin, const BLFont& font, std::string_view line, BLRgba32 color) override { inner_.text(at, origin, font, line, scenery_ ? marked(color) : BLRgba32((color.value & 0xFF000000u) | 0x00FFFF00u)); }
    void image(const BLMatrix2D& at, const BLRect& target, const BLImage& image, const BLRectI& area, std::optional<Color> tint) override {
        inner_.image(at, target, image, area, Color{(tint ? tint->argb & 0xFF000000u : 0xFF000000u) | (scenery_ ? 0u : 0x00FF0000u)});
    }
    void soft_image(const BLRect&, const BLImage&) override {}  // Shadows and light.
    void push_clip(const BLMatrix2D& at, const BLRect& rect) override { inner_.push_clip(at, rect); }
    void pop_clip() override { inner_.pop_clip(); }
    void begin_layer() override { inner_.begin_layer(); }
    void end_layer(double opacity) override { inner_.end_layer(opacity); }
    void end_layer(const BLPoint (&corners)[4]) override { inner_.end_layer(corners); }
    void end_layer(const BLPath& outline) override { inner_.end_layer(outline); }
    void scenery(bool on) override { scenery_ = on; }

private:
    BLRgba32 marked(BLRgba32 color) const { return BLRgba32((color.value & 0xFF000000u) | (scenery_ ? 0u : 0x00FF0000u)); }

    Canvas& inner_;
    bool scenery_ = true;
};

}  // namespace ae
