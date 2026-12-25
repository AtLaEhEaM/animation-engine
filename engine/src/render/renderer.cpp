#include "render/renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "core/hash.h"
#include "core/math.h"
#include "rig/pose.h"
#include "render/text_layout.h"

namespace ae {
namespace {

constexpr double kBezel = 12.0;

template <typename... Handlers>
struct Overload : Handlers... {
    using Handlers::operator()...;
};
template <typename... Handlers>
Overload(Handlers...) -> Overload<Handlers...>;

// Matrices are built by Affine, not by Blend2D, so that they only use our own sine and cosine.
BLMatrix2D within(const BLMatrix2D& parent, const Affine& inner) {
    BLMatrix2D out(inner.a, inner.b, inner.c, inner.d, inner.tx, inner.ty);
    out.post_transform(parent);
    return out;
}

BLRgba32 with_alpha(Color color, double alpha) {
    const BLRgba32 in(color.argb);
    return BLRgba32(in.r(), in.g(), in.b(), static_cast<std::uint32_t>(in.a() * alpha + 0.5));
}

BLRgba32 shade(Color color, int amount) {
    const auto shift = [&](std::uint32_t channel) { return static_cast<std::uint32_t>(std::clamp(static_cast<int>(channel) + amount, 0, 255)); };
    const BLRgba32 in(color.argb);
    return BLRgba32(shift(in.r()), shift(in.g()), shift(in.b()), in.a());
}

BLPath outline(const ShapeData& shape) {
    BLPath path;
    const double w = shape.size.x;
    const double h = shape.size.y;
    switch (shape.kind) {
        case ShapeData::Kind::rect: {
            const double radius = std::min({shape.corner_radius, w / 2.0, h / 2.0});
            if (radius > 0.0) path.add_round_rect(BLRoundRect(-w / 2.0, -h / 2.0, w, h, radius));
            else path.add_rect(-w / 2.0, -h / 2.0, w, h);
            break;
        }
        case ShapeData::Kind::ellipse: path.add_ellipse(BLEllipse(0.0, 0.0, w / 2.0, h / 2.0)); break;
        case ShapeData::Kind::line:
        case ShapeData::Kind::polyline:
            path.move_to(shape.points[0].x, shape.points[0].y);
            for (std::size_t i = 1; i < shape.points.size(); ++i) path.line_to(shape.points[i].x, shape.points[i].y);
            break;
        case ShapeData::Kind::path: {
            BLPoint start;
            bool closed = false;
            for (const PathCommand& c : shape.path) {
                if (closed && c.kind != 'M' && c.kind != 'Z') path.move_to(start);  // Drawing continues from where the closed part began.
                switch (c.kind) {
                    case 'M':
                        start = BLPoint(c.v[0], c.v[1]);
                        path.move_to(start);
                        break;
                    case 'L': path.line_to(c.v[0], c.v[1]); break;
                    case 'Q': path.quad_to(c.v[0], c.v[1], c.v[2], c.v[3]); break;
                    case 'C': path.cubic_to(c.v[0], c.v[1], c.v[2], c.v[3], c.v[4], c.v[5]); break;
                    default:
                        if (!closed) path.close();
                }
                closed = c.kind == 'Z';
            }
            break;
        }
    }
    return path;
}

// The path as short straight lines, cut to the part between two fractions of its total length.
BLPath trimmed(const BLPath& path, double from, double to) {
    constexpr int kSteps = 48;  // Per curve. Joins are round, so the corners do not show.
    std::vector<std::vector<BLPoint>> figures;
    const std::uint8_t* commands = path.command_data();
    const BLPoint* v = path.vertex_data();
    const auto curve = [&](const BLPoint& a, const BLPoint& b, const BLPoint& c, const BLPoint& d) {
        for (int step = 1; step <= kSteps; ++step) {
            const double t = static_cast<double>(step) / kSteps;
            const double s = 1.0 - t;
            const double w[] = {s * s * s, 3.0 * s * s * t, 3.0 * s * t * t, t * t * t};
            figures.back().emplace_back(w[0] * a.x + w[1] * b.x + w[2] * c.x + w[3] * d.x, w[0] * a.y + w[1] * b.y + w[2] * c.y + w[3] * d.y);
        }
    };
    for (std::size_t i = 0; i < path.size(); ++i) {
        if (commands[i] == BL_PATH_CMD_MOVE) {
            figures.push_back({v[i]});
        } else if (commands[i] == BL_PATH_CMD_CLOSE) {
            figures.back().push_back(BLPoint(figures.back().front()));
        } else if (commands[i] == BL_PATH_CMD_ON) {
            figures.back().push_back(v[i]);
        } else if (commands[i] == BL_PATH_CMD_QUAD) {
            const BLPoint start = figures.back().back();
            const BLPoint& handle = v[i];
            const BLPoint& end = v[i + 1];
            curve(start, BLPoint((start.x + 2.0 * handle.x) / 3.0, (start.y + 2.0 * handle.y) / 3.0), BLPoint((end.x + 2.0 * handle.x) / 3.0, (end.y + 2.0 * handle.y) / 3.0), end);
            i += 1;
        } else if (commands[i] == BL_PATH_CMD_CUBIC) {
            const BLPoint start = figures.back().back();
            curve(start, v[i], v[i + 1], v[i + 2]);
            i += 2;
        }
    }

    const auto length = [](const BLPoint& a, const BLPoint& b) { return std::sqrt((b.x - a.x) * (b.x - a.x) + (b.y - a.y) * (b.y - a.y)); };
    double total = 0.0;
    for (const auto& figure : figures)
        for (std::size_t i = 1; i < figure.size(); ++i) total += length(figure[i - 1], figure[i]);
    const double first = from * total;
    const double last = to * total;
    BLPath out;
    double walked = 0.0;
    for (const auto& figure : figures) {
        bool drawing = false;
        for (std::size_t i = 1; i < figure.size(); ++i) {
            const double step = length(figure[i - 1], figure[i]);
            const double begin = std::max(first - walked, 0.0);
            const double end = std::min(last - walked, step);
            walked += step;
            if (!(step > 0.0) || begin >= end) continue;
            const auto along = [&](double distance) {
                const double t = distance / step;
                return BLPoint(figure[i - 1].x + (figure[i].x - figure[i - 1].x) * t, figure[i - 1].y + (figure[i].y - figure[i - 1].y) * t);
            };
            if (!drawing) out.move_to(along(begin));
            out.line_to(along(end));
            drawing = true;
        }
    }
    return out;
}

// One colour whose alpha is set by `alpha(x, y)`, from 0 to 1. Soft shapes are made here and scaled up,
// because Blend2D's gradients are not known to be identical on every processor.
template <typename Alpha>
BLImage soft_image(int width, int height, Color color, const Alpha& alpha) {
    BLImage image(width, height, BL_FORMAT_PRGB32);
    BLImageData data;
    image.make_mutable(&data);
    for (int y = 0; y < height; ++y) {
        auto* row = reinterpret_cast<std::uint32_t*>(static_cast<std::byte*>(data.pixel_data) + y * data.stride);
        for (int x = 0; x < width; ++x) {
            const double a = std::clamp(alpha(x + 0.5, y + 0.5), 0.0, 1.0) * ((color.argb >> 24) / 255.0);
            const auto part = [&](int shift) { return static_cast<std::uint32_t>(((color.argb >> shift) & 0xFFu) * a + 0.5) << shift; };
            row[x] = static_cast<std::uint32_t>(255.0 * a + 0.5) << 24 | part(16) | part(8) | part(0);
        }
    }
    return image;
}

double smooth(double x) { return ease({Easing::Kind::smooth_step}, x); }

class Painter {
public:
    Painter(const Resources& resources, int width, int height, Ticks time) : resources_(resources), width_(width), height_(height), time_(time) {}

