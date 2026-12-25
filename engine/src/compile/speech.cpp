#include "compile/speech.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <utility>

namespace ae {
namespace {

constexpr std::int64_t kLongestHeldGap = 120;  // Shorter pauses do not close the mouth.
constexpr std::int64_t kBeatGap = 480;

struct Group {
    std::string_view shape;
    int weight;
};

// Splits a word into groups of letters that share a mouth shape. English spelling is irregular, so this is
// only close; phoneme times are better when the voice provider has them.
std::vector<Group> letter_groups(const std::string& word) {
    std::string letters;
    for (const char c : word) {
        if (c >= 'A' && c <= 'Z') letters += static_cast<char>(c - 'A' + 'a');
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) letters += c;
    }
    static constexpr std::pair<std::string_view, Group> pairs[] = {
        {"th", {"tongue", 1}}, {"sh", {"round", 1}}, {"ch", {"round", 1}}, {"ph", {"teeth_lip", 1}}, {"wh", {"round", 1}}, {"oo", {"round", 2}},
        {"ou", {"open", 2}},   {"ow", {"round", 2}}, {"ee", {"wide", 2}},  {"ea", {"wide", 2}},      {"ai", {"wide", 2}},  {"ay", {"wide", 2}}};
    std::vector<Group> out;
    for (std::size_t i = 0; i < letters.size();) {
        Group group{"small", 1};
        std::size_t used = 1;
        const auto pair = std::find_if(std::begin(pairs), std::end(pairs), [&](const auto& each) { return letters.compare(i, 2, each.first) == 0; });
        const char c = letters[i];
        if (pair != std::end(pairs)) {
            group = pair->second;
            used = 2;
        } else if (c == 'a') group = {"open", 2};
        else if (c == 'e') group = {i + 1 == letters.size() && i > 1 ? "rest" : "small", i + 1 == letters.size() && i > 1 ? 0 : 2};  // Usually silent at the end.
        else if (c == 'i' || c == 'y') group = {"wide", 2};
        else if (c == 'o' || c == 'u') group = {"round", 2};
        else if (c >= '0' && c <= '9') group = {(c - '0') % 2 == 0 ? "round" : "open", 2};
        else if (c == 'm' || c == 'b' || c == 'p') group = {"closed", 1};
        else if (c == 'f' || c == 'v') group = {"teeth_lip", 1};
        else if (c == 'l' || c == 'd' || c == 't' || c == 'n') group = {"tongue", 1};
        else if (c == 'w' || c == 'q') group = {"round", 1};
        i += used;
        if (group.weight == 0) continue;
        if (!out.empty() && out.back().shape == group.shape) ++out.back().weight;
        else out.push_back(group);
    }
    if (out.empty()) out.push_back({"small", 1});
    return out;
}

void add_cue(std::vector<MouthCue>& cues, std::int64_t start, std::int64_t end, std::string_view shape) {
    if (!cues.empty()) start = std::max(start, cues.back().end_ms);
    if (end > start) cues.push_back({start, end, std::string(shape)});
}

std::int64_t whole(const Json& value) { return static_cast<std::int64_t>(value.get<double>()); }

}  // namespace

std::optional<Wav> read_wav(std::span<const std::byte> bytes) {
    const auto number = [&](std::size_t at, std::size_t size) {
        std::uint32_t out = 0;
        for (std::size_t i = 0; i < size; ++i) out |= std::to_integer<std::uint32_t>(bytes[at + i]) << (8 * i);
        return out;
    };
    const auto tag = [&](std::size_t at, const char* name) { return std::memcmp(bytes.data() + at, name, 4) == 0; };
    if (bytes.size() < 12 || !tag(0, "RIFF") || !tag(8, "WAVE")) return std::nullopt;
    Wav out;
    std::uint32_t bytes_per_second = 0;
    for (std::size_t at = 12; at + 8 <= bytes.size();) {
        const std::size_t size = number(at + 4, 4);
        const std::size_t body = at + 8;
        if (tag(at, "fmt ") && size >= 16 && body + 16 <= bytes.size()) {
            std::uint32_t format = number(body, 2);
            if (format == 0xFFFE && size >= 26 && body + 26 <= bytes.size()) format = number(body + 24, 2);  // "Extensible" names the real format later.
            out.floating = format == 3;
            out.channels = static_cast<int>(number(body + 2, 2));
            out.rate = static_cast<int>(std::min<std::uint32_t>(number(body + 4, 4), 1'000'000));
            bytes_per_second = number(body + 8, 4);
            out.bits = format == 1 || format == 3 ? static_cast<int>(number(body + 14, 2)) : 0;
        }
        if (tag(at, "data")) {
            if (bytes_per_second == 0 || size > bytes.size() - body) return std::nullopt;
            out.duration_ms = static_cast<double>(size) * 1000.0 / bytes_per_second;
            out.samples = bytes.subspan(body, size);
            return out;
        }
        if (size > bytes.size() - body) return std::nullopt;
        at = body + size + (size & 1);
    }
    return std::nullopt;
}

