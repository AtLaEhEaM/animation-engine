// Characters: rigs, channels, actions, faces, speech, tentacles and what hangs on them.
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstring>
#include <functional>

#include "core/math.h"
#include "rig/ink.h"
#include "rig/pose.h"
#include "support.h"

using namespace ae;
using namespace ae::test;

namespace {

const fs::path kDemo = kRoot / "examples/character_demo";

bool near(double a, double b, double tolerance = 1.0e-9) { return std::fabs(a - b) <= tolerance; }
double distance(Vec2 a, Vec2 b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }

Json action(const char* id, const char* target, const char* name, int start, int duration, Json params = Json::object()) {
    return {{"id", id}, {"type", "action"}, {"target", target}, {"action", name}, {"start_ms", start}, {"duration_ms", duration}, {"params", std::move(params)}};
}

struct Scene {
    std::optional<ValidProject> valid;
    std::shared_ptr<const CompiledProject> compiled;
    Diagnostics diagnostics;

    const Stage& stage() const { return compiled->stages[0]; }
    std::size_t index(const std::string& id) const {
        for (std::size_t i = 0; i < stage().nodes.size(); ++i)
            if (stage().nodes[i].id == id) return i;
        throw std::runtime_error("no such object");
    }
    CharacterPose pose(const std::string& id, Ticks time) const {
        const Node& node = stage().nodes[index(id)];
        const NodeState state = node.at(time);
        return pose_character(stage(), index(id), std::get<CharacterData>(state.changed ? *state.changed : node.content), time);
    }
    CharacterPose pose_ms(const std::string& id, std::int64_t ms) const { return pose(id, ticks_from_ms(ms)); }
    // An anchor or part on the stage, as posed.
    Vec2 at(const std::string& id, const std::string& place, Ticks time) const {
        const std::size_t i = index(id);
        const Affine where = stage().world_of(i, time) * pose(id, time).place(*std::get<CharacterData>(stage().nodes[i].content).rig, place);
        return {where.tx, where.ty};
    }
    Vec2 at_ms(const std::string& id, const std::string& place, std::int64_t ms) const { return at(id, place, ticks_from_ms(ms)); }
};

// The demo scene with other clips, and optionally other settings of its objects.
Scene scene(Json clips, const std::function<void(Json&)>& edit = [](Json&) {}) {
    Json project = read_json(kDemo / "project.json");
    Json timeline = read_json(kDemo / "timeline/timeline.json");
    timeline["clips"] = std::move(clips);
    edit(project);
    Scene out;
    out.valid = check(project, timeline, kDemo, out.diagnostics);
    if (out.valid) out.compiled = compile_project(*out.valid, library());
    return out;
}
Scene demo() { return scene(read_json(kDemo / "timeline/timeline.json")["clips"]); }

std::set<std::string> codes(Json clips) { return error_codes(scene(std::move(clips)).diagnostics); }

// Parameters that make an action valid in the demo scene.
Json params_for(const catalog::Action& action, const std::string& character) {
    Json out = Json::object();
    for (const catalog::Param& param : action.params) {
        const std::string& name = param.property.path;
        if (name == "mark") out["mark"] = character == "octopus" ? "right_near_monitor" : "left_near_monitor";
        else if (name == "line") out["line"] = character == "octopus" ? "line_02" : "line_01";
        else if (name == "at") out["at"] = "main_monitor";
        else if (param.required) out[name] = param.property.choices.front();
    }
    return out;
}

}  // namespace

TEST_CASE("atan2 is right in every direction") {
    for (int i = -180; i <= 180; ++i) {
        const double angle = i * 3.14159265358979323846 / 180.0;
        for (const double size : {1.0e-6, 1.0, 1.0e6}) {
            const double y = size * std::sin(angle);
            const double x = size * std::cos(angle);
            CHECK(near(math::atan2(y, x), std::atan2(y, x), 1.0e-15 * 4.0));
        }
    }
    CHECK(math::atan2(0.0, 0.0) == 0.0);
    CHECK(math::atan2(1.0, 0.0) == math::kPi / 2.0);
    CHECK(math::atan2(0.0, -1.0) == math::kPi);
}

TEST_CASE("two bones reach any point they can, bending the chosen way") {
    const auto end = [](const TwoBones& bones, double a, double b) {
        const Affine tip = place({}, bones.upper) * place({0.0, a}, bones.lower) * place({0.0, b}, 0.0);
        return Vec2{tip.tx, tip.ty};
    };
    for (int angle = 0; angle < 360; angle += 15)
        for (const double size : {30.0, 90.0, 180.0}) {
            const math::SinCos way = math::sincos_degrees(angle);
            const Vec2 target{way.cos * size, way.sin * size};
            CHECK(distance(end(reach(100.0, 90.0, 1.0, target), 100.0, 90.0), target) < 1.0e-9);
            CHECK(distance(end(reach(100.0, 90.0, -1.0, target), 100.0, 90.0), target) < 1.0e-9);
        }
    CHECK(reach(100.0, 90.0, 1.0, {0.0, 120.0}).upper > 0.0);
    CHECK(reach(100.0, 90.0, -1.0, {0.0, 120.0}).upper < 0.0);
    // Too far or too near: the arm points the right way and nothing breaks.
    const Vec2 far = end(reach(100.0, 90.0, 1.0, {1.0e6, 0.0}), 100.0, 90.0);
    CHECK((far.x > 189.0 && std::fabs(far.y) < 1.0e-6));
    CHECK(std::isfinite(reach(100.0, 90.0, 1.0, {0.0, 0.0}).lower));
}

TEST_CASE("a smooth curve goes through its points") {
    const std::vector<Vec2> points = {{0, 0}, {30, 10}, {35, 60}, {80, 70}, {80, 75}, {160, 20}};
    const std::vector<Vec2> curve = smooth_curve(points, 26);  // Five samples to a span.
    REQUIRE(curve.size() == 26);
    for (std::size_t i = 0; i < points.size(); ++i) CHECK(distance(curve[i * 5], points[i]) < 1.0e-9);
    for (const Vec2& point : smooth_curve(std::vector<Vec2>(6, Vec2{5, 5}), 24)) CHECK(distance(point, {5, 5}) < 1.0e-9);
}

