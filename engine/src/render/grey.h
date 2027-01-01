// The "grey_world" effect: everything loses its colour, except the hues that are kept.
#pragma once

#include <string>
#include <vector>

#include "render/canvas.h"

namespace ae {

class Resources;

// `color` with its colour taken away by `strength`, from 0 to 1. A hue within `tolerance` degrees of one in
// `keep` stays, and a few degrees further on it is half grey.
Color grey(Color color, const std::vector<Color>& keep, double tolerance, double strength);
BLImage grey_image(const BLImage& image, const std::vector<Color>& keep, double tolerance);

// Passes everything on to another canvas, in grey.
class GreyCanvas : public Canvas {
public:
    GreyCanvas(Canvas& inner, const Resources& resources, const Effect& effect, double strength) : inner_(inner), resources_(resources), effect_(effect), strength_(strength) {}
    // For what keeps its colours.
    Canvas& inner() const { return inner_; }

    void fill(const BLMatrix2D& at, const BLPath& path, BLRgba32 color) override { inner_.fill(at, path, greyed(color)); }
    void fill(const BLMatrix2D& at, const BLRect& rect, BLRgba32 color) override { inner_.fill(at, rect, greyed(color)); }
    void fill(const BLMatrix2D& at, const BLRoundRect& rect, BLRgba32 color) override { inner_.fill(at, rect, greyed(color)); }
    void stroke(const BLMatrix2D& at, const BLPath& path, double width, BLRgba32 color) override { inner_.stroke(at, path, width, greyed(color)); }
    void text(const BLMatrix2D& at, const BLPoint& origin, const BLFont& font, std::string_view line, BLRgba32 color) override { inner_.text(at, origin, font, line, greyed(color)); }
    void image(const BLMatrix2D& at, const BLRect& target, const BLImage& image, const BLRectI& area, std::optional<Color> tint) override;
    void soft_image(const BLRect& target, const BLImage& image) override { inner_.soft_image(target, image); }
    void push_clip(const BLMatrix2D& at, const BLRect& rect) override { inner_.push_clip(at, rect); }
    void pop_clip() override { inner_.pop_clip(); }
    void begin_layer() override { inner_.begin_layer(); }
    void end_layer(double opacity) override { inner_.end_layer(opacity); }
    void end_layer(const BLPoint (&corners)[4]) override { inner_.end_layer(corners); }
    void end_layer(const BLPath& outline) override { inner_.end_layer(outline); }
    void scenery(bool on) override { inner_.scenery(on); }

private:
    BLRgba32 greyed(BLRgba32 color) const { return BLRgba32(grey(Color{color.value}, effect_.keep, effect_.tolerance, strength_).argb); }

    Canvas& inner_;
    const Resources& resources_;
    const Effect& effect_;
    double strength_;
};

}  // namespace ae
