// The plain data of a transform, of a drawn shape and of a drawn text.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "compile/animation.h"
#include "compile/svg_path.h"
#include "core/math.h"

namespace ae {

struct Transform {
    Vec2 position;
    double rotation = 0.0;  // Degrees, clockwise.
    Vec2 scale{1.0, 1.0};
    double opacity = 1.0;
    bool visible = true;
};

// Maps (x, y) to (a x + c y + tx, b x + d y + ty).
struct Affine {
    double a = 1.0;
    double b = 0.0;
    double c = 0.0;
    double d = 1.0;
    double tx = 0.0;
    double ty = 0.0;

    Vec2 map(Vec2 p) const { return {a * p.x + c * p.y + tx, b * p.x + d * p.y + ty}; }
    // Without the translation, for directions and distances.
    Vec2 map_vector(Vec2 v) const { return {a * v.x + c * v.y, b * v.x + d * v.y}; }
    double determinant() const { return a * d - b * c; }
    // Of something squashed flat this is the identity, so nothing divides by zero.
    Affine inverse() const {
        const double det = determinant();
        if (!(det > 1.0e-12 || det < -1.0e-12)) return {};
        return {d / det, -b / det, -c / det, a / det, (c * ty - d * tx) / det, (b * tx - a * ty) / det};
    }
};

// Applies `inner` first.
inline Affine operator*(const Affine& outer, const Affine& inner) {
    const Vec2 origin = outer.map({inner.tx, inner.ty});
    return {outer.a * inner.a + outer.c * inner.b, outer.b * inner.a + outer.d * inner.b, outer.a * inner.c + outer.c * inner.d,
            outer.b * inner.c + outer.d * inner.d, origin.x, origin.y};
}

// translate(position) x rotate x scale
inline Affine place(Vec2 position, double rotation, Vec2 scale = {1.0, 1.0}) {
    const math::SinCos r = math::sincos_degrees(rotation);
    return {r.cos * scale.x, r.sin * scale.x, -r.sin * scale.y, r.cos * scale.y, position.x, position.y};
}
inline Affine place(const Transform& transform) { return place(transform.position, transform.rotation, transform.scale); }

struct ShapeData {
    enum class Kind { rect, ellipse, line, polyline, path };
    Kind kind = Kind::rect;
    Vec2 size;  // rect and ellipse, centred on the position.
    std::vector<Vec2> points;
    std::vector<PathCommand> path;
    double corner_radius = 0.0;
    std::optional<Color> fill;
    std::optional<Color> stroke;
    double stroke_width = 0.0;
    double trim_start = 0.0;  // The part of the outline that is stroked, as fractions of its length.
    double trim_end = 1.0;
};

struct TextData {
    enum class Align { left, center, right };
    std::string text;
    std::string font;
    double size = 0.0;
    double line_height = 0.0;  // World units.
    Color color;
    Align align = Align::center;
    double max_width = 0.0;  // 0 means no wrapping.
    double reveal = 1.0;     // Fraction of the characters shown.
    std::optional<Color> stroke;  // An edge around the letters, behind them.
    double stroke_width = 0.0;
    // The position is where lines start, have their middle or end, by `align`, instead of the middle of the block.
    bool at_edge = false;
};

}  // namespace ae
