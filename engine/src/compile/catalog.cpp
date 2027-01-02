#include "compile/catalog.h"

#include <algorithm>
#include <cmath>
#include <map>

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
            {"gesture", {choice_of("arm", {"left", "right", "both"}, "both"), amount("energy", 0.0, 1.0, 0.6), choice_of("hand", {"auto", "relaxed", "open", "fist", "point"}, "auto")}, {"arm"}, {}, kLimbBlend},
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


// ---- What things are for ----

struct About {
    const char* description;
    Json fallback = nullptr;
    const char* unit = "";
};

// Of properties, for the capability manifest. "tentacle_3.root" is looked up as "tentacle_N.root".
const std::map<std::string, About, std::less<>>& property_texts() {
    static const std::map<std::string, About, std::less<>> all = {
        {"position", {"Where the object's pivot is, in the space of its stage or parent.", {0, 0}, "world units"}},
        {"position.x", {"The first number of \"position\". A clip on it conflicts with one on \"position\".", 0, "world units"}},
        {"position.y", {"The second number of \"position\". Down is positive.", 0, "world units"}},
        {"rotation", {"Clockwise turn around the pivot.", 0, "degrees"}},
        {"scale", {"Size as a factor, across and down.", {1, 1}}},
        {"opacity", {"0 is invisible, 1 is solid. Children fade with their parent.", 1}},
        {"visible", {"Whether the object is drawn at all.", true}},
        {"tint", {"Multiplies the colours of the picture."}},
        {"frame", {"Which picture of a sprite sheet is shown, from 0.", 0}},
        {"fill", {"Colour of the inside. Without fill and stroke, a shape gets the theme's panel colour."}},
        {"stroke", {"Colour of the outline. On a text it is an edge behind the letters, which keeps captions readable on any picture."}},
        {"stroke_width", {"Width of the outline: 2 unless given, and 4 for lines and polylines. Half of a text's edge is hidden behind the letters.", nullptr, "world units"}},
        {"size", {"Width and height of a rect or ellipse. Of a text, the height of its letters; the default comes from its style.", nullptr, "world units"}},
        {"corner_radius", {"Roundness of a rect.", 0, "world units"}},
        {"points", {"Corners of a line or polyline, or the six control points of a tentacle from root to tip. The number of points cannot change."}},
        {"trim_start", {"Where along the outline drawing starts, from 0 to 1.", 0}},
        {"trim_end", {"Where along the outline drawing ends. Animate it from 0 to 1 to draw a line.", 1}},
        {"text", {"The words."}},
        {"color", {"Colour of the letters. The default comes from the style."}},
        {"reveal", {"Share of the letters that are shown. Animate it from 0 to 1 to type a text.", 1}},
        {"facing", {"The way the character looks. Travelling sets it. Balthazar starts \"right\", the octopus \"left\"."}},
        {"face.expression", {"The whole face at once. It sets eyes and mouth unless they have clips of their own.", "neutral"}},
        {"face.intensity", {"How strong the expression is.", 1}},
        {"eyes.shape", {"Shape of the eyelids. Follows the expression unless set."}},
        {"eyes.direction", {"Where the pupils look: right and down are positive.", {0, 0}}},
        {"eyes.open", {"0 is closed, 1 normal, 1.5 wide open. Follows the expression and blinking unless set."}},
        {"mouth.shape", {"Shape of the mouth. Follows speech and the expression unless set."}},
        {"mouth.open", {"How far the mouth is open. Follows speech unless set."}},
        {"mood.color", {"The octopus's colour. The action set_mood changes it to one of the four that have a meaning."}},
        {"tentacle_N.root", {"The place on the body where the tentacle starts.", nullptr, "world units"}},
        {"tentacle_N.points", {"The tentacle's six control points, from root to tip.", nullptr, "world units"}},
        {"camera.center", {"What the middle of the picture shows. Starts from the shot's preset.", nullptr, "world units"}},
        {"camera.zoom", {"1 shows the whole canvas, 2 half of it. Starts from the shot's preset."}},
        {"camera.rotation", {"Tilts the picture.", 0, "degrees"}}};
    return all;
}

