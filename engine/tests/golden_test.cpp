// Compares frames with approved images, and with themselves across thread counts and orders.
//
// On the compiler and system a hash was recorded for, the pixels must be identical. Elsewhere they must
// look the same: at least 45 dB PSNR against the approved PNG (SPEC.md section 3).
// tools/bless_golden.py records new images and hashes.
#include <algorithm>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <numeric>
#include <thread>

#include "support.h"

using namespace ae;
using namespace ae::test;

namespace {

#if defined(_MSC_VER)
constexpr const char* kPlatform = "windows-msvc";
#elif defined(_WIN32)
constexpr const char* kPlatform = "windows-gcc";
#else
constexpr const char* kPlatform = "linux-gcc";
#endif

double psnr(const BLImage& a, const BLImage& b) {
    BLImageData x;
    BLImageData y;
    a.get_data(&x);
    b.get_data(&y);
    double total = 0.0;
    for (int row = 0; row < x.size.h; ++row) {
        const auto* p = static_cast<const std::uint8_t*>(x.pixel_data) + row * x.stride;
        const auto* q = static_cast<const std::uint8_t*>(y.pixel_data) + row * y.stride;
        for (int i = 0; i < x.size.w * 4; ++i)
            if (i % 4 != 3) total += (p[i] - q[i]) * (p[i] - q[i]);
    }
    if (total == 0.0) return std::numeric_limits<double>::infinity();
    return 10.0 * std::log10(255.0 * 255.0 * 3.0 * x.size.w * x.size.h / total);
}

Renderer open_example(const std::string& name) {
    const fs::path folder = kRoot / "examples" / name;
    return renderer_for(read_json(folder / "project.json"), read_json(folder / "timeline/timeline.json"), folder);
}

}  // namespace

TEST_CASE("frames match the approved images") {
    Json golden = read_json(kRoot / "tests/golden/golden.json");
    const char* bless = std::getenv("AE_BLESS_GOLDEN");
    for (Json& entry : golden["frames"]) {
        const auto project = entry["project"].get<std::string>();
        const auto frame = entry["frame"].get<std::int64_t>();
        const fs::path file = kRoot / "tests/golden" / entry["image"].get<std::string>();
        const BLImage image = open_example(project).render(frame, 1920, 1080);
        if (bless) {
            // "image" approves a new look and drops the hashes of other systems; "hash" only adds this one's.
            if (std::string(bless) == "image") {
                REQUIRE(write_file_atomic(file, encode_png(image)));
                entry["hashes"] = Json::object();
            }
            entry["hashes"][kPlatform] = frame_hash(image);
            continue;
        }
        INFO(project << " frame " << frame << " hash " << frame_hash(image));
        if (entry["hashes"].contains(kPlatform)) CHECK(frame_hash(image) == entry["hashes"][kPlatform].get<std::string>());
        else WARN("No " << kPlatform << " hash is recorded for " << project << " frame " << frame << ". It is " << frame_hash(image));
        const auto png = read_file(file);
        REQUIRE(png);
        BLImage approved;
        REQUIRE(approved.read_from_data(png->data(), png->size()) == BL_SUCCESS);
        REQUIRE(approved.convert(BL_FORMAT_XRGB32) == BL_SUCCESS);
        CHECK(psnr(image, approved) >= 45.0);
    }
    if (bless) {
        const std::string text = golden.dump(2) + "\n";
        REQUIRE(write_file_atomic(kRoot / "tests/golden/golden.json", std::as_bytes(std::span(text))));
    }
}

TEST_CASE("thread count and frame order do not change a pixel") {
    // Every frame of the moving example is the exit check of Phase 2; character_demo is that of Phase 3.
    for (const auto& [name, every] : {std::pair{"studio_frame", 11}, std::pair{"pointer_demo", 11}, std::pair{"sprite_movement", 1}, std::pair{"character_demo", 5}}) {
        const Renderer renderer = open_example(name);
        std::vector<std::int64_t> frames;
        for (std::int64_t frame = 0; frame < renderer.project().frames; frame += every) frames.push_back(frame);

        const auto render_all = [&](unsigned threads, const std::vector<std::size_t>& order) {
            std::vector<std::string> hashes(frames.size());
            std::atomic<std::size_t> next = 0;
            std::vector<std::thread> workers;
            for (unsigned i = 0; i < threads; ++i)
                workers.emplace_back([&] {
                    for (std::size_t turn; (turn = next++) < order.size();) hashes[order[turn]] = frame_hash(renderer.render(frames[order[turn]], 1920, 1080));
                });
            for (std::thread& worker : workers) worker.join();
            return hashes;
        };
        std::vector<std::size_t> order(frames.size());
        std::iota(order.begin(), order.end(), std::size_t{0});
        const auto expected = render_all(1, order);
        CHECK(render_all(4, order) == expected);
        std::reverse(order.begin(), order.end());
        CHECK(render_all(1, order) == expected);
        for (std::size_t i = 0; i < order.size(); ++i) std::swap(order[i], order[(i * 7 + 3) % order.size()]);
        CHECK(render_all(8, order) == expected);
        CHECK(std::set<std::string>(expected.begin(), expected.end()).size() >= 2);  // The shots do differ.
    }
}
