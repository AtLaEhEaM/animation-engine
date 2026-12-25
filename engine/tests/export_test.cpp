// The parts of the export that need no FFmpeg. render_test.py covers whole renders.
#include <catch2/catch_test_macros.hpp>

#include "export/ffmpeg.h"
#include "export/render_job.h"
#include "export/subtitles.h"
#include "support.h"

using namespace ae;
using namespace ae::test;

namespace {

std::vector<SpokenWord> say(const std::string& text) {
    std::vector<SpokenWord> out;
    std::string word;
    for (const char c : text + " ") {
        if (c != ' ') word += c;
        else if (!word.empty()) {
            const auto start = static_cast<std::int64_t>(out.size()) * 300;
            out.push_back({word, start, start + 250});
            word.clear();
        }
    }
    return out;
}

}  // namespace

TEST_CASE("subtitles have at most two lines of 42 characters") {
    const auto cues = subtitle_cues(say("Next time round, the pointer gets a brand new box and the old one is lost, because nothing in the whole program remembers where it was put. Done."), 1000);
    REQUIRE(cues.size() >= 3);
    std::string all;
    for (const SubtitleCue& cue : cues) {
        CHECK(cue.lines.size() <= 2);
        CHECK(cue.end_ms > cue.start_ms);
        CHECK(cue.end_ms - cue.start_ms <= 5250);
        for (const std::string& line : cue.lines) {
            CHECK(line.size() <= 42);
            all += line + " ";
        }
    }
    CHECK(all == "Next time round, the pointer gets a brand new box and the old one is lost, because nothing in the whole program remembers where it was put. Done. ");
    CHECK(cues.front().start_ms == 1000);
    CHECK(cues.back().lines == std::vector<std::string>{"Done."});  // A sentence starts a new one.
    const auto odd = subtitle_cues(say("Supercalifragilisticexpialidociousandevenmorethanthat is long"), 0);
    CHECK(odd.front().lines.front().starts_with("Supercali"));
    CHECK(subtitle_cues(std::vector<SpokenWord>{}, 0).empty());
}

TEST_CASE("subtitle files") {
    const std::vector<SubtitleCue> cues = {{1500, 3725043, {"if (a < b && c)", "next"}}};
    CHECK(to_srt(cues) == "1\n00:00:01,500 --> 01:02:05,043\nif (a < b && c)\nnext\n\n");
    CHECK(to_vtt(cues) == "WEBVTT\n\n00:00:01.500 --> 01:02:05.043\nif (a &lt; b &amp;&amp; c)\nnext\n\n");
}

TEST_CASE("profiles follow the canvas") {
    const auto size = [](const char* profile, double width, double height) {
        const PictureFormat format = format_of(*find_profile(profile), width, height, {30, 1});
        return std::pair(format.width, format.height);
    };
    CHECK(size("final", 1920, 1080) == std::pair(1920, 1080));
    CHECK(size("preview", 1920, 1080) == std::pair(960, 540));
    CHECK(size("draft", 1920, 1080) == std::pair(640, 360));
    CHECK(size("final", 1080, 1920) == std::pair(1080, 1920));
    CHECK(size("draft", 1080, 1920) == std::pair(360, 640));
    CHECK(find_profile("huge") == nullptr);
}

TEST_CASE("the content of a frame has a hash of its own") {
    Json project = studio_project();
    Json timeline = studio_timeline();
    const Renderer first = renderer_for(project, timeline);
    const Renderer again = renderer_for(project, timeline);
    CHECK(first.content_hash(10, 960, 540) == again.content_hash(10, 960, 540));
    CHECK(first.content_hash(10, 960, 540) != first.content_hash(10, 640, 360));
    for (Json& object : project["objects"])
        if (object["type"] == "text") object["text"] = "Something else";
    const Renderer changed = renderer_for(project, timeline);
    bool differs = false;
    for (std::int64_t frame = 0; frame < first.project().frames; frame += 10) {
        const bool same_content = first.content_hash(frame, 960, 540) == changed.content_hash(frame, 960, 540);
        CHECK(same_content == (frame_hash(first.render(frame, 960, 540)) == frame_hash(changed.render(frame, 960, 540))));
        differs = differs || !same_content;
    }
    CHECK(differs);
}

TEST_CASE("a text can have an edge behind its letters") {
    Json project = studio_project();
    const Json timeline = studio_timeline();
    const Renderer plain = renderer_for(project, timeline);
    for (Json& object : project["objects"])
        if (object["type"] == "text") object["stroke"] = "#FF00FF";
    const auto magenta = [](const BLImage& image) {
        std::size_t count = 0;
        const auto pixels = frame_pixels(image);
        for (std::size_t i = 0; i + 3 < pixels.size(); i += 4)  // Blue, green, red, unused.
            count += static_cast<int>(pixels[i]) > 200 && static_cast<int>(pixels[i + 1]) < 60 && static_cast<int>(pixels[i + 2]) > 200;
        return count;
    };
    const auto edge = [&](double width) {
        for (Json& object : project["objects"])
            if (object["type"] == "text") object["stroke_width"] = width;
        const Renderer renderer = renderer_for(project, timeline);
        std::size_t most = 0;
        for (std::int64_t frame = 0; frame < renderer.project().frames; frame += 10) most = std::max(most, magenta(renderer.render(frame, 960, 540)));
        return most;
    };
    CHECK(magenta(plain.render(30, 960, 540)) == 0);
    CHECK(edge(0.0) == 0);
    const std::size_t thin = edge(8.0);
    CHECK(thin > 100);
    CHECK(edge(20.0) > thin);
}

TEST_CASE("render IDs cannot lead out of the project") {
    for (const char* id : {"..", "../..", "a/b", "C:", "nothing_here"}) {
        CHECK_FALSE(inspect_render(kRoot / "examples/studio_frame", id));
        CHECK_FALSE(cancel_render(kRoot / "examples/studio_frame", id));
    }
    CHECK(process_is_running(own_process_id()));
}
