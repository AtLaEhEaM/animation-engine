// The camera of a shot. Like everything else, it is a function of time: a list of moves, each of which
// starts from what the ones before it left.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "compile/animation.h"
#include "compile/shape.h"

namespace ae {

struct Stage;
struct ValidProject;

struct Camera {
    Vec2 center;
    double zoom = 1.0;      // 1 shows the whole canvas.
    double rotation = 0.0;  // Degrees. Turning the camera clockwise turns the picture the other way.
};

struct Bounds {
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
};

struct CameraMove {
    Ticks start = 0;
    Ticks end = 0;
    std::optional<Value> from;  // Without it, the move starts from where the camera is.
    Value to;
    Easing easing;
    Mix mix = Mix::linear;

    // Only for "follow": the centre stays on this node, averaged over the time before.
    std::optional<std::size_t> node;
    std::string place;
    Ticks smoothing = 0;
};

struct CameraShake {
    Ticks start = 0;
    Ticks end = 0;
    std::string id;
    double amplitude = 0.0;  // World units at zoom 1.
    double frequency = 0.0;  // Per second.
    bool lasting = false;    // A wobble keeps its strength, a shake dies away.
    double tilt = 0.0;       // Degrees.
};

struct CameraPlan {
    Camera base;  // The framing of the shot's preset.
    std::uint64_t seed = 0;
    std::vector<CameraMove> center;  // Each list is sorted by start.
    std::vector<CameraMove> zoom;
    std::vector<CameraMove> rotation;
    std::vector<CameraShake> shakes;

    // Before the view is kept inside the stage.
    Camera at(Ticks time, const Stage& stage) const;
};

// Takes the camera clips between `start` and `end`. The stage must be complete. The IDs of the clips it
// uses go into `used`.
struct CameraScene {
    const Stage& stage;
    Ticks start;
    Ticks end;
    Vec2 view;  // The canvas.
};
CameraPlan plan_camera(const Camera& base, const CameraScene& scene, const ValidProject& valid, std::vector<std::string>& used);

// Raises the zoom if the view, turned as it is, is larger than the bounds. Then moves the centre so that the
// view is inside.
Camera keep_inside(Camera camera, const Bounds& bounds, double view_width, double view_height);

// From the stage to the canvas.
Affine view_of(const Camera& camera, double view_width, double view_height);

}  // namespace ae
