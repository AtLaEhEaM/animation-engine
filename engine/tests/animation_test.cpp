#include <catch2/catch_test_macros.hpp>
#include <cmath>

#include "core/hash.h"
#include "render/text_layout.h"
#include "support.h"

using namespace ae;
using namespace ae::test;

namespace {

bool near(double a, double b, double tolerance = 1.0e-9) { return std::fabs(a - b) <= tolerance; }

Json tween(const char* id, const char* target, const char* property, int start, int duration, Json to) {
    return {{"id", id}, {"type", "tween"}, {"target", target}, {"property", property}, {"start_ms", start}, {"duration_ms", duration}, {"to", std::move(to)}, {"easing", "linear"}};
}

// The moving example with other clips. Its "ball" starts at 260, 420 and its duration is 5000 ms.
std::optional<ValidProject> with_clips(Json clips, Diagnostics& diagnostics) {
    const fs::path folder = kRoot / "examples/sprite_movement";
    static const Json project = read_json(folder / "project.json");
    static const Json timeline = read_json(folder / "timeline/timeline.json");
    Json edited = timeline;
    edited["clips"] = std::move(clips);
    return check(project, edited, folder, diagnostics);
}

NodeState state_of(const std::string& object, std::int64_t ms, Json clips) {
    Diagnostics diagnostics;
    const auto valid = with_clips(std::move(clips), diagnostics);
    if (!valid) throw std::runtime_error(diagnostics.errors().front().code + ": " + diagnostics.errors().front().message);
    const auto compiled = compile_project(*valid, library());
    for (const Node& node : compiled->stages[0].nodes)
        if (node.id == object) return node.at(ticks_from_ms(ms));
    throw std::runtime_error("no such object");
}

std::set<std::string> codes_for(Json clips) {
    Diagnostics diagnostics;
    with_clips(std::move(clips), diagnostics);
    return error_codes(diagnostics);
}

}  // namespace

TEST_CASE("every easing starts at 0, ends at 1 and has the documented middle") {
    using enum Easing::Kind;
    for (const auto kind : {linear, ease_in, ease_out, ease_in_out, smooth_step, step, cubic_bezier}) {
        const Easing easing{kind, 0.42, 0.0, 0.58, 1.0};
        CHECK(ease(easing, 0.0) == 0.0);
        CHECK(ease(easing, -1.0) == 0.0);
        CHECK(ease(easing, 1.0) == 1.0);
        CHECK(ease(easing, 2.0) == 1.0);
    }
    CHECK(near(ease({ease_in}, 0.5), 0.125));
    CHECK(near(ease({ease_out}, 0.5), 0.875));
    CHECK(near(ease({ease_in_out}, 0.25), 0.0625));
    CHECK(near(ease({ease_in_out}, 0.75), 0.9375));
    CHECK(near(ease({smooth_step}, 0.25), 0.15625));
    CHECK(ease({step}, 0.999) == 0.0);
}

TEST_CASE("cubic bezier agrees with CSS, also for awkward handles") {
    using enum Easing::Kind;
    CHECK(near(ease({cubic_bezier, 0.25, 0.1, 0.25, 1.0}, 0.5), 0.8024033877399112, 1.0e-6));  // CSS "ease".
    CHECK(near(ease({cubic_bezier, 0.42, 0.0, 0.58, 1.0}, 0.5), 0.5, 1.0e-6));
    CHECK(ease({cubic_bezier, 0.34, 1.56, 0.64, 1.0}, 0.7) > 1.0);  // Overshoots.
    // Flat at the ends or in the middle, where Newton's method alone fails.
    for (const Easing& easing : {Easing{cubic_bezier, 1.0, 0.0, 0.0, 1.0}, Easing{cubic_bezier, 0.0, 0.0, 0.0, 1.0}, Easing{cubic_bezier, 1.0, 0.0, 1.0, 1.0}}) {
        double previous = 0.0;
        for (int i = 1; i <= 1000; ++i) {
            const double value = ease(easing, i / 1000.0);
            CHECK(value >= previous - 1.0e-6);
            previous = value;
        }
    }
}

