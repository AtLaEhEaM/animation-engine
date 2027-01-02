// The technical visuals, the camera and the transitions between shots.
#include <catch2/catch_test_macros.hpp>
#include <cmath>

#include "compile/camera.h"
#include "compile/layout_check.h"
#include "core/font_metrics.h"
#include "core/hash.h"
#include "render/grey.h"
#include "support.h"
#include "visuals/component.h"

using namespace ae;
using namespace ae::test;

namespace {

constexpr int kStep = 500;

Json action(const std::string& id, const std::string& name, int start, Json params, const std::string& target = "it", int duration = kStep) {
    return {{"id", id}, {"type", "action"}, {"target", target}, {"action", name}, {"start_ms", start}, {"duration_ms", duration}, {"params", std::move(params)}};
}

struct Documents {
    Json project;
    Json timeline;
};

// One component called "it" in the middle of an empty stage, for ten seconds.
Documents board(const std::string& component, Json props, Json clips) {
    Documents out{studio_project(), studio_timeline()};
    out.project["stages"] = Json::array({{{"id", "studio"}, {"environment", "concept_stage"}}});
    out.project["objects"] = Json::array({{{"id", "it"}, {"type", "component"}, {"component", component}, {"stages", Json::array({"studio"})}, {"layer", "characters_back"}, {"transform", {{"position", {960, 540}}}}, {"props", std::move(props)}}});
    out.timeline["duration_ms"] = 10000;
    out.timeline["chunks"] = Json::array({{{"id", "all"}, {"start_ms", 0}, {"end_ms", 10000}, {"title", "All"}}});
    out.timeline["shots"] = Json::array({{{"id", "only"}, {"stage", "studio"}, {"preset", "concept_stage"}, {"start_ms", 0}}});
    out.timeline["clips"] = std::move(clips);
    out.timeline["audio"] = {{"dialogue", Json::array()}, {"sfx", Json::array()}, {"music", Json::array()}};
    return out;
}

std::shared_ptr<const CompiledProject> compiled(const Documents& documents) {
    Diagnostics diagnostics;
    const auto valid = check(documents.project, documents.timeline, kRoot / "examples/studio_frame", diagnostics);
    if (!valid) throw std::runtime_error(diagnostics.errors().front().to_json().dump());
    return compile_project(*valid, library());
}

std::set<std::string> codes(const Documents& documents, Diagnostics& diagnostics) {
    check(documents.project, documents.timeline, kRoot / "examples/studio_frame", diagnostics);
    return error_codes(diagnostics);
}
std::set<std::string> codes(const std::string& component, Json props, Json clips) {
    Diagnostics diagnostics;
    return codes(board(component, std::move(props), std::move(clips)), diagnostics);
}

std::optional<Box> box_at(const CompiledProject& project, const std::string& part, std::int64_t ms) {
    const Stage& stage = project.stages[0];
    const std::size_t node = stage.find("it").value();
    return std::get<ComponentData>(stage.nodes[node].content).component->box(part, ticks_from_ms(ms), stage.around(node, ticks_from_ms(ms)));
}

std::string picture(const Renderer& renderer, std::int64_t ms) { return frame_hash(renderer.render(ms * 30 / 1000, 960, 540)); }

const std::set<std::string> kNone;
const std::set<std::string> kState = {"E_COMPONENT_STATE"};
const std::set<std::string> kParams = {"E_PARAMS"};

}  // namespace

TEST_CASE("every component and action has a description and an example that works") {
    CHECK(component_types().size() == 16);
    for (const ComponentType& type : component_types()) {
        INFO(type.id);
        CHECK(type.description.size() > 20);
        REQUIRE_FALSE(type.actions.empty());
        CHECK(codes(type.id, type.example, Json::array()) == kNone);

        // The actions in the order they are listed, one every 700 ms. Each has to change the picture.
        Json clips = Json::array();
        int start = 200;
        for (const ComponentActionType& each : type.actions) {
            INFO(each.id);
            CHECK(each.description.size() > 10);
            clips.push_back(action("c_" + each.id, each.id, start, each.example));
            start += 700;
        }
        REQUIRE(start <= 10000);
        const Documents documents = board(type.id, type.example, clips);
        Diagnostics diagnostics;
        codes(documents, diagnostics);
        for (const Diagnostic& error : diagnostics.errors()) UNSCOPED_INFO(error.to_json().dump());
        REQUIRE(diagnostics.ok());
        const Renderer renderer = renderer_for(documents.project, documents.timeline);
        CHECK(renderer.project().clips_not_drawn.empty());
        CHECK(renderer.project().placeholders.empty());
        for (std::size_t i = 0; i < type.actions.size(); ++i) {
            const int begin = 200 + 700 * static_cast<int>(i);
            INFO(type.actions[i].id);
            CHECK(picture(renderer, begin - 50) != picture(renderer, begin + kStep / 2));
        }
    }
}

