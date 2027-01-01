#include "render/renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "core/hash.h"
#include "core/math.h"
#include "rig/pose.h"
#include "render/canvas.h"
#include "render/grey.h"
#include "render/subjects.h"
#include "render/text_layout.h"

namespace ae {
namespace {

constexpr double kBezel = 12.0;
constexpr double kInk = 5.0;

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
    // `colorful` is a node that a GreyCanvas has no effect on.
    Painter(const Resources& resources, int width, int height, Ticks time, const Node* colorful = nullptr) : resources_(resources), width_(width), height_(height), time_(time), colorful_(colorful) {}

    void draw_node(Canvas& canvas, const Stage& stage, const Node& node, const BLMatrix2D& parent) const {
        if (&node == colorful_)
            if (const auto* in_grey = dynamic_cast<const GreyCanvas*>(&canvas)) return draw_node(in_grey->inner(), stage, node, parent);
        const NodeState state = node.at(time_);
        const Transform& t = state.transform;
        const NodeContent& content = state.changed ? *state.changed : node.content;
        if (!t.visible || t.opacity <= 0.0) return;
        const BLMatrix2D matrix = within(parent, place(t));
        if (!(std::fabs(matrix.determinant()) > 1.0e-12)) return;  // Squashed flat.

        if (t.opacity >= 1.0) return draw_parts(canvas, stage, node, content, matrix);
        // Draw at full strength on the side, then blend once, so overlapping parts do not show through.
        canvas.begin_layer();
        draw_parts(canvas, stage, node, content, matrix);
        canvas.end_layer(t.opacity);
    }

    void draw_effect(Canvas& canvas, const Stage& stage, const Effect& effect, const BLMatrix2D& world) const {
        if (time_ < effect.start || time_ >= effect.end) return;
        const double progress = static_cast<double>(time_ - effect.start) / static_cast<double>(effect.end - effect.start);
        // Effects that change the whole picture fade in and out, over a quarter of the clip or 400 ms if that is less.
        const double fade_ticks = std::min(static_cast<double>(effect.end - effect.start) / 4.0, static_cast<double>(ticks_from_ms(400)));
        const double shown = effect.strength * smooth(static_cast<double>(std::min(time_ - effect.start, effect.end - time_)) / fade_ticks);

        if (effect.kind == Effect::Kind::vignette) {
            const BLImage dark = soft_image(kSoftWidth, kSoftHeight, Color{0xFF000000u}, [&](double x, double y) {
                const double dx = x / kSoftWidth * 2.0 - 1.0;
                const double dy = y / kSoftHeight * 2.0 - 1.0;
                return shown * smooth((std::sqrt(dx * dx + dy * dy) - 0.6) / 0.8);
            });
            canvas.soft_image(BLRect(0.0, 0.0, width_, height_), dark);
            return;
        }

        if (effect.kind == Effect::Kind::speed_lines) return draw_speed_lines(canvas, stage, effect, world, shown);
        const BLPoint at = center_of(stage, *effect.target, effect.place, world);
        const double scale = std::sqrt(std::fabs(world.determinant()));  // Pixels per world unit.
        const double radius = effect.radius * scale;
        if (effect.kind == Effect::Kind::spotlight) {
            const BLImage dark = soft_image(kSoftWidth, kSoftHeight, Color{0xFF000000u}, [&](double x, double y) {
                const double dx = x / kSoftWidth * width_ - at.x;
                const double dy = y / kSoftHeight * height_ - at.y;
                return shown * smooth((std::sqrt(dx * dx + dy * dy) / radius - 0.85) / 0.3);
            });
            canvas.soft_image(BLRect(0.0, 0.0, width_, height_), dark);
        } else if (effect.kind == Effect::Kind::glow_pulse) {
            const double wave = math::sin(math::kPi * effect.pulses * progress);
            const double strength = effect.strength * wave * wave;
            const BLImage glow = soft_image(kGlowSize, kGlowSize, effect.color, [&](double x, double y) {
                const double dx = x / kGlowSize * 2.0 - 1.0;
                const double dy = y / kGlowSize * 2.0 - 1.0;
                const double left = std::max(0.0, 1.0 - std::sqrt(dx * dx + dy * dy));
                return strength * left * left;
            });
            canvas.soft_image(BLRect(at.x - radius, at.y - radius, 2.0 * radius, 2.0 * radius), glow);
        } else {
            for (int i = 0; i < effect.count; ++i) {
                const auto random = [&](const char* stream) { return noise(effect.seed, effect.id, stream, static_cast<std::uint64_t>(i)); };
                // Evenly spread directions, each a little off, so there are no gaps.
                const math::SinCos direction = math::sincos_degrees((i + random("angle")) * 360.0 / effect.count);
                const double distance = effect.spread * scale * (0.4 + 0.6 * random("distance")) * ease({Easing::Kind::ease_out}, progress);
                const double size = effect.size * scale * (0.5 + 0.5 * random("size")) * (1.0 - progress);
                BLPath dot;
                dot.add_circle(BLCircle(at.x + direction.cos * distance, at.y + direction.sin * distance, size / 2.0));
                canvas.fill(BLMatrix2D::make_identity(), dot, with_alpha(effect.color, 1.0 - progress * progress));
            }
        }
    }