TEST_CASE("values mix by their kind") {
    CHECK(std::get<double>(mix(Mix::linear, 10.0, 20.0, 0.25)) == 12.5);
    CHECK(std::get<double>(mix(Mix::shortest_angle, 350.0, 10.0, 0.5)) == 360.0);
    CHECK(std::get<double>(mix(Mix::shortest_angle, 10.0, 350.0, 0.5)) == 0.0);
    CHECK(std::get<double>(mix(Mix::linear, 0.0, 720.0, 0.5)) == 360.0);
    CHECK(std::get<Vec2>(mix(Mix::linear, Vec2{0, 10}, Vec2{10, 0}, 0.5)) == Vec2{5, 5});
    CHECK(std::get<std::string>(mix(Mix::discrete, std::string("a"), std::string("b"), 0.0)) == "b");

    const Color red = parse_color("#FF0000");
    const Color blue = parse_color("#0000FF");
    CHECK(std::get<Color>(mix(Mix::oklab, red, blue, 0.0)) == red);
    CHECK(std::get<Color>(mix(Mix::oklab, red, blue, 1.0)) == blue);
    CHECK(std::get<Color>(mix(Mix::oklab, red, blue, 0.5)).argb == 0xFF8C53A2u);  // The published OKLab midpoint.
    for (const char* name : {"#000000", "#FFFFFF", "#8A4FD0", "#12345678"}) {     // There and back without loss.
        const Color color = parse_color(name);
        CHECK(std::get<Color>(mix(Mix::oklab, color, color, 0.5)) == color);
    }
    // Fading in from nothing keeps the hue.
    CHECK((std::get<Color>(mix(Mix::oklab, Color{0x00000000u}, red, 0.5)).argb & 0xFFFFFFu) == 0xFF0000u);
}

TEST_CASE("a tween holds its end, and one without from continues where the property is") {
    const Json clips = {tween("a", "ball", "position.x", 1000, 1000, 460), tween("b", "ball", "position.x", 3000, 1000, 60)};
    const auto x = [&](std::int64_t ms) { return state_of("ball", ms, clips).transform.position.x; };
    CHECK(x(0) == 260);
    CHECK(x(1000) == 260);
    CHECK(near(x(1500), 360));
    CHECK(x(2000) == 460);
    CHECK(x(2999) == 460);
    CHECK(near(x(3500), 260));
    CHECK(x(4999) == 60);
    CHECK(state_of("ball", 1500, clips).transform.position.y == 420);
}

TEST_CASE("position and its axes share one state") {
    const Json clips = {tween("a", "ball", "position", 0, 1000, {500, 600}), tween("b", "ball", "position.y", 1000, 1000, 100), tween("c", "ball", "position", 2000, 1000, {0, 0})};
    CHECK(state_of("ball", 1500, clips).transform.position == Vec2{500, 350});
    CHECK(state_of("ball", 2500, clips).transform.position == Vec2{250, 50});
}

TEST_CASE("at a shared instant the later clip wins, whatever the order in the file") {
    Json set = {{"id", "s"}, {"type", "set"}, {"target", "ball"}, {"property", "rotation"}, {"start_ms", 1000}, {"value", 90}};
    const Json first = tween("a", "ball", "rotation", 0, 1000, 45);
    const Json second = tween("b", "ball", "rotation", 1000, 1000, 100);
    for (const Json& clips : {Json{first, set, second}, Json{second, set, first}}) {
        CHECK(near(state_of("ball", 999, clips).transform.rotation, 44.955));
        CHECK(state_of("ball", 1000, clips).transform.rotation == 90);
        CHECK(near(state_of("ball", 1500, clips).transform.rotation, 95));
    }
}

TEST_CASE("keyframes ease each segment, and values that cannot mix wait for their key") {
    const Json clips = {{{"id", "k"}, {"type", "keyframes"}, {"target", "ball"}, {"property", "opacity"}, {"start_ms", 100},
                         {"keys", {{{"offset_ms", 0}, {"value", 0}, {"easing", "ease_in"}}, {{"offset_ms", 1000}, {"value", 1}}, {{"offset_ms", 2000}, {"value", 0.5}}}}},
                        {{"id", "t"}, {"type", "keyframes"}, {"target", "counter"}, {"property", "text"}, {"start_ms", 0},
                         {"keys", {{{"offset_ms", 500}, {"value", "a"}}, {{"offset_ms", 1000}, {"value", "b"}}}}}};
    CHECK(state_of("ball", 99, clips).transform.opacity == 1);
    CHECK(near(state_of("ball", 600, clips).transform.opacity, 0.125));
    CHECK(near(state_of("ball", 1600, clips).transform.opacity, 0.75));
    CHECK_FALSE(state_of("counter", 499, clips).changed);
    CHECK(std::get<TextData>(*state_of("counter", 999, clips).changed).text == "a");
    CHECK(std::get<TextData>(*state_of("counter", 1000, clips).changed).text == "b");
}

