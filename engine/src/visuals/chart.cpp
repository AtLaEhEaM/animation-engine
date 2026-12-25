// diagram.chart.
#include <algorithm>
#include <charconv>
#include <cmath>

#include "visuals/component.h"

namespace ae {
namespace {

constexpr const char* kLabel = "inter_semibold";
constexpr const char* kBody = "inter_regular";

// The shortest text of a number, with "k" and "M" for round thousands and millions.
std::string number_text(double value) {
    const auto plain = [](double v) {
        char text[40];
        const auto end = std::to_chars(text, text + sizeof text, v, std::chars_format::fixed, 6).ptr;
        std::string out(text, end);
        out.erase(out.find_last_not_of('0') + 1);
        if (out.ends_with('.')) out.pop_back();
        return out == "-0" ? std::string("0") : out;
    };
    const double size = std::fabs(value);
    if (size >= 1.0e6) return plain(value / 1.0e6) + "M";
    if (size >= 1.0e4) return plain(value / 1.0e3) + "k";
    return plain(value);
}

// 1, 2 or 5 times a power of ten, at least `rough`.
double nice_step(double rough) {
    double power = 1.0e-9;
    while (power * 10.0 <= rough) power *= 10.0;
    for (const double factor : {1.0, 2.0, 5.0})
        if (power * factor >= rough * 0.999999) return power * factor;
    return power * 10.0;
}

class Chart : public Component {
public:
    explicit Chart(const ComponentPlan& plan) {
        const Json& props = plan.props;
        bars_ = props["kind"] == "bar";
        size_ = {props["width"].get<double>(), props["height"].get<double>()};
        font_ = props["font_size"].get<double>();
        double low = 0.0;
        double high = 0.0;
        bool any = false;
        const Color palette[] = {plan.theme.accent, plan.theme.warn, Color{0xFFBD93EEu}, plan.theme.ok, plan.theme.danger, plan.theme.text};
        for (const Json& given : props["series"]) {
            Series series;
            series.name = given["name"].get<std::string>();
            series.color = given.contains("color") ? parse_color(given["color"].get<std::string>()) : palette[series_.size() % std::size(palette)];
            for (const Json& value : given["values"]) {
                series.values.push_back(value.get<double>());
                low = any ? std::min(low, series.values.back()) : series.values.back();
                high = any ? std::max(high, series.values.back()) : series.values.back();
                any = true;
            }
            points_ = std::max(points_, series.values.size());
            series_.push_back(std::move(series));
        }
        const Json axes = props["axes"];
        x_label_ = axes.value("x_label", "");
        y_label_ = axes.value("y_label", "");
        if (axes.contains("categories"))
            for (const Json& name : axes["categories"]) categories_.push_back(text_of(name));
        if (!categories_.empty() && categories_.size() != points_)
            plan.wrong(nullptr, "E_PARAMS", "The chart has " + std::to_string(points_) + " points in a series, but " + std::to_string(categories_.size()) + " categories.");
        // Bars start at zero, or their lengths would lie.
        if (bars_ || low > 0.0) low = std::min(low, 0.0);
        if (bars_) high = std::max(high, 0.0);
        if (axes.contains("minimum") && !bars_) low = axes["minimum"].get<double>();
        if (axes.contains("maximum")) high = std::max(high, axes["maximum"].get<double>());
        if (high - low < 1.0e-6) high = low + 1.0;
        step_ = nice_step((high - low) / 5.0);
        low_ = std::floor(low / step_ + 1.0e-9) * step_;
        high_ = std::ceil(high / step_ - 1.0e-9) * step_;

        double widest = 0.0;
        for (const double tick : ticks()) widest = std::max(widest, plan.theme.width(number_text(tick), kBody, font_));
        const double top = (series_.size() > 1 ? font_ * 1.9 : font_ * 0.6) + (y_label_.empty() ? 0.0 : font_ * 1.5);
        const double bottom = font_ * 1.7 + (x_label_.empty() ? 0.0 : font_ * 1.4);
        const double left = widest + font_ * 0.8;
        area_ = Box::of(-size_.x / 2.0 + left, -size_.y / 2.0 + top, std::max(1.0, size_.x - left - font_ * 0.6), std::max(1.0, size_.y - top - bottom));

        for (const ComponentAction& action : plan.actions) {
            if (action.name == "draw") {
                if (action.start < draw_start_) {
                    draw_start_ = action.start;
                    draw_end_ = action.end;
                }
            } else if (action.name == "highlight_point") {
                std::size_t which = 0;
                if (action.params.contains("series")) {
                    std::vector<std::string> names;
                    for (const Series& each : series_) names.push_back(each.name);
                    const auto name = action.params["series"].get<std::string>();
                    if (!plan.knows(&action, "series", name, names)) continue;
                    which = static_cast<std::size_t>(std::find(names.begin(), names.end(), name) - names.begin());
                }
                const int point = int_of(action.params["point"]);
                if (point > static_cast<int>(series_[which].values.size())) {
                    plan.wrong(&action, "E_PARAMS", "The series \"" + series_[which].name + "\" has " + std::to_string(series_[which].values.size()) + " points, numbered from 1.");
                    continue;
                }
                marks_.push_back({action.start, action.end, which, static_cast<std::size_t>(point - 1)});
            }
        }
    }