TEST_CASE("the rigs hold everything the engine offers") {
    REQUIRE(library().rigs().size() == catalog::characters().size());
    CHECK(library().rigs().at("octopus")->tentacles.size() == 8);
    for (const catalog::Character& character : catalog::characters()) {
        const Rig& rig = *library().rigs().at(character.id);
        CHECK(rig.expressions.size() == character.expressions.size());
        const Json file = read_json(kRoot / "templates/characters" / (character.id + ".json"));
        CHECK(file["actions"].size() == character.actions.size());
        for (const catalog::Action& each : character.actions)
            for (const auto* list : {&each.channels, &each.spare_channels})
                for (const std::string& channel : *list) CHECK((channel == "arm" || channel == "tentacle" || file["channels"].contains(channel)));
    }
}

TEST_CASE("a broken rig is refused with a reason") {
    const Json original = read_json(kRoot / "templates/characters/octopus.json");
    const auto codes_after = [&](const char* pointer, Json value) {
        Json rig = original;
        rig[Json::json_pointer(pointer)] = std::move(value);
        Diagnostics diagnostics;
        const JsonDoc doc = JsonDoc::from_value(rig, "octopus.json");
        if (library().schemas().validate(doc, "rig", diagnostics)) CHECK_FALSE(read_rig(doc, diagnostics));
        return error_codes(diagnostics);
    };
    CHECK(codes_after("/parts/1/parent", "bodyy") == std::set<std::string>{"E_REF_UNKNOWN"});
    CHECK(codes_after("/parts/0/parent", "body") == std::set<std::string>{"E_REF_UNKNOWN"});
    CHECK(codes_after("/tentacles/1/id", "tentacle_1") == std::set<std::string>{"E_ID_DUPLICATE"});
    CHECK(codes_after("/tentacles/1/rest_points", {{0, 0}, {1, 1}}) == std::set<std::string>{"E_VALUE_RANGE"});
    CHECK(codes_after("/expressions/0/eye_shape", "square") == std::set<std::string>{"E_REF_UNKNOWN"});
    CHECK(codes_after("/parts/0/placeholder/path", "M 0") == std::set<std::string>{"E_VALUE_TYPE"});
    CHECK(codes_after("/anchors/0/id", "heads") == std::set<std::string>{"E_REF_UNKNOWN"});
    CHECK(codes_after("/parts/1/continues", true) == std::set<std::string>{"E_VALUE_RANGE"});  // Only from a capsule or a rect.
}

TEST_CASE("every action moves its character, and gives the channels back") {
    for (const catalog::Character& character : catalog::characters()) {
        const std::string& id = character.id;
        const auto still = scene(Json::array(), [](Json& project) { project["objects"][0]["transform"]["mark"] = "left_default"; });
        const auto shapes = [&](const Scene& from, std::int64_t ms) {
            const Node& node = from.stage().nodes[from.index(id)];
            const NodeState state = node.at(ticks_from_ms(ms));
            const auto& data = std::get<CharacterData>(state.changed ? *state.changed : node.content);
            Affine world = place(state.transform);
            std::vector<double> out;
            for (const PlacedShape& each : draw_character(data, from.pose_ms(id, ms))) {
                const Affine a = world * each.at;
                out.insert(out.end(), {a.a, a.b, a.c, a.d, a.tx, a.ty, static_cast<double>(each.shape.fill.value_or(Color{0}).argb)});
                for (const Vec2& point : each.shape.points) out.insert(out.end(), {point.x, point.y});
            }
            return out;
        };
        for (const catalog::Action& each : character.actions) {
            INFO(id << " " << each.id);
            const auto moved = scene(Json::array({action("a", id.c_str(), each.id.c_str(), 1500, 1800, params_for(each, id))}),
                                     [](Json& project) { project["objects"][0]["transform"]["mark"] = "left_default"; });
            for (const Diagnostic& error : moved.diagnostics.errors()) UNSCOPED_INFO(error.to_json().dump());
            REQUIRE(moved.valid);
            CHECK(moved.compiled->clips_not_drawn.empty());
            CHECK(shapes(moved, 1499) == shapes(still, 1499));
            const bool lasting = each.id.ends_with("_to") || each.id == "sit" || each.id == "lean" || each.id == "express" || each.id == "set_mood";
            // "neutral" is the first expression and the start, so expressing it changes nothing.
            if (each.id != "idle" && each.id != "express") CHECK((shapes(moved, 2100) != shapes(still, 2100) || shapes(moved, 2300) != shapes(still, 2300)));
            if (!lasting) CHECK(shapes(moved, 4600) == shapes(still, 4600));
        }
    }
}

TEST_CASE("nothing on a character jumps from one moment to the next") {
    const Scene all = demo();
    REQUIRE(all.valid);
    for (const std::string id : {"balthazar", "octopus"}) {
        const Rig& rig = *library().rigs().at(id);
        const std::vector<std::string> places = rig.places();
        std::vector<Vec2> before;
        for (std::int64_t ms = 0; ms < 14000; ms += 4) {
            const Affine world = all.stage().world_of(all.index(id), ticks_from_ms(ms));
            const CharacterPose pose = all.pose_ms(id, ms);
            std::vector<Vec2> now;
            for (const std::string& name : places) now.push_back((world * pose.place(rig, name)).map({}));
            for (std::size_t i = 0; i < before.size(); ++i) {
                if (distance(before[i], now[i]) <= 18.0) continue;
                FAIL_CHECK(id << " " << places[i] << " jumps " << distance(before[i], now[i]) << " units at " << ms << " ms");
            }
            before = std::move(now);
        }
    }
}

