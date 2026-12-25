// Sound in memory: 48 kHz stereo floats, the only form the mixer works in.
#pragma once

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace ae {

inline constexpr int kSampleRate = 48000;

struct Sound {
    std::vector<float> samples;  // Left, right, left, right ...

    std::size_t frames() const { return samples.size() / 2; }
};

// Reads WAV or OGG Vorbis at any sample rate. Mono plays on both sides; of more than two channels, the first two count.
std::optional<Sound> decode_sound(std::span<const std::byte> bytes);

// Changes the sample rate of interleaved sound with a windowed sinc filter.
std::vector<float> resample(std::span<const float> samples, int channels, int from_rate, int to_rate);

// A 24-bit WAV file.
std::vector<std::byte> encode_wav(const Sound& sound);

}  // namespace ae
