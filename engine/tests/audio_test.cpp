// Sound: decoding, sample rates, loudness, the limiter and the mixer.
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <numbers>

#include "audio/loudness.h"
#include "audio/mix.h"
#include "export/render_job.h"
#include "support.h"

using namespace ae;
using namespace ae::test;
using Catch::Approx;

namespace {

Sound tone(double frequency, double level, double seconds, bool both = true) {
    Sound out;
    for (int i = 0; i < static_cast<int>(seconds * kSampleRate); ++i) {
        const auto sample = static_cast<float>(level * std::sin(2.0 * std::numbers::pi * frequency * i / kSampleRate));
        out.samples.push_back(sample);
        out.samples.push_back(both ? sample : 0.0f);
    }
    return out;
}

std::shared_ptr<const Sound> shared(Sound sound) { return std::make_shared<const Sound>(std::move(sound)); }

double level_db(const Sound& sound, double from_s, double to_s) {
    double total = 0.0;
    const auto first = static_cast<std::size_t>(from_s * kSampleRate);
    const auto last = static_cast<std::size_t>(to_s * kSampleRate);
    for (std::size_t i = first; i < last; ++i) total += static_cast<double>(sound.samples[i * 2]) * sound.samples[i * 2];
    return gain_to_db(std::sqrt(total / static_cast<double>(last - first)));
}

}  // namespace

TEST_CASE("loudness follows BS.1770") {
    // The standard's own reference: a full-scale 997 Hz tone on one side is -3.01 LUFS.
    CHECK(*integrated_loudness(tone(997.0, 1.0, 5.0, false)) == Approx(-3.01).margin(0.02));
    CHECK(*integrated_loudness(tone(997.0, 1.0, 5.0)) == Approx(0.0).margin(0.02));
    CHECK(*integrated_loudness(tone(997.0, db_to_gain(-23.0), 5.0)) == Approx(-23.0).margin(0.02));
    // Pauses do not count.
    Sound with_pause = tone(997.0, 0.1, 5.0);
    const double before = *integrated_loudness(with_pause);
    with_pause.samples.resize(with_pause.samples.size() * 3, 0.0f);
    CHECK(*integrated_loudness(with_pause) == Approx(before).margin(0.2));
    CHECK_FALSE(integrated_loudness(Sound{std::vector<float>(kSampleRate * 4, 0.0f)}));
    CHECK_FALSE(integrated_loudness(tone(997.0, 0.5, 0.3)));
    CHECK_FALSE(integrated_loudness(Sound{}));
}

TEST_CASE("true peak sees between the samples") {
    // At a quarter of the sample rate, with a shift of 45 degrees, every sample is 3 dB below the real peak.
    Sound sound;
    for (int i = 0; i < 4800; ++i) {
        const auto sample = static_cast<float>(std::sin(std::numbers::pi / 2.0 * i + std::numbers::pi / 4.0));
        sound.samples.insert(sound.samples.end(), {sample, sample});
    }
    CHECK(gain_to_db(true_peak(sound)) == Approx(0.0).margin(0.3));
    CHECK(true_peak(Sound{}) == 0.0);
}

TEST_CASE("the limiter holds the ceiling and leaves the rest alone") {
    Sound sound = tone(220.0, 0.3, 2.0);
    for (std::size_t i = 48000; i < 48200; ++i) sound.samples[i * 2] = i % 2 == 0 ? 1.9f : -1.7f;
    const Sound original = sound;
    const double smallest = limit(sound, 0.8);
    CHECK(true_peak(sound) <= 0.8 * 1.01);
    CHECK(smallest < 0.5);
    for (std::size_t i = 0; i < 40000 * 2; ++i) REQUIRE(sound.samples[i] == original.samples[i]);
    Sound quiet = tone(220.0, 0.3, 0.5);
    const Sound same = quiet;
    CHECK(limit(quiet, 0.8) == 1.0);
    CHECK(quiet.samples == same.samples);
    Sound nothing;
    CHECK(limit(nothing, 0.8) == 1.0);
}

TEST_CASE("changing the sample rate keeps a tone and its length") {
    for (const int rate : {8000, 24000, 44100, 96000}) {
        std::vector<float> samples;
        for (int i = 0; i < rate; ++i) samples.push_back(static_cast<float>(0.5 * std::sin(2.0 * std::numbers::pi * 1000.0 * i / rate)));
        const std::vector<float> out = resample(samples, 1, rate, kSampleRate);
        REQUIRE(out.size() == static_cast<std::size_t>(kSampleRate));
        for (std::size_t i = 2000; i < out.size() - 2000; ++i) REQUIRE(std::fabs(out[i] - 0.5 * std::sin(2.0 * std::numbers::pi * 1000.0 * static_cast<double>(i) / kSampleRate)) < 0.002);
    }
}