TEST_CASE("feet stay where they are put") {
    for (const char* name : {"walk_to", "run_to"}) {
        const Scene walk = scene(Json::array({action("a", "balthazar", name, 0, std::string(name) == "run_to" ? 1400 : 3200, {{"position", {1300, 1010}}})}));
        REQUIRE(walk.valid);
        CHECK(walk.diagnostics.warnings().empty());
        const std::int64_t length = walk.valid->actions[0].end_ms;
        int standing = 0;
        for (std::int64_t ms = length / 5; ms < length * 4 / 5; ms += 5)
            for (const char* foot : {"foot_left", "foot_right"}) {
                const Vec2 a = walk.at_ms("balthazar", foot, ms);
                const Vec2 b = walk.at_ms("balthazar", foot, ms + 5);
                if (a.y < 1009.99 || b.y < 1009.99) continue;  // In the air.
                CHECK(a.y < 1011.0);
                CHECK(std::fabs(b.x - a.x) < 0.6);  // The body covers 4 units or more in this time.
                ++standing;
            }
        CHECK(standing > 50);
        // A step is heard when a foot comes down.
        std::vector<std::int64_t> steps;
        for (const Event& event : walk.valid->events)
            if (event.name == "footstep") steps.push_back(event.time_ms);
        CHECK(steps.size() == static_cast<std::size_t>(walk.valid->actions[0].steps));
        for (std::size_t i = 1; i + 1 < steps.size(); ++i) {
            const double lowest = std::max(walk.at_ms("balthazar", "foot_left", steps[i]).y, walk.at_ms("balthazar", "foot_right", steps[i]).y);
            CHECK(lowest > 1007.0);
        }
    }
}

TEST_CASE("travelling turns a character the way it goes, and it arrives exactly") {
    const Scene there = scene(Json::array({action("a", "balthazar", "run_to", 0, 1500, {{"mark", "left_near_monitor"}}), action("b", "balthazar", "walk_to", 2000, 1500, {{"mark", "left_default"}})}));
    REQUIRE(there.valid);
    CHECK(there.pose_ms("balthazar", 1000).figure.a == 1.0);
    CHECK(there.pose_ms("balthazar", 3000).figure.a == -1.0);
    CHECK(there.pose_ms("balthazar", 6000).figure.a == -1.0);
    const Vec2 end = there.stage().nodes[there.index("balthazar")].at(ticks_from_ms(3500)).transform.position;
    CHECK(end == Vec2{250, 1010});
    CHECK(there.valid->actions[1].from == Vec2{420, 1010});
}

TEST_CASE("the elbow leads when an arm goes up or comes down") {
    for (const std::string side : {"left", "right"}) {
        const Scene waving = scene(Json::array({action("a", "balthazar", "wave", 500, 1500, {{"arm", side}})}));
        REQUIRE(waving.valid);
        const auto stretched = [&](std::int64_t ms) {
            const auto at = [&](const char* part) { return waving.at_ms("balthazar", part + side, ms); };
            const auto apart = [&](const char* a, const char* b) { return std::hypot(at(a).x - at(b).x, at(a).y - at(b).y); };
            return apart("upper_arm_", "hand_") / (apart("upper_arm_", "forearm_") + apart("forearm_", "hand_"));
        };
        CHECK(stretched(400) > 0.97);
        CHECK(stretched(650) < 0.93);
        CHECK(stretched(2150) < 0.95);
    }
}

TEST_CASE("the hands fit what he does") {
    const auto hands = [](const Json& clips, std::int64_t ms) {
        const Scene made = scene(clips);
        REQUIRE(made.valid);
        return made.pose_ms("balthazar", ms);
    };
    const auto one = [&](const char* name, Json params, std::int64_t ms) { return hands(Json::array({action("a", "balthazar", name, 500, 1500, std::move(params))}), ms); };
    const CharacterPose still = hands(Json::array(), 1000);
    CHECK(still.hands[0].grasp == Grasp::relaxed);
    CHECK(still.hands[1].grasp == Grasp::fist);  // Around the mug.
    CHECK(still.far_arm_behind);
    const CharacterPose waving = one("wave", {{"arm", "right"}}, 1500);
    CHECK(waving.hands[1].grasp == Grasp::open);
    CHECK(waving.hands[1].mirrored);
    CHECK_FALSE(one("wave", {{"arm", "left"}}, 1500).hands[0].mirrored);
    CHECK(one("point", {{"at", "main_monitor"}}, 1500).hands[1].grasp == Grasp::point);
    CHECK(one("gesture", {{"hand", "fist"}}, 1500).hands[0].grasp == Grasp::fist);
    CHECK_FALSE(one("check_watch", Json::object(), 1500).far_arm_behind);  // The forearm is in front of his chest.
}

TEST_CASE("pointing lines the hand up with the target") {
    const auto angle_error = [](Vec2 from, Vec2 through, Vec2 target) {
        const double a = std::atan2(through.y - from.y, through.x - from.x) - std::atan2(target.y - from.y, target.x - from.x);
        return std::fabs(std::remainder(a, 2.0 * 3.14159265358979323846)) * 180.0 / 3.14159265358979323846;
    };
    const Json target = {960, 390};
    const Scene both = scene(Json::array({action("a", "balthazar", "point", 500, 2000, {{"at", "main_monitor"}}), action("b", "octopus", "point", 500, 2000, {{"at", target}})}),
                             [](Json& project) { project["objects"][0]["transform"]["mark"] = "left_default"; });
    REQUIRE(both.valid);
    CHECK(angle_error(both.at_ms("balthazar", "upper_arm_right", 1500), both.at_ms("balthazar", "hand_right", 1500), {960, 390}) < 6.0);
    const CharacterPose pose = both.pose_ms("octopus", 1500);
    const Affine world = both.stage().world_of(both.index("octopus"), ticks_from_ms(1500)) * pose.figure;
    CHECK(angle_error(world.map(pose.tentacles[7][3]), world.map(pose.tentacles[7][5]), {960, 390}) < 12.0);
}