    void draw_node(BLContext& ctx, const Stage& stage, const Node& node, const BLMatrix2D& parent) const {
        const NodeState state = node.at(time_);
        const Transform& t = state.transform;
        const NodeContent& content = state.changed ? *state.changed : node.content;
        if (!t.visible || t.opacity <= 0.0) return;
        const BLMatrix2D matrix = within(parent, place(t));
        if (!(std::fabs(matrix.determinant()) > 1.0e-12)) return;  // Squashed flat.

        if (t.opacity >= 1.0) return draw_parts(ctx, stage, node, content, matrix);
        // Draw at full strength on the side, then blend once, so overlapping parts do not show through.
        BLImage image(width_, height_, BL_FORMAT_PRGB32);
        BLContext side(image);
        side.clear_all();
        draw_parts(side, stage, node, content, matrix);
        side.end();
        ctx.save();
        ctx.reset_transform();
        ctx.set_global_alpha(t.opacity);
        ctx.blit_image(BLPointI(0, 0), image);
        ctx.restore();
    }

    void draw_effect(BLContext& ctx, const Stage& stage, const Effect& effect, const BLMatrix2D& world) const {
        if (time_ < effect.start || time_ >= effect.end) return;
        const double progress = static_cast<double>(time_ - effect.start) / static_cast<double>(effect.end - effect.start);
        // Effects that change the whole picture fade in and out, over a quarter of the clip or 400 ms if that is less.
        const double fade_ticks = std::min(static_cast<double>(effect.end - effect.start) / 4.0, static_cast<double>(ticks_from_ms(400)));
        const double shown = effect.strength * smooth(static_cast<double>(std::min(time_ - effect.start, effect.end - time_)) / fade_ticks);

        ctx.save();
        ctx.reset_transform();
        if (effect.kind == Effect::Kind::vignette) {
            const BLImage dark = soft_image(kSoftWidth, kSoftHeight, Color{0xFF000000u}, [&](double x, double y) {
                const double dx = x / kSoftWidth * 2.0 - 1.0;
                const double dy = y / kSoftHeight * 2.0 - 1.0;
                return shown * smooth((std::sqrt(dx * dx + dy * dy) - 0.6) / 0.8);
            });
            ctx.blit_image(BLRect(0.0, 0.0, width_, height_), dark);
            ctx.restore();
            return;
        }

        const BLPoint at = center_of(stage, effect.target, effect.place, world);
        const double scale = std::sqrt(std::fabs(world.determinant()));  // Pixels per world unit.
        const double radius = effect.radius * scale;
        if (effect.kind == Effect::Kind::spotlight) {
            const BLImage dark = soft_image(kSoftWidth, kSoftHeight, Color{0xFF000000u}, [&](double x, double y) {
                const double dx = x / kSoftWidth * width_ - at.x;
                const double dy = y / kSoftHeight * height_ - at.y;
                return shown * smooth((std::sqrt(dx * dx + dy * dy) / radius - 0.85) / 0.3);
            });
            ctx.blit_image(BLRect(0.0, 0.0, width_, height_), dark);
        } else if (effect.kind == Effect::Kind::glow_pulse) {
            const double wave = math::sin(math::kPi * effect.pulses * progress);
            const double strength = effect.strength * wave * wave;
            const BLImage glow = soft_image(kGlowSize, kGlowSize, effect.color, [&](double x, double y) {
                const double dx = x / kGlowSize * 2.0 - 1.0;
                const double dy = y / kGlowSize * 2.0 - 1.0;
                const double left = std::max(0.0, 1.0 - std::sqrt(dx * dx + dy * dy));
                return strength * left * left;
            });
            ctx.blit_image(BLRect(at.x - radius, at.y - radius, 2.0 * radius, 2.0 * radius), glow);
        } else {
            for (int i = 0; i < effect.count; ++i) {
                const auto random = [&](const char* stream) { return noise(effect.seed, effect.id, stream, static_cast<std::uint64_t>(i)); };
                // Evenly spread directions, each a little off, so there are no gaps.
                const math::SinCos direction = math::sincos_degrees((i + random("angle")) * 360.0 / effect.count);
                const double distance = effect.spread * scale * (0.4 + 0.6 * random("distance")) * ease({Easing::Kind::ease_out}, progress);
                const double size = effect.size * scale * (0.5 + 0.5 * random("size")) * (1.0 - progress);
                ctx.fill_circle(BLCircle(at.x + direction.cos * distance, at.y + direction.sin * distance, size / 2.0), with_alpha(effect.color, 1.0 - progress * progress));
            }
        }
        ctx.restore();
    }

private:
    static constexpr int kSoftWidth = 480;
    static constexpr int kSoftHeight = 270;
    static constexpr int kGlowSize = 192;

