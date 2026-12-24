#include <catch2/catch_test_macros.hpp>
#include <cstring>

#include "render/text_layout.h"
#include "support.h"

using namespace ae;
using namespace ae::test;

namespace {

// A project on the plain floating stage, seen at zoom 1, holding the given objects.
Renderer plain(Json objects) {
    Json project = studio_project();
    project["stages"] = Json::array({{{"id", "stage"}, {"environment", "floating_object_demo"}}});
    for (Json& object : objects)
        if (!object.contains("parent")) object["stages"] = Json::array({"stage"});
    project["objects"] = std::move(objects);
    Json timeline = studio_timeline();
    timeline["shots"] = Json::array({{{"id", "only"}, {"stage", "stage"}, {"preset", "floating_object_demo"}, {"start_ms", 0}}});
    return renderer_for(project, timeline);
}

std::uint32_t pixel(const BLImage& image, int x, int y) {
    BLImageData data;
    image.get_data(&data);
    std::uint32_t out = 0;
    std::memcpy(&out, static_cast<const std::byte*>(data.pixel_data) + y * data.stride + x * 4, 4);
    return out & 0xFFFFFFu;
}

Json rect(const char* id, double x, double y, double size, const char* fill) {
    return {{"id", id}, {"type", "shape"}, {"shape", "rect"}, {"size", {size, size}}, {"fill", fill}, {"transform", {{"position", {x, y}}}}};
}

constexpr std::uint32_t kBackground = 0x10151C;
constexpr std::uint32_t kRed = 0xFF0000;
constexpr std::uint32_t kBlue = 0x0000FF;

}  // namespace

TEST_CASE("position is the centre and scaling follows the output size") {
    const Renderer renderer = plain(Json::array({rect("a", 960, 540, 200, "#FF0000")}));
    const BLImage full = renderer.render(0, 1920, 1080);
    CHECK(pixel(full, 860, 440) == kRed);
    CHECK(pixel(full, 1059, 639) == kRed);
    CHECK(pixel(full, 859, 540) == kBackground);
    CHECK(pixel(full, 1060, 540) == kBackground);
    const BLImage half = renderer.render(0, 960, 540);
    CHECK(pixel(half, 430, 220) == kRed);
    CHECK(pixel(half, 429, 270) == kBackground);
}

TEST_CASE("order is layer, then z, then id, whatever the array order") {
    Json low = rect("b_low", 500, 500, 100, "#FF0000");
    Json high = rect("a_high", 500, 500, 100, "#0000FF");
    high["z"] = 1;
    CHECK(pixel(plain({high, low}).render(0, 1920, 1080), 500, 500) == kBlue);
    CHECK(pixel(plain({low, high}).render(0, 1920, 1080), 500, 500) == kBlue);
    low["layer"] = "foreground";
    CHECK(pixel(plain({low, high}).render(0, 1920, 1080), 500, 500) == kRed);
    CHECK(pixel(plain({rect("b", 500, 500, 100, "#0000FF"), rect("a", 500, 500, 100, "#FF0000")}).render(0, 1920, 1080), 500, 500) == kBlue);
}

TEST_CASE("children follow their parent, and negative z goes behind it") {
    Json parent = rect("parent", 1000, 500, 100, "#FF0000");
    parent["transform"]["rotation"] = 90;
    parent["transform"]["scale"] = {2, 2};
    Json child = rect("child", 100, 0, 20, "#0000FF");  // Turned a quarter clockwise and doubled: 200 below.
    child["parent"] = "parent";
    Json behind = rect("behind", 0, 0, 40, "#0000FF");
    behind["parent"] = "parent";
    behind["z"] = -1;
    const BLImage image = plain({parent, child, behind}).render(0, 1920, 1080);
    CHECK(pixel(image, 1000, 700) == kBlue);
    CHECK(pixel(image, 1200, 500) == kBackground);
    CHECK(pixel(image, 1000, 500) == kRed);

    parent["transform"]["visible"] = false;
    CHECK(pixel(plain({parent, child}).render(0, 1920, 1080), 1000, 700) == kBackground);
}

TEST_CASE("a transparent parent blends its children as one picture") {
    Json parent = rect("parent", 500, 500, 100, "#FF0000");
    parent["transform"]["opacity"] = 0.5;
    Json child = rect("child", 0, 0, 40, "#0000FF");
    child["parent"] = "parent";
    const std::uint32_t mixed = pixel(plain({parent, child}).render(0, 1920, 1080), 500, 500);
    CHECK((mixed >> 16) < 0x10);           // None of the red parent shows through the blue child.
    CHECK((mixed & 0xFF) > 0x80);
}

