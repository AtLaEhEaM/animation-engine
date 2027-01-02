// backdrop.pattern: scenery that never rests, for behind everything else.
#include <algorithm>
#include <cmath>

#include "core/hash.h"
#include "core/math.h"
#include "visuals/component.h"

namespace ae {
namespace {

constexpr const char* kMono = "mono_bold";

double part_of_one(double x) { return x - std::floor(x); }
double wave(double turns) { return math::sin(2.0 * math::kPi * part_of_one(turns)); }

class Backdrop : public Component {
public:
    explicit Backdrop(const ComponentPlan& plan) {
        pattern_ = plan.props["pattern"].get<std::string>();
        size_ = {plan.props["width"].get<double>(), plan.props["height"].get<double>()};
        speed_ = plan.props["speed"].get<double>();
        bright_ = plan.props["bright"].get<bool>();
        back_ = plan.theme.background;
        one_ = plan.theme.pattern;
        two_ = plan.theme.pattern_2;
        if (plan.props.contains("colors")) {
            back_ = parse_color(plan.props["colors"][0].get<std::string>());
            one_ = parse_color(plan.props["colors"][1].get<std::string>());
            two_ = parse_color(plan.props["colors"][2].get<std::string>());
        }
        for (const ComponentAction& action : plan.actions) flashes_.push_back({action.start, action.end});
    }

    void draw(Ticks time, const Surroundings&, Sketch& s) const override {
        s.part("", {{}, size_});
        const double t = static_cast<double>(time) / static_cast<double>(kTicksPerSecond) * speed_;
        double flash = 0.0;
        for (const auto& [start, end] : flashes_) flash = std::max(flash, during(time, start, end));
        const Theme& look = s.theme;
        const Color back = bright_ ? blend(look.accent, look.background, 0.42 - 0.3 * flash) : blend(back_, one_, 0.6 * flash);
        const Color one = bright_ ? blend(look.accent, look.background, 0.18 - 0.18 * flash) : blend(one_, two_, flash);
        const Color two = bright_ ? look.warn : blend(two_, look.accent, 0.35 * flash);
        s.rect({{}, size_}, 0.0, back);
        if (pattern_ == "waves") waves(s, t, one, two);
        else if (pattern_ == "lines") lines(s, t, one, two);
        else if (pattern_ == "rays") rays(s, t, one);
        else if (pattern_ == "dots") dots(s, t, one, two);
        else if (pattern_ == "grid") grid(s, t, back, one, two);
        else code(s, t, back, one, two);
    }

private:
    static double random(const char* stream, int index) { return noise(7, "backdrop", stream, static_cast<std::uint64_t>(index)); }

    // Hills that roll sideways, each nearer one faster.
    void waves(Sketch& s, double t, Color one, Color two) const {
        constexpr int kHills = 5;
        const int steps = static_cast<int>(size_.x / 36.0) + 1;
        for (int i = 0; i < kHills; ++i) {
            const double way = i % 2 ? -1.0 : 1.0;
            const double top = size_.y * (-0.2 + 0.15 * i);
            std::vector<Vec2> hill;
            for (int k = 0; k <= steps; ++k) {
                const double x = size_.x * (static_cast<double>(k) / steps - 0.5);
                hill.push_back({x, top + 58.0 * wave(x / (900.0 - 70.0 * i) + way * t * (0.10 + 0.035 * i) + 0.37 * i) + 20.0 * wave(x / 390.0 - way * t * 0.13 + 0.61 * i)});
            }
            hill.push_back({size_.x / 2.0, size_.y / 2.0});
            hill.push_back({-size_.x / 2.0, size_.y / 2.0});
            s.polygon(hill, blend(one, two, static_cast<double>(i) / (kHills - 1)));
        }
    }

    // Streaks that shoot up to the right.
    void lines(Sketch& s, double t, Color one, Color two) const {
        const Vec2 way{0.91, -0.41};
        const double reach = size_.x + size_.y;
        const int count = static_cast<int>(size_.x * size_.y / 42000.0);
        for (int i = 0; i < count; ++i) {
            const double length = 110.0 + 430.0 * random("length", i);
            const double along = (part_of_one(random("start", i) + t * (0.16 + 0.34 * random("speed", i))) - 0.5) * (reach + length);
            const double aside = (random("aside", i) - 0.5) * reach;
            const Vec2 middle{way.x * along - way.y * aside, way.y * along + way.x * aside};
            if (std::fabs(middle.x) > (size_.x + length) / 2.0 || std::fabs(middle.y) > (size_.y + length) / 2.0) continue;
            const Vec2 half{way.x * length / 2.0, way.y * length / 2.0};
            s.line({{middle.x - half.x, middle.y - half.y}, {middle.x + half.x, middle.y + half.y}}, random("color", i) < 0.6 ? one : two, 5.0 + 13.0 * random("width", i));
        }
    }

    // A sunburst that turns slowly.
    void rays(Sketch& s, double t, Color one) const {
        constexpr int kRays = 14;
        const double far = size_.x + size_.y;
        for (int i = 0; i < kRays; ++i) {
            const math::SinCos a = math::sincos_degrees(360.0 * i / kRays + t * 9.0);
            const math::SinCos b = math::sincos_degrees(360.0 * (i + 0.5) / kRays + t * 9.0);
            s.polygon({{0.0, 0.0}, {a.cos * far, a.sin * far}, {b.cos * far, b.sin * far}}, one);
        }
    }

