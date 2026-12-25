#include "render/canvas.h"

#include <stdexcept>

namespace ae {

struct CpuCanvas::Surface {
    BLImage image;
    BLContext context;
};

CpuCanvas::CpuCanvas(BLImage& target, BLRgba32 background) {
    auto surface = std::make_unique<Surface>();
    const BLContextCreateInfo single_thread{};
    if (target.is_empty() || surface->context.begin(target, single_thread) != BL_SUCCESS) throw std::runtime_error("Not enough memory for a frame.");
    surface->context.fill_all(background);
    surfaces_.push_back(std::move(surface));
}

CpuCanvas::~CpuCanvas() = default;

void CpuCanvas::finish() {
    if (surfaces_.size() != 1 || surfaces_.back()->context.end() != BL_SUCCESS) throw std::runtime_error("The frame could not be drawn.");
}

BLContext& CpuCanvas::on(const BLMatrix2D& at) {
    BLContext& context = surfaces_.back()->context;
    context.set_transform(at);
    return context;
}

void CpuCanvas::fill(const BLMatrix2D& at, const BLPath& path, BLRgba32 color) { on(at).fill_path(path, color); }
void CpuCanvas::fill(const BLMatrix2D& at, const BLRect& rect, BLRgba32 color) { on(at).fill_rect(rect, color); }
void CpuCanvas::fill(const BLMatrix2D& at, const BLRoundRect& rect, BLRgba32 color) { on(at).fill_round_rect(rect, color); }

void CpuCanvas::stroke(const BLMatrix2D& at, const BLPath& path, double width, BLRgba32 color) {
    BLContext& context = on(at);
    context.set_stroke_width(width);
    context.set_stroke_caps(BL_STROKE_CAP_ROUND);
    context.set_stroke_join(BL_STROKE_JOIN_ROUND);
    context.stroke_path(path, color);
}

void CpuCanvas::text(const BLMatrix2D& at, const BLPoint& origin, const BLFont& font, std::string_view line, BLRgba32 color) {
    on(at).fill_utf8_text(origin, font, line.data(), line.size(), color);
}

void CpuCanvas::image(const BLMatrix2D& at, const BLRect& target, const BLImage& image, const BLRectI& area, std::optional<Color> tint) {
    BLContext& context = on(at);
    if (!tint) {
        context.blit_image(target, image, area);
        return;
    }
    BLImage tinted(area.w, area.h, BL_FORMAT_PRGB32);
    BLContext side(tinted);
    side.clear_all();
    side.blit_image(BLPointI(0, 0), image, area);
    side.set_comp_op(BL_COMP_OP_MODULATE);
    side.fill_all(BLRgba32(tint->argb));
    side.end();
    context.blit_image(target, tinted);
}

void CpuCanvas::soft_image(const BLRect& target, const BLImage& image) { on(BLMatrix2D::make_identity()).blit_image(target, image); }

void CpuCanvas::push_clip(const BLMatrix2D& at, const BLRect& rect) {
    surfaces_.back()->context.save();
    on(at).clip_to_rect(rect);
}

void CpuCanvas::pop_clip() { surfaces_.back()->context.restore(); }

void CpuCanvas::begin_layer() {
    const BLSize size = surfaces_.front()->context.target_size();
    auto surface = std::make_unique<Surface>();
    surface->image = BLImage(static_cast<int>(size.w), static_cast<int>(size.h), BL_FORMAT_PRGB32);
    if (surface->context.begin(surface->image) != BL_SUCCESS) throw std::runtime_error("Not enough memory for a frame.");
    surface->context.clear_all();
    surfaces_.push_back(std::move(surface));
}

BLImage CpuCanvas::take_layer() {
    const std::unique_ptr<Surface> layer = std::move(surfaces_.back());
    surfaces_.pop_back();
    layer->context.end();
    return std::move(layer->image);
}

void CpuCanvas::end_layer(double opacity) {
    const BLImage image = take_layer();
    BLContext& context = on(BLMatrix2D::make_identity());
    context.set_global_alpha(opacity);
    context.blit_image(BLPointI(0, 0), image);
    context.set_global_alpha(1.0);
}

void CpuCanvas::end_layer(const BLPoint (&corners)[4]) {
    const BLImage image = take_layer();
    on(BLMatrix2D::make_identity()).fill_polygon(corners, 4, BLPattern(image));
}

void CpuCanvas::end_layer(const BLPath& outline) {
    const BLImage image = take_layer();
    on(BLMatrix2D::make_identity()).fill_path(outline, BLPattern(image));
}

}  // namespace ae