TEST_CASE("wrong properties and parameters of components are located") {
    Diagnostics diagnostics;
    CHECK(codes(board("diagram.box", {{"label", "A"}, {"stile", "accent"}}, Json::array()), diagnostics) == kParams);
    CHECK(diagnostics.errors().front().pointer.value_or("").starts_with("/objects/0/props"));
    CHECK(codes("code.window", {{"language", "cobol"}, {"source", "x"}}, Json::array()) == kParams);
    CHECK(codes("code.window", {{"language", "cpp"}}, Json::array()) == kParams);
    CHECK(codes("diagram.math", {{"latex", "\\frac{1}{"}}, Json::array()) != kNone);

    Diagnostics clip_problem;
    CHECK(codes(board("data.array", {{"values", {1, 2}}}, Json::array({action("c", "swap", 0, {{"a", 0}})})), clip_problem) == kParams);
    CHECK(clip_problem.errors().front().pointer.value_or("").starts_with("/clips/0/params"));
    CHECK(clip_problem.errors().front().clip_id == "c");
    CHECK(codes("data.array", {{"values", {1, 2}}}, Json::array({action("c", "explode", 0, Json::object())})) == std::set<std::string>{"E_ACTION_UNKNOWN"});
}

TEST_CASE("components know what is there at every time") {
    const Json numbers = {{"values", {1, 2, 3}}};
    CHECK(codes("data.array", numbers, Json::array({action("a", "highlight", 0, {{"from", 3}})})) != kNone);
    // Index 3 exists only after the insertion.
    CHECK(codes("data.array", numbers, Json::array({action("a", "insert", 0, {{"index", 1}, {"value", 9}}), action("b", "highlight", 1000, {{"from", 3}})})) == kNone);

    const Json memory = {{"stack_frames", Json::array({{{"id", "main"}, {"variables", Json::array({{{"id", "p"}, {"points_to", "a"}}})}}})}, {"blocks", Json::array({{{"id", "a"}, {"value", 1}}})}};
    const auto clips = [](const Json& last) { return Json::array({action("a", "free", 0, {{"id", "a"}}), last}); };
    CHECK(codes("memory.stack_heap", memory, clips(action("b", "dereference", 1000, {{"pointer", "p"}}))) == kState);
    CHECK(codes("memory.stack_heap", memory, clips(action("b", "dereference", 1000, {{"pointer", "p"}, {"allow_invalid", true}}))) == kNone);
    CHECK(codes("memory.stack_heap", memory, clips(action("b", "free", 1000, {{"id", "a"}}))) == kState);
    CHECK(codes("memory.stack_heap", memory, clips(action("b", "pop_frame", 1000, Json::object()))) == kNone);
    CHECK(codes("memory.stack_heap", memory, Json::array({action("a", "pop_frame", 0, Json::object()), action("b", "dereference", 1000, {{"pointer", "p"}})})) == kState);
    CHECK(codes("memory.stack_heap", memory, Json::array({action("a", "mark_leaked", 0, {{"id", "a"}})})) == kState);

    Diagnostics diagnostics;
    CHECK(codes(board("memory.stack_heap", memory, Json::array({action("a", "dereference", 0, {{"pointer", "pp"}})})), diagnostics) == kState);
    CHECK(diagnostics.errors().front().suggestion == "Use \"p\".");
}

TEST_CASE("parts are where they are drawn") {
    const auto project = compiled(board("data.array", {{"values", {10, 20, 30}}, {"cell_size", 100}}, Json::array({action("a", "swap", 1000, {{"a", 0}, {"b", 2}}), action("b", "insert", 3000, {{"index", 0}, {"value", 5}})})));
    const auto first = box_at(*project, "cell_0", 0);
    const auto last = box_at(*project, "cell_2", 0);
    REQUIRE(first);
    REQUIRE(last);
    CHECK(first->center.x < last->center.x);
    CHECK(first->center.x == -last->center.x);
    const auto wide = box_at(*project, "", 5000);
    REQUIRE(wide);
    CHECK(wide->size.x > box_at(*project, "", 0)->size.x);
    CHECK_FALSE(box_at(*project, "cell_9", 0));
}

