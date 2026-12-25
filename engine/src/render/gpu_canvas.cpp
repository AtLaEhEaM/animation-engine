#include "render/gpu_canvas.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace ae {
namespace {

// How far, in pixels, a straight line may be from the curve it stands for.
constexpr double kFlatness = 0.05;

void set(float (&out)[4], double a, double b, double c, double d) {
    out[0] = static_cast<float>(a);
    out[1] = static_cast<float>(b);
    out[2] = static_cast<float>(c);
    out[3] = static_cast<float>(d);
}

void set_color(GpuQuad& quad, BLRgba32 color) {
    const double alpha = color.a() / 255.0;
    set(quad.color, color.r() / 255.0 * alpha, color.g() / 255.0 * alpha, color.b() / 255.0 * alpha, alpha);
}

GpuDraw solid(BLRgba32 color) {
    GpuDraw draw;
    set_color(draw.quad, color);
    return draw;
}

BLBox intersection(const BLBox& a, const BLBox& b) { return {std::max(a.x0, b.x0), std::max(a.y0, b.y0), std::min(a.x1, b.x1), std::min(a.y1, b.y1)}; }

BLBox upright(const BLMatrix2D& at, const BLRect& rect) {
    const BLPoint a = at.map_point(rect.x, rect.y);
    const BLPoint b = at.map_point(rect.x + rect.w, rect.y + rect.h);
    return {std::min(a.x, b.x), std::min(a.y, b.y), std::max(a.x, b.x), std::max(a.y, b.y)};
}

bool is_upright(const BLMatrix2D& at) { return at.m01 == 0.0 && at.m10 == 0.0; }

BLPath rect_path(const BLRect& rect) {
    BLPath path;
    path.add_rect(rect);
    return path;
}

}  // namespace

PagePlace PagePacker::place(int width, int height) {
    if (width > kGpuPageSize || height > kGpuPageSize) throw std::logic_error("A mask is larger than its page.");
    for (std::size_t page = 0; page < rows_.size(); ++page) {
        auto& rows = rows_[page];
        // A row takes what is at least half as high as itself, so little space is lost.
        for (Row& row : rows) {
            if (height > row.height || height * 2 < row.height || row.used + width > kGpuPageSize) continue;
            row.used += width;
            return {static_cast<int>(page), row.used - width, row.y};
        }
        const int y = rows.back().y + rows.back().height;
        if (y + height > kGpuPageSize) continue;
        rows.push_back({y, std::min((height + 15) / 16 * 16, kGpuPageSize - y), width});
        return {static_cast<int>(page), 0, y};
    }
    rows_.push_back({{0, std::min((height + 15) / 16 * 16, kGpuPageSize), width}});
    return {static_cast<int>(rows_.size()) - 1, 0, 0};
}

std::vector<int> PagePacker::heights() const {
    std::vector<int> out;
    for (const auto& rows : rows_) out.push_back(rows.back().y + rows.back().height);
    return out;
}

GpuCanvas::GpuCanvas(int width, int height, BLRgba32 background) {
    if (width < 1 || height < 1 || width > kGpuPageSize || height > kGpuPageSize) throw std::runtime_error("The GPU cannot draw a frame of this size.");
    frame_.width = width;
    frame_.height = height;
    frame_.background = background;
    frame_.layers.emplace_back();
    open_.push_back({0, {BLBox(0.0, 0.0, width, height)}});
}