    void draw(Ticks time, const Surroundings&, Sketch& s) const override {
        s.part("", {{}, size_});
        const double outer = s.alpha;
        const bool waits = draw_start_ != kNever;
        const double axes = waits ? eased(time, draw_start_, draw_start_ + (draw_end_ - draw_start_) / 4) : 1.0;
        const double grown = waits ? eased(time, draw_start_ + (draw_end_ - draw_start_) / 5, draw_end_) : 1.0;
        for (std::size_t i = 0; i < series_.size(); ++i)
            for (std::size_t p = 0; p < series_[i].values.size(); ++p) s.part(numbered("point_", i + 1) + numbered("_", p + 1), {spot(i, p), {font_, font_}});
        if (axes <= 0.0) return;

        s.alpha = outer * axes;
        for (const double tick : ticks()) {
            const double y = y_of(tick);
            const bool zero = std::fabs(tick) < step_ * 1.0e-6;
            s.line({{area_.left(), y}, {area_.right(), y}}, zero ? s.theme.muted : s.theme.line, zero ? 3.0 : 2.0);
            s.text(number_text(tick), {area_.left() - font_ * 0.4, y}, kBody, font_, s.theme.muted, Sketch::Align::right);
        }
        for (std::size_t p = 0; p < categories_.size() && p < points_; ++p)
            s.fitted(categories_[p], {x_of(p), area_.bottom() + font_ * 0.9}, kBody, font_, s.theme.muted, Sketch::Align::center, area_.size.x / static_cast<double>(points_) * 0.92);
        const double head = -size_.y / 2.0 + font_ * 0.7;
        if (!x_label_.empty()) s.fitted(x_label_, {area_.center.x, size_.y / 2.0 - font_ * 0.7}, kLabel, font_, s.theme.text, Sketch::Align::center, area_.size.x);
        if (!y_label_.empty()) s.fitted(y_label_, {-size_.x / 2.0, head + (series_.size() > 1 ? font_ * 1.6 : 0.0)}, kLabel, font_, s.theme.text, Sketch::Align::left, size_.x);
        if (series_.size() > 1) {
            double total = 0.0;
            for (const Series& each : series_) total += s.theme.width(each.name, kLabel, font_) + font_ * 2.0;
            const double fit = std::min(1.0, size_.x / total);
            double x = -total * fit / 2.0;
            for (const Series& each : series_) {
                s.rect(Box::of(x, head - font_ * 0.32 * fit, font_ * 0.64 * fit, font_ * 0.64 * fit), font_ * 0.15 * fit, each.color);
                s.text(each.name, {x + font_ * 0.9 * fit, head}, kLabel, font_ * fit, s.theme.text, Sketch::Align::left);
                x += (s.theme.width(each.name, kLabel, font_) + font_ * 2.0) * fit;
            }
        }
        s.alpha = outer;

        for (std::size_t i = 0; i < series_.size(); ++i) {
            const Series& each = series_[i];
            if (bars_) {
                for (std::size_t p = 0; p < each.values.size(); ++p) {
                    // Bars rise from left to right, overlapping in time.
                    const double turn = std::clamp(grown * 1.6 - 0.6 * static_cast<double>(p) / static_cast<double>(points_), 0.0, 1.0);
                    const double zero = y_of(0.0);
                    const double y = lerp(zero, y_of(each.values[p]), turn);
                    const double width = bar_width();
                    s.rect(Box::of(spot(i, p).x - width / 2.0, std::min(zero, y), width, std::fabs(zero - y)), std::min(6.0, width / 5.0), each.color);
                }
            } else {
                std::vector<Vec2> points;
                for (std::size_t p = 0; p < each.values.size(); ++p) points.push_back(spot(i, p));
                s.line(points, each.color, 6.0, 0.0, grown);
                const Route route(points);
                if (points_ <= 16)
                    for (const Vec2& p : points)
                        if (grown > 0.0 && p.x <= route.at(grown).x + 0.5) s.ellipse({p, {15.0, 15.0}}, each.color);
            }
        }
        for (const Mark& mark : marks_) {
            const double strong = during(time, mark.start, mark.end);
            if (strong <= 0.0) continue;
            const Series& each = series_[mark.series];
            const Vec2 at = spot(mark.series, mark.point);
            s.alpha = outer * strong;
            if (!bars_) s.ellipse({at, {font_ * 1.1, font_ * 1.1}}, std::nullopt, s.theme.text, 4.0);
            const std::string text = number_text(each.values[mark.point]);
            const double width = s.theme.width(text, kLabel, font_ * 1.1) + font_ * 0.8;
            const bool below = each.values[mark.point] < 0.0;
            const double x = std::clamp(at.x, area_.left() + width / 2.0, std::max(area_.left() + width / 2.0, area_.right() - width / 2.0));
            const Vec2 label{x, at.y + font_ * (below ? 1.5 : -1.5)};
            s.rect({label, {width, font_ * 1.5}}, font_ * 0.3, s.theme.background, each.color, 3.0);
            s.text(text, label, kLabel, font_ * 1.1, s.theme.text);
        }
        s.alpha = outer;
    }

private:
    static constexpr Ticks kNever = INT64_MAX / 4;
    struct Series {
        std::string name;
        Color color;
        std::vector<double> values;
    };
    struct Mark {
        Ticks start;
        Ticks end;
        std::size_t series;
        std::size_t point;
    };