std::vector<Property> described(std::vector<Property> all, bool camera) {
    for (Property& property : all) {
        std::string name = camera ? "camera." + property.path : property.path;
        if (name.starts_with("tentacle_")) name[9] = 'N';
        const About& about = property_texts().at(name);
        property.description = about.description;
        property.fallback = about.fallback;
        property.unit = about.unit;
    }
    return all;
}

// Of parameters. "action.param" wins over "param".
void describe(Param& param, const std::string& owner) {
    static const std::map<std::string, About, std::less<>> all = {
        {"at", {"An object such as \"octopus\", a place on it such as \"octopus#head\", or a part of a component such as \"memory#block_a\"."}},
        {"look_at.at", {"An object, a place on it such as \"octopus#head\", a part of a component, or \"camera\"."}},
        {"line", {"ID of a dialogue line of this character."}},
        {"mark", {"A named place of the environment, from \"scene list\". Give this or \"position\"."}},
        {"position", {"A point, [x, y]. Give this or \"mark\"."}},
        {"magnifier.position", {"Middle of the glass on the picture, [x, y]. Without it, the glass lies over its target."}},
        {"speed", {"How fast the legs move.", nullptr, "world units per second"}},
        {"expression", {"Name of the face."}},
        {"intensity", {"How strong the expression is."}},
        {"mood", {"red: frustration, warning. yellow: excitement, curiosity. purple: confidence, explaining. green: calm, approval."}},
        {"arm", {"Which arm."}},
        {"tentacle", {"Which tentacle: 1 to 4 hang on the left from the outside in, 5 to 8 on the right from the inside out. That is while the octopus faces right. While it faces left, as is usual on the right side of the studio, the sides are swapped, so 8 is the outermost on the left."}},
        {"kind", {"What the reaction shows."}},
        {"energy", {"How large the movements are."}},
        {"hand", {"How the hand is held. \"auto\" opens it on the strong beats."}},
        {"amplitude", {"How far it moves from the middle.", nullptr, "world units"}},
        {"period_ms", {"Time of one rise and fall.", nullptr, "ms"}},
        {"tilt", {"How far it leans to either side.", nullptr, "degrees"}},
        {"height", {"How high.", nullptr, "world units"}},
        {"zoom", {"1 shows the whole canvas, 2 half of it."}},
        {"dramatic_zoom.zoom", {"Factor on the zoom there is."}},
        {"magnifier.zoom", {"How much larger the glass shows things."}},
        {"margin", {"Room left around the thing.", nullptr, "world units"}},
        {"target", {"What to follow: an object, or a place on it."}},
        {"smoothing_ms", {"Time over which the target's position is averaged.", nullptr, "ms"}},
        {"frequency", {"Shakes per second.", nullptr, "Hz"}},
        {"count", {"How many."}},
        {"spread", {"How far they fly.", nullptr, "world units"}},
        {"size", {"Size of a dot, or width of a line.", nullptr, "world units"}},
        {"radius", {"Radius of the light or the glass.", nullptr, "world units"}},
        {"speed_lines.radius", {"How much of the middle stays free.", nullptr, "world units"}},
        {"strength", {"0 is nothing, 1 is all."}},
        {"pulses", {"How often it swells during the clip."}},
        {"color", {"Colour of the effect, #RRGGBB."}},
        {"keep", {"Colours whose hue stays."}},
        {"tolerance", {"How far a hue may be from one in \"keep\".", nullptr, "degrees"}}};
    auto found = all.find(owner + "." + param.property.path);
    if (found == all.end()) found = all.find(param.property.path);
    param.property.description = found->second.description;
    param.property.unit = found->second.unit;
}

