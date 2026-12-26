// diagram.chart.
#include <algorithm>
#include <charconv>
#include <cmath>

#include "core/math.h"
#include "visuals/component.h"

namespace ae {
namespace {

constexpr const char* kLabel = "inter_semibold";
constexpr const char* kStrong = "inter_bold";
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

// How far something that starts at 0 and lands at 1 has come, with a little too much on the way.
double bounced(double x) {
    if (x <= 0.0) return 0.0;
    if (x >= 1.0) return 1.0;
    const double back = x - 1.0;
    return 1.0 + 2.6 * back * back * back + 1.6 * back * back;
}

class Chart : public Component {
public:
    explicit Chart(const ComponentPlan& plan) {
        const Json& props = plan.props;
        const auto kind = props["kind"].get<std::string>();
        kind_ = kind == "bar" ? Kind::bar : kind == "race" ? Kind::race : kind == "pie" ? Kind::pie : kind == "icons" ? Kind::icons : Kind::line;
        size_ = {props["width"].get<double>(), props["height"].get<double>()};
        font_ = props["font_size"].get<double>();
        palette_ = {plan.theme.accent, plan.theme.warn, plan.theme.danger, plan.theme.ok, Color{0xFFBD93EEu}, Color{0xFFFF9F45u}};
        double low = 0.0;
        double high = 0.0;
        bool any = false;
        for (const Json& given : props["series"]) {
            Series series;
            series.name = given["name"].get<std::string>();
            series.colored = given.contains("color");
            series.color = series.colored ? parse_color(given["color"].get<std::string>()) : palette_[series_.size() % palette_.size()];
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
        if (!has_axes()) {
            if (series_.size() > 1) plan.wrong(nullptr, "E_PARAMS", "A chart of the kind \"" + kind + "\" shows one series. Use \"bar\" for several.");
            if (points_ > 8) plan.wrong(nullptr, "E_PARAMS", "A chart of the kind \"" + kind + "\" shows at most 8 values.");
            if (low < 0.0) plan.wrong(nullptr, "E_PARAMS", "A chart of the kind \"" + kind + "\" cannot show values below 0.");
            if (high <= 0.0) plan.wrong(nullptr, "E_PARAMS", "A chart of the kind \"" + kind + "\" needs a value above 0.");
            categories_.resize(points_);
        }
        // Bars start at zero, or their lengths would lie.
        if (kind_ == Kind::bar || low > 0.0) low = std::min(low, 0.0);
        if (kind_ == Kind::bar) high = std::max(high, 0.0);
        largest_ = std::max(high, 1.0e-9);
        if (axes.contains("minimum") && kind_ == Kind::line) low = axes["minimum"].get<double>();
        if (axes.contains("maximum")) high = std::max(high, axes["maximum"].get<double>());
        if (high - low < 1.0e-6) high = low + 1.0;
        step_ = nice_step((high - low) / 3.0);
        low_ = std::floor(low / step_ + 1.0e-9) * step_;
        high_ = std::ceil(high / step_ - 1.0e-9) * step_;
        find_winner(props["winner"].get<std::string>());

        double widest = 0.0;
        for (const double tick : ticks()) widest = std::max(widest, plan.theme.width(number_text(tick), kBody, font_));
        const double top = (series_.size() > 1 ? font_ * 1.9 : font_ * 0.6) + (y_label_.empty() ? 0.0 : font_ * 1.5) + (labelled() ? font_ * 1.5 : 0.0);
        const double bottom = font_ * 1.9 + (x_label_.empty() ? 0.0 : font_ * 1.4);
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
        const bool waits = draw_start_ != kNever;
        const double done = waits ? linear(time, draw_start_, draw_end_) : 1.0;
        for (std::size_t i = 0; i < series_.size(); ++i)
            for (std::size_t p = 0; p < series_[i].values.size(); ++p) s.part(numbered("point_", i + 1) + numbered("_", p + 1), {spot(i, p), {font_, font_}});
        if (waits && time <= draw_start_) return;
        const double outer = s.alpha;
        // The winner's light beats slowly, from the moment it has landed.
        const double beat = 0.75 + 0.25 * math::sin(math::kPi * static_cast<double>(time % (2 * kTicksPerSecond)) / static_cast<double>(kTicksPerSecond));
        const double glow = std::clamp((done - landed(winner_.point)) / 0.05, 0.0, 1.0) * beat;
        if (has_axes()) draw_axes(s, std::min(1.0, done / 0.12));
        if (kind_ == Kind::bar) draw_bars(s, time, done, glow);
        else if (kind_ == Kind::line) draw_lines(s, done);
        else {
            if (!title().empty()) {
                s.alpha = outer * std::min(1.0, done / 0.12);
                s.fitted(title(), {0.0, -size_.y / 2.0 + font_ * 0.7}, kLabel, font_ * 1.1, s.theme.text, Sketch::Align::center, size_.x);
                s.alpha = outer;
            }
            if (kind_ == Kind::race) draw_race(s, time, done, glow);
            else if (kind_ == Kind::pie) draw_pie(s, time, done);
            else draw_icons(s, time, done, glow);
        }
        if (kind_ == Kind::line || (kind_ == Kind::bar && !labelled())) draw_marks(s, time);
        s.alpha = outer;
    }

private:
    static constexpr Ticks kNever = INT64_MAX / 4;
    static constexpr double kRise = 0.3;  // The share of the clip in which one bar rises. See CHART in orchestrator/pipeline/compiler.py.
    enum class Kind { line, bar, race, pie, icons };
    struct Series {
        std::string name;
        Color color;
        bool colored = false;
        std::vector<double> values;
    };
    struct Mark {
        Ticks start;
        Ticks end;
        std::size_t series;
        std::size_t point;
    };
    struct Winner {
        bool any = false;
        std::size_t series = 0;
        std::size_t point = 0;
    };

    bool has_axes() const { return kind_ == Kind::bar || kind_ == Kind::line; }
    // Whether each bar has its value above it, for which there must be room.
    bool labelled() const { return kind_ == Kind::bar && points_ * series_.size() <= 12; }
    const std::string& title() const { return y_label_.empty() ? x_label_ : y_label_; }

    void find_winner(const std::string& wanted) {
        if (wanted == "none" || kind_ == Kind::line) return;
        std::size_t equal = 0;
        for (std::size_t i = 0; i < series_.size(); ++i)
            for (std::size_t p = 0; p < series_[i].values.size(); ++p) {
                const double value = series_[i].values[p];
                const double best = series_[winner_.series].values[winner_.point];
                if (wanted == "biggest" ? value > best : value < best) {
                    winner_ = {true, i, p};
                    equal = 0;
                } else if (value == best) ++equal;
            }
        // Nobody wins a draw, or alone.
        const bool first = winner_.series == 0 && winner_.point == 0;
        winner_.any = equal == (first ? 1u : 0u) && series_.size() * points_ > 1;
    }

    // When the item starts to grow and when it has its whole size, as shares of the clip.
    double starts(std::size_t point) const { return 0.08 + 0.55 * static_cast<double>(point) / static_cast<double>(points_); }
    double landed(std::size_t point) const {
        if (kind_ == Kind::race) return 0.08 + 0.87 * series_[0].values[point] / largest_;
        return starts(point) + kRise;
    }
    double grown(std::size_t point, double done) const { return std::clamp((done - starts(point)) / kRise, 0.0, 1.0); }
    // Stronger while a highlight_point clip is on it.
    double marked(Ticks time, std::size_t series, std::size_t point) const {
        double out = 0.0;
        for (const Mark& mark : marks_)
            if (mark.series == series && mark.point == point) out = std::max(out, during(time, mark.start, mark.end));
        return out;
    }
    Color color_of(std::size_t point) const { return series_[0].colored ? series_[0].color : palette_[point % palette_.size()]; }
    // Counts up in the steps of the final number: whole ones for whole numbers.
    static std::string counting(double value, double part) {
        if (part >= 1.0) return number_text(value);
        const double now = value * part;
        return number_text(std::fabs(value) >= 10.0 || value == std::floor(value) ? std::floor(now) : std::floor(now * 10.0) / 10.0);
    }
    static void halo(Sketch& s, const Box& box, double radius, Color color, double strength) {
        for (int i = 3; i >= 1; --i) s.rect(box.grown(9.0 * i), radius + 9.0 * i, faded(color, 0.20 * strength));
    }

    void draw_axes(Sketch& s, double shown) const {
        const double outer = s.alpha;
        s.alpha = outer * shown;
        for (const double tick : ticks()) {
            const double y = y_of(tick);
            const bool zero = std::fabs(tick) < step_ * 1.0e-6;
            s.line({{area_.left(), y}, {area_.right(), y}}, zero ? s.theme.text : s.theme.line, zero ? 6.0 : 2.0);
            s.text(number_text(tick), {area_.left() - font_ * 0.4, y}, kBody, font_, s.theme.muted, Sketch::Align::right);
        }
        for (std::size_t p = 0; p < categories_.size() && p < points_; ++p)
            s.fitted(categories_[p], {x_of(p), area_.bottom() + font_}, kLabel, font_, s.theme.text, Sketch::Align::center, area_.size.x / static_cast<double>(points_) * 0.92);
        const double head = -size_.y / 2.0 + font_ * 0.7;
        if (!x_label_.empty()) s.fitted(x_label_, {area_.center.x, size_.y / 2.0 - font_ * 0.7}, kLabel, font_, s.theme.muted, Sketch::Align::center, area_.size.x);
        if (!y_label_.empty()) s.fitted(y_label_, {-size_.x / 2.0, head + (series_.size() > 1 ? font_ * 1.6 : 0.0)}, kLabel, font_, s.theme.muted, Sketch::Align::left, size_.x);
        if (series_.size() > 1) {
            double total = 0.0;
            for (const Series& each : series_) total += s.theme.width(each.name, kLabel, font_) + font_ * 2.0;
            const double fit = std::min(1.0, size_.x / total);
            double x = -total * fit / 2.0;
            for (const Series& each : series_) {
                s.rect(Box::of(x, head - font_ * 0.32 * fit, font_ * 0.64 * fit, font_ * 0.64 * fit), font_ * 0.15 * fit, each.color, s.theme.ink, 3.0);
                s.text(each.name, {x + font_ * 0.9 * fit, head}, kLabel, font_ * fit, s.theme.text, Sketch::Align::left);
                x += (s.theme.width(each.name, kLabel, font_) + font_ * 2.0) * fit;
            }
        }
        s.alpha = outer;
    }

    void draw_bars(Sketch& s, Ticks time, double done, double glow) const {
        const double zero = y_of(0.0);
        const double width = bar_width() * 0.9;
        for (std::size_t i = 0; i < series_.size(); ++i)
            for (std::size_t p = 0; p < series_[i].values.size(); ++p) {
                const double part = grown(p, done);
                if (part <= 0.0) continue;
                const double value = series_[i].values[p];
                const bool best = winner_.any && winner_.series == i && winner_.point == p;
                const double strong = marked(time, i, p);
                // Even a tiny value stays visible.
                const double whole = std::max(std::fabs(zero - y_of(value)), value == 0.0 ? 0.0 : 12.0);
                const double height = whole * bounced(part);
                const double x = spot(i, p).x;
                const Box box = Box::of(x - width / 2.0 - 6.0 * strong, value < 0.0 ? zero : zero - height, width + 12.0 * strong, height);
                const double radius = std::min({14.0, width / 5.0, height / 2.0});
                const Color color = best && !series_[i].colored && series_.size() == 1 ? blend(series_[i].color, s.theme.warn, std::min(1.0, glow * 2.0)) : series_[i].color;
                if (best && glow > 0.0) halo(s, box, radius, color, glow);
                s.rect(box, radius, color, blend(s.theme.ink, s.theme.text, strong), 5.0);
                // A strip of light on the left side.
                if (width > 40.0 && height > 40.0) s.rect(Box::of(box.left() + width * 0.12, box.top() + 14.0, width * 0.12, height - 28.0), std::min(width * 0.06, (height - 28.0) / 2.0), faded(s.theme.text, 0.30));
                if (labelled())
                    s.fitted(counting(value, part >= 1.0 ? 1.0 : std::min(bounced(part), 1.0)), {x, value < 0.0 ? box.bottom() + font_ * 0.85 : box.top() - font_ * 0.85}, kStrong, font_ * (best ? 1.4 : 1.2) * (1.0 + 0.2 * strong), best || strong > 0.5 ? s.theme.warn : s.theme.text,
                             Sketch::Align::center, bar_width() * (series_.size() == 1 ? 1.35 : 1.0));
            }
    }

    void draw_lines(Sketch& s, double done) const {
        const double drawn = eased_part(std::clamp((done - 0.1) / 0.85, 0.0, 1.0));
        if (drawn <= 0.0) return;
        for (std::size_t i = 0; i < series_.size(); ++i) {
            const Series& each = series_[i];
            std::vector<Vec2> points;
            for (std::size_t p = 0; p < each.values.size(); ++p) points.push_back(spot(i, p));
            const Route route(points);
            const Vec2 tip = route.at(drawn);
            if (points.size() > 1) {
                std::vector<Vec2> under = route.between(0.0, drawn);
                const double floor = y_of(std::clamp(0.0, low_, high_));
                under.push_back({tip.x, floor});
                under.push_back({points.front().x, floor});
                s.polygon(under, faded(each.color, 0.16));
                s.line(points, s.theme.ink, 20.0, 0.0, drawn);
                s.line(points, each.color, 12.0, 0.0, drawn);
            }
            if (points_ <= 16)
                for (const Vec2& p : points)
                    if (p.x <= tip.x + 0.5) s.ellipse({p, {24.0, 24.0}}, each.color, s.theme.ink, 4.0);
            s.ellipse({tip, {52.0, 52.0}}, faded(each.color, 0.35));
            s.ellipse({tip, {30.0, 30.0}}, s.theme.text, each.color, 7.0);
        }
    }

    // The part of the picture below the title.
    Box body() const {
        const double top = -size_.y / 2.0 + (title().empty() ? 0.0 : font_ * 1.9);
        return Box::of(-size_.x / 2.0, top, size_.x, size_.y / 2.0 - top);
    }
    Box row(std::size_t point) const {
        const Box all = body();
        const double height = std::min(all.size.y / static_cast<double>(points_), font_ * 4.6);
        return Box::of(all.left(), all.center.y - height * static_cast<double>(points_) / 2.0 + height * static_cast<double>(point), all.size.x, height);
    }

    // All bars run at the same speed, so the biggest runs longest.
    void draw_race(Sketch& s, Ticks time, double done, double glow) const {
        const double reached = std::clamp((done - 0.08) / 0.87, 0.0, 1.0) * largest_;
        for (std::size_t p = 0; p < points_; ++p) {
            const Box place = row(p);
            const double value = series_[0].values[p];
            const double now = std::min(value, reached);
            const bool best = winner_.any && winner_.point == p;
            const double strong = marked(time, 0, p);
            const double high = std::min(place.size.y * 0.46, font_ * 2.0);
            const double y = place.bottom() - place.size.y * 0.08 - high / 2.0;
            const double room = size_.x - font_ * 4.6;
            const Box track = Box::of(place.left(), y - high / 2.0, room, high);
            const Box bar = Box::of(place.left(), y - high / 2.0, std::max(high * 0.5, room * now / largest_), high);
            const Color color = color_of(p);
            s.fitted(categories_[p], {place.left(), track.top() - font_ * 0.75}, kLabel, font_, s.theme.text, Sketch::Align::left, size_.x);
            s.rect(track, high * 0.25, faded(s.theme.line, 0.35));
            if (best && glow > 0.0) halo(s, bar, high * 0.25, color, glow);
            s.rect(bar, high * 0.25, color, blend(s.theme.ink, s.theme.text, strong), 5.0);
            s.text(value <= reached ? number_text(value) : counting(value, now / value), {bar.right() + font_ * 0.5, y}, kStrong, font_ * (best ? 1.4 : 1.2) * (1.0 + 0.15 * strong), (best && glow > 0.0) || strong > 0.5 ? s.theme.warn : s.theme.text, Sketch::Align::left);
        }
    }

    void draw_pie(Sketch& s, Ticks time, double done) const {
        double total = 0.0;
        for (const double value : series_[0].values) total += value;
        const Box all = body();
        const bool wide = all.size.x > all.size.y * 1.2;
        const double names = static_cast<double>(points_) * font_ * 1.9;
        const double across = wide ? std::min(all.size.y * 0.94, all.size.x * 0.52) : std::max(100.0, std::min(all.size.x * 0.86, (all.size.y - names) * 0.94));
        const Vec2 middle = wide ? Vec2{all.left() + across / 2.0 + 24.0, all.center.y} : Vec2{0.0, all.top() + across / 2.0 + 12.0};
        const double shown = eased_part(std::clamp((done - 0.08) / 0.77, 0.0, 1.0));
        double from = 0.0;
        for (std::size_t p = 0; p < points_; ++p) {
            const double value = series_[0].values[p];
            const double share = value / total;
            const double to = std::min(from + share, shown);
            const bool best = winner_.any && winner_.point == p;
            const double strong = std::max(marked(time, 0, p), best ? std::clamp((done - 0.85) / 0.1, 0.0, 1.0) : 0.0);
            if (to > from) {
                const math::SinCos aim = math::sincos_degrees(360.0 * (from + share / 2.0) - 90.0);
                const Vec2 center{middle.x + aim.cos * 20.0 * bounced(strong), middle.y + aim.sin * 20.0 * bounced(strong)};
                std::vector<Vec2> slice{center};
                const int steps = std::max(2, static_cast<int>((to - from) * 96.0));
                for (int k = 0; k <= steps; ++k) {
                    const math::SinCos edge = math::sincos_degrees(360.0 * lerp(from, to, static_cast<double>(k) / steps) - 90.0);
                    slice.push_back({center.x + edge.cos * across / 2.0, center.y + edge.sin * across / 2.0});
                }
                s.polygon(slice, color_of(p), s.theme.ink, 6.0);
                const double x = wide ? middle.x + across / 2.0 + 70.0 : all.left() + 20.0;
                const double y = (wide ? all.center.y - names / 2.0 : all.bottom() - names) + (static_cast<double>(p) + 0.5) * font_ * 1.9;
                const double part = shown >= from + share - 1.0e-9 ? 1.0 : (to - from) / share;
                const double size = font_ * (1.0 + 0.15 * strong);
                s.rect({{x + font_ * 0.5, y}, {font_, font_}}, font_ * 0.25, color_of(p), s.theme.ink, 4.0);
                const std::string amount = counting(std::floor(share * 100.0 + 0.5), part) + "%";
                const double left = x + font_ * 1.4;
                const double room = all.right() - left - font_ * 3.4;
                s.fitted(categories_[p], {left, y}, kLabel, size, s.theme.text, Sketch::Align::left, std::max(font_ * 2.0, room));
                s.text(amount, {all.right(), y}, kStrong, size * 1.15, strong > 0.5 ? s.theme.warn : s.theme.text, Sketch::Align::right);
            }
            from += share;
        }
    }

    // Rows of dots to count.
    void draw_icons(Sketch& s, Ticks time, double done, double glow) const {
        const double each_is = largest_ <= 10.0 ? 1.0 : nice_step(largest_ / 10.0);
        const double name_room = size_.x * 0.30;
        const double number_room = font_ * 3.6;
        const double most = std::max(1.0, std::ceil(largest_ / each_is - 1.0e-9));
        const double room = size_.x - name_room - number_room;
        for (std::size_t p = 0; p < points_; ++p) {
            const Box place = row(p);
            const double part = grown(p, done);
            if (part <= 0.0) continue;
            const double value = series_[0].values[p];
            const bool best = winner_.any && winner_.point == p;
            const double strong = marked(time, 0, p);
            const double pitch = std::min(room / most, place.size.y * 0.8);
            const int count = value <= 0.0 ? 0 : std::max(1, static_cast<int>(value / each_is + 0.5));
            s.fitted(categories_[p], {place.left() + name_room - font_ * 0.5, place.center.y}, kLabel, font_ * 1.1, s.theme.text, Sketch::Align::right, name_room - font_ * 0.5);
            for (int i = 0; i < count; ++i) {
                const double size = pitch * 0.78 * bounced(std::clamp(part * (count + 2.0) / 2.0 - i / 2.0, 0.0, 1.0)) * (1.0 + 0.12 * std::max(strong, best ? glow : 0.0));
                if (size <= 1.0) continue;
                const Vec2 at{place.left() + name_room + pitch * (i + 0.5), place.center.y};
                if (best && glow > 0.0) s.ellipse({at, {size * 1.3, size * 1.3}}, faded(color_of(p), 0.3 * glow));
                s.ellipse({at, {size, size}}, color_of(p), s.theme.ink, 5.0);
                s.ellipse({{at.x - size * 0.16, at.y - size * 0.18}, {size * 0.24, size * 0.2}}, faded(s.theme.text, 0.55));
            }
            s.text(counting(value, std::clamp((part * (count + 2.0) - 1.0) / std::max(count, 1), 0.0, 1.0)), {place.left() + name_room + pitch * count + font_ * 0.5, place.center.y}, kStrong, font_ * (best ? 1.4 : 1.2), (best && glow > 0.0) || strong > 0.5 ? s.theme.warn : s.theme.text, Sketch::Align::left);
        }
        if (each_is != 1.0) s.text("1 dot = " + number_text(each_is), {size_.x / 2.0, size_.y / 2.0 - font_ * 0.5}, kBody, font_ * 0.8, s.theme.muted, Sketch::Align::right);
    }

    void draw_marks(Sketch& s, Ticks time) const {
        const double outer = s.alpha;
        for (const Mark& mark : marks_) {
            const double strong = during(time, mark.start, mark.end);
            if (strong <= 0.0) continue;
            const Series& each = series_[mark.series];
            const Vec2 at = spot(mark.series, mark.point);
            s.alpha = outer * strong;
            if (kind_ == Kind::line) s.ellipse({at, {font_ * 1.3, font_ * 1.3}}, std::nullopt, s.theme.text, 6.0);
            const std::string text = number_text(each.values[mark.point]);
            const double width = s.theme.width(text, kStrong, font_ * 1.3) + font_ * 0.8;
            const bool below = each.values[mark.point] < 0.0;
            const double x = std::clamp(at.x, area_.left() + width / 2.0, std::max(area_.left() + width / 2.0, area_.right() - width / 2.0));
            const Vec2 label{x, at.y + font_ * (below ? 1.7 : -1.7)};
            s.rect({label, {width, font_ * 1.8}}, font_ * 0.3, s.theme.background, each.color, 5.0);
            s.text(text, label, kStrong, font_ * 1.3, s.theme.text);
        }
        s.alpha = outer;
    }

    static double eased_part(double x) { return x * x * (3.0 - 2.0 * x); }

    std::vector<double> ticks() const {
        std::vector<double> out;
        const int count = std::min(40, static_cast<int>((high_ - low_) / step_ + 0.5));
        for (int i = 0; i <= count; ++i) out.push_back(low_ + step_ * i);
        return out;
    }
    double y_of(double value) const { return area_.bottom() - (value - low_) / (high_ - low_) * area_.size.y; }
    double x_of(std::size_t point) const { return area_.left() + area_.size.x * (static_cast<double>(point) + 0.5) / static_cast<double>(points_); }
    double bar_width() const { return std::min(area_.size.x / static_cast<double>(points_) * 0.78, area_.size.x * 0.3) / static_cast<double>(series_.size()); }
    Vec2 spot(std::size_t series, std::size_t point) const {
        if (!has_axes()) return row(point).center;
        const double aside = kind_ == Kind::bar ? (static_cast<double>(series) - (static_cast<double>(series_.size()) - 1.0) / 2.0) * bar_width() : 0.0;
        return {x_of(point) + aside, y_of(series_[series].values[point])};
    }

    Kind kind_ = Kind::line;
    Vec2 size_;
    double font_ = 0.0;
    std::vector<Color> palette_;
    std::vector<Series> series_;
    std::size_t points_ = 1;
    std::vector<std::string> categories_;
    std::string x_label_;
    std::string y_label_;
    double low_ = 0.0;
    double high_ = 1.0;
    double step_ = 1.0;
    double largest_ = 1.0;
    Winner winner_;
    Box area_;
    Ticks draw_start_ = kNever;
    Ticks draw_end_ = kNever;
    std::vector<Mark> marks_;
};

}  // namespace

ComponentType diagram_chart_type() {
    ComponentType out;
    out.id = "diagram.chart";
    out.description = "Numbers as a picture. The values count up while it is drawn. Points are numbered from 1.";
    out.props = Json::parse(R"json({
      "type": "object", "additionalProperties": false, "required": ["kind", "series"],
      "properties": {
        "kind": { "type": "string", "enum": ["line", "bar", "race", "pie", "icons"], "description": "line: how something grows. bar: a comparison. race: lying bars that run until the biggest wins. pie: parts of a whole. icons: rows of dots to count. The last three show one series of at most 8 values, with a category for each." },
        "winner": { "type": "string", "enum": ["biggest", "smallest", "none"], "default": "biggest", "description": "Which value lights up at the end. Take smallest where less is better." },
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
    out.actions = {{"draw", "Draws the chart while its numbers count up. It is hidden before.", Json::parse(R"json({ "type": "object", "additionalProperties": false, "properties": {} })json"), Json::object()},
                   {"highlight_point", "Points out one value during the clip.",
                    Json::parse(R"json({ "type": "object", "additionalProperties": false, "required": ["point"], "properties": { "point": { "type": "integer", "minimum": 1, "maximum": 200 }, "series": { "type": "string", "description": "The first series, if left out." } } })json"),
                    {{"point", 5}, {"series", "Binary search"}}}};
    out.make = [](const ComponentPlan& plan) -> std::unique_ptr<const Component> { return std::make_unique<Chart>(plan); };
    return out;
}

}  // namespace ae
