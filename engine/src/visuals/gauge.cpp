// ui.clock and ui.meter: small instruments, usually on the "overlay" layer, where the camera does not move them.
#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/math.h"
#include "visuals/component.h"

namespace ae {
namespace {

constexpr const char* kLabel = "inter_semibold";
constexpr const char* kDigits = "mono_bold";
constexpr double kDay = 24.0 * 60.0;

struct Span {
    Ticks start;
    Ticks end;
};

double strongest(const std::vector<Span>& spans, Ticks time) {
    double out = 0.0;
    for (const Span& each : spans) out = std::max(out, during(time, each.start, each.end));
    return out;
}

// Minutes since midnight. The schema has checked the form "HH:MM".
double minutes_of(const std::string& time) { return ((time[0] - '0') * 10 + time[1] - '0') * 60.0 + (time[3] - '0') * 10 + time[4] - '0'; }

class Clock : public Component {
public:
    explicit Clock(const ComponentPlan& plan) {
        size_ = plan.props["size"].get<double>();
        label_ = plan.props["label"].get<std::string>();
        digital_ = plan.props["style"] == "digital";
        double reached = minutes_of(plan.props["time"].get<std::string>());
        minutes_ = Level(reached);
        for (const ComponentAction& action : plan.actions) {
            if (action.name == "highlight") highlights_.push_back({action.start, action.end});
            if (action.name != "run_to") continue;
            // Time only goes forward, if need be into the next day.
            double wanted = minutes_of(action.params["time"].get<std::string>());
            while (wanted <= reached) wanted += kDay;
            minutes_.to(wanted, action.start, action.end);
            reached = wanted;
        }
    }

    void draw(Ticks time, const Surroundings&, Sketch& s) const override {
        const double minutes = minutes_.at(time);
        const double lit = strongest(highlights_, time);
        const Color edge = blend(s.theme.text, s.theme.warn, lit);
        const double line = size_ * 0.035 * (1.0 + 0.5 * lit);
        double bottom = size_ / 2.0;
        if (digital_) {
            const int all = static_cast<int>(std::floor(minutes + 1.0e-6)) % static_cast<int>(kDay);
            char text[8];
            std::snprintf(text, sizeof text, "%02d:%02d", all / 60, all % 60);
            const Box box{{}, {size_ * 1.3, size_ * 0.5}};
            bottom = box.bottom();
            s.part("face", box);
            s.rect(box, size_ * 0.08, s.theme.background, edge, line);
            s.text(text, {}, kDigits, size_ * 0.36, blend(s.theme.text, s.theme.warn, lit));
        } else {
            const Box box{{}, {size_, size_}};
            s.part("face", box);
            s.ellipse(box.grown(-line / 2.0), s.theme.panel, edge, line);
            for (int i = 0; i < 12; ++i) {
                const math::SinCos way = math::sincos_degrees(i * 30.0);
                const double inner = size_ * (i % 3 == 0 ? 0.35 : 0.39);
                s.line({{way.sin * inner, -way.cos * inner}, {way.sin * size_ * 0.43, -way.cos * size_ * 0.43}}, s.theme.muted, size_ * (i % 3 == 0 ? 0.028 : 0.016));
            }
            const auto hand = [&](double turns, double length, double width, Color color) {
                const math::SinCos way = math::sincos_degrees((turns - std::floor(turns)) * 360.0);
                s.line({{}, {way.sin * size_ * length, -way.cos * size_ * length}}, color, size_ * width);
            };
            hand(minutes / 720.0, 0.22, 0.045, s.theme.text);
            hand(minutes / 60.0, 0.34, 0.032, s.theme.accent);
            s.ellipse({{}, {size_ * 0.07, size_ * 0.07}}, s.theme.text);
        }
        const double width = digital_ ? size_ * 1.3 : size_;
        if (!label_.empty()) {
            s.fitted(label_, {0.0, bottom + size_ * 0.16}, kLabel, size_ * 0.17, s.theme.text, Sketch::Align::center, width * 1.4);
            bottom += size_ * 0.27;
        }
        s.part("", Box::of(-width / 2.0, digital_ ? -size_ * 0.25 : -size_ / 2.0, width, bottom + (digital_ ? size_ * 0.25 : size_ / 2.0)));
    }

private:
    double size_ = 0.0;
    std::string label_;
    bool digital_ = false;
    Level minutes_;
    std::vector<Span> highlights_;
};

class Meter : public Component {
public:
    explicit Meter(const ComponentPlan& plan) {
        const Json& props = plan.props;
        size_ = {props["width"].get<double>(), props["height"].get<double>()};
        font_ = props["font_size"].get<double>();
        label_ = props["label"].get<std::string>();
        unit_ = props["unit"].get<std::string>();
        maximum_ = props["maximum"].get<double>();
        warn_ = props["warn_at"].get<double>();
        danger_ = props["danger_at"].get<double>();
        const double first = props["value"].get<double>();
        check(plan, nullptr, first);
        value_ = Level(first);
        for (const ComponentAction& action : plan.actions) {
            if (action.name == "pulse") pulses_.push_back({action.start, action.end});
            if (action.name != "set_value") continue;
            const double value = action.params["value"].get<double>();
            check(plan, &action, value);
            value_.to(value, action.start, action.end);
        }
    }