TEST_CASE("other things can point at parts, and unknown parts are refused") {
    const Json props = {{"values", {1, 2, 3}}};
    CHECK(codes("data.array", props, Json::array({action("a", "focus", 0, {{"at", "it#cell_1"}}, "camera")})) == kNone);
    CHECK(codes("data.array", props, Json::array({action("a", "focus", 0, {{"at", "it#cell_7"}}, "camera")})) == std::set<std::string>{"E_REF_UNKNOWN"});

    Documents documents = board("diagram.box", {{"label", "A"}}, Json::array());
    const auto connector = [&](const Json& to) {
        Documents out = documents;
        out.project["objects"].push_back({{"id", "line"}, {"type", "component"}, {"component", "diagram.connector"}, {"stages", Json::array({"studio"})}, {"layer", "characters_back"}, {"transform", Json::object()}, {"props", {{"from", "it"}, {"to", to}}}});
        Diagnostics diagnostics;
        return codes(out, diagnostics);
    };
    CHECK(connector({100, 100}) == kNone);
    CHECK(connector("nobody") == std::set<std::string>{"E_REF_UNKNOWN"});
}

TEST_CASE("a connector follows the things it connects") {
    Documents documents = board("diagram.box", {{"label", "A"}, {"width", 200}, {"height", 100}}, Json::array({{{"id", "t"}, {"type", "tween"}, {"target", "it"}, {"property", "position"}, {"start_ms", 0}, {"duration_ms", 1000}, {"easing", "linear"}, {"to", {960, 840}}}}));
    documents.project["objects"].push_back({{"id", "line"}, {"type", "component"}, {"component", "diagram.connector"}, {"stages", Json::array({"studio"})}, {"layer", "characters_back"}, {"transform", Json::object()}, {"props", {{"from", {200, 540}}, {"to", "it"}}}});
    const auto project = compiled(documents);
    const Stage& stage = project->stages[0];
    const std::size_t line = stage.find("line").value();
    const Box before = stage.box_of(line, "", 0);
    const Box after = stage.box_of(line, "", ticks_from_ms(2000));
    CHECK(before.right() < 960.0 - 90.0);
    CHECK(after.size.y > before.size.y + 200.0);
}

TEST_CASE("formulas are checked and set") {
    for (const char* good : {"a^2 + b^2 = c^2", "\\sqrt{x}", "\\frac{\\partial L}{\\partial w}", "\\alpha \\cdot \\beta \\leq \\infty", "O(n \\log n)"}) {
        INFO(good);
        CHECK(codes("diagram.math", {{"latex", good}}, Json::array()) == kNone);
    }
    for (const char* bad : {"x^", "{a", "a}", "\\nosuchthing", "\\frac{a}"}) {
        INFO(bad);
        CHECK(codes("diagram.math", {{"latex", bad}}, Json::array()) == std::set<std::string>{"E_MATH_UNSUPPORTED"});
    }
    CHECK(codes("diagram.math", {{"latex", "a+b"}}, Json::array({action("a", "highlight_term", 0, {{"term", "c"}})})) != kNone);
}

TEST_CASE("the widths of characters come from the font") {
    const auto bytes = read_file(kRoot / "assets/fonts/Inter-Regular.ttf");
    REQUIRE(bytes);
    const auto metrics = FontMetrics::read(*bytes);
    REQUIRE(metrics);
    CHECK(metrics->width("iii") < metrics->width("mmm"));
    CHECK(std::fabs(metrics->width("ab") - metrics->width("a") - metrics->width("b")) < 1.0e-12);
    CHECK(code_points("a\u00e9\u20ac") == std::vector<std::uint32_t>{0x61, 0xE9, 0x20AC});
    // Damaged files are refused or read, but never overrun.
    for (std::size_t length = 0; length < bytes->size(); length += 997) FontMetrics::read(std::span(*bytes).first(length));
}

// ---- Camera ----