TEST_CASE("actions share a character by its channels") {
    const std::set<std::string> conflict = {"E_CHANNEL_CONFLICT"};
    CHECK(codes({action("a", "balthazar", "run_to", 0, 1000, {{"mark", "left_default"}}), action("b", "balthazar", "wave", 200, 600),
                 action("c", "balthazar", "look_at", 200, 600, {{"at", "octopus#face"}}), action("d", "balthazar", "express", 200, 600, {{"expression", "excited"}})})
              .empty());
    CHECK(codes({action("a", "balthazar", "wave", 0, 1000), action("b", "balthazar", "point", 999, 500, {{"at", "main_monitor"}})}) == conflict);
    CHECK(codes({action("a", "balthazar", "wave", 0, 1000), action("b", "balthazar", "point", 1000, 500, {{"at", "main_monitor"}})}).empty());
    CHECK(codes({action("a", "balthazar", "wave", 0, 1000), action("b", "balthazar", "point", 500, 500, {{"at", "main_monitor"}, {"arm", "left"}})}).empty());
    CHECK(codes({action("a", "balthazar", "wave", 0, 1000), action("b", "balthazar", "gesture", 500, 500)}) == conflict);
    CHECK(codes({action("a", "balthazar", "run_to", 0, 1000, {{"mark", "left_default"}}), action("b", "balthazar", "jump", 500, 600)}) == conflict);
    CHECK(codes({action("a", "octopus", "explain", 4900, 3000, {{"line", "line_02"}}), action("b", "octopus", "point", 5000, 1000, {{"at", "main_monitor"}})}).empty());
    CHECK(codes({action("a", "octopus", "set_mood", 0, 1000, {{"mood", "red"}}), action("b", "octopus", "set_mood", 500, 1000, {{"mood", "green"}})}) == conflict);
    // An action and a direct clip on the same property overlap like any two clips.
    const Json tween = {{"id", "t"}, {"type", "tween"}, {"target", "octopus"}, {"property", "mood.color"}, {"start_ms", 500}, {"duration_ms", 500}, {"to", "#FFFFFF"}, {"easing", "linear"}};
    CHECK(codes({action("a", "octopus", "set_mood", 0, 1000, {{"mood", "red"}}), tween}) == std::set<std::string>{"E_CLIP_OVERLAP"});
}

TEST_CASE("the parameters of actions are checked") {
    const auto one = [](const char* target, const char* name, Json params) { return codes(Json::array({action("a", target, name, 0, 1000, std::move(params))})); };
    const std::set<std::string> bad = {"E_PARAMS"};
    const std::set<std::string> unknown = {"E_REF_UNKNOWN"};
    CHECK(one("balthazar", "run_to", Json::object()) == bad);
    CHECK(one("balthazar", "run_to", {{"mark", "left_default"}, {"position", {0, 0}}}) == bad);
    CHECK(one("balthazar", "run_to", {{"mark", "left_defalt"}}) == unknown);
    CHECK(one("balthazar", "run_to", {{"position", {1.0e9, 0}}}) == bad);
    CHECK(one("balthazar", "wave", {{"hand", "left"}}) == bad);
    CHECK(one("balthazar", "wave", {{"arm", "both"}}) == bad);
    CHECK(one("octopus", "wave", {{"tentacle", 9}}) == bad);
    CHECK(one("octopus", "wave", {{"tentacle", 2.5}}) == bad);
    CHECK(one("balthazar", "react", Json::object()) == bad);
    CHECK(one("balthazar", "express", {{"expression", "happy"}}) == bad);
    CHECK(one("balthazar", "look_at", {{"at", "octopuss"}}) == unknown);
    CHECK(one("balthazar", "look_at", {{"at", "octopus#noze"}}) == unknown);
    CHECK(one("balthazar", "look_at", {{"at", "camera"}}).empty());
    CHECK(one("balthazar", "talk", {{"line", "line_99"}}) == unknown);
    CHECK(one("balthazar", "talk", {{"line", "line_02"}}) == bad);
    CHECK(one("balthazar#head", "wave", Json::object()) == std::set<std::string>{"E_ACTION_UNKNOWN"});
}

TEST_CASE("travel at an unnatural speed gives a warning, not an error") {
    const auto speed = [](int duration) {
        const Scene run = scene(Json::array({action("a", "balthazar", "run_to", 0, duration, {{"mark", "left_near_monitor"}})}));  // 680 units.
        CHECK(run.valid);
        std::set<std::string> out;
        for (const Diagnostic& warning : run.diagnostics.warnings()) out.insert(warning.code);
        return out;
    };
    CHECK(speed(1000).empty());
    CHECK(speed(400) == std::set<std::string>{"W_UNNATURAL_SPEED"});
    CHECK(speed(6000) == std::set<std::string>{"W_UNNATURAL_SPEED"});
}

TEST_CASE("the mouth opens during words and rests in pauses") {
    const Scene talk = scene(Json::array({action("a", "balthazar", "talk", 1300, 3300, {{"line", "line_01"}})}));
    REQUIRE(talk.valid);
    const Json words = read_json(kDemo / "audio/line_01.alignment.json")["words"];
    for (std::size_t i = 0; i < words.size(); ++i) {
        const auto start = words[i]["start_ms"].get<std::int64_t>();
        const auto end = words[i]["end_ms"].get<std::int64_t>();
        double widest = 0.0;
        for (std::int64_t ms = start; ms < end; ms += 5) widest = std::max(widest, talk.pose_ms("balthazar", 1300 + ms).face.mouth.open);
        INFO(words[i].dump());
        CHECK(widest > 0.12);
        if (i + 1 < words.size() && words[i + 1]["start_ms"].get<std::int64_t>() - end > 180)
            CHECK(talk.pose_ms("balthazar", 1300 + (end + words[i + 1]["start_ms"].get<std::int64_t>()) / 2).face.mouth.open < 0.02);
    }
    CHECK(talk.pose_ms("balthazar", 1000).face.mouth.open == 0.0);
    CHECK(talk.pose_ms("balthazar", 5000).face.mouth.open == 0.0);
}

TEST_CASE("speech uses phonemes when there are any, and letters otherwise") {
    Json alignment = {{"words", {{{"text", "Map!"}, {"start_ms", 0}, {"end_ms", 400}}, {{"text", "of"}, {"start_ms", 460}, {"end_ms", 600}}}}};
    Speech speech = read_speech(alignment);
    std::vector<std::string> shapes;
    for (const MouthCue& cue : speech.cues) shapes.push_back(cue.shape);
    CHECK(shapes == std::vector<std::string>{"closed", "open", "closed", "round", "teeth_lip"});
    CHECK(speech.cues[2].end_ms == 460);  // Short gaps are bridged.
    alignment["phonemes"] = {{{"symbol", "\u02C8\u00E6"}, {"start_ms", 0}, {"end_ms", 100}}, {{"symbol", "."}, {"start_ms", 100}, {"end_ms", 300}}, {{"symbol", "UW1"}, {"start_ms", 300}, {"end_ms", 400}}};
    speech = read_speech(alignment);
    REQUIRE(speech.cues.size() == 2);
    CHECK(speech.cues[0].shape == "open");
    CHECK(speech.cues[0].end_ms == 100);
    CHECK(speech.cues[1].shape == "round");
    for (const char* symbol : {"m", "f", "\u03B8", "u", "\u0251", "i", "s"}) CHECK(shape_of_phoneme(symbol) != "");
}

