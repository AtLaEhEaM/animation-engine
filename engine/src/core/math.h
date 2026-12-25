// Deterministic math. Rendering code must call these instead of the C library's versions,
// whose results differ between compilers and platforms (SPEC.md section 3, rule 3).
// std::sqrt, std::floor and std::fabs are exact under IEEE 754 and may be used directly.
#pragma once

namespace ae::math {

inline constexpr double kPi = 3.14159265358979323846;

struct SinCos {
    double sin;
    double cos;
};

// Accurate to about 1 ulp for |radians| below 1e6. Larger or non-finite input returns {0, 1}.
SinCos sincos(double radians);
// Exact at every multiple of 90 degrees.
SinCos sincos_degrees(double degrees);
double sin(double radians);
double cos(double radians);
// The angle of the vector (x, y) from the x axis, from -pi to pi. atan2(0, 0) is 0.
double atan2(double y, double x);
double exp(double x);
// x must be positive and finite; otherwise returns 0.
double log(double x);
// base must not be negative; a negative base returns 0. pow(x, 0) is 1.
double pow(double base, double exponent);

}  // namespace ae::math