namespace {

// Two shots of the same stage, 5 seconds each, with a box at 1300, 540.
Documents filmed(Json clips, Json transition = nullptr) {
    Documents out = board("diagram.box", {{"label", "A"}}, std::move(clips));
    out.project["objects"][0]["transform"]["position"] = {1300, 540};
    Json second = {{"id", "second"}, {"stage", "studio"}, {"preset", "concept_stage"}, {"start_ms", 5000}};
    if (!transition.is_null()) second["transition_in"] = std::move(transition);
    out.timeline["shots"].push_back(std::move(second));
    return out;
}
Camera camera(const CompiledProject& project, std::int64_t ms) { return project.camera_at(project.shot_at(ticks_from_ms(ms)), ticks_from_ms(ms)); }

}  // namespace

TEST_CASE("camera actions move the camera and each shot starts fresh") {
    const auto cam = [](const char* id, const char* name, int start, Json params) { return action(id, name, start, std::move(params), "camera"); };
    const auto project = compiled(filmed(Json::array({cam("a", "zoom_to", 0, {{"zoom", 2.0}}), cam("b", "pan_to", 1000, {{"at", {1000, 600}}}), cam("c", "focus", 2000, {{"at", "it"}, {"margin", 100}}), cam("d", "reset", 3500, Json::object()), cam("e", "dramatic_zoom", 5500, Json::object())})));
    CHECK(camera(*project, 0).zoom == 1.0);
    CHECK(camera(*project, 600).zoom == 2.0);
    CHECK(camera(*project, 1600).center == Vec2{1000, 600});
    const Camera close = camera(*project, 2600);
    CHECK(close.center == Vec2{1300, 540});
    // The box is 360 by 150 and has 100 around it. Its height is what limits the zoom.
    CHECK(std::fabs(close.zoom - 1080.0 / 350.0) < 0.05);
    CHECK(camera(*project, 4500).zoom == 1.0);
    CHECK(camera(*project, 4500).center == Vec2{960, 540});
    CHECK(camera(*project, 5000).zoom == 1.0);
    CHECK(camera(*project, 7000).zoom == 1.5);
}

TEST_CASE("a slow push-in can turn the picture, also in very short shots") {
    const auto tween = [](const char* id, const char* property, double to) { return Json{{"id", id}, {"type", "tween"}, {"target", "camera"}, {"property", property}, {"start_ms", 5000}, {"duration_ms", 400}, {"easing", "linear"}, {"to", to}}; };
    Documents documents = filmed(Json::array({tween("z", "zoom", 1.2), tween("r", "rotation", 3.0)}));
    documents.timeline["shots"].push_back({{"id", "third"}, {"stage", "studio"}, {"preset", "concept_stage"}, {"start_ms", 5400}});
    const auto project = compiled(documents);
    CHECK(project->clips_not_drawn.empty());
    const Camera halfway = camera(*project, 5200);
    CHECK(std::fabs(halfway.zoom - 1.1) < 1.0e-9);
    CHECK(std::fabs(halfway.rotation - 1.5) < 1.0e-9);
    CHECK(camera(*project, 5399).rotation > 2.9);
    CHECK(camera(*project, 5400).rotation == 0.0);
}

TEST_CASE("the camera follows and shakes, and rests when that is over") {
    const Json move = {{"id", "t"}, {"type", "tween"}, {"target", "it"}, {"property", "position"}, {"start_ms", 1000}, {"duration_ms", 1000}, {"easing", "linear"}, {"to", {700, 540}}};
    const auto project = compiled(filmed(Json::array({move, action("z", "zoom_to", 0, {{"zoom", 3.0}}, "camera", 200), action("f", "follow", 500, {{"target", "it"}, {"smoothing_ms", 200}}, "camera", 4000), action("s", "shake", 6000, Json::object(), "camera")})));
    CHECK(std::fabs(camera(*project, 4000).center.x - 700.0) < 1.0);
    const double during = camera(*project, 1500).center.x;
    CHECK(during > 700.0);
    CHECK(during < 1300.0);
    CHECK(camera(*project, 5900).center == Vec2{960, 540});
    CHECK_FALSE(camera(*project, 6200).center == Vec2{960, 540});
    CHECK(camera(*project, 6500).center == Vec2{960, 540});
    // Asking twice, in any order, gives the same.
    CHECK(camera(*project, 6200).center == camera(*project, 6200).center);
}