    BLMatrix2D matrix_of(const Stage& stage, std::size_t index, const BLMatrix2D& world) const {
        const Node& node = stage.nodes[index];
        BLMatrix2D outer = world;
        if (node.parent) {
            outer = matrix_of(stage, *node.parent, world);
            const auto* box = std::get_if<EnvironmentBox>(&stage.nodes[*node.parent].content);
            if (box && box->screen.x > 0.0) outer = within(outer, slot_of(*box));
            if (!node.attached.empty()) outer = within(outer, place_on(stage, *node.parent, node.attached));
        }
        return within(outer, place(node.transform_at(time_)));
    }

    BLPoint center_of(const Stage& stage, std::size_t index, const std::string& place, const BLMatrix2D& world) const {
        const bool character = std::holds_alternative<CharacterData>(stage.nodes[index].content);
        const Affine center = character ? place_on(stage, index, place) : Affine{};
        return matrix_of(stage, index, world).map_point(BLPoint(center.tx, center.ty));
    }

    // An anchor or part of a character, as it is posed now, in the character's node.
    Affine place_on(const Stage& stage, std::size_t index, const std::string& place) const {
        const NodeState state = stage.nodes[index].at(time_);
        const auto& data = std::get<CharacterData>(state.changed ? *state.changed : stage.nodes[index].content);
        return pose_character(stage, index, data, time_).place(*data.rig, place);
    }