TEST_CASE("monitor content uses the screen's own space and is clipped to it") {
    Json project = studio_project();
    Json big = rect("big", 0, 0, 400, "#FF0000");  // Centred on the screen's corner, so three quarters are cut off.
    big["parent"] = "main_monitor#screen";
    project["objects"] = Json::array({big});
    const BLImage image = renderer_for(project, studio_timeline()).render(0, 1920, 1080);
    CHECK(pixel(image, 481, 121) == kRed);
    CHECK(pixel(image, 480 + 119, 120 + 119) == kRed);  // 200 units at scale 0.6.
    CHECK(pixel(image, 480 + 121, 120 + 50) != kRed);
    CHECK(pixel(image, 479, 130) != kRed);
    CHECK(pixel(image, 490, 119) != kRed);
}

TEST_CASE("a turned monitor still clips its content") {
    Json project = studio_project();
    Json big = rect("big", 800, 450, 4000, "#FF0000");  // Larger than the screen on every side.
    big["parent"] = "main_monitor#screen";
    project["objects"] = Json::array({big});
    Json timeline = studio_timeline();
    timeline["clips"] = Json::array({{{"id", "turn"}, {"type", "set"}, {"target", "main_monitor"}, {"property", "rotation"}, {"start_ms", 0}, {"value", 30}}});
    const BLImage image = renderer_for(project, timeline).render(0, 1920, 1080);
    // The screen is 960 x 540 around 960, 390. Turned, its right edge drops and its top right corner leaves.
    CHECK(pixel(image, 960, 390) == kRed);
    CHECK(pixel(image, 960 + 390, 390 + 225) == kRed);
    CHECK(pixel(image, 960 + 450, 390 - 100) != kRed);
    CHECK(pixel(image, 960 - 450, 390 + 100) != kRed);
}

TEST_CASE("sprites use their frame, pivot, scale and tint") {
    const Json light = {{"id", "light"}, {"type", "sprite"}, {"asset", "effect.status_light"}, {"frame", 2}, {"tint", "#FF0000"}, {"transform", {{"position", {600, 400}}}}};
    const BLImage image = plain(Json::array({light})).render(0, 1920, 1080);
    CHECK(pixel(image, 600, 400) == kRed);
    CHECK(pixel(image, 600 + 33, 400) == kBackground);  // 128 pixels at scale 0.5 reach 32 units each way.
    CHECK(pixel(image, 664, 400) == kBackground);       // No neighbouring frame.
    Json off = light;
    off["frame"] = 0;
    CHECK(pixel(plain(Json::array({off})).render(0, 1920, 1080), 600, 400) == 0x460000);
}

TEST_CASE("the overlay layer ignores the camera") {
    Json project = studio_project();
    Json label = rect("label", 100, 100, 50, "#FF0000");
    label["stages"] = Json::array({"studio"});
    label["layer"] = "overlay";
    project["objects"] = Json::array({label});
    const Renderer renderer = renderer_for(project, studio_timeline());
    CHECK(pixel(renderer.render(0, 1920, 1080), 100, 100) == kRed);
    CHECK(pixel(renderer.render(65, 1920, 1080), 100, 100) == kRed);  // The monitor close-up.
}

TEST_CASE("a frame belongs to the shot that contains its time") {
    const Renderer renderer = renderer_for(studio_project(), studio_timeline());
    const CompiledProject& project = renderer.project();
    CHECK(project.frames == 90);
    CHECK(project.shot_at(frame_time(29, project.fps)).id == "wide");
    CHECK(project.shot_at(frame_time(30, project.fps)).id == "medium");
    CHECK(project.shot_at(frame_time(89, project.fps)).id == "monitor");
}

TEST_CASE("the camera never leaves the environment") {
    const Bounds bounds{-96, -54, 2112, 1188};
    const Camera corner = keep_inside({{0, 0}, 2.0}, bounds, 1920, 1080);
    CHECK(corner.center.x == 384.0);
    CHECK(corner.center.y == 216.0);
    CHECK(keep_inside({{960, 540}, 0.5}, bounds, 1920, 1080).zoom == 1920.0 / 2112.0);
}

TEST_CASE("text wraps between words and breaks at newlines") {
    BLFontFace face;
    REQUIRE(face.create_from_file((kRoot / "assets/fonts/Inter-Regular.ttf").string().c_str()) == BL_SUCCESS);
    BLFont font;
    font.create_from_face(face, 40.0f);
    TextData text;
    text.size = 40;
    text.line_height = 50;
    text.text = "one two three\n\nfour";
    CHECK(lay_out(font, text).lines.size() == 3);
    CHECK(lay_out(font, text).height == 150.0);
    text.max_width = measure(font, "one two") + 1;
    const TextLayout wrapped = lay_out(font, text);
    REQUIRE(wrapped.lines.size() == 4);
    CHECK(wrapped.lines[0].text == "one two");
    CHECK(wrapped.lines[1].text == "three");
    CHECK(wrapped.lines[2].text.empty());
}
