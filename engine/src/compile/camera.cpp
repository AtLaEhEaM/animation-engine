#include "compile/camera.h"

#include <algorithm>
#include <cmath>

#include "compile/scene.h"
#include "core/hash.h"

namespace ae {
namespace {

constexpr int kFollowSamples = 16;

// The value of one property after all moves that have started.
Value play(const std::vector<CameraMove>& moves, Value value, Ticks time, const Stage& stage) {
    for (const CameraMove& move : moves) {
        if (time < move.start) break;
        if (move.node) {
            const Ticks now = std::min(time, move.end);
            Vec2 sum;
            for (int i = 0; i < kFollowSamples; ++i) {
                const Vec2 point = stage.point_of(*move.node, move.place, std::max<Ticks>(0, now - move.smoothing * i / kFollowSamples));
                sum = {sum.x + point.x / kFollowSamples, sum.y + point.y / kFollowSamples};
            }
            // Swings over to the target first, instead of jumping.
            const Ticks swing = std::max<Ticks>(1, std::min(ticks_from_ms(500), (move.end - move.start) / 2));
            const double there = ease({Easing::Kind::smooth_step}, static_cast<double>(now - move.start) / static_cast<double>(swing));
            value = mix(Mix::linear, value, Value(sum), there);
            continue;
        }
        if (time >= move.end || move.mix == Mix::discrete) value = move.to;
        else value = mix(move.mix, move.from.value_or(value), move.to, ease(move.easing, static_cast<double>(time - move.start) / static_cast<double>(move.end - move.start)));
    }
    return value;
}

// Moves smoothly between random values, one per step.
double wander(std::uint64_t seed, const std::string& id, const char* stream, double at) {
    const double step = std::floor(at);
    const auto index = static_cast<std::uint64_t>(step);
    const double a = noise(seed, id, stream, index) * 2.0 - 1.0;
    const double b = noise(seed, id, stream, index + 1) * 2.0 - 1.0;
    return a + (b - a) * ease({Easing::Kind::smooth_step}, at - step);
}

}  // namespace

Camera CameraPlan::at(Ticks time, const Stage& stage) const {
    Camera out;
    out.center = std::get<Vec2>(play(center, Value(base.center), time, stage));
    out.zoom = std::max(0.01, std::get<double>(play(zoom, Value(base.zoom), time, stage)));
    out.rotation = std::get<double>(play(rotation, Value(base.rotation), time, stage));
    for (const CameraShake& shake : shakes) {
        if (time < shake.start || time >= shake.end) continue;
        const double done = static_cast<double>(time - shake.start) / static_cast<double>(shake.end - shake.start);
        const double steps = static_cast<double>(time - shake.start) / static_cast<double>(kTicksPerSecond) * shake.frequency * 2.0;
        const double strength = shake.amplitude * (shake.lasting ? 1.0 : (1.0 - done) * (1.0 - done) * std::min(1.0, steps)) / out.zoom;
        out.center.x += strength * wander(seed, shake.id, "x", steps);
        out.center.y += strength * wander(seed, shake.id, "y", steps);
        if (shake.tilt > 0.0) out.rotation += shake.tilt * wander(seed, shake.id, "tilt", steps);
    }
    return out;
}

CameraPlan plan_camera(const Camera& base, const CameraScene& scene, const ValidProject& valid, std::vector<std::string>& used) {
    CameraPlan out;
    out.base = base;
    out.seed = static_cast<std::uint64_t>(valid.files.project.value()["seed"].get<double>());
    const Stage& stage = scene.stage;
    const auto mine = [&](std::int64_t start_ms) { return ticks_from_ms(start_ms) >= scene.start && ticks_from_ms(start_ms) < scene.end; };

    for (const PrimitiveClip& clip : valid.clips) {
        if (clip.target != "camera" || !mine(clip.start_ms)) continue;
        used.push_back(clip.id);
        const auto properties = catalog::properties("camera", "");
        const auto property = *std::find_if(properties.begin(), properties.end(), [&](const catalog::Property& each) { return each.path == clip.property; });
        auto& moves = clip.property == "center" ? out.center : clip.property == "zoom" ? out.zoom : out.rotation;
        const Mix how = parse_mix(clip.interpolation, property);
        const auto value = [&](const PrimitiveClip::Key& key) { return parse_value(*key.value, property.type); };
        if (clip.kind == PrimitiveClip::Kind::set || (clip.kind == PrimitiveClip::Kind::keyframes && how == Mix::discrete)) {
            for (const PrimitiveClip::Key& key : clip.keys) moves.push_back({ticks_from_ms(key.time_ms), ticks_from_ms(key.time_ms), std::nullopt, value(key), {}, how, {}, {}, 0});
            continue;
        }
        for (std::size_t i = 0; i + 1 < clip.keys.size(); ++i) {
            CameraMove move;
            move.start = ticks_from_ms(clip.keys[i].time_ms);
            move.end = ticks_from_ms(clip.keys[i + 1].time_ms);
            if (clip.keys[i].value) move.from = value(clip.keys[i]);
            move.to = value(clip.keys[i + 1]);
            move.easing = parse_easing(clip.keys[i].easing);
            move.mix = how;
            moves.push_back(std::move(move));
        }
    }

    for (const ActionClip& clip : valid.actions) {
        if (clip.target != "camera" || !mine(clip.start_ms)) continue;
        used.push_back(clip.id);
        const Ticks start = ticks_from_ms(clip.start_ms);
        const Ticks end = ticks_from_ms(clip.end_ms);
        const auto move = [&](Value to, Easing easing = {Easing::Kind::ease_in_out}) { return CameraMove{start, end, std::nullopt, std::move(to), easing, Mix::linear, {}, {}, 0}; };
        // An object that moves is met where it is when the camera arrives.
        const auto box = [&](const Json& at) {
            if (at.is_array()) return Box{{at[0].get<double>(), at[1].get<double>()}, {}};
            const auto [name, place] = split_ref(at.get<std::string>());
            const auto node = stage.find(name);
            return node ? mapped(stage.world_of(*node, end), stage.box_of(*node, place, end)) : Box{base.center, {}};
        };
        if (clip.action == "pan_to") {
            out.center.push_back(move(Value(box(clip.params["at"]).center)));
        } else if (clip.action == "zoom_to") {
            out.zoom.push_back(move(Value(clip.params["zoom"].get<double>())));
        } else if (clip.action == "focus") {
            const double margin = clip.params["margin"].get<double>();
            const Box room = box(clip.params["at"]).grown(margin);
            out.center.push_back(move(Value(room.center)));
            out.zoom.push_back(move(Value(std::clamp(std::min(scene.view.x / std::max(room.size.x, 1.0), scene.view.y / std::max(room.size.y, 1.0)), 1.0, 8.0))));
        } else if (clip.action == "follow") {
            const Json& target = clip.params["target"];
            CameraMove follow = move(Value(Vec2{}));
            if (target.is_array()) {
                follow.to = Value(box(target).center);
            } else {
                const auto [name, place] = split_ref(target.get<std::string>());
                follow.node = stage.find(name);
                follow.place = place;
                follow.smoothing = ticks_from_ms(static_cast<std::int64_t>(clip.params["smoothing_ms"].get<double>()));
                if (!follow.node) continue;
            }
            out.center.push_back(std::move(follow));
        } else if (clip.action == "shake") {
            out.shakes.push_back({start, end, clip.id, clip.params["amplitude"].get<double>(), clip.params["frequency"].get<double>()});
        } else if (clip.action == "wobble") {
            out.shakes.push_back({start, end, clip.id, clip.params["amplitude"].get<double>(), clip.params["frequency"].get<double>(), true, clip.params["tilt"].get<double>()});
        } else if (clip.action == "dramatic_zoom") {
            // Relative to the zoom at its start, which earlier moves decide. Those are sorted first.
            CameraMove zoom = move(Value(clip.params["zoom"].get<double>()), {Easing::Kind::cubic_bezier, 0.7, 0.0, 0.15, 1.0});
            zoom.place = "times";
            out.zoom.push_back(std::move(zoom));
        } else {
            out.center.push_back(move(Value(base.center)));
            out.zoom.push_back(move(Value(base.zoom)));
            out.rotation.push_back(move(Value(base.rotation)));
        }
    }
    for (auto* moves : {&out.center, &out.zoom, &out.rotation})
        std::stable_sort(moves->begin(), moves->end(), [](const CameraMove& a, const CameraMove& b) { return std::pair(a.start, a.end) < std::pair(b.start, b.end); });
    for (std::size_t i = 0; i < out.zoom.size(); ++i) {
        CameraMove& move = out.zoom[i];
        if (move.place != "times") continue;
        move.place.clear();
        const std::vector<CameraMove> before(out.zoom.begin(), out.zoom.begin() + static_cast<std::ptrdiff_t>(i));
        move.to = Value(std::min(8.0, std::get<double>(move.to) * std::get<double>(play(before, Value(base.zoom), move.start, stage))));
    }
    return out;
}

Camera keep_inside(Camera camera, const Bounds& bounds, double view_width, double view_height) {
    const math::SinCos turn = math::sincos_degrees(camera.rotation);
    const double width = std::fabs(turn.cos) * view_width + std::fabs(turn.sin) * view_height;
    const double height = std::fabs(turn.sin) * view_width + std::fabs(turn.cos) * view_height;
    camera.zoom = std::max({camera.zoom, width / bounds.width, height / bounds.height});
    const double half_width = width / camera.zoom / 2.0;
    const double half_height = height / camera.zoom / 2.0;
    camera.center.x = std::max(bounds.x + half_width, std::min(camera.center.x, bounds.x + bounds.width - half_width));
    camera.center.y = std::max(bounds.y + half_height, std::min(camera.center.y, bounds.y + bounds.height - half_height));
    return camera;
}

Affine view_of(const Camera& camera, double view_width, double view_height) {
    return place({view_width / 2.0, view_height / 2.0}, -camera.rotation, {camera.zoom, camera.zoom}) * place({-camera.center.x, -camera.center.y}, 0.0);
}

}  // namespace ae