TEST_CASE("sound files are read and written") {
    const Sound sound = tone(440.0, 0.5, 0.5);
    const auto wav = encode_wav(sound);
    const auto back = decode_sound(wav);
    REQUIRE(back);
    REQUIRE(back->samples.size() == sound.samples.size());
    for (std::size_t i = 0; i < sound.samples.size(); ++i) REQUIRE(std::fabs(back->samples[i] - sound.samples[i]) < 1e-6);
    // The music is OGG Vorbis and must come out at its exact length, or its loop would stumble.
    const auto music = read_file(kRoot / "assets/audio/groove_120.ogg");
    REQUIRE(music);
    const auto decoded = decode_sound(*music);
    REQUIRE(decoded);
    CHECK(decoded->frames() == 32u * kSampleRate);
    // Broken files give nothing and do not crash.
    for (std::size_t keep = 0; keep < 200; keep += 7) decode_sound(std::span(wav).first(keep));
    auto damaged = *music;
    for (std::size_t i = 5000; i < damaged.size(); i += 997) damaged[i] ^= std::byte{0x5A};
    decode_sound(damaged);
    CHECK_FALSE(decode_sound(std::as_bytes(std::span("this is not a sound file at all, whatever its name says"))));
}

TEST_CASE("music goes down before a voice and comes back after it") {
    MixPlan plan;
    plan.length = 6 * kSampleRate;
    plan.duck_db = -12.0;
    plan.duck_attack = kSampleRate / 10;
    plan.duck_release = kSampleRate / 2;
    const auto voice = shared(tone(300.0, 0.0, 1.0));  // Silent, so that only the music is measured.
    plan.voices = {{"a", voice, 2 * kSampleRate, 0.0, 0.0}, {"b", voice, 3 * kSampleRate + kSampleRate / 4, 0.0, 0.0}};
    const auto curve = duck_curve(plan);
    REQUIRE(curve.size() == static_cast<std::size_t>(plan.length));
    const auto at = [&](double seconds) { return curve[static_cast<std::size_t>(seconds * kSampleRate)]; };
    CHECK(at(1.85) == 0.0f);
    CHECK(at(1.95) == Approx(-6.0).margin(0.1));
    CHECK(at(2.0) == -12.0f);
    CHECK(at(3.1) == -12.0f);  // The pause between the lines is too short to come back up.
    CHECK(at(4.2) == -12.0f);
    CHECK(at(4.5) == Approx(-6.0).margin(0.1));
    CHECK(at(4.8) == 0.0f);

    plan.music = {{{"m", shared(tone(500.0, 0.1, 1.0)), 0, 0.0, 0.0}, plan.length, true, 0, 0}};
    const MixedSound out = mix(plan);
    CHECK(level_db(out.sound, 2.5, 3.0) - level_db(out.sound, 0.5, 1.0) == Approx(-12.0).margin(0.1));
    CHECK(level_db(out.sound, 5.0, 5.5) == Approx(level_db(out.sound, 0.5, 1.0)).margin(0.1));  // It repeats.
}

TEST_CASE("the mix has the loudness and peak the project asks for") {
    MixPlan plan;
    plan.length = 5 * kSampleRate;
    plan.loudness_lufs = -14.0;
    plan.true_peak_db = -1.0;
    Sound voice = tone(300.0, 0.05, 3.0);
    for (std::size_t i = 0; i < voice.frames(); i += 12000) voice.samples[i * 2] = 0.9f;  // Clicks far above the rest.
    plan.voices = {{"a", shared(voice), kSampleRate / 2, 0.0, 0.0}};
    plan.sounds = {{"b", shared(tone(800.0, 0.05, 0.5)), 4 * kSampleRate, 0.0, 1.0}};
    const MixedSound out = mix(plan);
    CHECK_FALSE(out.silent);
    CHECK(out.sound.frames() == static_cast<std::size_t>(plan.length));
    CHECK(out.loudness_lufs == Approx(-14.0).margin(0.1));
    CHECK(out.true_peak_db <= -0.99);
    CHECK(out.limiter_db < -1.0);
    // The second sound is on the right only.
    CHECK(level_db(out.sound, 4.1, 4.4) < -150.0);
    CHECK(mix(plan).sound.samples == out.sound.samples);

    MixPlan nothing;
    nothing.length = kSampleRate;
    CHECK(mix(nothing).silent);
}

TEST_CASE("the mixer reads a whole project") {
    const fs::path folder = kRoot / "examples/memory_leak";
    Diagnostics diagnostics;
    const auto valid = validate_project(folder, library(), diagnostics);
    REQUIRE(valid);
    const auto plan = plan_mix(*valid, library(), diagnostics);
    REQUIRE(plan);
    const Json timeline = read_json(folder / "timeline/timeline.json");
    CHECK(plan->voices.size() == timeline["audio"]["dialogue"].size());
    CHECK(plan->sounds.size() > timeline["audio"]["sfx"].size());  // Footsteps come from events.
    const MixedSound out = mix(*plan);
    CHECK(out.loudness_lufs == Approx(-14.0).margin(0.2));
    CHECK(out.true_peak_db <= -0.95);
    CHECK(out.limiter_db > -9.0);

    // Without effects and music only the voices are left, as loud as the whole mix.
    MixPlan spoken = *plan;
    spoken.sounds.clear();
    spoken.music.clear();
    const MixedSound voices = mix_project(*valid, library(), diagnostics, false, false);
    CHECK(voices.sound.samples == mix(spoken).sound.samples);
    CHECK(voices.sound.frames() == out.sound.frames());
    CHECK(voices.loudness_lufs == Approx(-14.0).margin(0.2));
    CHECK(mix_project(*valid, library(), diagnostics, true, false).sound.samples != mix_project(*valid, library(), diagnostics, false, true).sound.samples);
}