TEST_CASE("a turned camera shows nothing outside the stage") {
    const Bounds bounds{-96, -54, 2112, 1188};
    for (const double angle : {-170.0, -45.0, 0.0, 3.0, 12.0, 90.0})
        for (const Vec2 center : {Vec2{0, 0}, Vec2{960, 540}, Vec2{5000, -3000}}) {
            const Camera kept = keep_inside({center, 1.0, angle}, bounds, 1920, 1080);
            const auto back = view_of(kept, 1920, 1080).inverse();
            for (const Vec2 corner : {Vec2{0, 0}, Vec2{1920, 0}, Vec2{0, 1080}, Vec2{1920, 1080}}) {
                const Vec2 seen = back.map(corner);
                CHECK(seen.x >= bounds.x - 1.0e-6);
                CHECK(seen.y >= bounds.y - 1.0e-6);
                CHECK(seen.x <= bounds.x + bounds.width + 1.0e-6);
                CHECK(seen.y <= bounds.y + bounds.height + 1.0e-6);
            }
        }
}

TEST_CASE("camera clips are checked") {
    const auto cam = [](const char* name, int start, Json params) { return filmed(Json::array({action("a", name, start, std::move(params), "camera")})); };
    Diagnostics unused;
    CHECK(codes(cam("zoom_to", 0, {{"zoom", 20}}), unused) != kNone);
    unused = {};
    CHECK(codes(cam("pan_to", 4800, {{"at", {900, 500}}}), unused) == std::set<std::string>{"E_CAMERA_CROSSES_SHOT"});
    unused = {};
    CHECK(codes(cam("focus", 0, {{"at", "nobody"}}), unused) == std::set<std::string>{"E_REF_UNKNOWN"});
}

// ---- Transitions ----

TEST_CASE("transitions start with the old shot and end with the new one") {
    const auto show = [](const char* type, std::int64_t ms) {
        const Json zoom = {{"id", "z"}, {"type", "action"}, {"target", "camera"}, {"action", "focus"}, {"start_ms", 0}, {"duration_ms", 500}, {"params", {{"at", "it"}}}};
        const Documents documents = filmed(Json::array({zoom}), {{"type", type}, {"duration_ms", std::string(type) == "cut" ? 0 : 400}});
        return renderer_for(documents.project, documents.timeline).render(ms * 30 / 1000, 960, 540);
    };
    const std::string before = frame_hash(show("cut", 4900));
    const std::string after = frame_hash(show("cut", 5000));
    REQUIRE(before != after);
    std::set<std::string> middles;
    for (const char* type : {"dissolve", "fade_black", "wipe_left", "wipe_right", "zoom_through"}) {
        INFO(type);
        CHECK(frame_hash(show(type, 4900)) == before);
        CHECK(frame_hash(show(type, 5400)) == after);
        const std::string middle = frame_hash(show(type, 5200));
        CHECK(middle != before);
        CHECK(middle != after);
        middles.insert(middle);
    }
    CHECK(middles.size() >= 4);  // The two wipes may look alike halfway if the picture is symmetric.
}

TEST_CASE("a transition must fit in its shot") {
    Diagnostics diagnostics;
    CHECK(codes(filmed(Json::array(), {{"type", "dissolve"}, {"duration_ms", 1500}}), diagnostics) == kNone);
    Documents documents = filmed(Json::array(), {{"type", "dissolve"}, {"duration_ms", 1500}});
    documents.timeline["shots"].push_back({{"id", "third"}, {"stage", "studio"}, {"preset", "concept_stage"}, {"start_ms", 6000}});
    diagnostics = {};
    CHECK(codes(documents, diagnostics) == std::set<std::string>{"E_SHOT_COVERAGE"});
}

// ---- What a viewer would complain about ----

TEST_CASE("small text and things near the edge give warnings") {
    const auto warned = [](Json props, Json position) {
        Documents documents = board("diagram.box", std::move(props), Json::array());
        documents.project["objects"][0]["transform"]["position"] = std::move(position);
        Diagnostics diagnostics;
        const auto valid = check(documents.project, documents.timeline, kRoot / "examples/studio_frame", diagnostics);
        REQUIRE(valid);
        check_picture(*compile_project(*valid, library()), *valid, diagnostics);
        std::set<std::string> out;
        for (const Diagnostic& each : diagnostics.warnings()) out.insert(each.code);
        return out;
    };
    CHECK(warned({{"label", "Fine"}}, {960, 540}).empty());
    CHECK(warned({{"label", "Tiny"}, {"font_size", 14}}, {960, 540}) == std::set<std::string>{"W_TEXT_TOO_SMALL"});
    CHECK(warned({{"label", "Edge"}}, {200, 540}) == std::set<std::string>{"W_OUTSIDE_SAFE_AREA"});
}