TEST_CASE("loudness is measured in every usual sample format") {
    // One second at 8 kHz: silence, then a square wave at half strength.
    for (const auto& [format, bits] : {std::pair{1, 16}, std::pair{1, 24}, std::pair{1, 32}, std::pair{3, 32}}) {
        const std::size_t width = static_cast<std::size_t>(bits) / 8;
        std::vector<std::byte> samples;
        for (int i = 0; i < 8000; ++i) {
            const double value = i < 4000 ? 0.0 : i % 2 ? 0.5 : -0.5;
            std::uint32_t raw = 0;
            if (format == 3) {
                const auto single = static_cast<float>(value);
                std::memcpy(&raw, &single, 4);
            } else {
                raw = static_cast<std::uint32_t>(static_cast<std::int32_t>(value * 2147483648.0)) >> (32 - bits);
            }
            for (std::size_t b = 0; b < width; ++b) samples.push_back(static_cast<std::byte>(raw >> (8 * b) & 0xFFu));
        }
        const Wav wav{1000.0, samples, 1, 8000, bits, format == 3};
        const std::vector<double> levels = loudness(wav);
        INFO(format << " " << bits);
        REQUIRE(levels.size() == 50);
        CHECK(levels[10] == 0.0);
        CHECK(near(levels[40], 1.0, 1.0e-6));
    }
    const std::vector<std::byte> silence(16000);
    CHECK(loudness({1000.0, silence, 1, 8000, 16, false}).empty());
}

TEST_CASE("eyes blink on their own, unless idle motion is off") {
    const auto blinks = [](const Scene& from) {
        int count = 0;
        bool shut = false;
        for (std::int64_t ms = 0; ms < 14000; ms += 10) {
            const bool now = from.pose_ms("octopus", ms).face.eye_open < 0.3;
            if (now && !shut) ++count;
            shut = now;
        }
        return count;
    };
    const int count = blinks(scene(Json::array()));
    CHECK((count >= 3 && count <= 8));
    const Scene still = scene(Json::array(), [](Json& project) { project["objects"][1]["auto_idle"] = false; });
    CHECK(blinks(still) == 0);
    CHECK(still.at_ms("octopus", "tentacle_tip_3", 1000) == still.at_ms("octopus", "tentacle_tip_3", 5000));
}

TEST_CASE("Balthazar's eyes blink one after the other") {
    const Scene quiet = scene(Json::array());
    const auto closing = [&](bool right) {
        for (std::int64_t ms = 0; ms < 8000; ms += 10) {
            const FacePose face = quiet.pose_ms("balthazar", ms).face;
            if ((right ? face.right_open.value() : face.eye_open) < 0.3) return ms;
        }
        return std::int64_t{-1};
    };
    REQUIRE(closing(false) >= 0);
    CHECK(closing(true) - closing(false) == static_cast<std::int64_t>(library().rigs().at("balthazar")->face.blink_apart));
    CHECK_FALSE(quiet.pose_ms("octopus", 0).face.right_open);
}

TEST_CASE("nothing hides the octopus's mouth, whatever shape it has") {
    const Scene still = scene(Json::array(), [](Json& project) { project["objects"][1]["auto_idle"] = false; });
    const CharacterPose rest = still.pose_ms("octopus", 0);
    const auto& node = still.stage().nodes[still.index("octopus")];
    const auto data = std::get<CharacterData>(node.content);
    const Rig& rig = *data.rig;
    const Affine face = rest.parts[0] * place(rig.anchors.at("face").position, 0.0);
    struct Box {
        Vec2 low{1.0e9, 1.0e9};
        Vec2 high{-1.0e9, -1.0e9};
        void add(Vec2 p) {
            low = {std::min(low.x, p.x), std::min(low.y, p.y)};
            high = {std::max(high.x, p.x), std::max(high.y, p.y)};
        }
    };
    // The moustache's own outline, to see that it stays above the lips.
    const RigPart& moustache = rig.parts[static_cast<std::size_t>(rig.find_part("moustache"))];
    for (const std::string& name : mouth_shape_names())
        for (const double turn : {-0.6, 0.0, 0.6}) {
            INFO(name << " at turn " << turn);
            CharacterPose pose = rest;
            pose.turn = turn;
            pose.face.mouth = mouth_shape(name);
            std::vector<PlacedShape> mouth;
            FaceLayout only_mouth = rig.face;
            only_mouth.glass.reset();
            draw_face(only_mouth, pose.face, pose.look, turn, face, mouth);
            const std::vector<PlacedShape> all = draw_character(data, pose);
            // The line of the lips is the last shape of the face.
            const std::vector<Vec2>& lips = mouth.back().shape.points;
            const Affine at = mouth.back().at;
            const double half_line = mouth.back().shape.stroke_width / 2.0;
            Box box;
            for (const Vec2& point : lips) box.add(at.map(point));
            const auto drawn = std::find_if(all.begin(), all.end(), [&](const PlacedShape& each) { return each.shape.points == lips; });
            REQUIRE(drawn != all.end());
            for (auto later = drawn + 1; later != all.end(); ++later) {
                const ShapeData& shape = later->shape;
                Box cover;
                if (shape.kind == ShapeData::Kind::path) {
                    for (const PathCommand& command : shape.path)
                        for (int i = 0; i + 1 < (command.kind == 'C' ? 6 : command.kind == 'Q' ? 4 : command.kind == 'Z' ? 0 : 2); i += 2) cover.add(later->at.map({command.v[i], command.v[i + 1]}));
                } else {
                    REQUIRE(shape.points.empty());
                    for (const double x : {-0.5, 0.5})
                        for (const double y : {-0.5, 0.5}) cover.add(later->at.map({x * shape.size.x, y * shape.size.y}));
                }
                const bool apart = cover.low.x > box.high.x || cover.high.x < box.low.x || cover.low.y > box.high.y || cover.high.y < box.low.y;
                CHECK(apart);
            }
            // Black lips on a black moustache would not show, so no point of the lips may be inside it.
            const Affine under = (rest.parts[0] * place({rig.face.shift(turn), 0.0}, 0.0) * place(moustache.art_offset, 0.0)).inverse();
            const ShapeData lines = hatching(*moustache.art, {1.0e4, 1.0e4}, {Color{0xFF000000u}, 0.0, Color{0xFF000000u}, 0.5, 0.5});
            REQUIRE(lines.path.size() > 100);
            double overlap = 1.0e9;
            for (const Vec2& point : lips) {
                const Vec2 p = under.map(at.map(point));
                for (std::size_t i = 0; i + 1 < lines.path.size(); i += 2) {
                    const Vec2 a{lines.path[i].v[0], lines.path[i].v[1]};
                    const Vec2 b{lines.path[i + 1].v[0], lines.path[i + 1].v[1]};
                    const double t = std::clamp(((p.x - a.x) * (b.x - a.x) + (p.y - a.y) * (b.y - a.y)) / std::max(distance(a, b) * distance(a, b), 1.0e-9), 0.0, 1.0);
                    overlap = std::min(overlap, distance(p, {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t}));
                }
            }
            CHECK(overlap > half_line);
        }
}

