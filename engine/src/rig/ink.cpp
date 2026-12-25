#include "rig/ink.h"

#include <algorithm>
#include <cmath>

namespace ae {
namespace {

using Loops = std::vector<std::vector<Vec2>>;
struct Span {
    double from;
    double to;
};

constexpr int kCurveSteps = 12;
constexpr double kDiagonal = 0.70710678118654752;
constexpr double kShortest = 2.5;

std::vector<Vec2> rounded(Vec2 size, double rx, double ry) {
    std::vector<Vec2> out;
    const Vec2 centres[] = {{size.x / 2.0 - rx, size.y / 2.0 - ry}, {rx - size.x / 2.0, size.y / 2.0 - ry}, {rx - size.x / 2.0, ry - size.y / 2.0}, {size.x / 2.0 - rx, ry - size.y / 2.0}};
    for (int corner = 0; corner < 4; ++corner)
        for (int i = 0; i <= kCurveSteps; ++i) {
            const math::SinCos turn = math::sincos_degrees(90.0 * corner + 90.0 * i / kCurveSteps);
            out.push_back({centres[corner].x + rx * turn.cos, centres[corner].y + ry * turn.sin});
        }
    return out;
}

Loops flattened(const ShapeData& shape) {
    if (shape.kind == ShapeData::Kind::ellipse) return {rounded(shape.size, shape.size.x / 2.0, shape.size.y / 2.0)};
    if (shape.kind == ShapeData::Kind::rect) return {rounded(shape.size, shape.corner_radius, shape.corner_radius)};
    if (shape.kind != ShapeData::Kind::path) return {shape.points};
    Loops out;
    for (const PathCommand& command : shape.path) {
        const double* v = command.v;
        if (command.kind == 'M') out.push_back({{v[0], v[1]}});
        if (out.empty() || command.kind == 'M' || command.kind == 'Z') continue;
        std::vector<Vec2>& loop = out.back();
        const Vec2 a = loop.back();
        if (command.kind == 'L') loop.push_back({v[0], v[1]});
        for (int i = 1; i <= kCurveSteps && command.kind != 'L'; ++i) {
            const double t = static_cast<double>(i) / kCurveSteps;
            const double u = 1.0 - t;
            if (command.kind == 'Q') loop.push_back({u * u * a.x + 2.0 * u * t * v[0] + t * t * v[2], u * u * a.y + 2.0 * u * t * v[1] + t * t * v[3]});
            else
                loop.push_back({u * u * u * a.x + 3.0 * u * u * t * v[0] + 3.0 * u * t * t * v[2] + t * t * t * v[4],
                                u * u * u * a.y + 3.0 * u * u * t * v[1] + 3.0 * u * t * t * v[3] + t * t * t * v[5]});
        }
    }
    return out;
}

// Where the line x + y = u * sqrt(2) is inside the loops, by the nonzero rule. Places on it are (y - x) / sqrt(2).
std::vector<Span> inside(const Loops& loops, Vec2 moved, double u) {
    struct Crossing {
        double at;
        int way;
    };
    std::vector<Crossing> crossings;
    for (const std::vector<Vec2>& loop : loops)
        for (std::size_t i = 0; i < loop.size(); ++i) {
            const Vec2 a = loop[i];
            const Vec2 b = loop[(i + 1) % loop.size()];
            const double ua = (a.x + moved.x + a.y + moved.y) * kDiagonal;
            const double ub = (b.x + moved.x + b.y + moved.y) * kDiagonal;
            if ((ua <= u) == (ub <= u)) continue;
            const double va = (a.y + moved.y - a.x - moved.x) * kDiagonal;
            const double vb = (b.y + moved.y - b.x - moved.x) * kDiagonal;
            crossings.push_back({va + (vb - va) * (u - ua) / (ub - ua), ua <= u ? 1 : -1});
        }
    std::sort(crossings.begin(), crossings.end(), [](const Crossing& a, const Crossing& b) { return a.at < b.at || (a.at == b.at && a.way < b.way); });
    std::vector<Span> out;
    int winding = 0;
    double from = 0.0;
    for (const Crossing& each : crossings) {
        if (winding == 0) from = each.at;
        winding += each.way;
        if (winding == 0) out.push_back({from, each.at});
    }
    return out;
}

}  // namespace

ShapeData hatching(const ShapeData& shape, Vec2 shade, const Ink& ink, Rows rows) {
    ShapeData out;
    out.kind = ShapeData::Kind::path;
    out.stroke = ink.hatch;
    out.stroke_width = ink.width;
    const Loops loops = flattened(shape);
    double low = 1.0e9;
    double high = -1.0e9;
    for (const std::vector<Vec2>& loop : loops)
        for (const Vec2& point : loop) {
            low = std::min(low, (point.x + point.y) * kDiagonal);
            high = std::max(high, (point.x + point.y) * kDiagonal);
        }
    if (!(ink.spacing > 0.0) || !(high > low)) return out;
    const auto add = [&](double u, double from, double to) {
        from = std::max(from, rows.top / kDiagonal - u);
        to = std::min(to, rows.bottom / kDiagonal - u);
        if (to - from < kShortest) return;
        out.path.push_back({'M', {(u - from) * kDiagonal, (u + from) * kDiagonal}});
        out.path.push_back({'L', {(u - to) * kDiagonal, (u + to) * kDiagonal}});
    };
    for (double row = std::ceil(low / ink.spacing); row * ink.spacing < high; row += 1.0) {
        const double u = row * ink.spacing;
        const std::vector<Span> lit = inside(loops, {-shade.x, -shade.y}, u);
        for (const Span& whole : inside(loops, {}, u)) {
            double from = whole.from;
            for (const Span& each : lit) {
                if (each.to <= from || each.from >= whole.to) continue;
                add(u, from, each.from);
                from = std::max(from, each.to);
            }
            add(u, from, whole.to);
        }
    }
    return out;
}

}  // namespace ae
