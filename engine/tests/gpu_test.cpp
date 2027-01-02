// The GPU must draw what the CPU draws. Without a real graphics card these tests use a software driver if
// there is one, and are skipped if not, unless AE_REQUIRE_GPU says that one must be there.
#include <algorithm>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <cstdlib>
#include <numeric>
#include <set>
#include <thread>

#include "render/compare.h"
#include "render/gpu_canvas.h"
#include "support.h"

using namespace ae;
using namespace ae::test;

namespace {

std::shared_ptr<GpuDevice> graphics() {
    std::string why_not;
    auto device = GpuDevice::open(true, why_not);
    if (!device && std::getenv("AE_REQUIRE_GPU")) FAIL("No graphics driver: " << why_not);
    if (!device) SKIP("No graphics driver: " << why_not);
    return device;
}

template <typename Draw>
std::pair<BLImage, BLImage> both(const std::shared_ptr<GpuDevice>& device, int width, int height, const Draw& draw) {
    const BLRgba32 background(0xFF10151Cu);
    BLImage cpu(width, height, BL_FORMAT_XRGB32);
    CpuCanvas on_cpu(cpu, background);
    draw(on_cpu);
    on_cpu.finish();
    GpuCanvas on_gpu(width, height, background);
    draw(on_gpu);
    GpuSession session(device);
    return {cpu, session.draw(on_gpu.finish())};
}

}  // namespace

TEST_CASE("the GPU draws the approved frames like the CPU") {
    const auto device = graphics();
    INFO(device->name() << ", " << device->interface_name() << ", " << device->driver());
    const Json golden = read_json(kRoot / "tests/golden/golden.json");
    std::string open;
    std::optional<Renderer> cpu;
    std::optional<Renderer> gpu;
    for (const Json& entry : golden["frames"]) {
        const auto project = entry["project"].get<std::string>();
        const auto frame = entry["frame"].get<std::int64_t>();
        if (open != project) {
            cpu.emplace(open_example(project));
            gpu.emplace(open_example(project, device));
            open = project;
        }
        const BLImage want = full_size(*cpu, frame);
        const BLImage got = full_size(*gpu, frame);
        if (const char* folder = std::getenv("AE_SAVE_GPU")) {
            const std::string name = project + "_" + std::to_string(frame);
            write_file_atomic(path_from_utf8(folder) / (name + "_cpu.png"), encode_png(want));
            write_file_atomic(path_from_utf8(folder) / (name + "_gpu.png"), encode_png(got));
        }
        const Difference difference = compare(want, got);
        INFO(project << " frame " << frame << ": " << difference.psnr << " dB, largest " << difference.largest << ", over 8: " << difference.share_over_8 * 100.0 << "%");
        if (std::getenv("AE_SAVE_GPU")) WARN("measured");
        CHECK(difference.psnr >= 45.0);
        // Rounding on the pixels along edges. The outlined characters have many: 0.11% in a close-up.
        CHECK(difference.share_over_8 < 0.002);
    }
}

TEST_CASE("the GPU draws a frame the same way every time") {
    const auto device = graphics();
    for (const auto& [name, every] : {std::pair{"studio_frame", 9}, std::pair{"sprite_movement", 7}, std::pair{"character_demo", 20}, std::pair{"visuals_demo", 37}, std::pair{"vertical_demo", 17}}) {
        const Renderer renderer = open_example(name, device);
        std::vector<std::int64_t> frames;
        for (std::int64_t frame = 0; frame < renderer.project().frames; frame += every) frames.push_back(frame);
        const auto draw_all = [&](const Renderer& with, unsigned threads, bool backwards) {
            std::vector<std::string> hashes(frames.size());
            std::atomic<std::size_t> next = 0;
            std::vector<std::thread> workers;
            for (unsigned i = 0; i < threads; ++i)
                workers.emplace_back([&] {
                    for (std::size_t turn; (turn = next++) < frames.size();) {
                        const std::size_t which = backwards ? frames.size() - 1 - turn : turn;
                        hashes[which] = frame_hash(full_size(with, frames[which]));
                    }
                });
            for (std::thread& worker : workers) worker.join();
            return hashes;
        };
        const auto expected = draw_all(renderer, 1, false);
        CHECK(draw_all(renderer, 1, true) == expected);
        CHECK(draw_all(renderer, 6, false) == expected);
        CHECK(draw_all(open_example(name, device), 2, true) == expected);
    }
}