TEST_CASE("hatching stays inside its shape, on the side it is asked for") {
    ShapeData circle;
    circle.kind = ShapeData::Kind::ellipse;
    circle.size = {100, 100};
    const Ink ink{Color{0xFF000000u}, 4.0, Color{0xFF000000u}, 6.0, 1.5};
    const ShapeData lines = hatching(circle, {12, 0}, ink);
    REQUIRE(lines.path.size() >= 10);
    for (const PathCommand& command : lines.path) {
        CHECK(distance({command.v[0], command.v[1]}, {0, 0}) < 50.1);
        CHECK(distance({command.v[0], command.v[1]}, {-12, 0}) > 49.9 - 0.5);
    }
    for (const PathCommand& command : hatching(circle, {12, 0}, ink, {-10, 10}).path) CHECK(std::fabs(command.v[1]) < 10.0 + 1.0e-6);
}

TEST_CASE("the mug is there only while its hand has nothing else to do") {
    const Scene busy = scene(Json::array({action("a", "balthazar", "wave", 1000, 1500, {{"arm", "right"}}), action("b", "balthazar", "wave", 6000, 1500, {{"arm", "left"}}), action("c", "balthazar", "walk", 9000, 1500)}));
    REQUIRE(busy.valid);
    const auto part = static_cast<std::size_t>(library().rigs().at("balthazar")->find_part("mug"));
    const auto size = [&](std::int64_t ms) { return busy.pose_ms("balthazar", ms).scales[part]; };
    CHECK(size(900) == 1.0);
    CHECK(size(2000) == 0.0);
    CHECK(size(5000) == 1.0);
    CHECK(size(7000) == 1.0);
    CHECK(size(10000) == 1.0);
}

TEST_CASE("a startled octopus drops his monocle") {
    const Scene face = scene(Json::array({action("a", "octopus", "express", 1000, 300, {{"expression", "shocked"}})}));
    REQUIRE(face.valid);
    CHECK(face.pose_ms("octopus", 900).face.startled == 0.0);
    CHECK(face.pose_ms("octopus", 2500).face.startled == 1.0);
}

namespace {

// Curves in straight pieces, one list of points per closed outline, in the space of the character.
std::vector<std::vector<Vec2>> outlines(const PlacedShape& placed) {
    const ShapeData& shape = placed.shape;
    std::vector<std::vector<Vec2>> out;
    if (shape.kind == ShapeData::Kind::path) {
        Vec2 pen;
        for (const PathCommand& c : shape.path) {
            if (c.kind == 'M') out.emplace_back();
            if (c.kind == 'Z') continue;
            const int last = c.kind == 'C' ? 4 : c.kind == 'Q' ? 2 : 0;
            const Vec2 end{c.v[static_cast<std::size_t>(last)], c.v[static_cast<std::size_t>(last + 1)]};
            for (int i = 1; i <= 12; ++i) {
                const double t = i / 12.0;
                const double s = 1.0 - t;
                Vec2 p = end;
                if (c.kind == 'Q') p = {s * s * pen.x + 2 * s * t * c.v[0] + t * t * end.x, s * s * pen.y + 2 * s * t * c.v[1] + t * t * end.y};
                if (c.kind == 'C') p = {s * s * s * pen.x + 3 * s * s * t * c.v[0] + 3 * s * t * t * c.v[2] + t * t * t * end.x, s * s * s * pen.y + 3 * s * s * t * c.v[1] + 3 * s * t * t * c.v[3] + t * t * t * end.y};
                out.back().push_back(p);
            }
            pen = end;
        }
    } else if (!shape.points.empty()) {
        out.push_back(shape.points);
    } else {
        out.emplace_back();
        for (int i = 0; i < 24; ++i) out.back().push_back({0.5 * shape.size.x * std::cos(i * 0.2618), 0.5 * shape.size.y * std::sin(i * 0.2618)});
    }
    for (std::vector<Vec2>& each : out)
        for (Vec2& p : each) p = placed.at.map(p);
    return out;
}

bool covers(const std::vector<std::vector<Vec2>>& shape, Vec2 p) {
    int turns = 0;
    for (const std::vector<Vec2>& points : shape)
        for (std::size_t i = 0; i < points.size(); ++i) {
            const Vec2 a = points[i];
            const Vec2 b = points[(i + 1) % points.size()];
            if ((a.y > p.y) == (b.y > p.y)) continue;
            if (p.x < a.x + (b.x - a.x) * (p.y - a.y) / (b.y - a.y)) turns += b.y > a.y ? 1 : -1;
        }
    return turns != 0;
}

// Every look with one item, and the arms with one thing in all of them.
std::vector<Json> single_looks(const std::string& character) {
    std::vector<Json> out = {Json::object()};
    for (const Json& slot : library().wardrobes().at(character)["slots"])
        for (const Json& item : slot["items"]) {
            Json look;
            if (slot["id"] != "arms") look[slot["id"].get<std::string>()] = item["id"];
            else
                for (int i = 1; i <= 8; ++i) look["arms"]["tentacle_" + std::to_string(i)] = item["id"];
            out.push_back(std::move(look));
        }
    return out;
}

Scene in_look(const std::string& character, const Json& look, Json clips = Json::array()) {
    return scene(std::move(clips), [&](Json& project) {
        for (Json& object : project["objects"])
            if (object["id"] == character) object["look"] = look;
    });
}

const CharacterData& data_of(const Scene& from, const std::string& id) { return std::get<CharacterData>(from.stage().nodes[from.index(id)].content); }

}  // namespace