TEST_CASE("a character in front of something to read gives a warning") {
    const auto warned = [](const char* mark) {
        Json project = read_json(kRoot / "examples/character_demo/project.json");
        Json timeline = read_json(kRoot / "examples/character_demo/timeline/timeline.json");
        timeline["clips"] = Json::array();
        timeline["shots"] = Json::array({timeline["shots"][0]});
        timeline["shots"][0]["preset"] = "studio_wide";
        for (Json& object : project["objects"])
            if (object["id"] == "balthazar") object["transform"] = {{"mark", mark}};
        const std::string stage = project["stages"][0]["id"];
        project["objects"].push_back({{"id", "note"}, {"type", "text"}, {"text", "Read me"}, {"style", "title"}, {"size", 60}, {"stages", Json::array({stage})}, {"layer", "characters_back"}, {"transform", {{"position", {960, 620}}}}});
        Diagnostics diagnostics;
        const auto valid = check(project, timeline, kRoot / "examples/character_demo", diagnostics);
        REQUIRE(valid);
        check_picture(*compile_project(*valid, library()), *valid, diagnostics);
        int count = 0;
        for (const Diagnostic& each : diagnostics.warnings()) count += each.code == "W_CHARACTER_COVERS_CONTENT";
        return count;
    };
    CHECK(warned("left_default") == 0);
    CHECK(warned("center_front") == 1);
}

// ---- Effects on the whole picture, and vertical videos ----

namespace {

// Pixel at x, y of a frame that is 960 pixels wide.
std::uint32_t pixel(const BLImage& image, int x, int y) {
    BLImageData data;
    image.get_data(&data);
    return reinterpret_cast<const std::uint32_t*>(static_cast<const std::byte*>(data.pixel_data) + y * data.stride)[x] & 0xFFFFFFu;
}
bool is_grey(std::uint32_t rgb) { return (rgb >> 16) == (rgb & 0xFFu) && ((rgb >> 8) & 0xFFu) == (rgb & 0xFFu); }

// Two coloured squares and the sprite of the studio frame, with one effect from 0 to 4 s.
BLImage with_effect(const char* effect, const Json& params, std::int64_t frame, const char* target = nullptr) {
    Documents documents = board("diagram.box", {{"label", "A"}}, Json::array());
    const auto square = [](const char* id, const char* color, int x) {
        return Json{{"id", id}, {"type", "shape"}, {"shape", "rect"}, {"size", {200, 200}}, {"fill", color}, {"stages", Json::array({"studio"})}, {"layer", "characters_back"}, {"transform", {{"position", {x, 300}}}}};
    };
    documents.project["objects"] = Json::array({square("yellow", "#EDB93A", 400), square("red", "#D0453F", 1500)});
    Json clip = {{"id", "e"}, {"type", "effect"}, {"effect", effect}, {"start_ms", 0}, {"duration_ms", 4000}, {"params", params}};
    if (target) clip["target"] = target;
    documents.timeline["clips"] = Json::array({clip});
    return renderer_for(documents.project, documents.timeline).render(frame, 960, 540);
}

}  // namespace

TEST_CASE("a grey world keeps the chosen hues") {
    const std::vector<Color> keep = {parse_color("#EDB93A")};
    CHECK(grey(parse_color("#EDB93A"), keep, 12.0, 1.0) == parse_color("#EDB93A"));
    CHECK(grey(parse_color("#776020"), keep, 12.0, 1.0) == parse_color("#776020"));  // Darker, but as yellow.
    CHECK(is_grey(grey(parse_color("#D0453F"), keep, 12.0, 1.0).argb & 0xFFFFFFu));
    CHECK(grey(parse_color("#D0453F"), keep, 12.0, 0.0) == parse_color("#D0453F"));
    CHECK((grey(parse_color("#D0453F80"), {}, 0.0, 1.0).argb >> 24) == (parse_color("#D0453F80").argb >> 24));

    const Json only_yellow = {{"keep", Json::array({"#EDB93A"})}};
    const BLImage middle = with_effect("grey_world", only_yellow, 60);
    CHECK(pixel(middle, 200, 150) == 0xEDB93Au);
    CHECK(is_grey(pixel(middle, 750, 150)));
    CHECK(pixel(with_effect("grey_world", only_yellow, 150), 750, 150) == 0xD0453Fu);  // It is over.
    const BLImage target = with_effect("grey_world", Json::object(), 60, "red");
    CHECK(pixel(target, 750, 150) == 0xD0453Fu);
    CHECK(is_grey(pixel(target, 200, 150)));
}