std::vector<Action> described(std::vector<Action> actions) {
    struct Text {
        const char* description;
        Json example = Json::object();
        std::vector<std::string> events = {};
    };
    static const std::map<std::string, Text, std::less<>> all = {
        {"walk_to", {"Walks to a place. Choose a duration that gives 150 to 500 units per second.", {{"mark", "left_near_monitor"}}, {"footstep"}}},
        {"run_to", {"Runs to a place. Choose a duration that gives 500 to 1400 units per second.", {{"mark", "left_near_monitor"}}, {"footstep"}}},
        {"walk", {"Walks on the spot.", {{"speed", 300}}, {"footstep"}}},
        {"run", {"Runs on the spot.", {{"speed", 900}}, {"footstep"}}},
        {"float_to", {"Floats to a place.", {{"mark", "right_near_monitor"}}}},
        {"float", {"Bobs up and down on the spot.", {{"amplitude", 30}}}},
        {"idle", {"Stands still, breathing and blinking. Characters do this by themselves unless \"auto_idle\" is false."}},
        {"talk", {"Moves the mouth to a dialogue line. Use the start and length of the line.", {{"line", "line_01"}}}},
        {"express", {"Changes the face and keeps it. The duration is that of the change; 250 ms looks natural.", {{"expression", "confused"}}}},
        {"set_mood", {"Changes the octopus's colour and keeps it. The duration is that of the change.", {{"mood", "yellow"}}}},
        {"look_at", {"Turns the eyes, and Balthazar's head, to something.", {{"at", "main_monitor"}}}},
        {"point", {"Points at something.", {{"at", "main_monitor"}}}},
        {"wave", {"Waves."}},
        {"explain", {"Moves body and tentacles to the words of a dialogue line, as a speaker does with the hands.", {{"line", "line_02"}}}},
        {"gesture", {"Moves the hands as people do while they talk.", {{"arm", "right"}}}},
        {"shrug", {"Lifts the shoulders and shows empty hands."}},
        {"think", {"Brings a hand or tentacle to the chin and looks away."}},
        {"jump", {"Jumps on the spot.", {{"height", 160}}, {"landed"}}},
        {"react", {"A whole-body reaction. Add express for the face.", {{"kind", "surprised"}}}},
        {"check_watch", {"Looks at the watch on the left arm."}},
        {"sit", {"Sits down on a stool that appears, after walking to the place if one is given."}},
        {"lean", {"Leans back, after walking to the place if one is given."}},
        {"pan_to", {"Moves the camera until something is in the middle.", {{"at", "main_monitor"}}}},
        {"zoom_to", {"Changes the zoom and keeps it.", {{"zoom", 1.4}}}},
        {"focus", {"Moves and zooms until something fills the picture.", {{"at", "main_monitor"}, {"margin", 60}}}},
        {"follow", {"Keeps a moving thing in the middle during the clip.", {{"target", "balthazar"}}}},
        {"shake", {"Shakes the picture during the clip.", {{"amplitude", 18}}}},
        {"wobble", {"Sways a little for the whole clip, as if a person held the camera.", {{"amplitude", 10}}}},
        {"dramatic_zoom", {"Zooms in with a rush.", {{"zoom", 1.6}}}},
        {"reset", {"Goes back to the shot's preset."}}};
    for (Action& action : actions) {
        const Text& text = all.at(action.id);
        action.description = text.description;
        action.example = text.example;
        action.events = text.events;
        for (Param& param : action.params) describe(param, action.id);
    }
    return actions;
}

}  // namespace