    // Where an effect is on the picture, in pixels. The middle if it has no target.
    BLPoint place_of(const Stage& stage, const Effect& effect, const BLMatrix2D& world) const {
        return effect.target ? center_of(stage, *effect.target, effect.place, world) : BLPoint(width_ / 2.0, height_ / 2.0);
    }

private:
    // Wedges that point at the target from beyond the edge of the picture. They change twelve times a second.
    void draw_speed_lines(Canvas& canvas, const Stage& stage, const Effect& effect, const BLMatrix2D& world, double shown) const {
        const BLPoint at = place_of(stage, effect, world);
        const double unit = std::sqrt(std::fabs(world.determinant()));
        const double far = std::sqrt(static_cast<double>(width_) * width_ + static_cast<double>(height_) * height_);
        const auto drawing = static_cast<std::uint64_t>((time_ - effect.start) * 12 / kTicksPerSecond);
        BLPath all;
        for (int i = 0; i < effect.count; ++i) {
            const auto random = [&](const char* stream) { return noise(effect.seed, effect.id, stream, drawing * 1000 + static_cast<std::uint64_t>(i)); };
            const math::SinCos way = math::sincos_degrees((i + random("angle")) * 360.0 / effect.count);
            const double tip = effect.radius * unit * (1.0 + 0.7 * random("length"));
            // About as wide as `size` near the edge of the picture.
            const double half = effect.size * unit * (0.4 + 1.2 * random("width"));
            all.move_to(at.x + way.cos * tip, at.y + way.sin * tip);
            all.line_to(at.x + way.cos * far - way.sin * half, at.y + way.sin * far + way.cos * half);
            all.line_to(at.x + way.cos * far + way.sin * half, at.y + way.sin * far - way.cos * half);
            all.close();
        }
        canvas.fill(BLMatrix2D::make_identity(), all, with_alpha(effect.color, shown));
    }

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
        const NodeContent& content = stage.nodes[index].content;
        const bool has_places = std::holds_alternative<CharacterData>(content) || std::holds_alternative<ComponentData>(content);
        const Affine center = has_places ? place_on(stage, index, place) : Affine{};
        return matrix_of(stage, index, world).map_point(BLPoint(center.tx, center.ty));
    }

    // An anchor or part of a character, as it is posed now, or a part of a component, in the space of its node.
    Affine place_on(const Stage& stage, std::size_t index, const std::string& place) const {
        if (std::holds_alternative<ComponentData>(stage.nodes[index].content)) return ae::place(stage.box_of(index, place, time_).center, 0.0);
        const NodeState state = stage.nodes[index].at(time_);
        const auto& data = std::get<CharacterData>(state.changed ? *state.changed : stage.nodes[index].content);
        return pose_character(stage, index, data, time_).place(*data.rig, place);
    }

    void draw_person(Canvas& canvas, const Stage& stage, const Node& node, const CharacterData& data, const BLMatrix2D& matrix) const {
        const CharacterPose pose = pose_character(stage, static_cast<std::size_t>(&node - stage.nodes.data()), data, time_);
        const auto child = [&](std::size_t index) {
            const Node& each = stage.nodes[index];
            draw_node(canvas, stage, each, each.attached.empty() ? matrix : within(matrix, pose.place(*data.rig, each.attached)));
        };
        const auto first_in_front = std::find_if(node.children.begin(), node.children.end(), [&](std::size_t index) { return stage.nodes[index].z >= 0; });
        std::for_each(node.children.begin(), first_in_front, child);
        for (const PlacedShape& each : draw_character(data, pose)) draw_shape(canvas, each.shape, within(matrix, each.at));
        std::for_each(first_in_front, node.children.end(), child);
    }

