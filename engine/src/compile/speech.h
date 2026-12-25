// What a dialogue line sounds like, as far as the picture needs to know: when each mouth shape is due and
// how loud the voice is.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "core/json_doc.h"

namespace ae {

struct Wav {
    double duration_ms = 0.0;
    std::span<const std::byte> samples;  // The whole data chunk.
    int channels = 0;
    int rate = 0;
    int bits = 0;
    bool floating = false;
};
std::optional<Wav> read_wav(std::span<const std::byte> bytes);

inline constexpr std::int64_t kLoudnessWindowMs = 20;
// One value from 0 to 1 per window, relative to the loudest one. Empty if the file is silent, as stand-in
// recordings are, or its samples are of a kind that is not measured.
std::vector<double> loudness(const Wav& wav);

struct MouthCue {
    std::int64_t start_ms = 0;  // From the start of the line.
    std::int64_t end_ms = 0;
    std::string shape;          // One of the eight shapes of speech.
};

struct SpokenWord {
    std::string text;
    std::int64_t start_ms = 0;  // From the start of the line.
    std::int64_t end_ms = 0;
};

struct Speech {
    std::vector<SpokenWord> words;
    std::vector<MouthCue> cues;  // In order, without overlaps. The mouth rests in between.
    std::vector<std::int64_t> beats;  // Starts of the words that gestures follow.
    std::vector<double> loudness;
};

// From an alignment that is already valid. Uses phoneme times if there are any, otherwise letters.
Speech read_speech(const Json& alignment);

// The mouth shape of a phoneme, in IPA or ARPAbet. Empty for silence and marks.
std::string_view shape_of_phoneme(std::string_view symbol);

}  // namespace ae
