#include "compile/catalog.h"

#include <algorithm>
#include <cmath>

#include "rig/face.h"
#include "visuals/component.h"

namespace ae::catalog {
namespace {

bool is_color(const Json& value) {
    if (!value.is_string()) return false;
    const auto& text = value.get_ref<const std::string&>();
    return (text.size() == 7 || text.size() == 9) && text[0] == '#' &&
           text.find_first_not_of("0123456789abcdefABCDEF", 1) == std::string::npos;
}

bool is_vec2(const Json& value) {
    return value.is_array() && value.size() == 2 && value[0].is_number() && value[1].is_number();
}

bool in_reach(const Json& number) { return std::fabs(number.get<double>()) <= kMaxMagnitude; }

const char* type_text(ValueType type) {
    switch (type) {
        case ValueType::number: return "a number";
        case ValueType::angle: return "an angle in degrees";
        case ValueType::vec2: return "a pair of numbers, such as [960, 540]";
        case ValueType::color: return "a color, such as \"#5CC8FF\"";
        case ValueType::string: return "a string";
        case ValueType::boolean: return "true or false";
        case ValueType::points: return "a list of points, such as [[0, 0], [10, 20]]";
        case ValueType::choice: return "one of a fixed set of names";
        case ValueType::colors: return "a list of up to 8 colors, such as [\"#EDB93A\"]";
    }
    return "";
}

}  // namespace

namespace {

using enum ValueType;

Param line() { return {{"line", string, {}, {}, {}}, true, nullptr, Param::Names::line}; }
Param at() { return {{"at", string, {}, {}, {}}, true, nullptr, Param::Names::place}; }
Param mark() { return {{"mark", string, {}, {}, {}}, false, nullptr, Param::Names::mark}; }
Param position() { return {{"position", vec2, {}, {}, {}}}; }
Param amount(const char* name, double low, double high, double fallback) { return {{name, number, low, high, {}}, false, fallback}; }
Param choice_of(const char* name, std::vector<std::string> choices, Json fallback) {
    const bool required = fallback.is_null();
    return {{name, choice, {}, {}, std::move(choices)}, required, std::move(fallback)};
}
Param arm() { return choice_of("arm", {"left", "right"}, "right"); }
Param tentacle(int fallback) { return {{"tentacle", number, 1.0, 8.0, {}}, false, fallback, Param::Names::nothing, true}; }
Param reaction() { return choice_of("kind", {"surprised", "annoyed", "delighted", "confused"}, nullptr); }

constexpr std::int64_t kLimbBlend = 300;  // A whole arm or tentacle needs longer than a nod.

std::vector<Action> balthazar_actions(const std::vector<std::string>& expressions) {
    const std::vector<std::string> arms = {"arm_left", "arm_right"};
    return {{"walk_to", {mark(), position()}, {"root", "body", "legs"}, arms},
            {"run_to", {mark(), position()}, {"root", "body", "legs"}, arms},
            {"walk", {amount("speed", 50.0, 1400.0, 320.0)}, {"body", "legs"}, arms},
            {"run", {amount("speed", 50.0, 1400.0, 850.0)}, {"body", "legs"}, arms},
            {"idle", {}, {}, {}},
            {"talk", {line()}, {"mouth"}, {}, 80},
            {"express", {choice_of("expression", expressions, nullptr), amount("intensity", 0.0, 1.0, 1.0)}, {"face"}, {}},
            {"look_at", {at()}, {"eyes", "head"}, {}, 200},
            {"point", {at(), arm()}, {"arm"}, {}, kLimbBlend},
            {"wave", {arm()}, {"arm"}, {}, kLimbBlend},
            {"gesture", {choice_of("arm", {"left", "right", "both"}, "both"), amount("energy", 0.0, 1.0, 0.6)}, {"arm"}, {}, kLimbBlend},
            {"shrug", {}, {"body", "head"}, arms, 200},
            {"think", {arm()}, {"arm", "head"}, {}, kLimbBlend},
            {"jump", {amount("height", 10.0, 600.0, 120.0)}, {"root", "body", "legs"}, {}},
            {"react", {reaction()}, {"body", "head"}, arms, 200},
            {"check_watch", {}, {"arm_left", "head", "eyes"}, {}, kLimbBlend},
            {"sit", {mark(), position()}, {"root", "body", "legs"}, {}, 350},
            {"lean", {mark(), position()}, {"root", "body", "legs"}, {}, 350}};
}

std::vector<Action> octopus_actions(const std::vector<std::string>& expressions) {
    return {{"float_to", {mark(), position()}, {"root", "body"}, {}, 250},
            {"float", {amount("amplitude", 0.0, 200.0, 24.0), amount("period_ms", 300.0, 20000.0, 2400.0)}, {"root", "body"}, {}, 300},
            {"idle", {}, {}, {}},
            {"talk", {line()}, {"mouth"}, {}, 80},
            {"express", {choice_of("expression", expressions, nullptr), amount("intensity", 0.0, 1.0, 1.0)}, {"face"}, {}},
            {"set_mood", {choice_of("mood", {"red", "yellow", "purple", "green"}, nullptr)}, {"mood"}, {}},
            {"look_at", {at()}, {"eyes"}, {}, 200},
            {"point", {at(), tentacle(8)}, {"tentacle"}, {}, kLimbBlend},
            {"wave", {tentacle(8)}, {"tentacle"}, {}, kLimbBlend},
            {"explain", {line(), amount("energy", 0.0, 1.0, 0.6)}, {"body"}, {"tentacle_1", "tentacle_2", "tentacle_7", "tentacle_8"}, kLimbBlend},
            {"think", {tentacle(8)}, {"tentacle", "body"}, {}, kLimbBlend},
            {"jump", {amount("height", 10.0, 600.0, 120.0)}, {"root", "body"}, {}},
            {"react", {reaction()}, {"body"}, {"tentacle_3", "tentacle_4", "tentacle_5", "tentacle_6"}, 200}};
}

}  // namespace

const std::vector<Character>& characters() {
    static const std::vector<Character> all = [] {
        Character balthazar{"balthazar", {"neutral", "confused", "worried", "excited", "angry", "surprised", "exhausted", "smug", "panicked"}, {}};
        balthazar.actions = balthazar_actions(balthazar.expressions);
        Character octopus{"octopus", {"neutral", "happy", "excited", "smug", "annoyed", "confused", "focused", "shocked", "satisfied"}, {}};
        octopus.actions = octopus_actions(octopus.expressions);
        return std::vector<Character>{std::move(balthazar), std::move(octopus)};
    }();
    return all;
}

const Action* find_action(const Character& character, std::string_view id) {
    const auto found = std::find_if(character.actions.begin(), character.actions.end(), [&](const Action& a) { return a.id == id; });
    return found == character.actions.end() ? nullptr : &*found;
}

const std::vector<Component>& components() {
    static const std::vector<Component> all = [] {
        std::vector<Component> out;
        for (const ComponentType& type : component_types()) {
            Component each{type.id, {}, true};
            for (const ComponentActionType& action : type.actions) each.actions.push_back(action.id);
            out.push_back(std::move(each));
        }
        const Component later[] = {{"cpp.class_diagram", {}},
                                   {"cpp.call_stack", {}},
                                   {"cpp.compile_pipeline", {}},
                                   {"cpp.template_expansion", {}},
                                   {"net.topology", {"send_packet", "request", "respond", "drop_packet"}},
                                   {"ai.neural_network", {}},
                                   {"ai.tokens", {}},
                                   {"ai.attention", {}},
                                   {"ai.embeddings", {}},
                                   {"ai.pipeline", {}},
                                   {"system.architecture", {"route_request", "replicate", "shard", "enqueue", "dequeue", "fail_node", "recover_node"}}};
        out.insert(out.end(), std::begin(later), std::end(later));
        return out;
    }();
    return all;
}

const Character* find_character(std::string_view id) {
    const auto found = std::find_if(characters().begin(), characters().end(), [&](const Character& c) { return c.id == id; });
    return found == characters().end() ? nullptr : &*found;
}

const Component* find_component(std::string_view id) {
    const auto found = std::find_if(components().begin(), components().end(), [&](const Component& c) { return c.id == id; });
    return found == components().end() ? nullptr : &*found;
}

const std::vector<Action>& camera_actions() {
    static const std::vector<Action> all = {
        {"pan_to", {at()}, {"center"}, {}},
        {"zoom_to", {{{"zoom", number, 1.0, 8.0, {}}, true}}, {"zoom"}, {}},
        {"focus", {at(), amount("margin", 0.0, 1000.0, 80.0)}, {"center", "zoom"}, {}},
        {"follow", {{{"target", string, {}, {}, {}}, true, nullptr, Param::Names::place}, amount("smoothing_ms", 0.0, 3000.0, 400.0)}, {"center"}, {}},
        {"shake", {amount("amplitude", 0.0, 200.0, 14.0), amount("frequency", 0.5, 30.0, 9.0)}, {}, {}},
        {"dramatic_zoom", {amount("zoom", 1.0, 8.0, 1.5)}, {"zoom"}, {}},
        {"reset", {}, {"center", "zoom", "rotation"}, {}}};
    return all;
}

const std::vector<Effect>& effects() {
    using enum ValueType;
    static const std::vector<Effect> all = {
        {"particles_pop", true, {{"count", number, 1.0, 200.0, {}}, {"spread", number, 1.0, 2000.0, {}}, {"size", number, 1.0, 200.0, {}}, {"color", color, {}, {}, {}}}},
        {"glow_pulse", true, {{"radius", number, 1.0, 2000.0, {}}, {"strength", number, 0.0, 1.0, {}}, {"pulses", number, 1.0, 100.0, {}}, {"color", color, {}, {}, {}}}},
        {"spotlight", true, {{"radius", number, 1.0, 2000.0, {}}, {"strength", number, 0.0, 1.0, {}}}},
        {"vignette", false, {{"strength", number, 0.0, 1.0, {}}}},
        {"grey_world", false, {{"keep", colors, {}, {}, {}}, {"tolerance", number, 0.0, 180.0, {}}, {"strength", number, 0.0, 1.0, {}}}},
        {"speed_lines", false, {{"count", number, 8.0, 200.0, {}}, {"radius", number, 0.0, 2000.0, {}}, {"size", number, 1.0, 200.0, {}}, {"strength", number, 0.0, 1.0, {}}, {"color", color, {}, {}, {}}}},
        {"magnifier", true, {{"zoom", number, 1.0, 8.0, {}}, {"radius", number, 20.0, 1000.0, {}}, {"position", vec2, {}, {}, {}}, {"color", color, {}, {}, {}}}}};
    return all;
}

std::vector<Property> properties(std::string_view type, std::string_view character) {
    using enum ValueType;
    if (type == "camera") return {{"center", vec2, {}, {}, {}}, {"zoom", number, 1.0, 8.0, {}}, {"rotation", angle, {}, {}, {}}};

    std::vector<Property> all = {{"position", vec2, {}, {}, {}},   {"position.x", number, {}, {}, {}}, {"position.y", number, {}, {}, {}},
                                 {"rotation", angle, {}, {}, {}},  {"scale", vec2, {}, {}, {}},        {"opacity", number, 0.0, 1.0, {}},
                                 {"visible", boolean, {}, {}, {}}};
    const auto add = [&](std::vector<Property> more) { all.insert(all.end(), more.begin(), more.end()); };
    if (type == "sprite") add({{"tint", color, {}, {}, {}}, {"frame", number, 0.0, {}, {}, 0, true}});
    if (type == "shape")
        add({{"fill", color, {}, {}, {}},
             {"stroke", color, {}, {}, {}},
             {"stroke_width", number, 0.0, 200.0, {}},
             {"size", vec2, 0.0, {}, {}},
             {"corner_radius", number, 0.0, 2000.0, {}},
             {"points", points, {}, {}, {}},
             {"trim_start", number, 0.0, 1.0, {}},
             {"trim_end", number, 0.0, 1.0, {}}});
    if (type == "text")
        add({{"text", string, {}, {}, {}}, {"color", color, {}, {}, {}}, {"size", number, 4.0, 400.0, {}}, {"reveal", number, 0.0, 1.0, {}},
             {"stroke", color, {}, {}, {}}, {"stroke_width", number, 0.0, 200.0, {}}});
    if (type == "character") {
        const Character* found = find_character(character);
        add({{"facing", choice, {}, {}, {"left", "right"}},
             {"face.expression", choice, {}, {}, found ? found->expressions : std::vector<std::string>{}},
             {"face.intensity", number, 0.0, 1.0, {}},
             {"eyes.shape", choice, {}, {}, eye_shape_names()},
             {"eyes.direction", vec2, -1.0, 1.0, {}},
             {"eyes.open", number, 0.0, 1.5, {}},
             {"mouth.shape", choice, {}, {}, mouth_shape_names()},
             {"mouth.open", number, 0.0, 1.0, {}}});
        if (character == "octopus") {
            add({{"mood.color", color, {}, {}, {}}});
            for (int i = 1; i <= 8; ++i) {
                const std::string name = "tentacle_" + std::to_string(i);
                add({{name + ".root", vec2, {}, {}, {}}, {name + ".points", points, {}, {}, {}, 6}});
            }
        }
    }
    return all;
}

std::vector<Property> properties_of(const Json& object) {
    const auto type = object["type"].get<std::string>();
    std::vector<Property> all = properties(type, type == "character" ? object["character"].get<std::string>() : "");
    if (type != "shape") return all;
    const auto kind = object["shape"].get<std::string>();
    const bool open = kind == "line" || kind == "polyline";
    std::erase_if(all, [&](const Property& property) {
        return (property.path == "size" && kind != "rect" && kind != "ellipse") || (property.path == "corner_radius" && kind != "rect") ||
               (property.path == "points" && !open) || (property.path == "fill" && kind == "line");
    });
    return all;
}

std::string value_problem(const Property& property, const Json& value, bool& out_of_range) {
    out_of_range = false;
    bool type_ok = false;
    std::vector<Json> numbers;
    switch (property.type) {
        case ValueType::number:
        case ValueType::angle:
            type_ok = value.is_number();
            if (type_ok) numbers.push_back(value);
            break;
        case ValueType::vec2:
            type_ok = is_vec2(value);
            if (type_ok) numbers = {value[0], value[1]};
            break;
        case ValueType::color: type_ok = is_color(value); break;
        case ValueType::string:
        case ValueType::choice: type_ok = value.is_string(); break;
        case ValueType::boolean: type_ok = value.is_boolean(); break;
        case ValueType::colors: type_ok = value.is_array() && value.size() <= 8 && std::all_of(value.begin(), value.end(), is_color); break;
        case ValueType::points:
            type_ok = value.is_array() && value.size() >= 2 && std::all_of(value.begin(), value.end(), is_vec2);
            if (type_ok)
                for (const Json& point : value) {
                    numbers.push_back(point[0]);
                    numbers.push_back(point[1]);
                }
            break;
    }
    const std::string shown = value.dump().substr(0, 80);
    if (!type_ok) return "\"" + property.path + "\" needs " + type_text(property.type) + ", found " + shown + ".";
    if (property.point_count > 0 && value.size() != property.point_count)
        return "\"" + property.path + "\" needs exactly " + std::to_string(property.point_count) + " points.";

    out_of_range = true;
    for (const Json& number : numbers) {
        if (!in_reach(number)) return "Numbers must stay between -1000000 and 1000000, found " + shown + ".";
        const double n = number.get<double>();
        if ((property.minimum && n < *property.minimum) || (property.maximum && n > *property.maximum)) {
            const auto limit = [](std::optional<double> bound) { return bound ? Json(*bound).dump() : std::string("anything"); };
            return "\"" + property.path + "\" must be between " + limit(property.minimum) + " and " + limit(property.maximum) + ", found " + shown + ".";
        }
    }
    if (property.type == ValueType::choice &&
        std::find(property.choices.begin(), property.choices.end(), value.get<std::string>()) == property.choices.end())
        return shown + " is not a value of \"" + property.path + "\".";
    out_of_range = false;
    return "";
}

}  // namespace ae::catalog
