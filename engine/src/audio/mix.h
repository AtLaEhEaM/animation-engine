// Puts voices, sounds and music together (SPEC.md section 12).
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "audio/sound.h"
#include "compile/library.h"
#include "compile/project.h"

namespace ae {

// Everything the mixer needs. Times are in samples per side at 48 kHz.
struct MixPlan {
    struct Item {
        std::string id;
        std::shared_ptr<const Sound> sound;
        std::int64_t start = 0;
        double gain_db = 0.0;
        double pan = 0.0;  // -1 is left, 1 is right.
    };
    struct Music {
        Item item;
        std::int64_t length = 0;
        bool loop = false;
        std::int64_t fade_in = 0;
        std::int64_t fade_out = 0;
    };
    std::int64_t length = 0;
    std::vector<Item> voices;
    std::vector<Item> sounds;
    std::vector<Music> music;

    double duck_db = 0.0;
    std::int64_t duck_attack = 1;
    std::int64_t duck_release = 1;
    double loudness_lufs = -14.0;
    double true_peak_db = -1.0;
};

// Reads the project's audio files. Reports those that cannot be decoded and gives nothing then.
std::optional<MixPlan> plan_mix(const ValidProject& valid, const Library& library, Diagnostics& diagnostics);

// Gain of the music in dB at each sample. It is down before a voice starts and until it ends, and stays
// down in pauses too short to come back up.
std::vector<float> duck_curve(const MixPlan& plan);

struct MixedSound {
    Sound sound;
    bool silent = false;  // Nothing to hear, so the levels below mean nothing.
    double loudness_lufs = -200.0;
    double true_peak_db = -200.0;
    double gain_db = 0.0;       // The one gain for the whole mix.
    double limiter_db = 0.0;    // The most the limiter took away, as a negative number.
};
MixedSound mix(const MixPlan& plan);

}  // namespace ae