GpuFrame GpuCanvas::finish() {
    if (open_.size() != 1 || open_.back().clips.size() != 1) throw std::logic_error("A layer or clip is still open.");
    // Layers of one depth share pages. They have to be drawn before those that use them, so depths do not mix.
    std::vector<PagePacker> packers;
    for (std::size_t i = 1; i < frame_.layers.size(); ++i) {
        GpuLayer& layer = frame_.layers[i];
        if (layer.draws.empty()) continue;
        if (packers.size() < static_cast<std::size_t>(layer.depth)) packers.resize(static_cast<std::size_t>(layer.depth));
        layer.place = packers[static_cast<std::size_t>(layer.depth) - 1].place(layer.bounds.x1 - layer.bounds.x0, layer.bounds.y1 - layer.bounds.y0);
    }
    for (const PagePacker& packer : packers) frame_.layer_heights.push_back(packer.heights());
    frame_.mask_heights = masks_.heights();
    for (GpuLayer& layer : frame_.layers) {
        const bool whole = layer.depth == 0;
        const double x = whole ? 0.0 : layer.place.x - layer.bounds.x0;
        const double y = whole ? 0.0 : layer.place.y - layer.bounds.y0;
        for (GpuDraw& draw : layer.draws) {
            draw.quad.offset[2] = static_cast<float>(x);
            draw.quad.offset[3] = static_cast<float>(y);
            if (draw.source != GpuDraw::Source::layer) continue;
            const GpuLayer& used = frame_.layers[draw.index];
            set(draw.quad.inverse, 1.0, 0.0, 0.0, 1.0);
            draw.quad.offset[0] = static_cast<float>(used.place.x - used.bounds.x0);
            draw.quad.offset[1] = static_cast<float>(used.place.y - used.bounds.y0);
            set(draw.quad.area, used.place.x, used.place.y, used.place.x + used.bounds.x1 - used.bounds.x0 - 1, used.place.y + used.bounds.y1 - used.bounds.y0 - 1);
        }
    }
    return std::move(frame_);
}

void GpuCanvas::fill(const BLMatrix2D& at, const BLPath& path, BLRgba32 color) { add_path(at, path, solid(color)); }
void GpuCanvas::fill(const BLMatrix2D& at, const BLRect& rect, BLRgba32 color) { add_rect(at, rect, solid(color)); }

void GpuCanvas::fill(const BLMatrix2D& at, const BLRoundRect& rect, BLRgba32 color) {
    BLPath path;
    path.add_round_rect(rect);
    add_path(at, path, solid(color));
}

void GpuCanvas::stroke(const BLMatrix2D& at, const BLPath& path, double width, BLRgba32 color) {
    BLStrokeOptions options;
    options.width = width;
    options.set_caps(BL_STROKE_CAP_ROUND);
    options.join = BL_STROKE_JOIN_ROUND;
    BLApproximationOptions approximation = bl_default_approximation_options;
    const double scale = std::max(1.0, std::sqrt(std::fabs(at.determinant())));
    approximation.flatten_tolerance /= scale;
    approximation.simplify_tolerance /= scale;
    BLPath outline;
    if (outline.add_stroked_path(path, options, approximation) == BL_SUCCESS) add_path(at, outline, solid(color));
}

void GpuCanvas::text(const BLMatrix2D& at, const BLPoint& origin, const BLFont& font, std::string_view line, BLRgba32 color) {
    BLGlyphBuffer glyphs;
    glyphs.set_utf8_text(line.data(), line.size());
    BLMatrix2D matrix = at;
    matrix.translate(origin);
    BLPath path;
    if (font.shape(glyphs) != BL_SUCCESS || font.get_glyph_run_outlines(glyphs.glyph_run(), path) != BL_SUCCESS) throw std::runtime_error("A text could not be drawn.");
    add_path(matrix, path, solid(color));
}

void GpuCanvas::image(const BLMatrix2D& at, const BLRect& target, const BLImage& image, const BLRectI& area, std::optional<Color> tint) {
    GpuDraw draw = solid(tint ? BLRgba32(tint->argb) : BLRgba32(0xFFFFFFFFu));
    draw.source = GpuDraw::Source::library;
    draw.image = &image;
    add_image(at, target, area, draw);
}

void GpuCanvas::soft_image(const BLRect& target, const BLImage& image) {
    GpuDraw draw = solid(BLRgba32(0xFFFFFFFFu));
    draw.source = GpuDraw::Source::soft;
    draw.index = frame_.soft.size();
    frame_.soft.push_back(image);
    add_image(BLMatrix2D::make_identity(), target, BLRectI(0, 0, image.width(), image.height()), draw);
}