    void draw_parts(Canvas& canvas, const Stage& stage, const Node& node, const NodeContent& content, const BLMatrix2D& matrix) const {
        if (const auto* character = std::get_if<CharacterData>(&content)) return draw_person(canvas, stage, node, *character, matrix);
        const auto first_in_front = std::find_if(node.children.begin(), node.children.end(), [&](std::size_t child) { return stage.nodes[child].z >= 0; });
        const auto* box = std::get_if<EnvironmentBox>(&content);
        if (box && box->screen.x > 0.0) {
            draw_content(canvas, content, matrix);
            if (node.children.empty()) return;
            const BLMatrix2D slot = within(matrix, slot_of(*box));
            if (slot.m01 != 0.0 || slot.m10 != 0.0) {
                // Clips are upright. Draw a turned screen on the side, then cut it to the screen's outline.
                canvas.begin_layer();
                for (const std::size_t child : node.children) draw_node(canvas, stage, stage.nodes[child], slot);
                BLPoint corners[] = {{0.0, 0.0}, {box->screen.x, 0.0}, {box->screen.x, box->screen.y}, {0.0, box->screen.y}};
                for (BLPoint& corner : corners) corner = slot.map_point(corner);
                canvas.end_layer(corners);
                return;
            }
            canvas.push_clip(slot, BLRect(0.0, 0.0, box->screen.x, box->screen.y));
            for (const std::size_t child : node.children) draw_node(canvas, stage, stage.nodes[child], slot);
            canvas.pop_clip();
            return;
        }
        const auto index = static_cast<std::size_t>(&node - stage.nodes.data());
        const auto child = [&](std::size_t each) {
            const std::string& attached = stage.nodes[each].attached;
            draw_node(canvas, stage, stage.nodes[each], attached.empty() ? matrix : within(matrix, place_on(stage, index, attached)));
        };
        std::for_each(node.children.begin(), first_in_front, child);
        if (const auto* data = std::get_if<ComponentData>(&content)) draw_component(canvas, *data->component, stage.around(index, time_), matrix);
        else draw_content(canvas, content, matrix);
        std::for_each(first_in_front, node.children.end(), child);
    }

    void draw_component(Canvas& canvas, const PlacedComponent& component, const Surroundings& surroundings, const BLMatrix2D& matrix) const {
        Sketch sketch(component.theme());
        component.draw(time_, surroundings, sketch);
        for (const VisualItem& item : sketch.items) {
            const BLMatrix2D at = within(matrix, item.at);
            if (const auto* shape = std::get_if<ShapeData>(&item.what)) draw_shape(canvas, *shape, at);
            else draw_text(canvas, std::get<TextData>(item.what), at);
        }
    }

    void draw_content(Canvas& canvas, const NodeContent& content, const BLMatrix2D& matrix) const {
        std::visit(Overload{[](const Group&) {},
                            [&](const ShapeData& shape) { draw_shape(canvas, shape, matrix); },
                            [&](const TextData& text) { draw_text(canvas, text, matrix); },
                            [&](const SpriteData& sprite) { draw_sprite(canvas, sprite, matrix); },
                            [&](const EnvironmentBox& box) { draw_box(canvas, box, matrix); },
                            [&](const Placeholder& stand_in) { draw_placeholder(canvas, stand_in, matrix); },
                            [](const CharacterData&) {},
                            [](const ComponentData&) {}},
                   content);
    }

    static void draw_shape(Canvas& canvas, const ShapeData& shape, const BLMatrix2D& matrix) {
        const BLPath path = outline(shape);
        const bool closed = shape.kind != ShapeData::Kind::line;
        if (shape.fill && closed) canvas.fill(matrix, path, BLRgba32(shape.fill->argb));
        if (shape.stroke && shape.stroke_width > 0.0) {
            const bool whole = shape.trim_start <= 0.0 && shape.trim_end >= 1.0;
            canvas.stroke(matrix, whole ? path : trimmed(path, shape.trim_start, shape.trim_end), shape.stroke_width, BLRgba32(shape.stroke->argb));
        }
    }