TEST_CASE("filters redraw the whole picture, the same way every time") {
    const auto device = graphics();
    const Renderer plain = open_example("vertical_demo", device);
    const auto with = [&](Json filters) {
        const fs::path folder = kRoot / "examples/vertical_demo";
        Json project = read_json(folder / "project.json");
        project["filters"] = std::move(filters);
        return renderer_for(project, read_json(folder / "timeline/timeline.json"), folder, device);
    };
    const Renderer drawn = with(Json::array({"hand_drawn"}));
    const Renderer dots = with(Json::array({"dots"}));
    const Renderer both = with(Json::array({"hand_drawn", "dots"}));
    const BLImage before = full_size(plain, 60);
    std::set<std::string> different{frame_hash(before)};
    for (const Renderer* each : {&drawn, &dots, &both}) {
        const BLImage image = full_size(*each, 60);
        CHECK(frame_hash(full_size(*each, 60)) == frame_hash(image));
        CHECK(different.insert(frame_hash(image)).second);
        CHECK(compare(before, image).psnr < 30.0);
        // What is drawn has not changed, so a still picture is still found.
        CHECK(each->content_hash(60, 540, 960) == drawn.content_hash(60, 540, 960));
    }
    // The plain renderer shares the card, and must not see anything of the filters.
    CHECK(frame_hash(full_size(plain, 60)) == frame_hash(before));
}

TEST_CASE("both backends draw every kind of call alike") {
    const auto device = graphics();
    // A checked image whose pixels are easy to tell apart, and one that is see-through.
    BLImage picture(64, 48, BL_FORMAT_PRGB32);
    BLImageData data;
    picture.make_mutable(&data);
    for (int y = 0; y < 48; ++y)
        for (int x = 0; x < 64; ++x) {
            const bool on = ((x / 8) + (y / 8)) % 2 == 0;
            reinterpret_cast<std::uint32_t*>(static_cast<std::byte*>(data.pixel_data) + y * data.stride)[x] = on ? 0xFF20C0F0u : 0x80402010u;
        }
    const BLMatrix2D none = BLMatrix2D::make_identity();
    const auto turned = [](double degrees, double x, double y) {
        BLMatrix2D m = BLMatrix2D::make_rotation(degrees * 3.14159265358979 / 180.0);
        m.post_translate(x, y);
        return m;
    };
    BLPath star;  // Crosses itself, so it shows the fill rule.
    for (int i = 0; i < 5; ++i) {
        const BLPoint p = BLMatrix2D::make_rotation(i * 4.0 * 3.14159265358979 / 5.0).map_point(0.0, -90.0);
        if (i == 0) star.move_to(p);
        else star.line_to(p);
    }
    star.close();
    BLPath ring;
    ring.add_circle(BLCircle(0.0, 0.0, 70.0));
    ring.add_circle(BLCircle(0.0, 0.0, 45.0), BL_GEOMETRY_DIRECTION_CCW);

    const auto check = [&](const char* what, const auto& draw, double wanted = 45.0) {
        const auto [cpu, gpu] = both(device, 640, 360, draw);
        const Difference difference = compare(cpu, gpu);
        INFO(what << ": " << difference.psnr << " dB, largest " << difference.largest);
        CHECK(difference.psnr >= wanted);
        BLImage empty(640, 360, BL_FORMAT_XRGB32);
        CpuCanvas(empty, BLRgba32(0xFF10151Cu)).finish();
        CHECK(compare(cpu, empty).psnr < 45.0);  // Something was drawn.
    };
    check("paths", [&](Canvas& c) {
        c.fill(turned(10.0, 120.0, 120.0), star, BLRgba32(0xFFEDB93Au));
        c.fill(turned(0.0, 320.3, 180.6), ring, BLRgba32(0x805CC8FFu));
        c.stroke(turned(25.0, 500.0, 200.0), star, 7.5, BLRgba32(0xFFD0453Fu));
        c.stroke(none, star, 0.6, BLRgba32(0xFFFFFFFFu));
    });
    check("a layer cut to a circle", [&](Canvas& c) {
        BLPath glass;
        glass.add_circle(BLCircle(300.4, 170.7, 110.0));
        c.begin_layer();
        c.fill(none, BLRect(0.0, 0.0, 640.0, 360.0), BLRgba32(0xFF1A222Du));
        c.fill(turned(10.0, 320.0, 200.0), star, BLRgba32(0xFFEDB93Au));
        c.end_layer(glass);
        c.stroke(none, glass, 6.0, BLRgba32(0xFF5CC8FFu));
    });
    check("rectangles that end inside pixels", [&](Canvas& c) {
        c.fill(none, BLRect(20.25, 30.5, 200.5, 0.4), BLRgba32(0xFFFFFFFFu));
        c.fill(none, BLRect(40.3, 60.7, 100.1, 80.9), BLRgba32(0xC04FB286u));
        c.fill(turned(33.0, 400.0, 180.0), BLRect(-60.0, -40.0, 120.0, 80.0), BLRgba32(0xFF8A4FD0u));
        c.fill(turned(3.0, 240.0, 280.0), BLRoundRect(-60.0, -40.0, 120.0, 80.0, 18.0), BLRgba32(0xFF8A4FD0u));
    });
    check("images", [&](Canvas& c) {
        c.image(none, BLRect(10.0, 10.0, 64.0, 48.0), picture, BLRectI(0, 0, 64, 48), std::nullopt);
        c.image(none, BLRect(100.0, 20.0, 256.0, 192.0), picture, BLRectI(0, 0, 64, 48), std::nullopt);
        c.image(turned(20.0, 450.0, 60.0), BLRect(0.0, 0.0, 128.0, 96.0), picture, BLRectI(16, 8, 32, 24), Color{0xC0FF8040u});
        c.soft_image(BLRect(0.0, 200.0, 300.0, 160.0), picture);
    });
    check("clips and layers", [&](Canvas& c) {
        c.push_clip(none, BLRect(50.0, 40.0, 220.0, 200.0));
        c.push_clip(none, BLRect(100.0, 0.0, 500.0, 150.0));
        c.fill(none, BLRect(0.0, 0.0, 640.0, 360.0), BLRgba32(0xFF2B6E55u));
        c.begin_layer();
        c.fill(turned(0.0, 200.0, 120.0), star, BLRgba32(0xFFEDB93Au));
        c.begin_layer();
        c.fill(turned(0.0, 230.0, 120.0), star, BLRgba32(0xFFD0453Fu));
        c.fill(turned(0.0, 260.0, 120.0), ring, BLRgba32(0xFFFFFFFFu));
        c.end_layer(0.5);
        c.end_layer(0.7);
        c.pop_clip();
        c.pop_clip();
        c.begin_layer();
        c.fill(none, BLRect(0.0, 0.0, 640.0, 360.0), BLRgba32(0xFF55308Au));
        c.image(none, BLRect(380.0, 100.0, 200.0, 150.0), picture, BLRectI(0, 0, 64, 48), std::nullopt);
        const BLPoint corners[4] = {{380.0, 90.0}, {600.0, 130.0}, {570.0, 320.0}, {350.0, 270.0}};
        c.end_layer(corners);
        c.begin_layer();
        c.end_layer(0.5);
    });
    check("shapes far larger than the frame", [&](Canvas& c) {
        BLMatrix2D huge = turned(12.0, 300.0, 200.0);
        huge.scale(30000.0);
        c.fill(huge, BLRect(0.0, 0.0, 30.0, 30.0), BLRgba32(0xFF8E2A2Au));
        BLPath circle;
        circle.add_circle(BLCircle(-90000.0, 180.0, 90200.0));
        c.fill(none, circle, BLRgba32(0x80FBE08Au));
    });
    check("more layers and masks than fit on one page", [&](Canvas& c) {
        BLPath nearly_all;
        nearly_all.add_circle(BLCircle(320.0, 180.0, 400.0));
        for (int i = 0; i < 90; ++i) {
            c.begin_layer();
            c.fill(none, nearly_all, BLRgba32(0xFF000000u | static_cast<std::uint32_t>(i * 2654435)));
            c.fill(turned(i * 4.0, 320.0, 180.0), star, BLRgba32(0xFFFFFFFFu));
            c.end_layer(0.1);
        }
    }, 40.0);  // Each of the 90 blends rounds to 8 bits, and the two round differently.
}

