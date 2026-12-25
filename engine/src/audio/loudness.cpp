#include "audio/loudness.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <deque>

#include "core/math.h"

namespace ae {
namespace {

struct Biquad {
    double b0, b1, b2, a1, a2;
    double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
    double next(double x) {
        const double y = b0 * x + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1;
        x1 = x;
        y2 = y1;
        y1 = y;
        return y;
    }
};
// The standard's two filters for 48 kHz: the effect of a head, then less bass.
constexpr Biquad kHead{1.53512485958697, -2.69169618940638, 1.19839281085285, -1.69065929318241, 0.73248077421585};
constexpr Biquad kLowCut{1.0, -2.0, 1.0, -1.99004745483398, 0.99007225036621};

constexpr std::size_t kStep = kSampleRate / 10;  // Blocks of 0.4 s start every 0.1 s.

constexpr int kTaps = 24;
// Weights for the three points between two samples.
const std::array<std::array<float, kTaps>, 3>& between() {
    static const auto table = [] {
        std::array<std::array<float, kTaps>, 3> out{};
        for (int phase = 0; phase < 3; ++phase) {
            double total = 0.0;
            std::array<double, kTaps> row{};
            for (int i = 0; i < kTaps; ++i) {
                const double x = i - (kTaps / 2 - 1) - (phase + 1) / 4.0;
                const double turn = math::kPi * x / (kTaps / 2);
                row[static_cast<std::size_t>(i)] = math::sin(math::kPi * x) / (math::kPi * x) * (0.42 + 0.5 * math::cos(turn) + 0.08 * math::cos(2.0 * turn));
                total += row[static_cast<std::size_t>(i)];
            }
            for (std::size_t i = 0; i < kTaps; ++i) out[static_cast<std::size_t>(phase)][i] = static_cast<float>(row[i] / total);
        }
        return out;
    }();
    return table;
}

// The highest level at each sample or between it and the next one, of both sides.
std::vector<float> peaks(const Sound& sound) {
    const auto& table = between();
    const auto count = static_cast<std::ptrdiff_t>(sound.frames());
    std::vector<float> out(sound.frames());
    for (std::ptrdiff_t n = 0; n < count; ++n) {
        const std::ptrdiff_t first = n - (kTaps / 2 - 1);
        const std::ptrdiff_t from = std::max<std::ptrdiff_t>(0, -first);
        const std::ptrdiff_t to = std::min<std::ptrdiff_t>(kTaps, count - first);
        float highest = 0.0f;
        for (std::ptrdiff_t side = 0; side < 2; ++side) {
            const float* samples = sound.samples.data() + side;
            highest = std::max(highest, std::fabs(samples[n * 2]));
            for (const auto& row : table) {
                float sum = 0.0f;
                for (std::ptrdiff_t i = from; i < to; ++i) sum += samples[(first + i) * 2] * row[static_cast<std::size_t>(i)];
                highest = std::max(highest, std::fabs(sum));
            }
        }
        out[static_cast<std::size_t>(n)] = highest;
    }
    return out;
}

}  // namespace

double db_to_gain(double db) { return math::exp(db * 0.11512925464970229); }  // ln(10) / 20
double gain_to_db(double gain) { return gain > 1e-10 ? math::log(gain) * 8.685889638065035 : -200.0; }

std::optional<double> integrated_loudness(const Sound& sound) {
    std::vector<double> steps(sound.frames() / kStep, 0.0);  // Energy of each 0.1 s, both sides together.
    for (std::size_t side = 0; side < 2; ++side) {
        Biquad head = kHead;
        Biquad low_cut = kLowCut;
        for (std::size_t n = 0; n < steps.size() * kStep; ++n) {
            const double y = low_cut.next(head.next(sound.samples[n * 2 + side]));
            steps[n / kStep] += y * y;
        }
    }
    std::vector<double> blocks;
    for (std::size_t i = 0; i + 4 <= steps.size(); ++i) blocks.push_back((steps[i] + steps[i + 1] + steps[i + 2] + steps[i + 3]) / (4.0 * kStep));
    const auto loudness = [](double energy) { return energy > 1e-20 ? -0.691 + 4.342944819032518 * math::log(energy) : -200.0; };
    const auto mean_above = [&](double gate) {
        double total = 0.0;
        int count = 0;
        for (const double block : blocks)
            if (loudness(block) > gate) {
                total += block;
                ++count;
            }
        return count > 0 ? total / count : 0.0;
    };
    const double loud_enough = mean_above(-70.0);
    if (loud_enough == 0.0) return std::nullopt;
    return loudness(mean_above(std::max(-70.0, loudness(loud_enough) - 10.0)));
}

double true_peak(const Sound& sound) {
    const std::vector<float> all = peaks(sound);
    return all.empty() ? 0.0 : *std::max_element(all.begin(), all.end());
}

double limit(Sound& sound, double ceiling) {
    constexpr std::ptrdiff_t kReach = kSampleRate / 200;  // 5 ms on each side.
    constexpr double kRelease = 0.99979168836;            // Per sample: e^(-1 / 4800), so 0.1 s.
    const std::vector<float> level = peaks(sound);
    const auto count = static_cast<std::ptrdiff_t>(level.size());
    std::vector<double> gain(level.size(), 1.0);
    for (std::ptrdiff_t n = 0; n < count; ++n) {
        const double needed = level[static_cast<std::size_t>(n)] > ceiling ? ceiling / level[static_cast<std::size_t>(n)] : 1.0;
        // A peak after sample n also depends on sample n + 1.
        gain[static_cast<std::size_t>(n)] = std::min(gain[static_cast<std::size_t>(n)], needed);
        if (n + 1 < count) gain[static_cast<std::size_t>(n + 1)] = needed;
    }

    // The smallest gain within reach, then a slow way back up. The average below then never passes a needed gain.
    std::vector<double> lowest(level.size());
    std::deque<std::ptrdiff_t> window;
    for (std::ptrdiff_t n = -kReach; n < count; ++n) {
        if (const std::ptrdiff_t fresh = n + kReach; fresh < count) {
            while (!window.empty() && gain[static_cast<std::size_t>(window.back())] >= gain[static_cast<std::size_t>(fresh)]) window.pop_back();
            window.push_back(fresh);
        }
        while (!window.empty() && window.front() < n - kReach) window.pop_front();
        if (n >= 0) lowest[static_cast<std::size_t>(n)] = gain[static_cast<std::size_t>(window.front())];
    }
    double before = 1.0;
    for (double& each : lowest) before = each = std::min(each, 1.0 - (1.0 - before) * kRelease);

    double sum = 0.0;
    double smallest = 1.0;
    const auto value = [&](std::ptrdiff_t n) { return lowest[static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(n, 0, count - 1))]; };
    for (std::ptrdiff_t n = -kReach; count > 0 && n <= kReach; ++n) sum += value(n);
    for (std::ptrdiff_t n = 0; n < count; ++n) {
        const double now = std::min(1.0, sum / (2 * kReach + 1));
        smallest = std::min(smallest, now);
        for (std::ptrdiff_t side = 0; side < 2; ++side) {
            float& sample = sound.samples[static_cast<std::size_t>(n * 2 + side)];
            sample = static_cast<float>(sample * now);
        }
        sum += value(n + kReach + 1) - value(n - kReach);
    }
    return smallest;
}

}  // namespace ae
