#include "compile/animation.h"

#include <algorithm>
#include <charconv>
#include <cmath>

#include "core/math.h"

namespace ae {
namespace {

// OKLab, by Bjorn Ottosson: mixing here keeps brightness and hue even between the ends.
struct Lab {
    double l;
    double a;
    double b;
    double alpha;
};

double channel(Color color, int shift) { return static_cast<double>((color.argb >> shift) & 0xFFu) / 255.0; }
double to_linear(double c) { return c <= 0.04045 ? c / 12.92 : math::pow((c + 0.055) / 1.055, 2.4); }
double from_linear(double c) { return c <= 0.0031308 ? c * 12.92 : 1.055 * math::pow(c, 1.0 / 2.4) - 0.055; }
double cube_root(double x) { return math::pow(x, 1.0 / 3.0); }
double cube(double x) { return x * x * x; }

Lab to_lab(Color color) {
    const double r = to_linear(channel(color, 16));
    const double g = to_linear(channel(color, 8));
    const double b = to_linear(channel(color, 0));
    const double l = cube_root(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = cube_root(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = cube_root(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    return {0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s, 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
            0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s, channel(color, 24)};
}

std::uint32_t to_byte(double c) { return static_cast<std::uint32_t>(std::clamp(c, 0.0, 1.0) * 255.0 + 0.5); }

Color from_lab(const Lab& lab) {
    const double l = cube(lab.l + 0.3963377774 * lab.a + 0.2158037573 * lab.b);
    const double m = cube(lab.l - 0.1055613458 * lab.a - 0.0638541728 * lab.b);
    const double s = cube(lab.l - 0.0894841775 * lab.a - 1.2914855480 * lab.b);
    const double r = from_linear(4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s);
    const double g = from_linear(-1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s);
    const double b = from_linear(-0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s);
    return {to_byte(lab.alpha) << 24 | to_byte(r) << 16 | to_byte(g) << 8 | to_byte(b)};
}

double lerp(double a, double b, double p) { return a + (b - a) * p; }
Vec2 lerp(Vec2 a, Vec2 b, double p) { return {lerp(a.x, b.x, p), lerp(a.y, b.y, p)}; }

Color mix_oklab(Color from, Color to, double p) {
    const Lab a = to_lab(from);
    const Lab b = to_lab(to);
    // Weighted by alpha, so a transparent end does not add its own hue.
    const double alpha = lerp(a.alpha, b.alpha, p);
    if (!(alpha > 0.0)) return {to.argb & 0x00FFFFFFu};
    const auto part = [&](double x, double y) { return lerp(x * a.alpha, y * b.alpha, p) / alpha; };
    return from_lab({part(a.l, b.l), part(a.a, b.a), part(a.b, b.b), alpha});
}

Color mix_srgb(Color from, Color to, double p) {
    std::uint32_t out = 0;
    for (const int shift : {24, 16, 8, 0}) out |= to_byte(lerp(channel(from, shift), channel(to, shift), p)) << shift;
    return {out};
}

}  // namespace

Color parse_color(const std::string& text) {
    std::uint32_t value = 0;
    std::from_chars(text.data() + 1, text.data() + text.size(), value, 16);
    if (text.size() == 9) return {(value >> 8) | (value << 24)};
    return {0xFF000000u | value};
}

Value mix(Mix how, const Value& from, const Value& to, double progress) {
    if (how == Mix::discrete || progress == 1.0) return to;
    if (progress == 0.0) return from;
    if (const auto* a = std::get_if<double>(&from)) {
        double turn = std::get<double>(to) - *a;
        if (how == Mix::shortest_angle) turn -= 360.0 * std::floor((turn + 180.0) / 360.0);
        return *a + turn * progress;
    }
    if (const auto* a = std::get_if<Vec2>(&from)) return lerp(*a, std::get<Vec2>(to), progress);
    if (const auto* a = std::get_if<Color>(&from)) return how == Mix::oklab ? mix_oklab(*a, std::get<Color>(to), progress) : mix_srgb(*a, std::get<Color>(to), progress);
    if (const auto* a = std::get_if<std::vector<Vec2>>(&from)) {
        const auto& b = std::get<std::vector<Vec2>>(to);
        std::vector<Vec2> out(std::min(a->size(), b.size()));
        for (std::size_t i = 0; i < out.size(); ++i) out[i] = lerp((*a)[i], b[i], progress);
        return out;
    }
    return to;
}

std::optional<Value> Track::at(Ticks time) const {
    const auto after = std::upper_bound(segments.begin(), segments.end(), time, [](Ticks t, const Segment& segment) { return t < segment.start; });
    if (after == segments.begin()) return std::nullopt;
    const Segment& segment = *std::prev(after);
    if (time >= segment.end) return segment.to;
    const double progress = static_cast<double>(time - segment.start) / static_cast<double>(segment.end - segment.start);
    Value out = mix(segment.mix, segment.from, segment.to, ease(segment.easing, progress));
    const auto limit = [this](double& number) { number = std::clamp(number, minimum, maximum); };
    if (auto* number = std::get_if<double>(&out)) limit(*number);
    if (auto* pair = std::get_if<Vec2>(&out)) {
        limit(pair->x);
        limit(pair->y);
    }
    if (auto* points = std::get_if<std::vector<Vec2>>(&out))
        for (Vec2& point : *points) {
            limit(point.x);
            limit(point.y);
        }
    return out;
}

Value parse_value(const Json& value, catalog::ValueType type) {
    const auto pair = [](const Json& v) { return Vec2{v[0].get<double>(), v[1].get<double>()}; };
    switch (type) {
        case catalog::ValueType::number:
        case catalog::ValueType::angle: return value.get<double>();
        case catalog::ValueType::vec2: return pair(value);
        case catalog::ValueType::color: return parse_color(value.get<std::string>());
        case catalog::ValueType::boolean: return value.get<bool>();
        case catalog::ValueType::string:
        case catalog::ValueType::choice: return value.get<std::string>();
        case catalog::ValueType::colors:  // Only effects have these, and clips cannot change them.
        case catalog::ValueType::points: break;
    }
    std::vector<Vec2> points;
    for (const Json& point : value) points.push_back(pair(point));
    return points;
}

Easing parse_easing(const Json& easing) {
    using enum Easing::Kind;
    if (easing.is_object()) {
        const Json& curve = easing["cubic_bezier"];
        return {cubic_bezier, curve[0].get<double>(), curve[1].get<double>(), curve[2].get<double>(), curve[3].get<double>()};
    }
    const auto name = easing.get<std::string>();
    return {name == "ease_in"       ? ease_in
            : name == "ease_out"    ? ease_out
            : name == "ease_in_out" ? ease_in_out
            : name == "smooth_step" ? smooth_step
            : name == "step"        ? step
                                    : linear};
}

Mix parse_mix(const std::string& interpolation, const catalog::Property& property) {
    if (interpolation == "linear") return Mix::linear;
    if (interpolation == "oklab") return Mix::oklab;
    if (interpolation == "shortest_angle") return Mix::shortest_angle;
    if (interpolation == "discrete" || property.discrete) return Mix::discrete;
    switch (property.type) {
        case catalog::ValueType::color: return Mix::oklab;
        case catalog::ValueType::string:
        case catalog::ValueType::boolean:
        case catalog::ValueType::choice: return Mix::discrete;
        default: return Mix::linear;
    }
}

}  // namespace ae
