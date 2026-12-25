#include "audio/sound.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>

#define MA_NO_DEVICE_IO
#define MA_NO_ENGINE
#define MA_NO_NODE_GRAPH
#define MA_NO_RESOURCE_MANAGER
#define MA_NO_GENERATION
#define MA_NO_ENCODING
#define MA_NO_FLAC
#define MA_NO_MP3
#include "miniaudio.h"

#include "core/math.h"

namespace ae {
namespace {

constexpr int kZeroCrossings = 24;  // On each side of the filter's middle.
constexpr std::size_t kMaxFrames = 48000 * 60 * 30;

}  // namespace

std::vector<float> resample(std::span<const float> samples, int channels, int from_rate, int to_rate) {
    if (from_rate == to_rate) return {samples.begin(), samples.end()};
    const std::int64_t divisor = std::gcd(from_rate, to_rate);
    const std::int64_t up = to_rate / divisor;
    const std::int64_t down = from_rate / divisor;
    // Going down, the filter also removes what the lower rate cannot hold.
    const double cutoff = std::min(1.0, static_cast<double>(to_rate) / from_rate) * 0.95;
    const auto reach = static_cast<std::int64_t>(std::ceil(kZeroCrossings / cutoff));

    // One row of weights for each position an output sample can have between two input samples.
    const auto width = static_cast<std::size_t>(2 * reach);
    std::vector<float> weights(static_cast<std::size_t>(up) * width);
    for (std::int64_t phase = 0; phase < up; ++phase) {
        float* row = weights.data() + static_cast<std::size_t>(phase) * width;
        double total = 0.0;
        for (std::int64_t i = 0; i < 2 * reach; ++i) {
            const double x = static_cast<double>(i - reach + 1) - static_cast<double>(phase) / static_cast<double>(up);
            const double at = math::kPi * x * cutoff;
            const double sinc = std::fabs(at) < 1e-9 ? 1.0 : math::sin(at) / at;
            const double turn = math::kPi * x / static_cast<double>(reach);
            const double window = std::fabs(x) >= static_cast<double>(reach) ? 0.0 : 0.42 + 0.5 * math::cos(turn) + 0.08 * math::cos(2.0 * turn);
            row[i] = static_cast<float>(sinc * window);
            total += sinc * window;
        }
        for (std::size_t i = 0; i < width; ++i) row[i] = static_cast<float>(row[i] / total);
    }

    const auto count = static_cast<std::int64_t>(samples.size()) / channels;
    const std::int64_t out_count = (count * up + down - 1) / down;
    std::vector<float> out(static_cast<std::size_t>(out_count * channels));
    for (std::int64_t n = 0; n < out_count; ++n) {
        const std::int64_t first = n * down / up - reach + 1;
        const float* row = weights.data() + static_cast<std::size_t>(n * down % up) * width;
        for (int channel = 0; channel < channels; ++channel) {
            double sum = 0.0;
            for (std::int64_t i = std::max<std::int64_t>(0, -first); i < std::min(2 * reach, count - first); ++i)
                sum += static_cast<double>(samples[static_cast<std::size_t>((first + i) * channels + channel)]) * row[i];
            out[static_cast<std::size_t>(n * channels + channel)] = static_cast<float>(sum);
        }
    }
    return out;
}

std::optional<Sound> decode_sound(std::span<const std::byte> bytes) {
    ma_decoder decoder;
    const ma_decoder_config config = ma_decoder_config_init(ma_format_f32, 0, 0);  // As many channels and samples as the file has.
    if (ma_decoder_init_memory(bytes.data(), bytes.size(), &config, &decoder) != MA_SUCCESS) return std::nullopt;
    const int channels = static_cast<int>(decoder.outputChannels);
    const int rate = static_cast<int>(decoder.outputSampleRate);
    std::vector<float> samples;
    std::vector<float> block(static_cast<std::size_t>(4096 * channels));
    bool good = channels >= 1 && rate >= 4000 && rate <= 384000;
    while (good) {
        ma_uint64 read = 0;
        const ma_result result = ma_decoder_read_pcm_frames(&decoder, block.data(), 4096, &read);
        const auto fresh = static_cast<std::ptrdiff_t>(read) * channels;
        samples.insert(samples.end(), block.begin(), block.begin() + fresh);
        if (result != MA_SUCCESS || read == 0) {
            good = result == MA_SUCCESS || result == MA_AT_END;
            break;
        }
        good = samples.size() / static_cast<std::size_t>(channels) <= kMaxFrames;
    }
    ma_decoder_uninit(&decoder);
    if (!good || samples.empty()) return std::nullopt;

    Sound out;
    const std::size_t count = samples.size() / static_cast<std::size_t>(channels);
    out.samples.resize(count * 2);
    for (std::size_t i = 0; i < count; ++i)
        for (std::size_t side = 0; side < 2; ++side) {
            const float value = samples[i * static_cast<std::size_t>(channels) + (channels > 1 ? side : 0)];
            out.samples[i * 2 + side] = std::isfinite(value) ? std::clamp(value, -8.0f, 8.0f) : 0.0f;
        }
    out.samples = resample(out.samples, 2, rate, kSampleRate);
    return out;
}

std::vector<std::byte> encode_wav(const Sound& sound) {
    const auto size = static_cast<std::uint32_t>(sound.samples.size() * 3);
    std::vector<std::byte> out;
    out.reserve(44 + size);
    const auto text = [&](const char* tag) { for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::byte>(tag[i])); };
    const auto number = [&](std::uint32_t value, int bytes) { for (int i = 0; i < bytes; ++i) out.push_back(static_cast<std::byte>(value >> (8 * i) & 0xFF)); };
    text("RIFF"); number(36 + size + (size & 1), 4); text("WAVE");
    text("fmt "); number(16, 4); number(1, 2); number(2, 2); number(kSampleRate, 4); number(kSampleRate * 6, 4); number(6, 2); number(24, 2);
    text("data"); number(size, 4);
    for (const float sample : sound.samples) {
        const double scaled = std::floor(static_cast<double>(sample) * 8388608.0 + 0.5);
        number(static_cast<std::uint32_t>(static_cast<std::int32_t>(std::clamp(scaled, -8388608.0, 8388607.0))), 3);
    }
    if (size & 1) out.push_back(std::byte{0});
    return out;
}

}  // namespace ae