TEST_CASE("every item can be worn, and none hides the mouth") {
    for (const std::string id : {"balthazar", "octopus"}) {
        const std::vector<Json> looks = single_looks(id);
        CHECK(looks.size() == (id == "octopus" ? 27u : 31u));
        for (const Json& look : looks) {
            INFO(id << " in " << look.dump());
            const Scene worn = in_look(id, look);
            for (const Diagnostic& error : worn.diagnostics.errors()) UNSCOPED_INFO(error.to_json().dump());
            REQUIRE(worn.valid);
            CHECK(worn.diagnostics.warnings().empty());
            const CharacterData& data = data_of(worn, id);
            const RigAnchor& anchor = data.rig->anchors.at("face");
            CharacterPose pose = worn.pose_ms(id, 0);
            const Affine face = pose.figure * pose.parts[static_cast<std::size_t>(anchor.part)] * place(anchor.position, 0.0);
            FaceLayout only_mouth = data.rig->face;
            only_mouth.glass.reset();
            int hidden = 0;
            for (const std::string& name : mouth_shape_names())
                for (const double turn : {-0.6, 0.0, 0.6}) {
                    pose.turn = turn;
                    pose.face.mouth = mouth_shape(name);
                    std::vector<PlacedShape> mouth;
                    draw_face(only_mouth, pose.face, pose.look, turn, face, mouth);
                    const std::vector<Vec2>& lips = mouth.back().shape.points;
                    const std::vector<PlacedShape> all = draw_character(data, pose);
                    const auto drawn = std::find_if(all.begin(), all.end(), [&](const PlacedShape& each) { return each.shape.points == lips; });
                    REQUIRE(drawn != all.end());
                    for (auto later = drawn + 1; later != all.end(); ++later) {
                        if (!later->shape.fill) continue;
                        const auto shape = outlines(*later);
                        for (const Vec2& point : lips) hidden += covers(shape, mouth.back().at.map(point));
                    }
                }
            CHECK(hidden == 0);
        }
    }
}

TEST_CASE("a character without a look wears the default one") {
    for (const std::string id : {"balthazar", "octopus"}) {
        const Json standard = library().wardrobes().at(id)["default"];
        const Scene plain = scene(Json::array());
        const Scene chosen = in_look(id, standard);
        const Scene bare = in_look(id, Json::object());
        REQUIRE((chosen.valid && bare.valid));
        const auto parts = [&](const Scene& from) {
            std::vector<std::string> out;
            for (const RigPart& part : data_of(from, id).rig->parts) out.push_back(part.id);
            return out;
        };
        CHECK(parts(plain) == parts(chosen));
        CHECK(parts(plain) != parts(bare));
    }
}

TEST_CASE("a tentacle carries what it holds") {
    const Json look = {{"arms", {{"tentacle_1", "mug"}, {"tentacle_7", "mug"}}}};
    const Scene held = in_look("octopus", look, Json::array({action("a", "octopus", "wave", 500, 2500, {{"tentacle", 7}})}));
    REQUIRE(held.valid);
    CHECK(data_of(held, "octopus").rig->find_part("mug_1") >= 0);
    CHECK(data_of(held, "octopus").rig->find_part("mug_2") < 0);
    Vec2 lowest{0.0, -1.0e9};
    Vec2 highest{0.0, 1.0e9};
    for (std::int64_t ms = 0; ms < 3500; ms += 50) {
        const Vec2 mug = held.at_ms("octopus", "mug_7", ms);
        CHECK(distance(mug, held.at_ms("octopus", "tentacle_tip_7", ms)) < 25.0);
        if (mug.y > lowest.y) lowest = mug;
        if (mug.y < highest.y) highest = mug;
    }
    CHECK(lowest.y - highest.y > 60.0);

    // Things in hand must not jump either, whatever the arms do.
    Json all;
    for (int i = 1; i <= 8; ++i) all["arms"]["tentacle_" + std::to_string(i)] = "book";
    const Scene busy = in_look("octopus", all, read_json(kDemo / "timeline/timeline.json")["clips"]);
    REQUIRE(busy.valid);
    const Rig& rig = *data_of(busy, "octopus").rig;
    std::vector<Vec2> before;
    for (std::int64_t ms = 0; ms < 14000; ms += 4) {
        const CharacterPose pose = busy.pose_ms("octopus", ms);
        std::vector<Vec2> now;
        for (int i = 1; i <= 8; ++i)
            for (const Vec2 corner : {Vec2{0, 0}, Vec2{50, -50}}) now.push_back(pose.place(rig, "book_pages_" + std::to_string(i)).map(corner));
        for (std::size_t i = 0; i < before.size(); ++i)
            if (distance(before[i], now[i]) > 18.0) FAIL_CHECK("thing " << i << " jumps " << distance(before[i], now[i]) << " units at " << ms << " ms");
        before = std::move(now);
    }
}

TEST_CASE("a look that names something else is refused with a suggestion") {
    const auto refused = [](const char* who, Json look) { return error_codes(in_look(who, look).diagnostics); };
    const std::set<std::string> unknown = {"E_REF_UNKNOWN"};
    CHECK(refused("balthazar", {{"hat", "beany"}}) == unknown);
    CHECK(refused("balthazar", {{"hats", "beanie"}}) == unknown);
    CHECK(refused("balthazar", {{"arms", {{"tentacle_1", "mug"}}}}) == unknown);
    CHECK(refused("octopus", {{"arms", {{"tentacle_1", "top_hat"}}}}) == unknown);
    CHECK(refused("octopus", {{"arms", {{"tentacle_9", "mug"}}}}) == std::set<std::string>{"E_SCHEMA"});
    CHECK(refused("octopus", {{"arms", "mug"}}) == std::set<std::string>{"E_SCHEMA"});
    const Scene wrong = in_look("balthazar", {{"hat", "beany"}});
    CHECK(wrong.diagnostics.errors().front().pointer == "/objects/0/look/hat");
    CHECK(wrong.diagnostics.errors().front().suggestion.find("beanie") != std::string::npos);

    // Things may hang on what is worn, and only then.
    const auto hanging = [](const char* extra) {
        return error_codes(scene(Json::array(), [&](Json& project) {
            project["objects"][0]["look"] = {{"extra", extra}};
            const Json note = {{"id", "note"}, {"type", "group"}, {"parent", "balthazar#duck"}};
            project["objects"].insert(project["objects"].begin(), note);
        }).diagnostics);
    };
    CHECK(hanging("rubber_duck").empty());
    CHECK(hanging("mug_404") == unknown);
}

