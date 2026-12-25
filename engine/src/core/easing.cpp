#include "core/easing.h"

#include <cmath>

namespace ae {
namespace {

// One coordinate of a cubic Bezier from 0 to 1 with inner handles a and b.
double bezier(double a, double b, double t) {
    const double s = 1.0 - t;
    return 3.0 * s * s * t * a + 3.0 * s * t * t * b + t * t * t;
}

double bezier_slope(double a, double b, double t) {
    const double s = 1.0 - t;
    return 3.0 * s * s * a + 6.0 * s * t * (b - a) + 3.0 * t * t * (1.0 - b);
}

double solve_bezier(const Easing& easing, double x) {
    constexpr double kClose = 1.0e-9;
    double t = x;
    for (int i = 0; i < 8; ++i) {
        const double error = bezier(easing.x1, easing.x2, t) - x;
        if (std::fabs(error) < kClose) return bezier(easing.y1, easing.y2, t);
        const double slope = bezier_slope(easing.x1, easing.x2, t);
        if (std::fabs(slope) < 1.0e-6) break;
        t -= error / slope;
        if (!(t >= 0.0 && t <= 1.0)) break;
    }
    // x grows with t, so halving always closes in on the answer.
    double low = 0.0;
    double high = 1.0;
    for (int i = 0; i < 20; ++i) {
        t = (low + high) / 2.0;
        if (bezier(easing.x1, easing.x2, t) < x) low = t;
        else high = t;
    }
    return bezier(easing.y1, easing.y2, (low + high) / 2.0);
}

}  // namespace

double ease(const Easing& easing, double progress) {
    if (!(progress > 0.0)) return 0.0;
    if (progress >= 1.0) return 1.0;
    const double p = progress;
    const double left = 1.0 - p;
    switch (easing.kind) {
        case Easing::Kind::linear: return p;
        case Easing::Kind::ease_in: return p * p * p;
        case Easing::Kind::ease_out: return 1.0 - left * left * left;
        case Easing::Kind::ease_in_out: return p < 0.5 ? 4.0 * p * p * p : 1.0 - 4.0 * left * left * left;
        case Easing::Kind::smooth_step: return p * p * (3.0 - 2.0 * p);
        case Easing::Kind::step: return 0.0;
        case Easing::Kind::cubic_bezier: return solve_bezier(easing, p);
    }
    return p;
}

}  // namespace ae