    void draw_text(Canvas& canvas, const TextData& text, const BLMatrix2D& matrix) const {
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
            const double side = text.align == TextData::Align::left ? 0.0 : text.align == TextData::Align::right ? 1.0 : 0.5;
            const double x = spare * side - layout.width * (text.at_edge ? side : 0.5);
            if (bytes > 0) {
                const std::string_view shown = std::string_view(line.text).substr(0, bytes);
                if (text.stroke && text.stroke_width > 0.0) {
                    BLMatrix2D line_matrix = matrix;
                    line_matrix.translate(x, y);
                    canvas.stroke(line_matrix, letter_outlines(font, shown), text.stroke_width, BLRgba32(text.stroke->argb));
                }
                canvas.text(matrix, BLPoint(x, y), font, shown, BLRgba32(text.color.argb));
            }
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

    void draw_sprite(Canvas& canvas, const SpriteData& sprite, const BLMatrix2D& matrix) const {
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
        canvas.image(matrix, target, image, area, sprite.tint);
    }

    void draw_box(Canvas& canvas, const EnvironmentBox& box, const BLMatrix2D& matrix) const {
        const BLRect area(-box.size.x / 2.0, -box.size.y / 2.0, box.size.x, box.size.y);
        const BLRgba32 color(box.color.argb);
        if (!box.asset.empty()) {
            const std::vector<BLImage>& levels = resources_.image(box.asset);
            const double device_scale = std::sqrt(std::fabs(matrix.determinant())) * box.size.x / levels[0].width();
            const BLImage& image = levels[pick_level(levels, device_scale)];
            canvas.image(matrix, area, image, BLRectI(0, 0, image.width(), image.height()), std::nullopt);
            return;
        }
        switch (box.role) {
            case EnvironmentBox::Role::background: canvas.fill(matrix, area, color); break;
            case EnvironmentBox::Role::screen:
                canvas.fill(matrix, BLRoundRect(area.x - kBezel - kInk, area.y - kBezel - kInk, area.w + 2.0 * (kBezel + kInk), area.h + 2.0 * (kBezel + kInk), kBezel + kInk), BLRgba32(box.ink.argb));
                canvas.fill(matrix, BLRoundRect(area.x - kBezel, area.y - kBezel, area.w + 2.0 * kBezel, area.h + 2.0 * kBezel, kBezel), shade(box.color, 32));
                canvas.fill(matrix, area, color);
                break;
            default: {
                if (!box.art.empty()) break;  // The art is all of it.
                const double radius = std::min({8.0, area.w / 4.0, area.h / 4.0});
                canvas.fill(matrix, BLRoundRect(area.x, area.y, area.w, area.h, radius), color);
                canvas.fill(matrix, BLRoundRect(area.x, area.y, area.w, std::min(6.0, area.h / 4.0), radius / 2.0), shade(box.color, 18));
            }
        }
        for (const PlacedArt& each : box.art) draw_shape(canvas, each.shape, within(matrix, each.at));
    }

    void draw_placeholder(Canvas& canvas, const Placeholder& stand_in, const BLMatrix2D& matrix) const {
        constexpr Color accent{0xFF5CC8FFu};
        const BLRoundRect area(-stand_in.size.x / 2.0, -stand_in.size.y / 2.0, stand_in.size.x, stand_in.size.y, 24.0);
        canvas.fill(matrix, area, with_alpha(accent, 0.12));
        BLPath edge;
        edge.add_round_rect(area);
        canvas.stroke(matrix, edge, 3.0, with_alpha(accent, 0.6));
        TextData label;
        label.text = stand_in.label;
        label.font = "inter_semibold";
        label.size = 36.0;
        label.line_height = 44.0;
        label.color = accent;
        draw_text(canvas, label, matrix);
    }

    const Resources& resources_;
    int width_;
    int height_;
    Ticks time_;
    const Node* colorful_;
};

}  // namespace