TEST_CASE("an overshooting easing stays inside the property's limits") {
    Json clip = tween("a", "ball", "opacity", 0, 1000, 1);
    clip["from"] = 0;
    clip["easing"] = {{"cubic_bezier", {0.3, 3.0, 0.6, 3.0}}};
    CHECK(state_of("ball", 500, Json::array({clip})).transform.opacity == 1.0);
    clip["property"] = "scale";
    clip["from"] = {0, 0};
    clip["to"] = {1, 1};
    CHECK(state_of("ball", 500, Json::array({clip})).transform.scale.x > 1.0);
}

TEST_CASE("a preset becomes scaled, named parts that count for overlaps") {
    Json preset = {{"id", "p"}, {"type", "preset"}, {"target", "ball"}, {"preset", "pop_in"}, {"start_ms", 1000}, {"time_scale", 2}, {"on_complete", "popped"}};
    Diagnostics diagnostics;
    const auto valid = with_clips(Json::array({preset}), diagnostics);
    REQUIRE(valid);
    REQUIRE(valid->clips.size() == 2);
    CHECK(valid->clips[0].id == "p/0");
    CHECK(valid->clips[0].end_ms == 1400);
    CHECK(valid->clips[1].end_ms == 2200);
    REQUIRE(valid->events.size() == 1);
    CHECK(valid->events[0].name == "popped");
    CHECK(valid->events[0].time_ms == 2200);
    CHECK(near(state_of("ball", 1200, Json::array({preset})).transform.opacity, 0.5));

    CHECK(codes_for({preset, tween("t", "ball", "opacity", 1300, 100, 0)}) == std::set<std::string>{"E_CLIP_OVERLAP"});
    CHECK(codes_for({preset, tween("t", "ball", "opacity", 1400, 100, 0)}).empty());
}

TEST_CASE("clips on things an object does not have are refused") {
    CHECK(codes_for(Json::array({tween("t", "ball", "corner_radius", 0, 100, 5)})) == std::set<std::string>{"E_PROPERTY_UNKNOWN"});
    CHECK(codes_for(Json::array({tween("t", "curve", "points", 0, 100, {{0, 0}, {1, 1}})})) == std::set<std::string>{"E_PROPERTY_UNKNOWN"});
    CHECK(codes_for(Json::array({tween("t", "wave", "points", 0, 100, {{0, 0}, {1, 1}})})) == std::set<std::string>{"E_VALUE_TYPE"});
    CHECK(codes_for(Json::array({tween("t", "light", "frame", 0, 100, 4)})) == std::set<std::string>{"E_VALUE_RANGE"});
    CHECK(codes_for(Json::array({tween("t", "ball", "size", 0, 100, {-1, 5})})) == std::set<std::string>{"E_VALUE_RANGE"});
}

TEST_CASE("text that only a clip shows is checked against the font") {
    Diagnostics diagnostics;
    const Json clip = {{"id", "s"}, {"type", "set"}, {"target", "title"}, {"property", "text"}, {"start_ms", 0}, {"value", "\u4f60"}};
    const auto valid = with_clips(Json::array({clip}), diagnostics);
    REQUIRE(valid);
    CHECK_FALSE(Resources::load(*compile_project(*valid, library()), *valid, diagnostics));
    CHECK(error_codes(diagnostics) == std::set<std::string>{"E_GLYPH_MISSING"});
    CHECK(diagnostics.errors().front().clip_id == "s");
}

