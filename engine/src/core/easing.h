// Easing maps the progress of a clip, 0 to 1, to eased progress (SPEC.md section 6.4).
#pragma once

namespace ae {

struct Easing {
    enum class Kind { linear, ease_in, ease_out, ease_in_out, smooth_step, step, cubic_bezier };
    Kind kind = Kind::linear;
    // Handles of a cubic_bezier. x1 and x2 must be in 0..1. y1 and y2 may leave it, which overshoots.
    double x1 = 0.0;
    double y1 = 0.0;
    double x2 = 1.0;
    double y2 = 1.0;
};

// Exactly 0 at or below 0 and exactly 1 at or above 1.
double ease(const Easing& easing, double progress);

}  // namespace ae
