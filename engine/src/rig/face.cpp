#include "rig/face.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "visuals/sketch.h"

namespace ae {
namespace {

using Named = std::pair<std::string, EyeShape>;
const std::vector<Named>& eyes() {
    static const std::vector<Named> all = {{"round", {}},
                                           {"wide", {0.0, 0.0, 0.0, 1.16, 0.0}},
                                           {"narrow", {0.34, 0.24, 0.0, 1.0, 0.0}},
                                           {"half", {0.42, 0.0, 0.0, 1.0, 0.0}},
                                           {"happy", {0.04, 0.42, 0.0, 1.0, 0.0}},
                                           {"angry", {0.26, 0.08, 0.36, 1.0, 0.0}},
                                           {"sad", {0.2, 0.0, -0.34, 1.0, 0.0}},
                                           {"doubtful", {0.16, 0.06, 0.0, 1.0, 1.0}}};
    return all;
}

const std::vector<std::pair<std::string, MouthShape>>& mouths() {
    // The first eight are the shapes of speech.
    static const std::vector<std::pair<std::string, MouthShape>> all = {{"closed", {0.55, 0.0, 0.0, 0.0, 0.0, 0.0}},
                                                                        {"small", {0.5, 0.26, 0.0, 0.2, 0.0, 0.0}},
                                                                        {"open", {0.68, 0.85, 0.05, 0.35, 0.3, 0.0}},
                                                                        {"wide", {0.98, 0.42, 0.25, 0.7, 0.0, 0.0}},
                                                                        {"round", {0.36, 0.62, 0.0, 0.0, 0.0, 0.0}},
                                                                        {"teeth_lip", {0.6, 0.16, 0.0, 1.0, 0.0, 0.0}},
                                                                        {"tongue", {0.62, 0.4, 0.0, 0.3, 1.0, 0.0}},
                                                                        {"rest", {0.6, 0.0, 0.15, 0.0, 0.0, 0.0}},
                                                                        {"smile", {0.86, 0.0, 0.85, 0.0, 0.0, 0.0}},
                                                                        {"grin", {1.05, 0.55, 0.9, 0.6, 0.2, 0.0}},
                                                                        {"frown", {0.72, 0.0, -0.7, 0.0, 0.0, 0.0}},
                                                                        {"smirk", {0.78, 0.0, 0.4, 0.0, 0.0, 0.8}},
                                                                        {"gasp", {0.48, 1.0, 0.0, 0.0, 0.2, 0.0}},
                                                                        {"grimace", {0.95, 0.36, -0.3, 1.0, 0.0, 0.0}},
                                                                        {"wavy", {0.7, 0.0, -0.25, 0.0, 0.0, -0.5}}};
    return all;
}

template <typename Shape>
std::vector<std::string> names_of(const std::vector<std::pair<std::string, Shape>>& all) {
    std::vector<std::string> out;
    for (const auto& [name, unused] : all) out.push_back(name);
    return out;
}

template <typename Shape>
const Shape& find(const std::vector<std::pair<std::string, Shape>>& all, std::string_view name) {
    return std::find_if(all.begin(), all.end(), [&](const auto& each) { return each.first == name; })->second;
}


ShapeData filled(std::vector<Vec2> points, Color color) {
    ShapeData out;
    out.kind = ShapeData::Kind::polyline;
    out.points = std::move(points);
    out.fill = color;
    return out;
}
ShapeData stroked(std::vector<Vec2> points, Color color, double width) {
    ShapeData out;
    out.kind = ShapeData::Kind::polyline;
    out.points = std::move(points);
    out.stroke = color;
    out.stroke_width = width;
    return out;
}
ShapeData oval(double width, double height, Color color) {
    ShapeData out;
    out.kind = ShapeData::Kind::ellipse;
    out.size = {width, height};
    out.fill = color;
    return out;
}

constexpr int kSteps = 20;  // Points along a lid or lip.

template <typename Curve>
std::vector<Vec2> along(double from, double to, const Curve& y) {
    std::vector<Vec2> out;
    for (int i = 0; i <= kSteps; ++i) {
        // Closer together towards the ends, where the edge of an ellipse is steep.
        const double x = lerp(from, to, 0.5 - 0.5 * math::cos(math::kPi * i / kSteps));
        out.push_back({x, y(x)});
    }
    return out;
}

// The area between two curves over the same x.
std::vector<Vec2> between(std::vector<Vec2> top, const std::vector<Vec2>& bottom) {
    top.insert(top.end(), bottom.rbegin(), bottom.rend());
    return top;
}

void draw_eye(const FaceLayout& layout, const FacePose& pose, Vec2 look, double side, const Affine& at, std::vector<PlacedShape>& out) {
    const double eye_open = side > 0.0 ? pose.right_open.value_or(pose.eye_open) : pose.eye_open;
    const double stretch = std::max(eye_open, 1.0);
    const double w = layout.eye_size.x / 2.0 * pose.eye.size;
    const double h = layout.eye_size.y / 2.0 * pose.eye.size * lerp(1.0, stretch, 0.4);
    const double open = std::clamp(eye_open, 0.0, 1.0);
    const double upper = 1.0 - (1.0 - pose.eye.upper) * open;
    const double lower = pose.eye.lower * open;

    out.push_back({oval(2.0 * w, 2.0 * h, layout.white), at});
    const double pupil = layout.pupil * (2.0 - pose.eye.size);
    const Vec2 centre{look.x * (w - pupil * 0.62), look.y * (h - pupil * 0.62)};
    out.push_back({oval(2.0 * pupil, 2.0 * pupil, layout.iris), at * place(centre, 0.0)});
    out.push_back({oval(1.15 * pupil, 1.15 * pupil, Color{0xFF0B0E13u}), at * place(centre, 0.0)});
    out.push_back({oval(0.6 * pupil, 0.6 * pupil, Color{0xFFFFFFFFu}), at * place({centre.x + 0.32 * pupil, centre.y - 0.38 * pupil}, 0.0)});

    // The lids are cut out of a slightly larger ellipse, so no white shows around them.
    const double lid_w = w + 1.5;
    const double lid_h = h + 1.5;
    const auto rim = [&](double x) { return lid_h * std::sqrt(std::max(0.0, 1.0 - x * x / (lid_w * lid_w))); };
    const auto upper_edge = [&](double x) {
        const double u = x / lid_w;
        const double bulge = -0.34 * (1.0 - u * u) * (1.0 - 2.0 * std::fabs(upper - 0.5)) + 0.22 * (1.0 - u * u) * std::max(0.0, upper - 0.7) / 0.3;
        // Towards the nose is -side.
        const double y = (-1.0 + 2.0 * upper + bulge - pose.eye.tilt * u * side * open) * lid_h;
        return std::clamp(y, -rim(x), rim(x));
    };
    const auto lower_edge = [&](double x) {
        const double u = x / lid_w;
        const double y = (1.0 - 2.0 * lower - 0.35 * (1.0 - u * u) * std::min(1.0, lower * 3.0)) * lid_h;
        return std::max(std::clamp(y, -rim(x), rim(x)), upper_edge(x));
    };
    if (upper > 0.001 || pose.eye.tilt != 0.0) out.push_back({filled(between(along(-lid_w, lid_w, [&](double x) { return -rim(x); }), along(-lid_w, lid_w, upper_edge)), layout.skin), at});
    if (lower > 0.001) out.push_back({filled(between(along(-lid_w, lid_w, lower_edge), along(-lid_w, lid_w, rim)), layout.skin), at});
    out.push_back({stroked(along(-lid_w, lid_w, upper_edge), layout.line, std::max(3.2, layout.outline)), at});
    if (layout.outline > 0.0) {
        ShapeData edge = oval(2.0 * lid_w, 2.0 * lid_h, layout.line);
        edge.stroke = edge.fill;
        edge.fill.reset();
        edge.stroke_width = layout.outline;
        out.push_back({std::move(edge), at});
    }

    const double raise = pose.brow * (pose.brow > 0.0 ? 11.0 : 7.0) + (side > 0.0 ? 9.0 : -4.0) * pose.eye.uneven;
    const double slope = pose.eye.tilt * 0.9 - (pose.brow < 0.0 ? pose.brow * 0.12 : 0.0);
    const double half = layout.brow_width / 2.0;
    const auto brow = [&](double x) { return layout.brow_height - raise - slope * x * side - (1.0 - x * x / (half * half)) * 5.0; };
    out.push_back({stroked(along(-half, half, brow), layout.line, layout.brow_thickness), at});
}

void draw_mouth(const FaceLayout& layout, const MouthShape& mouth, const Affine& at, std::vector<PlacedShape>& out) {
    const double w = layout.mouth_size.x / 2.0 * mouth.width;
    const double h = layout.mouth_size.y * mouth.open;
    if (!(w > 0.5)) return;
    const auto middle = [&](double x) {
        const double u = x / w;
        return -mouth.curve * layout.mouth_size.x * 0.17 * (u * u - 0.4) * mouth.width - mouth.skew * layout.mouth_size.x * 0.09 * u;
    };
    const auto half_open = [&](double x) { return std::sqrt(std::max(0.0, 1.0 - x * x / (w * w))); };
    const auto top = [&](double x) { return middle(x) - 0.35 * h * half_open(x); };
    const auto bottom = [&](double x) { return middle(x) + 0.65 * h * half_open(x); };
    if (h < 2.0) {
        out.push_back({stroked(along(-w, w, middle), layout.line, std::max(4.0, layout.outline)), at});
        return;
    }
    out.push_back({filled(between(along(-w, w, top), along(-w, w, bottom)), Color{0xFF5A1A26u}), at});
    if (mouth.tongue > 0.02) {
        const auto tongue = [&](double x) { return std::max(top(x), bottom(x) - mouth.tongue * 0.5 * h * (1.0 - x * x / (w * w * 0.49))); };
        out.push_back({filled(between(along(-w * 0.7, w * 0.7, tongue), along(-w * 0.7, w * 0.7, bottom)), Color{0xFFE0707Au}), at});
    }
    if (mouth.teeth > 0.02) {
        const double height = std::min(layout.mouth_size.y * 0.3, h * 0.6) * mouth.teeth;
        const auto teeth = [&](double x) { return std::min(bottom(x), top(x) + height * half_open(x)); };
        out.push_back({filled(between(along(-w, w, top), along(-w, w, teeth)), Color{0xFFF7F4EEu}), at});
    }
    std::vector<Vec2> rim = between(along(-w, w, top), along(-w, w, bottom));
    if (layout.outline > 0.0) rim.push_back(rim.front());
    out.push_back({stroked(std::move(rim), layout.line, std::max(3.0, layout.outline)), at});
}

void draw_glass(const Eyeglass& glass, const FaceLayout& layout, double startled, const Affine& at, std::vector<PlacedShape>& out) {
    const Vec2 centre{glass.drop.x * startled, glass.drop.y * startled};
    const Vec2 from{centre.x + glass.radius * 0.8, centre.y + glass.radius * 0.6};
    std::vector<Vec2> chain;
    for (int i = 0; i <= kSteps; ++i) {
        const double p = static_cast<double>(i) / kSteps;
        const double sag = 4.0 * p * (1.0 - p) * 10.0;
        chain.push_back({lerp(from.x, glass.chain.x, p) + sag, lerp(from.y, glass.chain.y, p) + sag});
    }
    out.push_back({stroked(chain, layout.line, 0.5 * glass.width + layout.outline), at});
    out.push_back({stroked(std::move(chain), glass.color, 0.5 * glass.width), at});
    for (const bool gold : {false, true}) {
        ShapeData ring = oval(2.0 * glass.radius, 2.0 * glass.radius, layout.line);
        ring.fill.reset();
        ring.stroke = gold ? glass.color : layout.line;
        ring.stroke_width = gold ? glass.width : glass.width + 2.0 * layout.outline;
        out.push_back({std::move(ring), at * place(centre, 0.0)});
    }
}

}  // namespace

EyeShape mix(const EyeShape& a, const EyeShape& b, double p) {
    return {lerp(a.upper, b.upper, p), lerp(a.lower, b.lower, p), lerp(a.tilt, b.tilt, p), lerp(a.size, b.size, p), lerp(a.uneven, b.uneven, p)};
}
MouthShape mix(const MouthShape& a, const MouthShape& b, double p) {
    return {lerp(a.width, b.width, p), lerp(a.open, b.open, p),     lerp(a.curve, b.curve, p),
            lerp(a.teeth, b.teeth, p), lerp(a.tongue, b.tongue, p), lerp(a.skew, b.skew, p)};
}
FacePose mix(const FacePose& a, const FacePose& b, double p) {
    return {mix(a.eye, b.eye, p), lerp(a.eye_open, b.eye_open, p), lerp(a.brow, b.brow, p), mix(a.mouth, b.mouth, p), std::nullopt, 0.0};
}

const std::vector<std::string>& eye_shape_names() {
    static const std::vector<std::string> names = names_of(eyes());
    return names;
}
const std::vector<std::string>& mouth_shape_names() {
    static const std::vector<std::string> names = names_of(mouths());
    return names;
}
const EyeShape& eye_shape(std::string_view name) { return find(eyes(), name); }
const MouthShape& mouth_shape(std::string_view name) { return find(mouths(), name); }

void draw_face(const FaceLayout& layout, const FacePose& pose, Vec2 look, double turn, const Affine& at, std::vector<PlacedShape>& out) {
    const double shift = layout.shift(turn);
    for (const double side : {-1.0, 1.0}) draw_eye(layout, pose, look, side, at * place({layout.eye.x * side + shift, layout.eye.y}, 0.0), out);
    if (layout.glass) draw_glass(*layout.glass, layout, pose.startled, at * place({layout.eye.x + shift, layout.eye.y}, 0.0), out);
    draw_mouth(layout, pose.mouth, at * place({layout.mouth.x + shift * 1.2, layout.mouth.y}, 0.0), out);
}

}  // namespace ae