void GpuCanvas::push_clip(const BLMatrix2D& at, const BLRect& rect) {
    if (!is_upright(at)) throw std::logic_error("Clips must be upright.");
    open_.back().clips.push_back(intersection(clip(), upright(at, rect)));
}

void GpuCanvas::pop_clip() { open_.back().clips.pop_back(); }

void GpuCanvas::begin_layer() {
    frame_.layers.emplace_back().depth = static_cast<int>(open_.size());
    open_.push_back({frame_.layers.size() - 1, {BLBox(0.0, 0.0, frame_.width, frame_.height)}});
}

std::optional<GpuDraw> GpuCanvas::close_layer(double opacity) {
    GpuDraw draw;
    draw.source = GpuDraw::Source::layer;
    draw.index = open_.back().layer;
    set(draw.quad.color, opacity, opacity, opacity, opacity);
    open_.pop_back();
    if (frame_.layers[draw.index].draws.empty()) return std::nullopt;
    draw.quad.mask[3] = 1.0f;
    return draw;
}

void GpuCanvas::end_layer(double opacity) {
    const auto draw = close_layer(opacity);
    if (!draw) return;
    const BLBoxI& used = frame_.layers[draw->index].bounds;
    add_draw(intersection(clip(), BLBox(used.x0, used.y0, used.x1, used.y1)), *draw);
}

void GpuCanvas::end_layer(const BLPoint (&corners)[4]) {
    BLPath path;
    path.add_polygon(corners, 4);
    end_layer(path);
}

void GpuCanvas::end_layer(const BLPath& outline) {
    const auto draw = close_layer(1.0);
    if (!draw) return;
    const BLBoxI& used = frame_.layers[draw->index].bounds;
    open_.back().clips.push_back(intersection(clip(), BLBox(used.x0, used.y0, used.x1, used.y1)));
    add_path(BLMatrix2D::make_identity(), outline, *draw);
    open_.back().clips.pop_back();
}

void GpuCanvas::add_image(const BLMatrix2D& at, const BLRect& target, const BLRectI& area, GpuDraw draw) {
    BLMatrix2D inverse;
    if (BLMatrix2D::invert(inverse, at) != BL_SUCCESS || !(target.w > 0.0) || !(target.h > 0.0)) return;
    inverse.post_translate(-target.x, -target.y);
    inverse.post_scale(area.w / target.w, area.h / target.h);
    inverse.post_translate(area.x, area.y);
    draw.quad.mask[3] = 1.0f;
    set(draw.quad.inverse, inverse.m00, inverse.m10, inverse.m01, inverse.m11);
    draw.quad.offset[0] = static_cast<float>(inverse.m20);
    draw.quad.offset[1] = static_cast<float>(inverse.m21);
    set(draw.quad.area, area.x, area.y, area.x + area.w - 1, area.y + area.h - 1);
    add_rect(at, target, draw);
}

void GpuCanvas::add_rect(const BLMatrix2D& at, const BLRect& rect, GpuDraw draw) {
    if (is_upright(at)) add_draw(intersection(clip(), upright(at, rect)), draw);
    else add_path(at, rect_path(rect), draw);
}

void GpuCanvas::add_draw(const BLBox& box, GpuDraw draw) {
    if (!(box.x0 < box.x1) || !(box.y0 < box.y1) || draw.quad.color[3] <= 0.0f) return;
    const BLBoxI pixels(static_cast<int>(std::floor(box.x0)), static_cast<int>(std::floor(box.y0)), static_cast<int>(std::ceil(box.x1)), static_cast<int>(std::ceil(box.y1)));
    set(draw.quad.rect, pixels.x0, pixels.y0, pixels.x1, pixels.y1);
    set(draw.quad.box, box.x0, box.y0, box.x1, box.y1);
    GpuLayer& layer = frame_.layers[open_.back().layer];
    layer.bounds = {std::min(layer.bounds.x0, pixels.x0), std::min(layer.bounds.y0, pixels.y0), std::max(layer.bounds.x1, pixels.x1), std::max(layer.bounds.y1, pixels.y1)};
    layer.draws.push_back(draw);
}

