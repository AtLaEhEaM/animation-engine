#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>

#include "core/files.h"
#include "core/hash.h"
#include "core/math.h"
#include "core/time.h"

using namespace ae;
using Catch::Approx;

TEST_CASE("math agrees with the C library") {
    for (int i = -20000; i <= 20000; ++i) {
        const double x = i * 0.0137;
        const auto near = [&](double value, double expected) { return std::fabs(value - expected) <= 4.0e-16; };
        if (!near(math::sin(x), std::sin(x)) || !near(math::cos(x), std::cos(x))) FAIL("sine or cosine is off at " << x);
        if (std::fabs(x) < 100 && math::exp(x) != Approx(std::exp(x)).epsilon(1e-15)) FAIL("exp is off at " << x);
        if (x > 0 && math::log(x) != Approx(std::log(x)).epsilon(1e-15).margin(1e-16)) FAIL("log is off at " << x);
        if (x > 0 && math::pow(x, 1.5) != Approx(std::pow(x, 1.5)).epsilon(1e-14)) FAIL("pow is off at " << x);
    }
    CHECK(math::sin(1.0e5) == Approx(std::sin(1.0e5)).margin(1e-11));
}

TEST_CASE("math handles the edges") {
    CHECK(math::sincos_degrees(90).sin == 1.0);
    CHECK(math::sincos_degrees(90).cos == 0.0);
    CHECK(math::sincos_degrees(-180).cos == -1.0);
    CHECK(math::sincos_degrees(720).sin == 0.0);
    CHECK(math::exp(0) == 1.0);
    CHECK(math::exp(-1000) == 0.0);
    CHECK(math::pow(0, 2) == 0.0);
    CHECK(math::pow(0, 0) == 1.0);
    CHECK(math::sin(std::nan("")) == 0.0);
}

TEST_CASE("time conversions are exact") {
    CHECK(frame_time(30, {30, 1}) == kTicksPerSecond);
    CHECK(frame_time(30000, {30000, 1001}) == 1001 * kTicksPerSecond);
    CHECK(ticks_from_ms(1000) == kTicksPerSecond);
    CHECK(frame_count(12000, {30, 1}) == 360);
    CHECK(frame_count(1001, {30, 1}) == 31);
    CHECK(frame_at(999, {30, 1}) == 29);
    CHECK(frame_at(1000, {30, 1}) == 30);
    for (const std::int64_t rate : {24, 25, 30, 60, 44100, 48000}) CHECK(kTicksPerSecond % rate == 0);
}

TEST_CASE("hashes match published values") {
    const std::string abc = "abc";
    CHECK(sha256_hex(std::as_bytes(std::span(abc))) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sha256_hex({}) == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    const std::string longer(1000, 'a');
    CHECK(sha256_hex(std::as_bytes(std::span(longer))) == "41edece42d63e8d9bf515a9ba6932e1c20cbc9f5a5d134645adb5db1b9737ea3");
    CHECK(xxh128_hex({}) == "99aa06d3014798d86001c324468d497f");
}

TEST_CASE("paths cannot leave a folder") {
    const fs::path root = fs::temp_directory_path() / "ae_path_test";
    fs::create_directories(root / "inside");
    CHECK(is_inside(root, root / "inside" / "new.png"));
    CHECK(is_inside(root, root));
    CHECK_FALSE(is_inside(root / "inside", root));
    CHECK_FALSE(is_inside(root, root / ".." / "other"));
    CHECK_FALSE(is_inside(root / "inside", fs::path(root).concat("inside2")));
    CHECK(has_reserved_name("audio/NUL"));
    CHECK(has_reserved_name("com1.txt"));
    CHECK_FALSE(has_reserved_name("audio/console.wav"));

    std::error_code no_links;
    fs::create_directory_symlink(fs::temp_directory_path(), root / "link", no_links);
    if (!no_links) CHECK_FALSE(is_inside(root, root / "link" / "x"));  // Windows allows links only in developer mode.
    fs::remove_all(root);
}

TEST_CASE("paths keep characters outside English") {
    const std::string name = "\xD8\xA7\xD8\xB1\xD8\xAF\xD9\x88 \xC3\xA9";
    CHECK(path_to_utf8(path_from_utf8(name)) == name);
    const fs::path folder = fs::temp_directory_path() / path_from_utf8("ae_" + name);
    const std::string text = "hello";
    REQUIRE(write_file_atomic(folder / "a.txt", std::as_bytes(std::span(text))));
    CHECK(as_text(*read_file(folder / "a.txt")) == text);
    fs::remove_all(folder);
}