    void draw_person(BLContext& ctx, const Stage& stage, const Node& node, const CharacterData& data, const BLMatrix2D& matrix) const {
        const CharacterPose pose = pose_character(stage, static_cast<std::size_t>(&node - stage.nodes.data()), data, time_);
        const auto child = [&](std::size_t index) {
            const Node& each = stage.nodes[index];
            draw_node(ctx, stage, each, each.attached.empty() ? matrix : within(matrix, pose.place(*data.rig, each.attached)));
        };
        const auto first_in_front = std::find_if(node.children.begin(), node.children.end(), [&](std::size_t index) { return stage.nodes[index].z >= 0; });
        std::for_each(node.children.begin(), first_in_front, child);
        ctx.save();
        for (const PlacedShape& each : draw_character(data, pose)) {
            ctx.set_transform(within(matrix, each.at));
            draw_shape(ctx, each.shape);
        }
        ctx.restore();
        std::for_each(first_in_front, node.children.end(), child);
    }

    void draw_parts(BLContext& ctx, const Stage& stage, const Node& node, const NodeContent& content, const BLMatrix2D& matrix) const {
        if (const auto* character = std::get_if<CharacterData>(&content)) return draw_person(ctx, stage, node, *character, matrix);
        const auto first_in_front = std::find_if(node.children.begin(), node.children.end(), [&](std::size_t child) { return stage.nodes[child].z >= 0; });
        const auto* box = std::get_if<EnvironmentBox>(&content);
        if (box && box->screen.x > 0.0) {
            draw_content(ctx, content, matrix);
            if (node.children.empty()) return;
            const BLMatrix2D slot = within(matrix, slot_of(*box));
            if (slot.m01 != 0.0 || slot.m10 != 0.0) {
                // Blend2D clips only to upright rectangles. Draw a turned screen on the side, then fill its outline with it.
                BLImage image(width_, height_, BL_FORMAT_PRGB32);
                BLContext side(image);
                side.clear_all();
                for (const std::size_t child : node.children) draw_node(side, stage, stage.nodes[child], slot);
                side.end();
                BLPoint corners[] = {{0.0, 0.0}, {box->screen.x, 0.0}, {box->screen.x, box->screen.y}, {0.0, box->screen.y}};
                for (BLPoint& corner : corners) corner = slot.map_point(corner);
                ctx.save();
                ctx.reset_transform();
                ctx.fill_polygon(corners, 4, BLPattern(image));
                ctx.restore();
                return;
            }
            ctx.save();
            ctx.set_transform(slot);
            ctx.clip_to_rect(BLRect(0.0, 0.0, box->screen.x, box->screen.y));
            for (const std::size_t child : node.children) draw_node(ctx, stage, stage.nodes[child], slot);
            ctx.restore();
            return;
        }
        for (auto child = node.children.begin(); child != first_in_front; ++child) draw_node(ctx, stage, stage.nodes[*child], matrix);
        draw_content(ctx, content, matrix);
        for (auto child = first_in_front; child != node.children.end(); ++child) draw_node(ctx, stage, stage.nodes[*child], matrix);
    }

    void draw_content(BLContext& ctx, const NodeContent& content, const BLMatrix2D& matrix) const {
        ctx.save();
        ctx.set_transform(matrix);
        std::visit(Overload{[](const Group&) {},
                            [&](const ShapeData& shape) { draw_shape(ctx, shape); },
                            [&](const TextData& text) { draw_text(ctx, text); },
                            [&](const SpriteData& sprite) { draw_sprite(ctx, sprite, matrix); },
                            [&](const EnvironmentBox& box) { draw_box(ctx, box, matrix); },
                            [&](const Placeholder& stand_in) { draw_placeholder(ctx, stand_in); },
                            [](const CharacterData&) {}},
                   content);
        ctx.restore();
    }

