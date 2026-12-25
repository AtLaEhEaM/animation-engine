#include "render/grey.h"

#include <algorithm>
#include <cmath>

#include "render/resources.h"

namespace ae {
namespace {

constexpr double kSoftEdge = 6.0;  // Degrees between "kept" and "grey".

// Degrees around the colour wheel, or -1 for a colour that is nearly grey itself.
double hue_of(double r, double g, double b) {
    const double most = std::max({r, g, b});
    const double range = most - std::min({r, g, b});
    if (range < 0.08 * most || range < 6.0) return -1.0;
    const double sixth = most == r ? (g - b) / range : most == g ? 2.0 + (b - r) / range : 4.0 + (r - g) / range;
    return (sixth < 0.0 ? sixth + 6.0 : sixth) * 60.0;
}

double share_kept(double r, double g, double b, const std::vector<double>& hues, double tolerance) {
    const double hue = hue_of(r, g, b);
    if (hue < 0.0) return 0.0;
    double out = 0.0;
    for (const double each : hues) {
        const double apart = std::fabs(hue - each);
        out = std::max(out, std::clamp(1.0 - (std::min(apart, 360.0 - apart) - tolerance) / kSoftEdge, 0.0, 1.0));
    }
    return out;
}

std::vector<double> hues_of(const std::vector<Color>& colors) {
    std::vector<double> out;
    for (const Color color : colors) {
        const double hue = hue_of((color.argb >> 16) & 0xFFu, (color.argb >> 8) & 0xFFu, color.argb & 0xFFu);
        if (hue >= 0.0) out.push_back(hue);
    }
    return out;
}

// Works on premultiplied colours just as well.
std::uint32_t without_hue(std::uint32_t argb, const std::vector<double>& hues, double tolerance, double strength) {
    const double r = (argb >> 16) & 0xFFu;
    const double g = (argb >> 8) & 0xFFu;
    const double b = argb & 0xFFu;
    const double amount = strength * (1.0 - share_kept(r, g, b, hues, tolerance));
    const double light = 0.2126 * r + 0.7152 * g + 0.0722 * b;
    const auto part = [&](double channel) { return static_cast<std::uint32_t>(channel + (light - channel) * amount + 0.5); };
    return (argb & 0xFF000000u) | part(r) << 16 | part(g) << 8 | part(b);
}

}  // namespace

Color grey(Color color, const std::vector<Color>& keep, double tolerance, double strength) { return Color{without_hue(color.argb, hues_of(keep), tolerance, strength)}; }

BLImage grey_image(const BLImage& image, const std::vector<Color>& keep, double tolerance) {
    const std::vector<double> hues = hues_of(keep);
    BLImageData from;
    image.get_data(&from);
    BLImage out(from.size.w, from.size.h, BL_FORMAT_PRGB32);
    BLImageData to;
    out.make_mutable(&to);
    for (int y = 0; y < from.size.h; ++y) {
        const auto* source = reinterpret_cast<const std::uint32_t*>(static_cast<const std::byte*>(from.pixel_data) + y * from.stride);
        auto* target = reinterpret_cast<std::uint32_t*>(static_cast<std::byte*>(to.pixel_data) + y * to.stride);
        for (int x = 0; x < from.size.w; ++x) target[x] = without_hue(source[x], hues, tolerance, 1.0);
    }
    return out;
}

void GreyCanvas::image(const BLMatrix2D& at, const BLRect& target, const BLImage& image, const BLRectI& area, std::optional<Color> tint) {
    if (strength_ < 1.0) inner_.image(at, target, image, area, tint);
    if (strength_ <= 0.0) return;
    // The grey picture over the coloured one, as strongly as the effect is there.
    Color color = tint ? Color{greyed(BLRgba32(tint->argb)).value} : Color{0xFFFFFFFFu};
    const auto alpha = static_cast<std::uint32_t>((color.argb >> 24) * strength_ + 0.5);
    color.argb = (color.argb & 0x00FFFFFFu) | alpha << 24;
    inner_.image(at, target, resources_.greyed(effect_.id, image), area, color);
}

}  // namespace ae