    void draw(Ticks time, const Surroundings&, Sketch& s) const override {
        const double value = value_.at(time);
        const double part = std::clamp(value / maximum_, 0.0, 1.0);
        const auto past = [&](double limit) { return std::clamp((part - limit / 100.0) * 25.0 + 1.0, 0.0, 1.0); };
        const Color color = blend(blend(s.theme.ok, s.theme.warn, past(warn_)), s.theme.danger, past(danger_));
        const double strong = strongest(pulses_, time);
        const double head = font_ * 1.5;
        const Box all = Box::of(-size_.x / 2.0, -(size_.y + head) / 2.0, size_.x, size_.y + head);
        s.part("", all);
        const Affine at = s.at;
        s.at = at * place({}, 0.0, {1.0 + 0.06 * strong, 1.0 + 0.06 * strong});
        const double y = all.top() + font_ * 0.6;
        const std::string number = std::to_string(static_cast<long long>(std::floor(value + 0.5))) + unit_;
        const double taken = s.theme.width(number, kDigits, font_);
        s.fitted(label_, {all.left(), y}, kLabel, font_, s.theme.text, Sketch::Align::left, size_.x - taken - font_);
        s.text(number, {all.right(), y}, kDigits, font_, blend(s.theme.text, color, std::max(past(warn_), strong)), Sketch::Align::right);
        const Box bar = Box::of(all.left(), all.top() + head, size_.x, size_.y);
        s.part("bar", bar);
        const double line = std::max(3.0, size_.y * 0.08);
        s.rect(bar, size_.y * 0.3, s.theme.background, blend(s.theme.text, color, strong), line);
        const double gap = line * 1.6;
        const double width = (bar.size.x - 2.0 * gap) * part;
        const double height = bar.size.y - 2.0 * gap;
        if (width > 0.5 && height > 0.0) s.rect(Box::of(bar.left() + gap, bar.top() + gap, width, height), std::min(size_.y * 0.18, width / 2.0), color);
        s.at = at;
    }

private:
    void check(const ComponentPlan& plan, const ComponentAction* action, double value) const {
        if (value > maximum_) plan.wrong(action, "E_PARAMS", "The value is above the meter's \"maximum\".");
    }

    Vec2 size_;
    double font_ = 0.0;
    std::string label_;
    std::string unit_;
    double maximum_ = 100.0;
    double warn_ = 0.0;
    double danger_ = 0.0;
    Level value_;
    std::vector<Span> pulses_;
};

const char* const kNoParams = R"json({ "type": "object", "additionalProperties": false, "properties": {} })json";

}  // namespace

ComponentType ui_clock_type() {
    ComponentType out;
    out.id = "ui.clock";
    out.description = "A clock whose hands or digits run to another time. Put it on the layer \"overlay\" to keep it in its place on the picture.";
    out.props = Json::parse(R"json({
      "type": "object", "additionalProperties": false,
      "properties": {
        "time": { "type": "string", "pattern": "^([01][0-9]|2[0-3]):[0-5][0-9]$", "default": "09:00", "description": "Hours and minutes, from 00:00 to 23:59." },
        "style": { "type": "string", "enum": ["hands", "digital"], "default": "hands" },
        "label": { "type": "string", "maxLength": 60, "default": "" },
        "size": { "type": "number", "minimum": 40, "maximum": 2000, "default": 240 }
      } })json");
    out.example = {{"time", "09:00"}, {"label", "Hour 1"}};
    out.parts = {"face"};
    out.actions = {{"run_to", "Runs forward to a time, if need be past midnight.",
                    Json::parse(R"json({ "type": "object", "additionalProperties": false, "required": ["time"], "properties": { "time": { "type": "string", "pattern": "^([01][0-9]|2[0-3]):[0-5][0-9]$" } } })json"), {{"time", "12:30"}}},
                   {"highlight", "Lights the clock up during the clip.", Json::parse(kNoParams), Json::object()}};
    out.make = [](const ComponentPlan& plan) -> std::unique_ptr<const Component> { return std::make_unique<Clock>(plan); };
    return out;
}

ComponentType ui_meter_type() {
    ComponentType out;
    out.id = "ui.meter";
    out.description = "A bar that fills up, such as memory in use. It turns yellow and then red as it gets full. Put it on the layer \"overlay\" to keep it in its place on the picture.";
    out.props = Json::parse(R"json({
      "type": "object", "additionalProperties": false, "required": ["label"],
      "properties": {
        "label": { "type": "string", "maxLength": 60 },
        "value": { "type": "number", "minimum": 0, "maximum": 1000000, "default": 0 },
        "maximum": { "type": "number", "exclusiveMinimum": 0, "maximum": 1000000, "default": 100 },
        "unit": { "type": "string", "maxLength": 12, "default": "%" },
        "warn_at": { "type": "number", "minimum": 0, "maximum": 100, "default": 65, "description": "Percent of the bar from which on it is yellow." },
        "danger_at": { "type": "number", "minimum": 0, "maximum": 100, "default": 88, "description": "Percent of the bar from which on it is red." },
        "width": { "type": "number", "minimum": 80, "maximum": 4000, "default": 460 },
        "height": { "type": "number", "minimum": 12, "maximum": 400, "default": 56 },
        "font_size": { "type": "number", "minimum": 12, "maximum": 200, "default": 40 }
      } })json");
    out.example = {{"label", "Memory"}, {"value", 12}};
    out.parts = {"bar"};
    out.actions = {{"set_value", "Moves the bar to another value.",
                    Json::parse(R"json({ "type": "object", "additionalProperties": false, "required": ["value"], "properties": { "value": { "type": "number", "minimum": 0, "maximum": 1000000 } } })json"), {{"value", 96}}},
                   {"pulse", "Swells and lights up during the clip.", Json::parse(kNoParams), Json::object()}};
    out.make = [](const ComponentPlan& plan) -> std::unique_ptr<const Component> { return std::make_unique<Meter>(plan); };
    return out;
}

}  // namespace ae