void GpuCanvas::flatten(const BLMatrix2D& at, const BLPath& path) {
    points_.clear();
    figures_.clear();
    const std::uint8_t* commands = path.command_data();
    const BLPoint* vertices = path.vertex_data();
    const auto point = [&](std::size_t i) { return at.map_point(vertices[i]); };
    // By Wang's formula, `bend` being the largest second difference times degree x (degree - 1).
    const auto steps_for = [](double bend) { return static_cast<int>(std::clamp(std::ceil(std::sqrt(bend / (8.0 * kFlatness))), 1.0, 256.0)); };
    const auto bend_at = [](const BLPoint& a, const BLPoint& b, const BLPoint& c) {
        const double x = a.x - 2.0 * b.x + c.x;
        const double y = a.y - 2.0 * b.y + c.y;
        return std::sqrt(x * x + y * y);
    };
    for (std::size_t i = 0; i < path.size(); ++i) {
        switch (commands[i]) {
            case BL_PATH_CMD_MOVE:
                figures_.push_back(points_.size());
                points_.push_back(point(i));
                break;
            case BL_PATH_CMD_ON: points_.push_back(point(i)); break;
            case BL_PATH_CMD_QUAD: {
                const BLPoint a = points_.back();
                const BLPoint b = point(i);
                const BLPoint c = point(i + 1);
                const int steps = steps_for(2.0 * bend_at(a, b, c));
                for (int step = 1; step < steps; ++step) {
                    const double t = static_cast<double>(step) / steps;
                    const double s = 1.0 - t;
                    points_.emplace_back(s * s * a.x + 2.0 * s * t * b.x + t * t * c.x, s * s * a.y + 2.0 * s * t * b.y + t * t * c.y);
                }
                points_.push_back(c);
                i += 1;
                break;
            }
            case BL_PATH_CMD_CUBIC: {
                const BLPoint a = points_.back();
                const BLPoint b = point(i);
                const BLPoint c = point(i + 1);
                const BLPoint d = point(i + 2);
                const int steps = steps_for(6.0 * std::max(bend_at(a, b, c), bend_at(b, c, d)));
                for (int step = 1; step < steps; ++step) {
                    const double t = static_cast<double>(step) / steps;
                    const double s = 1.0 - t;
                    const double w[] = {s * s * s, 3.0 * s * s * t, 3.0 * s * t * t, t * t * t};
                    points_.emplace_back(w[0] * a.x + w[1] * b.x + w[2] * c.x + w[3] * d.x, w[0] * a.y + w[1] * b.y + w[2] * c.y + w[3] * d.y);
                }
                points_.push_back(d);
                i += 2;
                break;
            }
            case BL_PATH_CMD_CLOSE: break;  // Every figure is closed when it is filled.
            default: throw std::logic_error("The GPU canvas does not know this kind of curve.");
        }
    }
}