std::vector<double> loudness(const Wav& wav) {
    const bool known = wav.floating ? wav.bits == 32 : wav.bits == 16 || wav.bits == 24 || wav.bits == 32;
    if (!known || wav.channels < 1 || wav.rate < 1000) return {};
    const std::size_t width = static_cast<std::size_t>(wav.bits) / 8;
    const std::size_t per_window = static_cast<std::size_t>(wav.rate) * kLoudnessWindowMs / 1000 * static_cast<std::size_t>(wav.channels);
    const std::size_t count = wav.samples.size() / width;
    const auto sample = [&](std::size_t index) {
        std::uint32_t raw = 0;  // Filled from the top, so the sign lands in the right place.
        for (std::size_t i = 0; i < width; ++i) raw |= std::to_integer<std::uint32_t>(wav.samples[index * width + i]) << (32 - wav.bits + static_cast<int>(8 * i));
        if (!wav.floating) return static_cast<double>(static_cast<std::int32_t>(raw)) / 2147483648.0;
        const double value = std::bit_cast<float>(raw);
        return value >= -8.0 && value <= 8.0 ? value : 0.0;
    };
    std::vector<double> out;
    double loudest = 0.0;
    for (std::size_t first = 0; first < count; first += per_window) {
        const std::size_t last = std::min(count, first + per_window);
        double total = 0.0;
        for (std::size_t i = first; i < last; ++i) total += sample(i) * sample(i);
        out.push_back(std::sqrt(total / static_cast<double>(last - first)));
        loudest = std::max(loudest, out.back());
    }
    if (loudest < 0.001) return {};  // -60 dB
    for (double& each : out) each /= loudest;
    return out;
}

std::string_view shape_of_phoneme(std::string_view symbol) {
    std::string plain;
    for (const char c : symbol)
        if (!(c >= '0' && c <= '9')) plain += c;  // ARPAbet stress.
    for (const std::string_view mark : {"\u02C8", "\u02CC", "\u02D0"})  // IPA stress and length.
        for (std::size_t at; (at = plain.find(mark)) != std::string::npos;) plain.erase(at, mark.size());
    static const std::pair<std::string_view, std::vector<std::string_view>> shapes[] = {
        {"closed", {"m", "b", "p", "M", "B", "P"}},
        {"teeth_lip", {"f", "v", "F", "V"}},
        {"tongue", {"\u03B8", "\u00F0", "l", "t", "d", "n", "\u027E", "TH", "DH", "L", "T", "D", "N", "DX"}},
        {"round", {"u", "\u028A", "o", "\u0254", "w", "\u0283", "\u0292", "t\u0283", "d\u0292", "\u02A7", "\u02A4", "o\u028A", "\u0254\u026A", "O", "Y", "UW", "UH", "OW", "AO", "OY", "W", "SH", "ZH", "CH", "JH"}},
        {"open", {"\u0251", "a", "\u00E6", "\u028C", "\u0252", "a\u026A", "a\u028A", "I", "AA", "AE", "AH", "AY", "AW", "HH", "h"}},
        {"wide", {"i", "\u026A", "e\u026A", "j", "A", "IY", "IH", "EY"}},
        {"small", {"\u025B", "\u0259", "\u025A", "\u025C", "\u025D", "e", "s", "z", "k", "\u0261", "g", "\u0279", "r", "\u014B", "EH", "ER", "S", "Z", "K", "G", "R", "NG"}}};
    if (plain.empty()) return "";
    for (const auto& [shape, symbols] : shapes)
        if (std::find(symbols.begin(), symbols.end(), plain) != symbols.end()) return shape;
    const std::string_view silent = " .,!?;:-_'\"";
    if (plain.find_first_not_of(silent) == std::string::npos || plain == "sil" || plain == "sp" || plain == "SIL" || plain == "SP") return "";
    return "small";
}

Speech read_speech(const Json& alignment) {
    Speech out;
    std::int64_t last_beat = -kBeatGap;
    for (const Json& word : alignment["words"]) {
        const std::int64_t start = whole(word["start_ms"]);
        out.words.push_back({word["text"].get<std::string>(), start, whole(word["end_ms"])});
        if (start - last_beat >= kBeatGap) out.beats.push_back(last_beat = start);
    }
    if (alignment.contains("phonemes") && !alignment["phonemes"].empty()) {
        for (const Json& phoneme : alignment["phonemes"])
            if (const auto shape = shape_of_phoneme(phoneme["symbol"].get_ref<const std::string&>()); !shape.empty())
                add_cue(out.cues, whole(phoneme["start_ms"]), whole(phoneme["end_ms"]), shape);
    } else {
        for (const Json& word : alignment["words"]) {
            const std::vector<Group> groups = letter_groups(word["text"].get<std::string>());
            const std::int64_t start = whole(word["start_ms"]);
            const std::int64_t length = whole(word["end_ms"]) - start;
            std::int64_t total = 0;
            for (const Group& group : groups) total += group.weight;
            std::int64_t passed = 0;
            for (const Group& group : groups) {
                const std::int64_t from = start + length * passed / total;
                passed += group.weight;
                add_cue(out.cues, from, start + length * passed / total, group.shape);
            }
        }
    }
    for (std::size_t i = 1; i < out.cues.size(); ++i)
        if (out.cues[i].start_ms - out.cues[i - 1].end_ms <= kLongestHeldGap) out.cues[i - 1].end_ms = out.cues[i].start_ms;
    return out;
}

}  // namespace ae