void Renderer::draw_shot(Canvas& canvas, const Shot& shot, Ticks time, double closer, int width, int height) const {
    const Stage& stage = project_->stages[shot.stage];
    const BLMatrix2D screen(width / project_->width, 0.0, 0.0, height / project_->height, 0.0, 0.0);
    const BLMatrix2D world = within(screen, view_of(project_->camera_at(shot, time, closer), project_->width, project_->height));

    // Only the newest grey world counts. It leaves the layers on the picture itself alone.
    const Effect* grey_world = nullptr;
    for (const Effect& effect : stage.effects)
        if (effect.kind == Effect::Kind::grey_world && time >= effect.start && time < effect.end) grey_world = &effect;
    std::optional<GreyCanvas> in_grey;
    if (grey_world) {
        const Ticks fade = std::min((grey_world->end - grey_world->start) / 4, ticks_from_ms(400));
        const double shown = grey_world->strength * smooth(static_cast<double>(std::min(time - grey_world->start, grey_world->end - time)) / static_cast<double>(fade));
        in_grey.emplace(canvas, *resources_, *grey_world, shown);
    }
    const Painter painter(*resources_, width, height, time, grey_world && grey_world->target ? &stage.nodes[*grey_world->target] : nullptr);
    const auto draw_world = [&](Canvas& on, const BLMatrix2D& at) {
        for (const Layer& layer : stage.layers)
            if (!layer.screen_space)
                for (const std::size_t node : layer.nodes) painter.draw_node(on, stage, stage.nodes[node], at);
    };
    for (const Layer& layer : stage.layers) {
        Canvas& on = in_grey && !layer.screen_space ? *in_grey : canvas;
        canvas.scenery(layer.id == "background" || layer.id == "wall");
        for (const std::size_t node : layer.nodes) painter.draw_node(on, stage, stage.nodes[node], layer.screen_space ? screen : world);
        if (layer.id != "fx") continue;
        for (const Effect& effect : stage.effects) {
            if (effect.kind != Effect::Kind::magnifier) {
                if (effect.kind != Effect::Kind::grey_world) painter.draw_effect(canvas, stage, effect, world);
                continue;
            }
            if (time < effect.start || time >= effect.end) continue;
            // The glass grows from nothing and shrinks away again. What it shows is drawn anew, larger, so it is sharp.
            const Ticks fade = std::min((effect.end - effect.start) / 4, ticks_from_ms(250));
            const double shown = smooth(static_cast<double>(std::min(time - effect.start, effect.end - time)) / static_cast<double>(fade));
            const double pixels = width / project_->width;
            const double radius = effect.radius * pixels * shown;
            if (radius < 1.0) continue;
            const BLPoint under = painter.place_of(stage, effect, world);
            const BLPoint middle = effect.position ? BLPoint(effect.position->x * pixels, effect.position->y * pixels) : under;
            BLMatrix2D enlarged = world;
            enlarged.post_translate(-under.x, -under.y);
            enlarged.post_scale(effect.zoom, effect.zoom);
            enlarged.post_translate(middle.x, middle.y);
            BLPath glass;
            glass.add_circle(BLCircle(middle.x, middle.y, radius));
            canvas.begin_layer();
            canvas.fill(BLMatrix2D::make_identity(), BLRect(0.0, 0.0, width, height), background());
            draw_world(in_grey ? static_cast<Canvas&>(*in_grey) : canvas, enlarged);
            canvas.end_layer(glass);
            canvas.stroke(BLMatrix2D::make_identity(), glass, 10.0 * pixels, BLRgba32(effect.color.argb));
        }
    }
    canvas.scenery(true);
}

void Renderer::draw(Canvas& canvas, std::int64_t frame, int width, int height) const {
    const Ticks time = frame_time(frame, project_->fps);
    const Shot& shot = project_->shot_at(time);
    using enum Shot::Transition;
    if (shot.transition == cut || time >= shot.transition_end) return draw_shot(canvas, shot, time, 1.0, width, height);

    // Both shots are drawn. The one that ends goes on moving. Before the first shot there is only the background.
    const Shot* before = &shot == project_->shots.data() ? nullptr : &shot - 1;
    const double progress = static_cast<double>(time - shot.start) / static_cast<double>(shot.transition_end - shot.start);
    const double eased = ease({Easing::Kind::ease_in_out}, progress);
    const BLRect all(0.0, 0.0, width, height);
    const BLMatrix2D pixels = BLMatrix2D::make_identity();
    const auto old_shot = [&](double closer) {
        if (before) draw_shot(canvas, *before, time, closer, width, height);
    };
    const auto new_shot = [&](double closer) {
        canvas.fill(pixels, all, background());
        draw_shot(canvas, shot, time, closer, width, height);
    };
    if (shot.transition == fade_black) {
        if (progress < 0.5) old_shot(1.0);
        else draw_shot(canvas, shot, time, 1.0, width, height);
        canvas.fill(pixels, all, with_alpha(Color{0xFF000000u}, smooth(1.0 - std::fabs(2.0 * progress - 1.0))));
    } else if (shot.transition == wipe_left || shot.transition == wipe_right) {
        // Whole pixels, so that the two pictures meet without a seam. The edge moves the way the name says.
        const double shown = std::floor(eased * width + 0.5);
        old_shot(1.0);
        if (shown < 1.0) return;
        canvas.push_clip(pixels, shot.transition == wipe_left ? BLRect(width - shown, 0.0, shown, height) : BLRect(0.0, 0.0, shown, height));
        new_shot(1.0);
        canvas.pop_clip();
    } else {
        // Going through: the old picture comes closer until it is passed, and the new one settles behind it.
        const bool through = shot.transition == zoom_through;
        old_shot(through ? 1.0 + 0.9 * progress * progress : 1.0);
        canvas.begin_layer();
        new_shot(through ? 0.91 + 0.09 * ease({Easing::Kind::ease_out}, progress) : 1.0);
        canvas.end_layer(through ? smooth((progress - 0.25) / 0.6) : smooth(progress));
    }
}