const std::vector<Character>& characters() {
    static const std::vector<Character> all = [] {
        Character balthazar{"balthazar", {"neutral", "confused", "worried", "excited", "angry", "surprised", "exhausted", "smug", "panicked"}, {}};
        balthazar.actions = described(balthazar_actions(balthazar.expressions));
        Character octopus{"octopus", {"neutral", "happy", "excited", "smug", "annoyed", "confused", "focused", "shocked", "satisfied"}, {}};
        octopus.actions = described(octopus_actions(octopus.expressions));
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
    static const std::vector<Action> all = described({
        {"pan_to", {at()}, {"center"}, {}},
        {"zoom_to", {{{"zoom", number, 1.0, 8.0, {}}, true}}, {"zoom"}, {}},
        {"focus", {at(), amount("margin", 0.0, 1000.0, 80.0)}, {"center", "zoom"}, {}},
        {"follow", {{{"target", string, {}, {}, {}}, true, nullptr, Param::Names::place}, amount("smoothing_ms", 0.0, 3000.0, 400.0)}, {"center"}, {}},
        {"shake", {amount("amplitude", 0.0, 200.0, 14.0), amount("frequency", 0.5, 30.0, 9.0)}, {}, {}},
        {"wobble", {amount("amplitude", 0.0, 200.0, 7.0), amount("frequency", 0.1, 30.0, 0.5), amount("tilt", 0.0, 10.0, 0.35)}, {}, {}},
        {"dramatic_zoom", {amount("zoom", 1.0, 8.0, 1.5)}, {"zoom"}, {}},
        {"reset", {}, {"center", "zoom", "rotation"}, {}}});
    return all;
}

const std::vector<Effect>& effects() {
    static const std::vector<Effect> all = [] {
        const auto color_of = [](const char* fallback) { return Param{{"color", color, {}, {}, {}}, false, fallback}; };
        const auto strength = [](double fallback) { return amount("strength", 0.0, 1.0, fallback); };
        std::vector<Effect> out = {
            {"particles_pop", true, {amount("count", 1.0, 200.0, 24.0), amount("spread", 1.0, 2000.0, 260.0), amount("size", 1.0, 200.0, 16.0), color_of("#5CC8FF")},
             "Dots fly out from the target and shrink.", {{"count", 32}, {"color", "#EDB93A"}}},
            {"glow_pulse", true, {amount("radius", 1.0, 2000.0, 260.0), strength(0.6), amount("pulses", 1.0, 100.0, 1.0), color_of("#5CC8FF")},
             "A soft light swells around the target and fades again.", {{"pulses", 2}}},
            {"spotlight", true, {amount("radius", 1.0, 2000.0, 260.0), strength(0.6)}, "Darkens everything except a circle around the target.", {{"radius", 320}}},
            {"vignette", false, {strength(0.6)}, "Darkens the edges of the picture. It has no target.", {{"strength", 0.5}}},
            {"grey_world", false, {{{"keep", colors, {}, {}, {}}, false, Json::array()}, amount("tolerance", 0.0, 180.0, 10.0), strength(1.0)},
             "Takes the colours out of the picture, except those of the target, if there is one, and the hues in \"keep\". The layer \"overlay\" stays as it is.", {{"keep", Json::array({"#EDB93A"})}}},
            {"speed_lines", false, {amount("count", 8.0, 200.0, 60.0), amount("radius", 0.0, 2000.0, 420.0), amount("size", 1.0, 200.0, 18.0), strength(0.6), color_of("#FFFFFF")},
             "Comic lines that point at the target, or at the middle of the picture without one.", {{"count", 80}}},
            {"magnifier", true, {amount("zoom", 1.0, 8.0, 2.0), amount("radius", 20.0, 1000.0, 260.0), {{"position", vec2, {}, {}, {}}}, color_of("#5CC8FF")},
             "A round glass that shows the target larger, over it or at \"position\" on the picture.", {{"zoom", 2.5}, {"position", {1500, 300}}}}};
        for (Effect& effect : out)
            for (Param& param : effect.params) describe(param, effect.id);
        return out;
    }();
    return all;
}

Json effect_params(const Json& clip) {
    Json out = clip.value("params", Json::object());
    const auto effect = std::find_if(effects().begin(), effects().end(), [&](const Effect& each) { return each.id == clip["effect"].get_ref<const std::string&>(); });
    for (const Param& param : effect->params)
        if (!param.fallback.is_null() && !out.contains(param.property.path)) out[param.property.path] = param.fallback;
    return out;
}

const std::vector<Named>& easings() {
    static const std::vector<Named> all = {{"linear", "Constant speed."},
                                           {"ease_in", "Starts slowly."},
                                           {"ease_out", "Ends slowly. Good for things that arrive."},
                                           {"ease_in_out", "Starts and ends slowly. Good for moves from place to place."},
                                           {"smooth_step", "A gentler ease_in_out."},
                                           {"step", "Stays at the first value and jumps at the end."},
                                           {"cubic_bezier", "A curve of your own, written {\"cubic_bezier\": [x1, y1, x2, y2]} as in CSS. x from 0 to 1, y from -10 to 10, so it can overshoot."}};
    return all;
}

const std::vector<Named>& interpolations() {
    static const std::vector<Named> all = {{"auto", "The default: linear for numbers and points, oklab for colours, discrete for names, text, yes or no, and sprite frames."},
                                           {"linear", "Mixes numbers evenly. Angles too, so 0 to 720 turns twice. On \"frame\" it plays the frames in between."},
                                           {"oklab", "Mixes colours the way eyes see them."},
                                           {"discrete", "Jumps to the new value at the start of the clip or at each key."},
                                           {"shortest_angle", "Turns the short way round."}};
    return all;
}

const std::vector<Named>& transitions() {
    static const std::vector<Named> all = {{"cut", "The new shot is simply there. Its duration_ms is 0."},
                                           {"dissolve", "The new shot fades in over the old one."},
                                           {"fade_black", "Down to black and up again."},
                                           {"wipe_left", "An edge moves to the left and uncovers the new shot."},
                                           {"wipe_right", "An edge moves to the right and uncovers the new shot."},
                                           {"zoom_through", "Flies into the old shot and out into the new one."}};
    return all;
}

std::vector<Property> properties(std::string_view type, std::string_view character) {
    using enum ValueType;
    if (type == "camera") return described({{"center", vec2, {}, {}, {}}, {"zoom", number, 1.0, 8.0, {}}, {"rotation", angle, {}, {}, {}}}, true);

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
    return described(std::move(all), false);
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

Json schema_of(const Property& property) {
    const Json two = {{"type", "array"}, {"items", {{"type", "number"}}}, {"minItems", 2}, {"maxItems", 2}};
    Json out;
    switch (property.type) {
        case ValueType::number:
        case ValueType::angle:
            out = {{"type", "number"}};
            if (property.minimum) out["minimum"] = *property.minimum;
            if (property.maximum) out["maximum"] = *property.maximum;
            break;
        case ValueType::vec2: out = two; break;
        case ValueType::color: out = {{"type", "string"}, {"pattern", "^#[0-9A-Fa-f]{6}([0-9A-Fa-f]{2})?$"}}; break;
        case ValueType::string: out = {{"type", "string"}}; break;
        case ValueType::boolean: out = {{"type", "boolean"}}; break;
        case ValueType::points: out = {{"type", "array"}, {"items", two}, {"minItems", 2}}; break;
        case ValueType::choice: out = {{"type", "string"}, {"enum", property.choices}}; break;
        case ValueType::colors: out = {{"type", "array"}, {"items", {{"type", "string"}, {"pattern", "^#[0-9A-Fa-f]{6}([0-9A-Fa-f]{2})?$"}}}, {"maxItems", 8}}; break;
    }
    out["description"] = property.description + (property.unit.empty() ? "" : " In " + property.unit + ".");
    return out;
}

Json schema_of(const std::vector<Param>& params) {
    Json out = {{"type", "object"}, {"additionalProperties", false}, {"properties", Json::object()}};
    for (const Param& param : params) {
        Json each = schema_of(param.property);
        if (param.whole) each["type"] = "integer";
        if (!param.fallback.is_null()) each["default"] = param.fallback;
        out["properties"][param.property.path] = std::move(each);
        if (param.required) out["required"].push_back(param.property.path);
    }
    return out;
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