TEST_CASE("a magnifier shows its target larger, also elsewhere") {
    const BLImage plain = with_effect("vignette", {{"strength", 0}}, 60);
    REQUIRE(pixel(plain, 480, 400) != 0xEDB93Au);
    const BLImage glass = with_effect("magnifier", {{"position", {960, 800}}, {"radius", 150}, {"zoom", 3}}, 60, "yellow");
    CHECK(pixel(glass, 480, 400) == 0xEDB93Au);
    CHECK(pixel(glass, 480 + 65, 400) == 0xEDB93Au);  // The square is 300 pixels wide in there and fills it.
    CHECK(pixel(glass, 480 + 90, 400) == pixel(plain, 480 + 90, 400));
}

TEST_CASE("speed lines leave the middle free") {
    const BLImage plain = with_effect("vignette", {{"strength", 0}}, 60);
    const BLImage lines = with_effect("speed_lines", {{"radius", 500}}, 60);
    CHECK(frame_hash(plain) != frame_hash(lines));
    for (int x = 280; x < 680; x += 7) CHECK(pixel(lines, x, 270) == pixel(plain, x, 270));
}

TEST_CASE("a clock only runs forward") {
    const auto hour_at = [](const char* from, const char* to, std::int64_t ms) {
        return picture(renderer_for(board("ui.clock", {{"time", from}, {"style", "digital"}}, Json::array({action("a", "run_to", 0, {{"time", to}})})).project,
                                    board("ui.clock", {{"time", from}, {"style", "digital"}}, Json::array({action("a", "run_to", 0, {{"time", to}})})).timeline), ms);
    };
    CHECK(hour_at("09:00", "17:30", 900) == hour_at("08:00", "17:30", 900));
    CHECK(hour_at("23:00", "01:00", 900) == hour_at("00:30", "01:00", 900));
    CHECK(codes("ui.clock", {{"time", "25:00"}}, Json::array()) == kParams);
    CHECK(codes("ui.meter", {{"label", "Memory"}, {"value", 120}}, Json::array()) == kParams);
}

TEST_CASE("a vertical project uses the vertical layout of the same places") {
    Documents documents = board("diagram.box", {{"label", "A"}}, Json::array());
    documents.project["canvas"]["width"] = 1080;
    documents.project["canvas"]["height"] = 1920;
    documents.project["objects"][0]["transform"] = {{"mark", "center"}};
    const auto project = compiled(documents);
    const Stage& stage = project->stages[0];
    CHECK(stage.bounds.height > stage.bounds.width);
    CHECK(stage.point_of(stage.find("it").value(), "", 0) == Vec2{540, 960});
    CHECK(camera(*project, 0).zoom == 1.0);

    documents.project["canvas"]["height"] = 1080;
    Diagnostics diagnostics;
    CHECK(codes(documents, diagnostics) == std::set<std::string>{"E_VALUE_RANGE"});
}

TEST_CASE("both layouts of a place use the same names") {
    for (const auto& [id, wide] : library().environments()) {
        INFO(id);
        REQUIRE(library().environments(true).contains(id));
        const Json& tall = library().environments(true).at(id);
        for (const auto& [list, key] : {std::pair{"layers", "id"}, std::pair{"marks", "id"}, std::pair{"objects", "id"}, std::pair{"framings", "preset"}}) {
            std::set<std::string> a;
            std::set<std::string> b;
            for (const Json& each : wide[list]) a.insert(each[key].get<std::string>());
            for (const Json& each : tall[list]) b.insert(each[key].get<std::string>());
            CHECK(a == b);
        }
    }
}

TEST_CASE("a grey world takes the colour out of images too") {
    const fs::path folder = kRoot / "examples/sprite_movement";
    const Json project = read_json(folder / "project.json");
    Json timeline = read_json(folder / "timeline/timeline.json");
    const auto colours = [&] {
        const BLImage image = renderer_for(project, timeline, folder).render(68, 960, 540);
        int out = 0;
        for (int y = 0; y < 540; ++y)
            for (int x = 0; x < 960; ++x) out += !is_grey(pixel(image, x, y));
        return out;
    };
    CHECK(colours() > 10000);
    Json clips = Json::array();
    for (const Json& clip : timeline["clips"])
        if (clip["type"] != "effect") clips.push_back(clip);
    clips.push_back({{"id", "grey"}, {"type", "effect"}, {"effect", "grey_world"}, {"start_ms", 0}, {"duration_ms", 5000}});
    timeline["clips"] = clips;
    CHECK(colours() == 0);
}