// How long one drawing stays when a filter draws by hand: about seven a second, as in cartoons made on paper.
constexpr std::int64_t kBeatMs = 150;

GpuFrame Renderer::record(std::int64_t frame, int width, int height) const {
    GpuCanvas canvas(width, height, background());
    draw(canvas, frame, width, height);
    const std::size_t before = canvas.draws();
    if (!project_->filters.empty()) {
        SubjectsCanvas subjects(canvas);
        canvas.begin_layer();
        draw(subjects, frame, width, height);
        canvas.end_layer(1.0);
    }
    const bool found = canvas.draws() > before;
    GpuFrame out = canvas.finish();
    if (found) {  // Filters read it. It is not part of the picture.
        out.subjects = out.layers[0].draws.back();
        out.layers[0].draws.pop_back();
    }
    out.filters = project_->filters;
    out.scale = static_cast<float>(width / project_->width);
    out.beat = static_cast<float>(frame_time(frame, project_->fps) / ticks_from_ms(kBeatMs));
    return out;
}

BLImage Renderer::render(std::int64_t frame, int width, int height) const {
    if (gpu_) return gpu_->draw(record(frame, width, height));
    BLImage image(width, height, BL_FORMAT_XRGB32);
    CpuCanvas canvas(image, background());
    draw(canvas, frame, width, height);
    canvas.finish();
    return image;
}

std::string Renderer::content_hash(std::int64_t frame, int width, int height) const {
    const GpuFrame content = record(frame, width, height);
    std::string all;
    const auto add = [&]<typename T>(const std::vector<T>& list) { all += xxh128_hex(std::as_bytes(std::span(list))) + " "; };
    const auto number = [&](auto value) { all += std::to_string(value) + " "; };
    number(width);
    number(height);
    number(content.background.value);
    for (const auto& page : content.mask_pages) add(page);
    for (const BLImage& soft : content.soft) add(frame_pixels(soft));
    for (const GpuLayer& layer : content.layers) {
        number(layer.depth);
        for (const int edge : {layer.bounds.x0, layer.bounds.y0, layer.bounds.x1, layer.bounds.y1, layer.place.page, layer.place.x, layer.place.y}) number(edge);
        std::vector<GpuQuad> quads;
        quads.reserve(layer.draws.size());
        for (const GpuDraw& draw : layer.draws) {
            quads.push_back(draw.quad);
            number(draw.mask_page);
            number(static_cast<int>(draw.source));
            number(draw.index);
            if (draw.image) all += resources_->identity(draw.image) + " ";
        }
        add(quads);
    }
    return xxh128_hex(std::as_bytes(std::span(all)));
}

std::vector<std::byte> frame_pixels(const BLImage& image) {
    BLImageData data;
    image.get_data(&data);
    const std::size_t row = static_cast<std::size_t>(data.size.w) * 4;
    std::vector<std::byte> pixels(row * static_cast<std::size_t>(data.size.h));
    for (int y = 0; y < data.size.h; ++y)
        std::memcpy(pixels.data() + static_cast<std::size_t>(y) * row, static_cast<const std::byte*>(data.pixel_data) + y * data.stride, row);
    return pixels;
}

std::string frame_hash(const BLImage& image) { return xxh128_hex(frame_pixels(image)); }

std::vector<std::byte> encode_png(const BLImage& image) {
    BLImageCodec codec;
    BLArray<std::uint8_t> out;
    if (codec.find_by_name("PNG") != BL_SUCCESS || image.write_to_data(out, codec) != BL_SUCCESS) throw std::runtime_error("The PNG could not be encoded.");
    const auto* first = reinterpret_cast<const std::byte*>(out.data());
    return {first, first + out.size()};
}

}  // namespace ae