TEST_CASE("GPU edges are as smooth as CPU edges") {
    const auto device = graphics();
    // The truth is the same picture drawn 16 times larger and averaged.
    constexpr int kSize = 256;
    constexpr int kTimes = 16;
    BLPath blob;
    blob.add_ellipse(BLEllipse(128.3, 127.6, 101.4, 60.2));
    BLPath line;
    line.move_to(12.0, 20.0);
    line.cubic_to(90.0, 260.0, 160.0, -40.0, 245.0, 231.0);
    const auto draw = [&](Canvas& c, double scale) {
        const BLMatrix2D at = BLMatrix2D::make_scaling(scale);
        c.fill(at, blob, BLRgba32(0xFF808080u));
        c.stroke(at, line, 3.0, BLRgba32(0xFFFFFFFFu));
    };
    BLImage large(kSize * kTimes, kSize * kTimes, BL_FORMAT_XRGB32);
    CpuCanvas on_large(large, BLRgba32(0xFF10151Cu));
    draw(on_large, kTimes);
    on_large.finish();
    BLImage truth(kSize, kSize, BL_FORMAT_XRGB32);
    BLImageData from;
    BLImageData to;
    large.get_data(&from);
    truth.make_mutable(&to);
    for (int y = 0; y < kSize; ++y)
        for (int x = 0; x < kSize * 4; ++x) {
            int sum = 0;
            for (int i = 0; i < kTimes * kTimes; ++i)
                sum += static_cast<const std::uint8_t*>(from.pixel_data)[(y * kTimes + i / kTimes) * from.stride + (x / 4 * kTimes + i % kTimes) * 4 + x % 4];
            static_cast<std::uint8_t*>(to.pixel_data)[y * to.stride + x] = static_cast<std::uint8_t>((sum + kTimes * kTimes / 2) / (kTimes * kTimes));
        }
    const auto [cpu, gpu] = both(device, kSize, kSize, [&](Canvas& c) { draw(c, 1.0); });
    const Difference by_cpu = compare(truth, cpu);
    const Difference by_gpu = compare(truth, gpu);
    INFO("CPU " << by_cpu.psnr << " dB, largest " << by_cpu.largest << ". GPU " << by_gpu.psnr << " dB, largest " << by_gpu.largest);
    if (std::getenv("AE_SAVE_GPU")) WARN("measured");
    CHECK(by_gpu.psnr >= by_cpu.psnr);
    CHECK(by_gpu.psnr >= 45.0);
}