    std::vector<double> ticks() const {
        std::vector<double> out;
        const int count = std::min(40, static_cast<int>((high_ - low_) / step_ + 0.5));
        for (int i = 0; i <= count; ++i) out.push_back(low_ + step_ * i);
        return out;
    }
    double y_of(double value) const { return area_.bottom() - (value - low_) / (high_ - low_) * area_.size.y; }
    double x_of(std::size_t point) const { return area_.left() + area_.size.x * (static_cast<double>(point) + 0.5) / static_cast<double>(points_); }
    double bar_width() const { return area_.size.x / static_cast<double>(points_) * 0.72 / static_cast<double>(series_.size()); }
    Vec2 spot(std::size_t series, std::size_t point) const {
        const double aside = bars_ ? (static_cast<double>(series) - (static_cast<double>(series_.size()) - 1.0) / 2.0) * bar_width() : 0.0;
        return {x_of(point) + aside, y_of(series_[series].values[point])};
    }

    bool bars_ = false;
    Vec2 size_;
    double font_ = 0.0;
    std::vector<Series> series_;
    std::size_t points_ = 1;
    std::vector<std::string> categories_;
    std::string x_label_;
    std::string y_label_;
    double low_ = 0.0;
    double high_ = 1.0;
    double step_ = 1.0;
    Box area_;
    Ticks draw_start_ = kNever;
    Ticks draw_end_ = kNever;
    std::vector<Mark> marks_;
};

}  // namespace

ComponentType diagram_chart_type() {
    ComponentType out;
    out.id = "diagram.chart";
    out.description = "A line or bar chart with labelled axes. Points are numbered from 1.";
    out.props = Json::parse(R"json({
      "type": "object", "additionalProperties": false, "required": ["kind", "series"],
      "properties": {
        "kind": { "type": "string", "enum": ["line", "bar"] },
        "series": { "type": "array", "minItems": 1, "maxItems": 6, "items": { "type": "object", "additionalProperties": false, "required": ["name", "values"],
          "properties": { "name": { "type": "string", "maxLength": 60 }, "color": { "type": "string", "pattern": "^#[0-9A-Fa-f]{6}([0-9A-Fa-f]{2})?$" },
                          "values": { "type": "array", "minItems": 1, "maxItems": 200, "items": { "type": "number", "minimum": -1000000000, "maximum": 1000000000 } } } } },
        "axes": { "type": "object", "additionalProperties": false, "default": {},
          "properties": { "x_label": { "type": "string", "maxLength": 100 }, "y_label": { "type": "string", "maxLength": 100 },
                          "categories": { "type": "array", "maxItems": 200, "items": { "anyOf": [ { "type": "string", "maxLength": 60 }, { "type": "number" } ] }, "description": "One name under each point." },
                          "minimum": { "type": "number", "minimum": -1000000000, "maximum": 1000000000, "description": "Bars always start at 0." },
                          "maximum": { "type": "number", "minimum": -1000000000, "maximum": 1000000000 } } },
        "width": { "type": "number", "minimum": 200, "maximum": 4000, "default": 1200 },
        "height": { "type": "number", "minimum": 200, "maximum": 4000, "default": 700 },
        "font_size": { "type": "number", "minimum": 12, "maximum": 200, "default": 32 }
      } })json");
    out.example = {{"kind", "line"},
                   {"series", {{{"name", "Linear search"}, {"values", {10, 20, 40, 80, 160}}}, {{"name", "Binary search"}, {"values", {4, 5, 6, 7, 8}}}}},
                   {"axes", {{"x_label", "Items"}, {"y_label", "Comparisons"}, {"categories", {10, 20, 40, 80, 160}}}}};
    out.parts = {"point_<series>_<number>"};
    out.actions = {{"draw", "Draws the axes, then the lines or bars. The chart is hidden before.", Json::parse(R"json({ "type": "object", "additionalProperties": false, "properties": {} })json"), Json::object()},
                   {"highlight_point", "Shows the value of a point during the clip.",
                    Json::parse(R"json({ "type": "object", "additionalProperties": false, "required": ["point"], "properties": { "point": { "type": "integer", "minimum": 1, "maximum": 200 }, "series": { "type": "string", "description": "The first series, if left out." } } })json"),
                    {{"point", 5}, {"series", "Binary search"}}}};
    out.make = [](const ComponentPlan& plan) -> std::unique_ptr<const Component> { return std::make_unique<Chart>(plan); };
    return out;
}

}  // namespace ae