TEST_CASE("clips that need a later phase are listed, not hidden") {
    for (const char* name : {"pointer_demo", "sprite_movement", "character_demo", "visuals_demo", "vertical_demo"}) {
        Diagnostics diagnostics;
        const auto valid = validate_project(kRoot / "examples" / name, library(), diagnostics);
        REQUIRE(valid);
        const auto compiled = compile_project(*valid, library());
        INFO(name);
        CHECK(compiled->clips_not_drawn.empty());
        CHECK(compiled->placeholders.empty());
    }

    // A component that comes later is a labelled box, and what it should do is listed.
    const fs::path folder = kRoot / "examples/pointer_demo";
    Json project = read_json(folder / "project.json");
    Json timeline = read_json(folder / "timeline/timeline.json");
    project["objects"].push_back({{"id", "layers"}, {"type", "component"}, {"component", "ai.tokens"}, {"stages", Json::array({"concept"})}, {"layer", "characters_back"}, {"transform", {{"position", {960, 540}}}}, {"props", Json::object()}});
    Diagnostics diagnostics;
    const auto valid = check(project, timeline, folder, diagnostics);
    for (const Diagnostic& error : diagnostics.errors()) UNSCOPED_INFO(error.to_json().dump());
    REQUIRE(valid);
    CHECK(compile_project(*valid, library())->placeholders == std::vector<std::string>{"layers"});
}

TEST_CASE("effects check their target and parameters") {
    const auto effect = [](const char* name, Json more) {
        Json clip = {{"id", "e"}, {"type", "effect"}, {"effect", name}, {"start_ms", 0}, {"duration_ms", 1000}};
        clip.update(more);
        return codes_for(Json::array({clip}));
    };
    const std::set<std::string> bad = {"E_PARAMS"};
    CHECK(effect("vignette", Json::object()).empty());
    CHECK(effect("spotlight", Json::object()) == bad);
    CHECK(effect("spotlight", {{"target", "camera"}}) == bad);
    CHECK(effect("spotlight", {{"target", "ball"}, {"params", {{"radius", 100}}}}).empty());
    CHECK(effect("spotlight", {{"target", "ball"}, {"params", {{"radios", 100}}}}) == bad);
    CHECK(effect("spotlight", {{"target", "ball"}, {"params", {{"strength", 2}}}}) == bad);
    CHECK(effect("grey_world", {{"params", {{"keep", {"#EDB93A", "#FF0000"}}, {"tolerance", 20}}}}).empty());
    CHECK(effect("grey_world", {{"params", {{"keep", "#EDB93A"}}}}) == bad);
    CHECK(effect("grey_world", {{"params", {{"keep", {"yellow"}}}}}) == bad);
    CHECK(effect("speed_lines", Json::object()).empty());
    CHECK(effect("speed_lines", {{"target", "ball"}, {"params", {{"count", 2}}}}) == bad);
    CHECK(effect("magnifier", {{"target", "ball"}, {"params", {{"zoom", 3}, {"position", {200, 300}}}}}).empty());
    CHECK(effect("magnifier", Json::object()) == bad);
    CHECK(effect("sparkle", Json::object()) == std::set<std::string>{"E_REF_UNKNOWN"});
}

TEST_CASE("noise depends on every input and nothing else") {
    const double value = noise(1, "a", "s", 0);
    CHECK(noise(1, "a", "s", 0) == value);
    for (const double other : {noise(2, "a", "s", 0), noise(1, "b", "s", 0), noise(1, "a", "t", 0), noise(1, "a", "s", 1)}) CHECK(other != value);
    double total = 0.0;
    for (std::uint64_t i = 0; i < 10000; ++i) {
        const double each = noise(421337, "octopus", "blink", i);
        CHECK((each >= 0.0 && each < 1.0));
        total += each;
    }
    CHECK(near(total / 10000.0, 0.5, 0.02));
}

TEST_CASE("reveal counts characters, not bytes, across lines") {
    TextLayout layout;
    layout.lines = {{"\u00e9a", 0.0}, {"bc", 0.0}};
    CHECK(shown_characters(layout, 0.0) == 0);
    CHECK(shown_characters(layout, 0.75) == 3);
    CHECK(shown_characters(layout, 1.0) == 4);
    std::size_t left = 1;
    CHECK(bytes_of_characters(layout.lines[0].text, left) == 2);
    CHECK(left == 0);
    CHECK(bytes_of_characters(layout.lines[1].text, left) == 0);
}
