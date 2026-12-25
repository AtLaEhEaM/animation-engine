#include "audio/mix.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>

#include "audio/loudness.h"
#include "core/math.h"

namespace ae {
namespace {

constexpr std::int64_t kPerMs = kSampleRate / 1000;
constexpr double kMostGain = 40.0;  // dB. More would only raise noise.
constexpr std::int64_t kEdge = 5 * kPerMs;  // Fade at the very end, against a click.

double smooth(double p) { return p * p * (3.0 - 2.0 * p); }

void add(Sound& mix, const MixPlan::Item& item) {
    const double gain = db_to_gain(item.gain_db);
    // Equal power, and exactly 1 on both sides in the middle.
    const auto turn = math::sincos((item.pan + 1.0) * math::kPi / 4.0);
    const double sides[] = {gain * std::min(1.0, turn.cos * std::sqrt(2.0)), gain * std::min(1.0, turn.sin * std::sqrt(2.0))};
    const auto length = static_cast<std::int64_t>(mix.frames());
    const auto count = static_cast<std::int64_t>(item.sound->frames());
    for (std::int64_t i = std::max<std::int64_t>(0, -item.start); i < count && item.start + i < length; ++i)
        for (std::int64_t side = 0; side < 2; ++side)
            mix.samples[static_cast<std::size_t>((item.start + i) * 2 + side)] += static_cast<float>(item.sound->samples[static_cast<std::size_t>(i * 2 + side)] * sides[side]);
}

void add_music(Sound& mix, const MixPlan::Music& music, const std::vector<float>& duck) {
    const double gain = db_to_gain(music.item.gain_db);
    const auto count = static_cast<std::int64_t>(music.item.sound->frames());
    const std::int64_t length = music.loop ? music.length : std::min(music.length, count);
    double ducked_db = 0.0;
    double ducked = 1.0;
    for (std::int64_t i = std::max<std::int64_t>(0, -music.item.start); i < length && music.item.start + i < static_cast<std::int64_t>(mix.frames()); ++i) {
        const auto at = static_cast<std::size_t>(music.item.start + i);
        if (duck[at] != ducked_db) ducked = db_to_gain(ducked_db = duck[at]);
        double now = gain * ducked;
        if (i < music.fade_in) now *= smooth(static_cast<double>(i) / static_cast<double>(music.fade_in));
        if (const std::int64_t left = length - i; left < music.fade_out) now *= smooth(static_cast<double>(left) / static_cast<double>(music.fade_out));
        for (std::size_t side = 0; side < 2; ++side)
            mix.samples[at * 2 + side] += static_cast<float>(music.item.sound->samples[static_cast<std::size_t>(i % count) * 2 + side] * now);
    }
}

}  // namespace

std::optional<MixPlan> plan_mix(const ValidProject& valid, const Library& library, Diagnostics& diagnostics) {
    const Json& project = valid.files.project.value();
    const Json& timeline = valid.files.timeline.value();
    const Json& settings = project["audio_mix"];
    const auto whole = [](const Json& number) { return static_cast<std::int64_t>(number.get<double>()); };

    MixPlan plan;
    plan.length = whole(timeline["duration_ms"]) * kPerMs;
    plan.duck_db = settings["duck_db"].get<double>();
    plan.duck_attack = whole(settings["duck_attack_ms"]) * kPerMs;
    plan.duck_release = whole(settings["duck_release_ms"]) * kPerMs;
    plan.loudness_lufs = settings["loudness_lufs"].get<double>();
    plan.true_peak_db = settings["true_peak_db"].get<double>();

    bool complete = true;
    const auto decode = [&](const fs::path& file, const JsonDoc& doc, const std::string& pointer) -> std::shared_ptr<const Sound> {
        const auto bytes = read_file(file);
        auto sound = bytes ? decode_sound(*bytes) : std::nullopt;
        if (sound) return std::make_shared<const Sound>(std::move(*sound));
        diagnostics.add(doc.at(pointer, bytes ? "E_ASSET_FORMAT" : "E_ASSET_MISSING", "\"" + path_to_utf8(file.filename()) + "\" is not a readable WAV or OGG Vorbis file."));
        complete = false;
        return nullptr;
    };
    std::map<std::string, std::shared_ptr<const Sound>> decoded;
    const auto asset = [&](const std::string& id, const JsonDoc& doc, const std::string& pointer) {
        const auto [entry, fresh] = decoded.try_emplace(id);
        if (fresh)
            for (const Json& pin : project["assets"])
                if (pin["id"] == id) entry->second = decode(library.assets().at(id).at(static_cast<int>(whole(pin["version"]))).file, doc, pointer);
        return entry->second;
    };

    const Json& audio = timeline["audio"];
    const auto item_of = [&](const Json& item, std::shared_ptr<const Sound> sound) {
        const auto id = item["id"].get<std::string>();
        return MixPlan::Item{id, std::move(sound), valid.start_ms.at(id) * kPerMs, item.value("gain_db", 0.0), item.value("pan", 0.0)};
    };
    for (std::size_t i = 0; i < audio["dialogue"].size(); ++i) {
        const Json& line = audio["dialogue"][i];
        plan.voices.push_back(item_of(line, decode(valid.files.folder / path_from_utf8(line["audio"].get<std::string>()), valid.files.timeline, "/audio/dialogue/" + std::to_string(i) + "/audio")));
    }
    for (std::size_t i = 0; i < audio["sfx"].size(); ++i)
        plan.sounds.push_back(item_of(audio["sfx"][i], asset(audio["sfx"][i]["asset"].get<std::string>(), valid.files.timeline, "/audio/sfx/" + std::to_string(i) + "/asset")));
    for (const Event& event : valid.events)
        if (const auto sound = settings["event_sounds"].find(event.name); sound != settings["event_sounds"].end())
            plan.sounds.push_back({event.clip_id + "/" + event.name, asset(sound->get<std::string>(), valid.files.project, "/audio_mix/event_sounds/" + pointer_escape(event.name)), event.time_ms * kPerMs, 0.0, 0.0});
    for (std::size_t i = 0; i < audio["music"].size(); ++i) {
        const Json& item = audio["music"][i];
        plan.music.push_back({item_of(item, asset(item["asset"].get<std::string>(), valid.files.timeline, "/audio/music/" + std::to_string(i) + "/asset")), whole(item["duration_ms"]) * kPerMs, item.value("loop", false),
                              item.contains("fade_in_ms") ? whole(item["fade_in_ms"]) * kPerMs : 0, item.contains("fade_out_ms") ? whole(item["fade_out_ms"]) * kPerMs : 0});
    }
    if (!complete) return std::nullopt;
    return plan;
}

std::vector<float> duck_curve(const MixPlan& plan) {
    std::vector<std::pair<std::int64_t, std::int64_t>> spoken;
    for (const auto& voice : plan.voices) spoken.push_back({voice.start, voice.start + static_cast<std::int64_t>(voice.sound->frames())});
    std::sort(spoken.begin(), spoken.end());
    std::vector<std::pair<std::int64_t, std::int64_t>> down;
    for (const auto& span : spoken) {
        if (!down.empty() && span.first - down.back().second < plan.duck_attack + plan.duck_release) down.back().second = std::max(down.back().second, span.second);
        else down.push_back(span);
    }
    std::vector<float> out(static_cast<std::size_t>(plan.length), 0.0f);
    for (const auto& [begin, end] : down)
        for (std::int64_t i = std::max<std::int64_t>(0, begin - plan.duck_attack); i < std::min(plan.length, end + plan.duck_release); ++i) {
            const double depth = i < begin ? smooth(static_cast<double>(i - begin + plan.duck_attack) / static_cast<double>(plan.duck_attack))
                                 : i < end ? 1.0
                                           : 1.0 - smooth(static_cast<double>(i - end) / static_cast<double>(plan.duck_release));
            out[static_cast<std::size_t>(i)] = static_cast<float>(plan.duck_db * depth);
        }
    return out;
}

MixedSound mix(const MixPlan& plan) {
    MixedSound out;
    Sound raw;
    raw.samples.assign(static_cast<std::size_t>(plan.length) * 2, 0.0f);
    for (const auto& voice : plan.voices) add(raw, voice);
    for (const auto& sound : plan.sounds) add(raw, sound);
    if (!plan.music.empty()) {
        const std::vector<float> duck = duck_curve(plan);
        for (const auto& music : plan.music) add_music(raw, music, duck);
    }
    for (std::int64_t i = std::max<std::int64_t>(0, plan.length - kEdge); i < plan.length; ++i)
        for (std::int64_t side = 0; side < 2; ++side) raw.samples[static_cast<std::size_t>(i * 2 + side)] *= static_cast<float>(plan.length - i) / static_cast<float>(kEdge);

    const auto measured = integrated_loudness(raw);
    if (!measured) {
        out.silent = true;
        out.sound = std::move(raw);
        return out;
    }
    // The limiter takes a little loudness away, so the gain is corrected until the result is right.
    out.gain_db = std::min(kMostGain, plan.loudness_lufs - *measured);
    for (int attempt = 0; attempt < 5; ++attempt) {
        const auto gain = static_cast<float>(db_to_gain(out.gain_db));
        out.sound.samples.resize(raw.samples.size());
        std::transform(raw.samples.begin(), raw.samples.end(), out.sound.samples.begin(), [&](float sample) { return sample * gain; });
        // Aimed a little lower, because the limiter's own movement can raise a peak by a hair.
        out.limiter_db = gain_to_db(limit(out.sound, db_to_gain(plan.true_peak_db - 0.05)));
        out.loudness_lufs = integrated_loudness(out.sound).value_or(-200.0);
        const double missing = plan.loudness_lufs - out.loudness_lufs;
        if (std::fabs(missing) < 0.05 || out.gain_db + missing > kMostGain) break;
        if (attempt < 4) out.gain_db += missing;
    }
    out.true_peak_db = gain_to_db(true_peak(out.sound));
    return out;
}

}  // namespace ae