TEST_CASE("a project can set its own colours, and only those of the theme") {
    Documents given = board("diagram.box", {{"label", "Hi"}}, Json::array());
    const std::string plain = picture(renderer_for(given.project, given.timeline), 0);
    given.project["colors"] = {{"background", "#401020"}};
    CHECK(picture(renderer_for(given.project, given.timeline), 0) != plain);
    CHECK(compiled(given)->stages[0].look->background == Color{0xFF401020u});
    CHECK(compiled(given)->stages[0].look->accent == library().look()->accent);
    given.project["colors"] = {{"sofa", "#401020"}};
    Diagnostics diagnostics;
    CHECK(codes(given, diagnostics) != kNone);
}

TEST_CASE("backgrounds move, and are no content that could be too near the edge") {
    for (const char* pattern : {"waves", "lines", "rays", "dots", "grid", "code"}) {
        INFO(pattern);
        Documents given = board("backdrop.pattern", {{"pattern", pattern}}, Json::array());
        given.project["objects"][0]["layer"] = "background";
        given.project["objects"][0]["z"] = 1;
        const Renderer renderer = renderer_for(given.project, given.timeline);
        CHECK(picture(renderer, 1000) != picture(renderer, 1100));
        CHECK(picture(renderer, 1000) == picture(renderer, 1000));
        Diagnostics diagnostics;
        const auto valid = check(given.project, given.timeline, kRoot / "examples/studio_frame", diagnostics);
        REQUIRE(valid);
        check_picture(*compile_project(*valid, library()), *valid, diagnostics);
        CHECK(diagnostics.warnings().empty());
    }
}

TEST_CASE("a wobble lasts as long as its clip") {
    const auto project = compiled(board("diagram.box", {{"label", "Hi"}}, Json::array({action("w", "wobble", 1000, {{"amplitude", 40}, {"frequency", 2.0}, {"tilt", 2.0}}, "camera", 6000)})));
    double early = 0.0;
    double late = 0.0;
    for (int ms = 0; ms < 2000; ms += 50) {
        early = std::max(early, std::fabs(camera(*project, 1200 + ms).center.x - 960.0));
        late = std::max(late, std::fabs(camera(*project, 4900 + ms).center.x - 960.0));
    }
    CHECK(early > 8.0);
    CHECK(late > 8.0);
    CHECK(camera(*project, 7000).center == Vec2{960, 540});
    CHECK(camera(*project, 7000).rotation == 0.0);
}

TEST_CASE("each kind of chart is drawn, and refuses what it cannot show") {
    const auto chart = [](const std::string& kind, Json values) {
        Json names = Json::array();
        for (std::size_t i = 0; i < values.size(); ++i) names.push_back("n" + std::to_string(i));
        return Json{{"kind", kind}, {"series", Json::array({{{"name", "a"}, {"values", std::move(values)}}})}, {"axes", {{"categories", names}}}};
    };
    const Json draw = Json::array({action("d", "draw", 0, Json::object(), "it", 2000)});
    std::set<std::string> pictures;
    for (const char* kind : {"line", "bar", "race", "pie", "icons"}) {
        INFO(kind);
        const Documents given = board("diagram.chart", chart(kind, {3, 7, 5}), draw);
        const Renderer renderer = renderer_for(given.project, given.timeline);
        for (const int ms : {500, 1500, 3000}) pictures.insert(picture(renderer, ms));
        CHECK(box_at(*compiled(given), "point_1_3", 3000).has_value());
    }
    CHECK(pictures.size() == 15);
    for (const char* kind : {"race", "pie", "icons"}) {
        INFO(kind);
        CHECK(codes("diagram.chart", chart(kind, {3, -1}), draw) == kParams);
        CHECK(codes("diagram.chart", chart(kind, {0, 0}), draw) == kParams);
        CHECK(codes("diagram.chart", chart(kind, {1, 2, 3, 4, 5, 6, 7, 8, 9}), draw) == kParams);
    }
    CHECK(codes("diagram.chart", chart("bar", {3, -1}), draw) == kNone);
}
