// Malformed input must produce diagnostics, never a crash. The mutations are fixed, so a failure repeats.
#include <catch2/catch_test_macros.hpp>

#include "support.h"

using namespace ae;
using namespace ae::test;

namespace {

class Random {
public:
    std::uint64_t next(std::uint64_t limit) {
        state_ += 0x9E3779B97F4A7C15ull;  // SplitMix64
        std::uint64_t z = state_;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
        return (z ^ (z >> 31)) % limit;
    }

private:
    std::uint64_t state_ = 2026;
};

void collect(Json& value, std::vector<Json*>& out) {
    out.push_back(&value);
    if (value.is_structured())
        for (Json& child : value) collect(child, out);
}

}  // namespace

TEST_CASE("damaged text never crashes the loader") {
    Random random;
    const std::string original(as_text(*read_file(kRoot / "examples/pointer_demo/timeline/timeline.json")));
    const std::string interesting = "{}[]\",:\\0-e.\xFF\n";
    for (int round = 0; round < 1500; ++round) {
        std::string text = original;
        for (std::uint64_t edit = 0; edit <= random.next(3); ++edit) {
            const std::size_t at = random.next(text.size());
            switch (random.next(4)) {
                case 0: text[at] = interesting[random.next(interesting.size())]; break;
                case 1: text.resize(at + 1); break;
                case 2: text.erase(at, random.next(20) + 1); break;
                default: text.insert(at, text.substr(random.next(text.size()), random.next(40)));
            }
        }
        Diagnostics diagnostics;
        const auto doc = JsonDoc::parse(text, "timeline.json", diagnostics);
        if (doc) library().schemas().validate(*doc, "timeline", diagnostics);
        if (!doc && diagnostics.ok()) FAIL("round " << round << " failed without a reason");
    }
    SUCCEED();
}

TEST_CASE("damaged values never crash validation or drawing") {
    Random random;
    const std::vector<Json> replacements = {nullptr, true, 0, -1, 1, 1e300, -1e300, 1e-300, 0.5, 600000, "", "a", "camera", "card", "main_monitor#screen", "#FFFFFF",
                                            "M 0 0 L 1 1", "M 0 0 Z L 9 9 Z Z", Json::array(), Json::object(), Json::array({0, 0}), Json::array({1e6, -1e6}),
                                            Json::array({{0, 0}, {0, 0}}), "step", "octopus", "balthazar#hand_left", "left_default"};
    int drawn = 0;
    for (int round = 0; round < 5000; ++round) {
        static const std::vector<std::string> names = {"studio_frame", "pointer_demo", "sprite_movement", "character_demo", "visuals_demo", "vertical_demo"};
        static const std::vector<std::pair<Json, Json>> sources = [] {
            std::vector<std::pair<Json, Json>> out;
            for (const std::string& name : names) out.emplace_back(read_json(kRoot / "examples" / name / "project.json"), read_json(kRoot / "examples" / name / "timeline/timeline.json"));
            return out;
        }();
        const std::size_t which = static_cast<std::size_t>(random.next(names.size()));
        const fs::path folder = kRoot / "examples" / names[which];
        Json documents[2] = {sources[which].first, sources[which].second};
        std::vector<Json*> places;
        collect(documents[random.next(2)], places);
        *places[1 + random.next(places.size() - 1)] = replacements[random.next(replacements.size())];
        Diagnostics diagnostics;
        const auto valid = check(documents[0], documents[1], folder, diagnostics);
        if (!valid) {
            if (diagnostics.ok()) FAIL("round " << round << " failed without a reason");
            continue;
        }
        const auto compiled = compile_project(*valid, library());
        // Loading fonts takes most of the time, so only some rounds draw.
        if (round % 8 != 0) continue;
        const auto resources = Resources::load(*compiled, *valid, diagnostics);
        if (!resources) continue;
        const Renderer renderer(compiled, resources);
        for (const Shot& shot : compiled->shots) renderer.render(frame_at(shot.start / kTicksPerMs, compiled->fps), 192, 108);
        for (std::int64_t frame = 0; frame < compiled->frames; frame += 1 + compiled->frames / 6) {
            renderer.render(frame, 192, 108);
            renderer.record(frame, 192, 108);
        }
        ++drawn;
    }
    CHECK(drawn > 20);
}
