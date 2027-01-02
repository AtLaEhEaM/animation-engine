#include "visuals/sketch.h"

#include <algorithm>
#include <cmath>

#include "core/easing.h"

namespace ae {

double lerp(double from, double to, double amount) { return from + (to - from) * amount; }
Vec2 lerp(Vec2 from, Vec2 to, double amount) { return {lerp(from.x, to.x, amount), lerp(from.y, to.y, amount)}; }

Box mapped(const Affine& map, const Box& box) {
    const Vec2 center = map.map(box.center);
    return {center, {std::fabs(map.a) * box.size.x + std::fabs(map.c) * box.size.y, std::fabs(map.b) * box.size.x + std::fabs(map.d) * box.size.y}};
}

Theme Theme::from(const Json& theme, std::map<std::string, FontMetrics> fonts) {
    Theme out;
    const auto color = [&](const char* name) { return parse_color(theme["colors"][name].get<std::string>()); };
    out.background = color("background");
    out.panel = color("panel");
    out.line = color("line");
    out.text = color("text");
    out.muted = color("muted");
    out.accent = color("accent");
    out.ok = color("ok");
    out.warn = color("warn");
    out.danger = color("danger");
    out.pattern = color("pattern");
    out.pattern_2 = color("pattern_2");
    out.ink = color("ink");
    out.fonts = std::move(fonts);
    return out;
}

Color Theme::style(const std::string& name) const {
    return name == "accent" ? accent : name == "ok" ? ok : name == "warn" ? warn : name == "danger" ? danger : name == "muted" ? line : blend(line, text, 0.35);
}

double Theme::width(std::string_view words, const std::string& font, double size) const {
    const auto found = fonts.find(font);
    return size * (found == fonts.end() ? 0.6 * static_cast<double>(code_points(words).size()) : found->second.width(words));
}

Color blend(Color from, Color to, double amount) {
    amount = std::clamp(amount, 0.0, 1.0);
    std::uint32_t out = 0;
    for (const int shift : {0, 8, 16, 24}) {
        const double a = (from.argb >> shift) & 0xFFu;
        const double b = (to.argb >> shift) & 0xFFu;
        out |= static_cast<std::uint32_t>(lerp(a, b, amount) + 0.5) << shift;
    }
    return {out};
}

Color faded(Color color, double alpha) {
    const double a = (color.argb >> 24) * std::clamp(alpha, 0.0, 1.0);
    return {(color.argb & 0xFFFFFFu) | static_cast<std::uint32_t>(a + 0.5) << 24};
}

// ---- Sketch ----

void Sketch::add(ShapeData shape, Vec2 where) {
    const auto fade = [&](std::optional<Color>& color) {
        if (color) color = faded(*color, alpha);
        if (color && color->argb >> 24 == 0) color.reset();
    };
    fade(shape.fill);
    fade(shape.stroke);
    if (shape.fill || shape.stroke) items.push_back({at * place(where, 0.0), std::move(shape)});
}

void Sketch::rect(const Box& box, double radius, std::optional<Color> fill, std::optional<Color> stroke, double stroke_width) {
    if (!(box.size.x > 0.0) || !(box.size.y > 0.0)) return;
    ShapeData shape;
    shape.size = box.size;
    shape.corner_radius = radius;
    shape.fill = fill;
    shape.stroke = stroke;
    shape.stroke_width = stroke_width;
    add(std::move(shape), box.center);
}

void Sketch::ellipse(const Box& box, std::optional<Color> fill, std::optional<Color> stroke, double stroke_width) {
    if (!(box.size.x > 0.0) || !(box.size.y > 0.0)) return;
    ShapeData shape;
    shape.kind = ShapeData::Kind::ellipse;
    shape.size = box.size;
    shape.fill = fill;
    shape.stroke = stroke;
    shape.stroke_width = stroke_width;
    add(std::move(shape), box.center);
}

void Sketch::line(std::vector<Vec2> points, Color color, double width, double from, double to) {
    if (points.size() < 2 || from >= to) return;
    ShapeData shape;
    shape.kind = ShapeData::Kind::polyline;
    shape.points = from > 0.0 || to < 1.0 ? Route(std::move(points)).between(from, to) : std::move(points);
    if (shape.points.size() < 2) return;
    shape.stroke = color;
    shape.stroke_width = width;
    add(std::move(shape), {});
}

void Sketch::polygon(const std::vector<Vec2>& points, std::optional<Color> fill, std::optional<Color> stroke, double stroke_width) {
    ShapeData shape;
    shape.kind = ShapeData::Kind::path;
    for (const Vec2& point : points) {
        PathCommand command{};
        command.kind = shape.path.empty() ? 'M' : 'L';
        command.v[0] = point.x;
        command.v[1] = point.y;
        shape.path.push_back(command);
    }
    PathCommand close{};
    close.kind = 'Z';
    shape.path.push_back(close);
    shape.fill = fill;
    shape.stroke = stroke;
    shape.stroke_width = stroke_width;
    add(std::move(shape), {});
}

void Sketch::text(std::string text, Vec2 where, const std::string& font, double size, Color color, Align align) {
    color = faded(color, alpha);
    if (text.empty() || size < 0.01 || color.argb >> 24 == 0) return;
    TextData out;
    out.text = std::move(text);
    out.font = font;
    out.size = size;
    out.line_height = size * 1.2;
    out.color = color;
    out.align = align;
    out.at_edge = true;
    items.push_back({at * place(where, 0.0), std::move(out)});
}

void Sketch::fitted(const std::string& text, Vec2 where, const std::string& font, double size, Color color, Align align, double max_width) {
    const double width = theme.width(text, font, size);
    if (width > max_width) size *= std::max(max_width, 0.0) / width;
    this->text(text, where, font, size, color, align);
}

void Sketch::paragraph(const std::string& text, const Box& box, const std::string& font, double size, Color color, Align align) {
    std::vector<std::string> lines;
    for (int attempt = 0; attempt < 24; ++attempt) {
        lines = {""};
        double widest = 0.0;
        for (std::size_t from = 0; from <= text.size();) {
            const std::size_t to = std::min(text.find_first_of(" \n", from), text.size());
            const std::string word = text.substr(from, to - from);
            const std::string longer = lines.back().empty() ? word : lines.back() + " " + word;
            if (lines.back().empty() || theme.width(longer, font, size) <= box.size.x) lines.back() = longer;
            else lines.push_back(word);
            widest = std::max(widest, theme.width(lines.back(), font, size));
            if (to < text.size() && text[to] == '\n') lines.emplace_back();
            from = to + 1;
        }
        if (widest <= box.size.x && static_cast<double>(lines.size()) * size * 1.2 <= box.size.y) break;
        size *= 0.92;
    }
    const double x = align == Align::left ? box.left() : align == Align::right ? box.right() : box.center.x;
    double y = box.center.y - (static_cast<double>(lines.size()) - 1.0) / 2.0 * size * 1.2;
    for (const std::string& line : lines) {
        this->text(line, {x, y}, font, size, color, align);
        y += size * 1.2;
    }
}

// ---- Routes ----

Route::Route(std::vector<Vec2> points) : points_(std::move(points)) {
    for (std::size_t i = 0; i < points_.size(); ++i) {
        if (i > 0) {
            const double dx = points_[i].x - points_[i - 1].x;
            const double dy = points_[i].y - points_[i - 1].y;
            total_ += std::sqrt(dx * dx + dy * dy);
        }
        reached_.push_back(total_);
    }
}

Vec2 Route::at(double part) const {
    if (points_.empty()) return {};
    const double wanted = std::clamp(part, 0.0, 1.0) * total_;
    for (std::size_t i = 1; i < points_.size(); ++i) {
        if (reached_[i] < wanted) continue;
        const double step = reached_[i] - reached_[i - 1];
        return step > 0.0 ? lerp(points_[i - 1], points_[i], (wanted - reached_[i - 1]) / step) : points_[i];
    }
    return points_.back();
}

std::vector<Vec2> Route::between(double from, double to) const {
    from = std::clamp(from, 0.0, 1.0);
    to = std::clamp(to, 0.0, 1.0);
    if (!(from < to) || !(total_ > 0.0)) return {};
    std::vector<Vec2> out = {at(from)};
    for (std::size_t i = 0; i < points_.size(); ++i)
        if (reached_[i] > from * total_ && reached_[i] < to * total_) out.push_back(points_[i]);
    out.push_back(at(to));
    return out;
}

std::vector<Vec2> curve(Vec2 a, Vec2 b, Vec2 c, Vec2 d, int steps) {
    std::vector<Vec2> out;
    for (int i = 0; i <= steps; ++i) out.push_back(lerp(lerp(lerp(a, b, i / double(steps)), lerp(b, c, i / double(steps)), i / double(steps)),
                                                        lerp(lerp(b, c, i / double(steps)), lerp(c, d, i / double(steps)), i / double(steps)), i / double(steps)));
    return out;
}

void arrow(Sketch& sketch, const Route& route, Color color, double width, double drawn, ArrowHeads heads) {
    if (drawn <= 0.0 || route.length() < 1.0) return;
    const double size = std::min(width * 4.5, route.length() * 0.45);
    const double part = size / route.length();
    drawn = std::min(drawn, 1.0);
    // The line stops inside the head, so that its blunt end does not show at the tip.
    const double end = heads.end ? drawn - 0.7 * part : drawn;
    const double start = heads.start ? 0.7 * part : 0.0;
    if (end > start) sketch.line(route.between(start, end), color, width);
    const auto head = [&](Vec2 tip, Vec2 back, double scale) {
        const double dx = tip.x - back.x;
        const double dy = tip.y - back.y;
        const double length = std::sqrt(dx * dx + dy * dy);
        if (length < 1.0e-6) return;
        const Vec2 along{dx / length, dy / length};
        const Vec2 base{tip.x - along.x * size * scale, tip.y - along.y * size * scale};
        const double half = size * 0.48 * scale;
        sketch.polygon({tip, {base.x - along.y * half, base.y + along.x * half}, {base.x + along.y * half, base.y - along.x * half}}, color);
    };
    const double grown = std::min(1.0, drawn / std::max(part, 1.0e-6));
    if (heads.end) head(route.at(drawn), route.at(std::max(0.0, drawn - part)), grown);
    if (heads.start) head(route.at(0.0), route.at(part), grown);
}

// ---- Change ----

double linear(Ticks time, Ticks start, Ticks end) {
    if (time >= end) return 1.0;
    if (time <= start) return 0.0;
    return static_cast<double>(time - start) / static_cast<double>(end - start);
}

double eased(Ticks time, Ticks start, Ticks end) { return ease({Easing::Kind::ease_in_out}, linear(time, start, end)); }

double during(Ticks time, Ticks start, Ticks end) {
    if (time < start || time >= end) return 0.0;
    const Ticks ramp = std::max<Ticks>(1, std::min(ticks_from_ms(250), (end - start) / 3));
    return ease({Easing::Kind::smooth_step}, std::min(linear(time, start, start + ramp), 1.0 - linear(time, end - ramp, end)));
}

double Level::at(Ticks time) const {
    double value = first_;
    for (const Change& change : changes_) {
        if (time < change.start) break;
        value = lerp(value, change.value, eased(time, change.start, change.end));
    }
    return value;
}

void Wording::draw(Sketch& sketch, Ticks time, Vec2 where, const std::string& font, double size, Color color, TextData::Align align, double max_width) const {
    const std::string* before = &first_;
    const std::string* now = &first_;
    double change = 1.0;
    for (const Change& each : changes_) {
        if (time < each.start) break;
        before = now;
        now = &each.text;
        change = linear(time, each.start, each.end);
    }
    const double alpha = sketch.alpha;
    // The old text is gone before the new one comes, because two texts on top of each other cannot be read.
    if (change < 0.5) {
        sketch.alpha = alpha * (1.0 - 2.0 * change);
        sketch.fitted(*before, where, font, size, color, align, max_width);
    } else {
        sketch.alpha = alpha * (2.0 * change - 1.0);
        sketch.fitted(*now, where, font, size, color, align, max_width);
    }
    sketch.alpha = alpha;
}

double Wording::fresh(Ticks time) const {
    double out = 0.0;
    for (const Change& change : changes_) out = std::max(out, during(time, change.start, change.end));
    return out;
}

double Glide::shown(const std::string& key, Ticks time) const {
    double out = 0.0;
    bool before = false;
    for (std::size_t i = 0; i < steps_.size(); ++i) {
        const bool now = steps_[i].layout.contains(key);
        // Things appear once the others have mostly made room, and are gone before the others close up.
        const Ticks middle = steps_[i].start + (steps_[i].end - steps_[i].start) * 2 / 5;
        if (now != before) out += i == 0 ? 1.0 : now ? eased(time, middle, steps_[i].end) : -eased(time, steps_[i].start, middle);
        before = now;
    }
    return std::clamp(out, 0.0, 1.0);
}

Box Glide::at(const std::string& key, Ticks time) const {
    std::optional<Box> out;
    Box last;
    for (const Step& step : steps_) {
        const auto found = step.layout.find(key);
        if (found == step.layout.end()) continue;
        const Box& box = found->second;
        if (!out) {
            out = box;
        } else {
            const double done = eased(time, step.start, step.end);
            out->center.x += (box.center.x - last.center.x) * done;
            out->center.y += (box.center.y - last.center.y) * done;
            out->size.x += (box.size.x - last.size.x) * done;
            out->size.y += (box.size.y - last.size.y) * done;
        }
        last = box;
    }
    return out.value_or(Box{});
}

}  // namespace ae
