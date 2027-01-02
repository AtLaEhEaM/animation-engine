#include <algorithm>
#include <cmath>

#include "compile/project.h"
#include "compile/scene.h"
#include "compile/tracks.h"
#include "core/hash.h"
#include "rig/character.h"

namespace ae {
namespace {

constexpr std::int64_t kFaceFadeMs = 250;
constexpr std::int64_t kTurnMs = 160;
constexpr std::int64_t kGestureBeatMs = 620;

RigAction::Kind kind_of(const std::string& action) {
    using enum RigAction::Kind;
    static const std::map<std::string, RigAction::Kind> all = {
        {"walk_to", walk_to}, {"run_to", run_to},   {"walk", walk},   {"run", run},     {"float_to", float_to}, {"float", floating}, {"talk", talk},
        {"look_at", look_at}, {"point", point},     {"wave", wave},   {"gesture", gesture}, {"shrug", shrug},   {"think", think},    {"jump", jump},
        {"react", react},     {"check_watch", check_watch}, {"sit", sit}, {"lean", lean}, {"explain", explain}};
    const auto found = all.find(action);
    return found == all.end() ? nothing : found->second;
}

channel::Mask mask_of(const std::vector<std::string>& names) {
    channel::Mask out = 0;
    for (const std::string& name : names) out |= channel::from_name(name);
    return out;
}

AimTarget aim(const Json& at, const Stage& stage) {
    AimTarget out;
    if (at.is_array()) {
        out.kind = AimTarget::Kind::point;
        out.point = {at[0].get<double>(), at[1].get<double>()};
        return out;
    }
    const auto [name, place] = split_ref(at.get<std::string>());
    if (name == "camera") {
        out.kind = AimTarget::Kind::viewer;
        return out;
    }
    const auto node = std::find_if(stage.nodes.begin(), stage.nodes.end(), [&](const Node& each) { return each.id == name; });
    if (node == stage.nodes.end()) return out;
    out.kind = AimTarget::Kind::node;
    out.node = static_cast<std::size_t>(node - stage.nodes.begin());
    out.place = place;
    return out;
}

RigAction compile_action(const ActionClip& clip, const Stage& stage, const ValidProject& valid, double scale) {
    RigAction out;
    out.id = clip.id;
    out.kind = kind_of(clip.action);
    out.start = ticks_from_ms(clip.start_ms);
    out.end = ticks_from_ms(clip.end_ms);
    out.blend_in = ticks_from_ms(clip.blend_in_ms);
    out.blend_out = ticks_from_ms(clip.blend_out_ms);
    out.claimed = mask_of(clip.channels);
    out.spare = mask_of(clip.spare_channels);

    const Json& params = clip.params;
    if (params.contains("at")) out.at = aim(params["at"], stage);
    for (const char* name : {"speed", "height", "amplitude", "energy"})
        if (params.contains(name)) out.amount = params[name].get<double>();
    if (params.contains("period_ms")) out.period = params["period_ms"].get<double>() / 1000.0;
    if (params.contains("arm")) out.limb = params["arm"] == "left" ? 0 : params["arm"] == "right" ? 1 : 2;
    if (params.contains("hand") && params["hand"] != "auto") out.grasp = params["hand"] == "open" ? Grasp::open : params["hand"] == "fist" ? Grasp::fist : params["hand"] == "point" ? Grasp::point : Grasp::relaxed;
    if (params.contains("tentacle")) out.limb = static_cast<int>(params["tentacle"].get<double>()) - 1;
    if (params.contains("kind")) {
        using enum RigAction::Reaction;
        out.reaction = params["kind"] == "surprised" ? surprised : params["kind"] == "annoyed" ? annoyed : params["kind"] == "delighted" ? delighted : confused;
    }

    out.path = {clip.to.x - clip.from.x, clip.to.y - clip.from.y};
    out.travel = ticks_from_ms(clip.travel_ms);
    out.steps = clip.steps;
    out.easing = clip.easing;
    if (clip.steps > 0.0) out.stride = clip.stride / scale;

    if (params.contains("line")) {
        const auto line = params["line"].get<std::string>();
        const Speech& speech = valid.speech.at(line);
        out.line_start = ticks_from_ms(valid.start_ms.at(line));
        for (const std::int64_t beat : speech.beats) out.beats.push_back(out.line_start + ticks_from_ms(beat));
        if (out.kind == RigAction::Kind::talk) {
            for (const MouthCue& cue : speech.cues) out.mouths.push_back({out.line_start + ticks_from_ms(cue.start_ms), out.line_start + ticks_from_ms(cue.end_ms), mouth_shape(cue.shape)});
            out.loudness = speech.loudness;
        }
    } else if (out.kind == RigAction::Kind::gesture) {
        for (std::int64_t beat = 0; beat < clip.end_ms - clip.start_ms; beat += kGestureBeatMs) out.beats.push_back(out.start + ticks_from_ms(beat));
    }
    return out;
}

void add_faces(CharacterPlan& plan, const Rig& rig, const std::vector<PrimitiveClip>& clips, std::set<std::string>& used) {
    for (const PrimitiveClip& clip : clips) {
        if (clip.target != plan.object || clip.property != "face.expression") continue;
        used.insert(clip.id);
        const auto add = [&](std::int64_t start, std::int64_t length, const Json& name) {
            plan.faces.push_back({ticks_from_ms(start), ticks_from_ms(start + length), rig.expressions.at(name.get<std::string>())});
        };
        if (clip.kind == PrimitiveClip::Kind::tween) add(clip.start_ms, clip.end_ms - clip.start_ms, *clip.keys.back().value);
        else
            for (const PrimitiveClip::Key& key : clip.keys) add(key.time_ms, kFaceFadeMs, *key.value);
    }
}

void add_turns(CharacterPlan& plan, const std::vector<PrimitiveClip>& clips, std::set<std::string>& used) {
    for (const PrimitiveClip& clip : clips) {
        if (clip.target != plan.object || clip.property != "facing") continue;
        used.insert(clip.id);
        const bool tween = clip.kind == PrimitiveClip::Kind::tween;
        for (std::size_t i = tween ? clip.keys.size() - 1 : 0; i < clip.keys.size(); ++i)
            plan.turns.push_back({ticks_from_ms(tween ? clip.start_ms : clip.keys[i].time_ms), *clip.keys[i].value == "left" ? -1.0 : 1.0});
    }
    // Travelling turns a character the way it goes, unless that is almost straight up or down.
    for (const RigAction& action : plan.actions)
        if (std::fabs(action.path.x) > 20.0) plan.turns.push_back({action.start, action.path.x > 0.0 ? 1.0 : -1.0});
    std::stable_sort(plan.turns.begin(), plan.turns.end(), [](const Turn& a, const Turn& b) { return a.start < b.start; });
}

void add_parts(CharacterPlan& plan, const Rig& rig, const std::vector<PrimitiveClip>& clips, std::set<std::string>& used) {
    for (std::size_t i = 0; i < rig.parts.size(); ++i) {
        const std::string target = plan.object + "#" + rig.parts[i].id;
        std::vector<const PrimitiveClip*> mine;
        for (const PrimitiveClip& clip : clips)
            if (clip.target == target) mine.push_back(&clip);
        if (mine.empty()) continue;
        Track track = make_track({"rotation", catalog::ValueType::angle, {}, {}, {}}, Value(0.0), mine, used);
        if (!track.segments.empty()) plan.parts.push_back({static_cast<int>(i), std::move(track)});
    }
}

}  // namespace

channel::Mask channel::from_name(const std::string& name) {
    static const std::map<std::string, Mask> all = {{"root", root}, {"body", body}, {"legs", legs}, {"arm_left", arm_left}, {"arm_right", arm_right},
                                                    {"head", head}, {"face", face}, {"eyes", eyes}, {"mouth", mouth},       {"mood", mood}};
    if (name.starts_with("tentacle_")) return tentacle_1 << (name.back() - '1');
    return all.at(name);
}

CharacterData character_data(const Json& object, std::shared_ptr<const Rig> rig) {
    CharacterData out;
    if (!rig->moods.empty()) out.mood = rig->moods.at(object.value("mood", "purple")).base;
    out.rig = std::move(rig);
    return out;
}

std::shared_ptr<const CharacterPlan> make_plan(const Json& object, const Rig& rig, const Stage& stage, const ValidProject& valid, std::set<std::string>& used) {
    auto out = std::make_shared<CharacterPlan>();
    out->object = object["id"].get<std::string>();
    out->seed = static_cast<std::uint64_t>(valid.files.project.value()["seed"].get<double>());
    out->idle = object.value("auto_idle", true);
    double scale = 1.0;
    if (object.contains("transform") && object["transform"].contains("scale")) scale = std::max(0.01, std::fabs(object["transform"]["scale"][0].get<double>()));
    for (const ActionClip& clip : valid.actions) {
        if (clip.target != out->object) continue;
        used.insert(clip.id);
        out->actions.push_back(compile_action(clip, stage, valid, scale));
    }
    out->faces.push_back({0, 0, rig.expressions.at(object.value("expression", "neutral"))});
    add_faces(*out, rig, valid.clips, used);
    // The two live on opposite sides of the studio and face each other.
    out->turns.push_back({0, object.value("facing", rig.walks() ? "right" : "left") == "left" ? -1.0 : 1.0});
    add_turns(*out, valid.clips, used);
    add_parts(*out, rig, valid.clips, used);
    return out;
}

double facing_at(const CharacterPlan& plan, Ticks time) {
    double before = plan.turns.front().side;
    double side = before;
    Ticks start = 0;
    for (const Turn& turn : plan.turns) {
        if (turn.start > time) break;
        if (turn.side == side) continue;
        before = side;
        side = turn.side;
        start = turn.start;
    }
    const double progress = side == before || start == 0 ? 1.0 : ease({Easing::Kind::smooth_step}, static_cast<double>(time - start) / static_cast<double>(ticks_from_ms(kTurnMs)));
    const double now = before + (side - before) * progress;
    // Turning edge on would make the character vanish for a moment.
    return now >= 0.0 ? std::max(now, 0.2) : std::min(now, -0.2);
}

}  // namespace ae