void GpuCanvas::add_path(const BLMatrix2D& at, const BLPath& path, GpuDraw draw) {
    if (draw.quad.color[3] <= 0.0f) return;
    flatten(at, path);
    if (points_.empty()) return;
    BLBox around(points_[0].x, points_[0].y, points_[0].x, points_[0].y);
    for (const BLPoint& p : points_) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return;
        around = {std::min(around.x0, p.x), std::min(around.y0, p.y), std::max(around.x1, p.x), std::max(around.y1, p.y)};
    }
    const BLBox box = intersection(clip(), {std::floor(around.x0), std::floor(around.y0), std::ceil(around.x1), std::ceil(around.y1)});
    if (!(box.x0 < box.x1) || !(box.y0 < box.y1)) return;
    const BLBoxI region(static_cast<int>(std::floor(box.x0)), static_cast<int>(std::floor(box.y0)), static_cast<int>(std::ceil(box.x1)), static_cast<int>(std::ceil(box.y1)));

    const PagePlace place = masks_.place(region.x1 - region.x0, region.y1 - region.y0);
    if (frame_.mask_pages.size() <= static_cast<std::size_t>(place.page)) frame_.mask_pages.resize(static_cast<std::size_t>(place.page) + 1);
    std::vector<GpuEdge>& edges = frame_.mask_pages[static_cast<std::size_t>(place.page)];
    const BLPointI to_page(place.x - region.x0, place.y - region.y0);
    for (std::size_t f = 0; f < figures_.size(); ++f) {
        const std::size_t first = figures_[f];
        const std::size_t end = f + 1 < figures_.size() ? figures_[f + 1] : points_.size();
        // To the right of a whole figure its edges cancel out, so they need not be drawn there.
        double right = points_[first].x;
        for (std::size_t i = first; i < end; ++i) right = std::max(right, points_[i].x);
        for (std::size_t i = first; i < end; ++i) add_edge(edges, points_[i], points_[i + 1 < end ? i + 1 : first], region, to_page, right);
    }
    draw.mask_page = place.page;
    draw.quad.mask[0] = static_cast<float>(to_page.x);
    draw.quad.mask[1] = static_cast<float>(to_page.y);
    draw.quad.mask[2] = 1.0f;
    add_draw(box, draw);
}

// Cuts the edge to its region first, so that what the GPU gets is small numbers, however far the path goes.
void GpuCanvas::add_edge(std::vector<GpuEdge>& edges, BLPoint a, BLPoint b, const BLBoxI& region, const BLPointI& to_page, double right) {
    const double top = region.y0;
    const double bottom = region.y1;
    if (a.y == b.y || std::max(a.y, b.y) <= top || std::min(a.y, b.y) >= bottom || std::min(a.x, b.x) >= region.x1) return;
    const BLPoint from = a;
    const BLPoint step(b.x - a.x, b.y - a.y);
    const auto at_y = [&](double y) { return BLPoint(from.x + (y - from.y) * (step.x / step.y), y); };
    const auto at_x = [&](double x) { return BLPoint(x, from.y + (x - from.x) * (step.y / step.x)); };
    if (a.y < top) a = at_y(top);
    else if (a.y > bottom) a = at_y(bottom);
    if (b.y < top) b = at_y(top);
    else if (b.y > bottom) b = at_y(bottom);

    const double last = std::min(std::ceil(right), static_cast<double>(region.x1));
    const auto add = [&](const BLPoint& p, const BLPoint& q) {
        if (p.y == q.y) return;
        GpuEdge edge;
        set(edge.edge, p.x + to_page.x, p.y + to_page.y, q.x + to_page.x, q.y + to_page.y);
        const double left = std::floor(std::min(p.x, q.x));
        if (left >= last) return;
        set(edge.rect, left + to_page.x, std::floor(std::min(p.y, q.y)) + to_page.y, last + to_page.x, std::ceil(std::max(p.y, q.y)) + to_page.y);
        edges.push_back(edge);
    };
    // Left of the region, an edge counts the same as one along its left side. Right of it, it counts for nothing.
    const auto keep = [&](BLPoint p, BLPoint q) {
        if (std::max(p.x, q.x) <= region.x1) return add(p, q);
        if (std::min(p.x, q.x) >= region.x1) return;
        if (p.x > region.x1) p = at_x(region.x1);
        else q = at_x(region.x1);
        add(p, q);
    };
    const double side = region.x0;
    if (std::min(a.x, b.x) >= side) return keep(a, b);
    if (std::max(a.x, b.x) <= side) return add({side, a.y}, {side, b.y});
    const BLPoint crossing = at_x(side);
    if (a.x < side) {
        add({side, a.y}, crossing);
        keep(crossing, b);
    } else {
        keep(a, crossing);
        add(crossing, {side, b.y});
    }
}

}  // namespace ae