TEST_CASE("mood, expression and body are independent") {
    const Scene mood = scene(Json::array({action("a", "octopus", "set_mood", 1000, 500, {{"mood", "red"}})}));
    const Scene none = scene(Json::array());
    REQUIRE(mood.valid);
    const auto data = [](const Scene& from, std::int64_t ms) { return std::get<CharacterData>(from.stage().nodes[from.index("octopus")].at(ticks_from_ms(ms)).changed.value()); };
    CHECK(data(mood, 1500).mood == parse_color("#D0453F"));
    CHECK(data(mood, 1250).mood != data(mood, 1500).mood);
    const auto same_face = [](const FacePose& a, const FacePose& b) { return a.brow == b.brow && a.eye.upper == b.eye.upper && a.mouth.curve == b.mouth.curve; };
    CHECK(same_face(mood.pose_ms("octopus", 2000).face, none.pose_ms("octopus", 2000).face));
    const Rig& rig = *library().rigs().at("octopus");
    for (const auto& [name, colors] : rig.moods) {
        CHECK(mood_colors(rig, colors.base).shade == colors.shade);
        CHECK(mood_colors(rig, colors.base).light == colors.light);
    }
}

TEST_CASE("an expression fades in, and its intensity scales it") {
    const Scene face = scene({action("a", "octopus", "express", 1000, 400, {{"expression", "shocked"}}), action("b", "octopus", "express", 3000, 400, {{"expression", "shocked"}, {"intensity", 0.5}})});
    REQUIRE(face.valid);
    const auto brow = [&](std::int64_t ms) { return face.pose_ms("octopus", ms).face.brow; };
    const auto brow_of = [](const char* expression) { return library().rigs().at("octopus")->expressions.at(expression).brow; };
    const double start = brow_of("neutral");
    const double end = brow_of("shocked");
    REQUIRE(start < end);
    CHECK(brow(1000) == start);
    CHECK((brow(1200) > start && brow(1200) < end));
    CHECK(brow(2000) == end);
    CHECK(near(brow(3500), lerp(start, end, 0.5)));
}

TEST_CASE("tentacles trail behind a moving body and settle again") {
    const Scene drift = scene(Json::array({action("a", "octopus", "float_to", 1000, 700, {{"position", {900, 620}}})}));
    const Scene still = scene(Json::array(), [](Json& project) { project["objects"][1]["transform"] = {{"position", {900, 620}}}; });
    REQUIRE(drift.valid);
    // It moves left, so the tips are farther right of the body than at rest.
    const auto tip = [](const Scene& from, std::int64_t ms) { return from.at_ms("octopus", "tentacle_tip_4", ms).x - from.at_ms("octopus", "center", ms).x; };
    CHECK(tip(drift, 1350) > tip(still, 1350) + 15.0);
    CHECK(near(tip(drift, 4000), tip(still, 4000), 1.0e-6));
}

TEST_CASE("an object can hang on a hand") {
    const auto edit = [](Json& project) {
        project["objects"].push_back({{"id", "note"}, {"type", "shape"}, {"shape", "rect"}, {"size", {40, 40}}, {"fill", "#FF00FF"}, {"parent", "balthazar#hand_left"}});
        project["objects"][0]["transform"]["mark"] = "left_default";
    };
    const Scene held = scene(Json::array({action("a", "balthazar", "wave", 0, 3000, {{"arm", "left"}}), action("b", "balthazar", "look_at", 0, 3000, {{"at", "note"}})}), edit);
    REQUIRE(held.valid);
    const Vec2 hand = held.at_ms("balthazar", "hand_left", 1500);
    Diagnostics diagnostics;
    const auto resources = Resources::load(*held.compiled, *held.valid, diagnostics);
    REQUIRE(resources);
    const BLImage image = Renderer(held.compiled, resources).render(45, 1920, 1080);
    BLImageData data;
    image.get_data(&data);
    const auto* row = reinterpret_cast<const std::uint32_t*>(static_cast<const std::byte*>(data.pixel_data) + static_cast<int>(hand.y) * data.stride);
    CHECK((row[static_cast<int>(hand.x)] & 0xFFFFFFu) == 0xFF00FFu);

    const Scene wrong = scene(Json::array(), [](Json& project) {
        project["objects"].push_back({{"id", "note"}, {"type", "group"}, {"parent", "balthazar#hand"}});
    });
    CHECK(error_codes(wrong.diagnostics) == std::set<std::string>{"E_REF_UNKNOWN"});
}

TEST_CASE("a clip can turn one joint and then lets go of it") {
    const Json turn = {{"id", "t"}, {"type", "tween"}, {"target", "balthazar#upper_arm_right"}, {"property", "rotation"}, {"start_ms", 1000}, {"duration_ms", 500}, {"from", 90}, {"to", 90}, {"easing", "linear"}};
    const Scene arm = scene(Json::array({turn}));
    const Scene none = scene(Json::array());
    REQUIRE(arm.valid);
    CHECK(arm.compiled->clips_not_drawn.empty());
    const auto hand = [](const Scene& from, std::int64_t ms) { return from.at_ms("balthazar", "hand_right", ms); };
    CHECK(hand(arm, 999) == hand(none, 999));
    CHECK(distance(hand(arm, 1400), hand(none, 1400)) > 100.0);
    CHECK(hand(arm, 1700) == hand(none, 1700));
    Json wrong = turn;
    wrong["property"] = "scale";
    CHECK(codes(Json::array({wrong})) == std::set<std::string>{"E_PROPERTY_UNKNOWN"});
    wrong = turn;
    wrong["target"] = "balthazar#elbow";
    CHECK(codes(Json::array({wrong})) == std::set<std::string>{"E_REF_UNKNOWN"});
}