    static void draw_shape(BLContext& ctx, const ShapeData& shape) {
        const BLPath path = outline(shape);
        const bool closed = shape.kind != ShapeData::Kind::line;
        if (shape.fill && closed) ctx.fill_path(path, BLRgba32(shape.fill->argb));
        if (shape.stroke && shape.stroke_width > 0.0) {
            ctx.set_stroke_width(shape.stroke_width);
            ctx.set_stroke_caps(BL_STROKE_CAP_ROUND);
            ctx.set_stroke_join(BL_STROKE_JOIN_ROUND);
            const bool whole = shape.trim_start <= 0.0 && shape.trim_end >= 1.0;
            ctx.stroke_path(whole ? path : trimmed(path, shape.trim_start, shape.trim_end), BLRgba32(shape.stroke->argb));
        }
    }

    void draw_text(BLContext& ctx, const TextData& text) const {
        BLFont font;
        font.create_from_face(resources_.font(text.font), static_cast<float>(text.size));
        const TextLayout layout = lay_out(font, text);
        const BLFontMetrics& metrics = font.metrics();
        // The block is centred on the position. Within a line, ascent and descent are centred.
        double y = -layout.height / 2.0 + (text.line_height + metrics.ascent - metrics.descent) / 2.0;
        std::size_t left = shown_characters(layout, text.reveal);
        for (const TextLine& line : layout.lines) {
            const std::size_t bytes = bytes_of_characters(line.text, left);
            const double spare = layout.width - line.width;
            const double x = -layout.width / 2.0 + (text.align == TextData::Align::left ? 0.0 : text.align == TextData::Align::right ? spare : spare / 2.0);
            if (bytes > 0) ctx.fill_utf8_text(BLPoint(x, y), font, line.text.data(), bytes, BLRgba32(text.color.argb));
            y += text.line_height;
        }
    }

    // The smallest prebuilt size that is still at least as large as it will appear.
    static std::size_t pick_level(const std::vector<BLImage>& levels, double device_scale) {
        std::size_t level = 0;
        while (device_scale < 0.5 && level + 1 < levels.size()) {
            device_scale *= 2.0;
            ++level;
        }
        return level;
    }

    void draw_sprite(BLContext& ctx, const SpriteData& sprite, const BLMatrix2D& matrix) const {
        const std::vector<BLImage>& levels = resources_.image(sprite.asset);
        const double device_scale = std::sqrt(std::fabs(matrix.determinant())) * sprite.scale;
        const BLImage& image = levels[pick_level(levels, device_scale)];
        const double cell_width = static_cast<double>(levels[0].width()) / sprite.columns;
        const double cell_height = static_cast<double>(levels[0].height()) / sprite.rows;
        const double level_x = static_cast<double>(image.width()) / levels[0].width();
        const double level_y = static_cast<double>(image.height()) / levels[0].height();
        const BLRectI area(static_cast<int>(sprite.frame % sprite.columns * cell_width * level_x + 0.5),
                           static_cast<int>(sprite.frame / sprite.columns * cell_height * level_y + 0.5),
                           std::max(1, static_cast<int>(cell_width * level_x + 0.5)), std::max(1, static_cast<int>(cell_height * level_y + 0.5)));
        const BLRect target(-sprite.pivot.x * sprite.scale, -sprite.pivot.y * sprite.scale, cell_width * sprite.scale, cell_height * sprite.scale);
        if (!sprite.tint) {
            ctx.blit_image(target, image, area);
            return;
        }
        BLImage tinted(area.w, area.h, BL_FORMAT_PRGB32);
        BLContext side(tinted);
        side.clear_all();
        side.blit_image(BLPointI(0, 0), image, area);
        side.set_comp_op(BL_COMP_OP_MODULATE);
        side.fill_all(BLRgba32(sprite.tint->argb));
        side.end();
        ctx.blit_image(target, tinted);
    }