    // Printed dots, larger towards the bottom, that drift past.
    void dots(Sketch& s, double t, Color one, Color two) const {
        constexpr double kStep = 118.0;
        const double drift = t * 46.0;
        const int rows = static_cast<int>(size_.y / kStep) + 2;
        const int columns = static_cast<int>(size_.x / kStep) + 3;
        const auto passed = static_cast<int>(std::floor(drift / kStep));
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < columns; ++c) {
                const double y = -size_.y / 2.0 + (r - 0.5) * kStep + drift - passed * kStep;
                const bool shifted = (r - passed) % 2 != 0;
                const double x = -size_.x / 2.0 + (c - 1.0 + (shifted ? 0.5 : 0.0)) * kStep;
                const double grown = std::clamp((y + size_.y / 2.0) / size_.y, 0.0, 1.0);
                const double size = kStep * (0.14 + 0.62 * grown);
                s.ellipse({{x, y}, {size, size}}, blend(one, two, grown));
            }
    }

    // A floor of lines that rushes towards the viewer, under a low sun.
    void grid(Sketch& s, double t, Color back, Color one, Color two) const {
        const double horizon = -size_.y * 0.08;
        const double bottom = size_.y / 2.0;
        const double sun = std::min(size_.x, size_.y) * 0.62;
        s.ellipse({{0.0, horizon - sun * 0.12}, {sun, sun}}, one);
        for (int i = 0; i < 5; ++i) s.rect(Box::of(-sun / 2.0, horizon - sun * 0.30 + i * sun * 0.09, sun, 4.0 + 5.0 * i), 0.0, back);
        s.rect(Box::of(-size_.x / 2.0, horizon, size_.x, bottom - horizon), 0.0, blend(back, one, 0.35));
        for (int i = -12; i <= 12; ++i) s.line({{i * size_.x * 0.03, horizon}, {i * size_.x * 0.22, bottom}}, two, 4.0);
        for (int i = 0; i < 9; ++i) {
            const double near = (i + part_of_one(t * 0.9)) / 9.0;
            const double y = lerp(horizon, bottom, near * near * near);
            s.line({{-size_.x / 2.0, y}, {size_.x / 2.0, y}}, two, 1.5 + 5.0 * near);
        }
        s.line({{-size_.x / 2.0, horizon}, {size_.x / 2.0, horizon}}, two, 6.0);
    }

    // Columns of zeros and ones that rain down.
    void code(Sketch& s, double t, Color back, Color one, Color two) const {
        constexpr double kColumn = 104.0;
        constexpr double kRow = 62.0;
        constexpr int kLength = 9;
        const int columns = static_cast<int>(size_.x / kColumn) + 1;
        const double fall = size_.y + kLength * kRow;
        for (int c = 0; c < columns; ++c) {
            const double head = -size_.y / 2.0 + part_of_one(random("start", c) + t * (0.10 + 0.12 * random("speed", c))) * fall;
            for (int i = 0; i < kLength; ++i) {
                const double y = head - i * kRow;
                if (y < -size_.y / 2.0 - kRow || y > size_.y / 2.0 + kRow) continue;
                const int change = static_cast<int>(t * 3.0 + 10.0 * random("beat", c * 31 + i));
                s.text(random("digit", c * 1009 + i * 101 + change) < 0.5 ? "0" : "1", {-size_.x / 2.0 + (c + 0.5) * kColumn, y}, kMono, 54.0, blend(i < 2 ? two : one, back, static_cast<double>(i) / kLength));
            }
        }
    }

    std::string pattern_;
    Vec2 size_;
    double speed_ = 1.0;
    bool bright_ = false;
    Color back_;
    Color one_;
    Color two_;
    std::vector<std::pair<Ticks, Ticks>> flashes_;
};

}  // namespace

ComponentType backdrop_pattern_type() {
    ComponentType out;
    out.id = "backdrop.pattern";
    out.description = "A moving background in the theme's colours \"background\", \"pattern\" and \"pattern_2\". Put it on the layer \"background\" with z 1, in the middle of the stage, as large as the stage's bounds.";
    out.props = Json::parse(R"json({
      "type": "object", "additionalProperties": false, "required": ["pattern"],
      "properties": {
        "pattern": { "type": "string", "enum": ["waves", "lines", "rays", "dots", "grid", "code"], "description": "waves: rolling hills. lines: streaks that shoot past. rays: a turning sunburst. dots: comic print that drifts. grid: a floor that rushes closer, under a sun. code: falling zeros and ones." },
        "speed": { "type": "number", "minimum": 0, "maximum": 5, "default": 1 },
        "bright": { "type": "boolean", "default": false, "description": "In the colours \"accent\" and \"warn\". For behind a character, not behind text." },
        "colors": { "type": "array", "minItems": 3, "maxItems": 3, "items": { "type": "string", "pattern": "^#[0-9A-Fa-f]{6}([0-9A-Fa-f]{2})?$" }, "description": "Instead of the theme's: the colour behind and the two of the pattern." },
        "width": { "type": "number", "minimum": 200, "maximum": 4000, "default": 2112 },
        "height": { "type": "number", "minimum": 200, "maximum": 4000, "default": 1188 }
      } })json");
    out.example = {{"pattern", "waves"}};
    out.actions = {{"flash", "Lights up during the clip. Good on a punch line.", Json::parse(R"json({ "type": "object", "additionalProperties": false, "properties": {} })json"), Json::object()}};
    out.make = [](const ComponentPlan& plan) -> std::unique_ptr<const Component> { return std::make_unique<Backdrop>(plan); };
    return out;
}

}  // namespace ae
