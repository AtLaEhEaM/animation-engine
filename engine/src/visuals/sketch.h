// What a technical visual looks like at one moment: a flat list of shapes and texts, and the places of its
// parts. Components draw into a Sketch, and the renderer draws the list like any other shapes.
#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "compile/shape.h"
#include "core/font_metrics.h"
#include "core/time.h"

namespace ae {

struct Box {
    Vec2 center;
    Vec2 size;
    double left() const { return center.x - size.x / 2.0; }
    double right() const { return center.x + size.x / 2.0; }
    double top() const { return center.y - size.y / 2.0; }
    double bottom() const { return center.y + size.y / 2.0; }
    static Box of(double left, double top, double width, double height) { return {{left + width / 2.0, top + height / 2.0}, {width, height}}; }
    Box grown(double by) const { return {center, {size.x + 2.0 * by, size.y + 2.0 * by}}; }
};

// The smallest upright box around `box` after `map`.
Box mapped(const Affine& map, const Box& box);

// Colours and fonts of templates/theme.json.
struct Theme {
    Color background, panel, line, text, muted, accent, ok, warn, danger, pattern, pattern_2, ink;
    std::map<std::string, FontMetrics> fonts;

    static Theme from(const Json& theme, std::map<std::string, FontMetrics> fonts);
    // The colour of a "style": default, accent, ok, warn, danger or muted.
    Color style(const std::string& name) const;
    double width(std::string_view text, const std::string& font, double size) const;
};

Color blend(Color from, Color to, double amount);
Color faded(Color color, double alpha);
double lerp(double from, double to, double amount);
Vec2 lerp(Vec2 from, Vec2 to, double amount);

struct VisualItem {
    Affine at;
    std::variant<ShapeData, TextData> what;
};

class Sketch {
public:
    using Align = TextData::Align;

    explicit Sketch(const Theme& look) : theme(look) {}

    const Theme& theme;
    std::vector<VisualItem> items;
    std::map<std::string, Box> parts;  // "" is the whole component.

    // Apply to everything drawn until they are changed again.
    double alpha = 1.0;
    Affine at;

    void part(const std::string& name, const Box& box) { parts.insert_or_assign(name, mapped(at, box)); }

    void rect(const Box& box, double radius, std::optional<Color> fill, std::optional<Color> stroke = std::nullopt, double stroke_width = 3.0);
    void ellipse(const Box& box, std::optional<Color> fill, std::optional<Color> stroke = std::nullopt, double stroke_width = 3.0);
    void line(std::vector<Vec2> points, Color color, double width, double from = 0.0, double to = 1.0);
    void polygon(const std::vector<Vec2>& points, std::optional<Color> fill, std::optional<Color> stroke = std::nullopt, double stroke_width = 3.0);
    // One line of text. `at` is its left end, middle or right end, halfway up.
    void text(std::string text, Vec2 where, const std::string& font, double size, Color color, Align align = Align::center);
    // The same, made smaller if it is wider than `max_width`.
    void fitted(const std::string& text, Vec2 where, const std::string& font, double size, Color color, Align align, double max_width);
    // Several lines, broken between words, centred on `where` and made smaller until they fit the box.
    void paragraph(const std::string& text, const Box& box, const std::string& font, double size, Color color, Align align = Align::center);

private:
    void add(ShapeData shape, Vec2 where);
};

// A line made of points, with places along it given as fractions of its length.
class Route {
public:
    explicit Route(std::vector<Vec2> points);
    Vec2 at(double part) const;
    double length() const { return total_; }
    // The points between two parts.
    std::vector<Vec2> between(double from, double to) const;
    const std::vector<Vec2>& points() const { return points_; }

private:
    std::vector<Vec2> points_;
    std::vector<double> reached_;
    double total_ = 0.0;
};

std::vector<Vec2> curve(Vec2 a, Vec2 b, Vec2 c, Vec2 d, int steps = 28);

struct ArrowHeads {
    bool start = false;
    bool end = true;
};
// A line of which the part up to `drawn` is there, with a head on its moving tip.
void arrow(Sketch& sketch, const Route& route, Color color, double width, double drawn, ArrowHeads heads = {});

// ---- Things that change ----

// 0 before `start`, 1 from `end` on, smooth in between.
double eased(Ticks time, Ticks start, Ticks end);
double linear(Ticks time, Ticks start, Ticks end);
// Rises to 1 at the start of a clip and falls back to 0 at its end.
double during(Ticks time, Ticks start, Ticks end);

// A number that moves to new values one after another.
class Level {
public:
    explicit Level(double first = 0.0) : first_(first) {}
    void to(double value, Ticks start, Ticks end) { changes_.push_back({value, start, end}); }
    double at(Ticks time) const;
    bool changes() const { return !changes_.empty(); }

private:
    struct Change {
        double value;
        Ticks start;
        Ticks end;
    };
    double first_;
    std::vector<Change> changes_;  // In order.
};

// A text that is replaced by others, fading from one to the next.
class Wording {
public:
    explicit Wording(std::string first = "") : first_(std::move(first)) {}
    void to(std::string text, Ticks start, Ticks end) { changes_.push_back({std::move(text), start, end}); }
    const std::string& last() const { return changes_.empty() ? first_ : changes_.back().text; }
    void draw(Sketch& sketch, Ticks time, Vec2 where, const std::string& font, double size, Color color, TextData::Align align, double max_width) const;
    // 1 while a change is happening, 0 otherwise.
    double fresh(Ticks time) const;

private:
    struct Change {
        std::string text;
        Ticks start;
        Ticks end;
    };
    std::string first_;
    std::vector<Change> changes_;
};

// Boxes whose arrangement changes in steps. Things glide from each arrangement to the next, also while
// several steps overlap, and fade in and out when they are added or left out.
class Glide {
public:
    using Layout = std::map<std::string, Box>;
    // The first call gives the arrangement at the beginning.
    void add(Ticks start, Ticks end, Layout layout) { steps_.push_back({start, end, std::move(layout)}); }
    // How much of it is there, from 0 to 1.
    double shown(const std::string& key, Ticks time) const;
    // Before something is there, the place where it will appear.
    Box at(const std::string& key, Ticks time) const;

private:
    struct Step {
        Ticks start;
        Ticks end;
        Layout layout;
    };
    std::vector<Step> steps_;
};

}  // namespace ae