    void draw_box(BLContext& ctx, const EnvironmentBox& box, const BLMatrix2D& matrix) const {
        const BLRect area(-box.size.x / 2.0, -box.size.y / 2.0, box.size.x, box.size.y);
        const BLRgba32 color(box.color.argb);
        if (!box.asset.empty()) {
            const std::vector<BLImage>& levels = resources_.image(box.asset);
            const double device_scale = std::sqrt(std::fabs(matrix.determinant())) * box.size.x / levels[0].width();
            ctx.blit_image(area, levels[pick_level(levels, device_scale)]);
            return;
        }
        switch (box.role) {
            case EnvironmentBox::Role::background: ctx.fill_rect(area, color); break;
            case EnvironmentBox::Role::screen:
                ctx.fill_round_rect(BLRoundRect(area.x - kBezel, area.y - kBezel, area.w + 2.0 * kBezel, area.h + 2.0 * kBezel, kBezel), shade(box.color, 32));
                ctx.fill_rect(area, color);
                break;
            default: {
                const double radius = std::min({8.0, area.w / 4.0, area.h / 4.0});
                ctx.fill_round_rect(BLRoundRect(area.x, area.y, area.w, area.h, radius), color);
                ctx.fill_round_rect(BLRoundRect(area.x, area.y, area.w, std::min(6.0, area.h / 4.0), radius / 2.0), shade(box.color, 18));
            }
        }
    }

    void draw_placeholder(BLContext& ctx, const Placeholder& stand_in) const {
        constexpr Color accent{0xFF5CC8FFu};
        const BLRoundRect area(-stand_in.size.x / 2.0, -stand_in.size.y / 2.0, stand_in.size.x, stand_in.size.y, 24.0);
        ctx.fill_round_rect(area, with_alpha(accent, 0.12));
        ctx.set_stroke_width(3.0);
        ctx.stroke_round_rect(area, with_alpha(accent, 0.6));
        TextData label;
        label.text = stand_in.label;
        label.font = "inter_semibold";
        label.size = 36.0;
        label.line_height = 44.0;
        label.color = accent;
        draw_text(ctx, label);
    }

    const Resources& resources_;
    int width_;
    int height_;
    Ticks time_;
};

}  // namespace

BLImage Renderer::render(std::int64_t frame, int width, int height) const {
    const Ticks time = frame_time(frame, project_->fps);
    const Shot& shot = project_->shot_at(time);
    const Stage& stage = project_->stages[shot.stage];

    BLImage image(width, height, BL_FORMAT_XRGB32);
    BLContextCreateInfo single_thread{};
    BLContext ctx;
    if (image.is_empty() || ctx.begin(image, single_thread) != BL_SUCCESS) throw std::runtime_error("Not enough memory for a frame.");
    ctx.fill_all(BLRgba32(project_->background.argb | 0xFF000000u));

    const double sx = width / project_->width;
    const double sy = height / project_->height;
    const BLMatrix2D screen(sx, 0.0, 0.0, sy, 0.0, 0.0);
    const double zoom = shot.camera.zoom;
    BLMatrix2D world(zoom, 0.0, 0.0, zoom, project_->width / 2.0 - shot.camera.center.x * zoom, project_->height / 2.0 - shot.camera.center.y * zoom);
    world.post_transform(screen);

    const Painter painter(*resources_, width, height, time);
    for (const Layer& layer : stage.layers) {
        for (const std::size_t node : layer.nodes) painter.draw_node(ctx, stage, stage.nodes[node], layer.screen_space ? screen : world);
        if (layer.id != "fx") continue;
        for (const Effect& effect : stage.effects) painter.draw_effect(ctx, stage, effect, world);
    }
    if (ctx.end() != BL_SUCCESS) throw std::runtime_error("The frame could not be drawn.");
    return image;
}

std::string frame_hash(const BLImage& image) {
    BLImageData data;
    image.get_data(&data);
    const std::size_t row = static_cast<std::size_t>(data.size.w) * 4;
    std::vector<std::byte> pixels(row * static_cast<std::size_t>(data.size.h));
    for (int y = 0; y < data.size.h; ++y)
        std::memcpy(pixels.data() + static_cast<std::size_t>(y) * row, static_cast<const std::byte*>(data.pixel_data) + y * data.stride, row);
    return xxh128_hex(pixels);
}

std::vector<std::byte> encode_png(const BLImage& image) {
    BLImageCodec codec;
    BLArray<std::uint8_t> out;
    if (codec.find_by_name("PNG") != BL_SUCCESS || image.write_to_data(out, codec) != BL_SUCCESS) throw std::runtime_error("The PNG could not be encoded.");
    const auto* first = reinterpret_cast<const std::byte*>(out.data());
    return {first, first + out.size()};
}

}  // namespace ae
