#include "core/math.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

// The polynomials are the classic minimax ones published with Sun's fdlibm.
namespace ae::math {
namespace {

constexpr double kMaxAngle = 1.0e6;

double sin_kernel(double x) {
    const double z = x * x;
    const double r = 8.33333333332248946124e-03 +
                     z * (-1.98412698298579493134e-04 +
                          z * (2.75573137070700676789e-06 +
                               z * (-2.50507602534068634195e-08 + z * 1.58969099521155010221e-10)));
    return x + z * x * (-1.66666666666666324348e-01 + z * r);
}

double cos_kernel(double x) {
    const double z = x * x;
    const double r = 4.16666666666666019037e-02 +
                     z * (-1.38888888888741095749e-03 +
                          z * (2.48015872894767294178e-05 +
                               z * (-2.75573143513906633035e-07 +
                                    z * (2.08757232129817482790e-09 + z * -1.13596475577881948265e-11))));
    const double half = 0.5 * z;
    const double w = 1.0 - half;
    return w + (((1.0 - w) - half) + z * z * r);
}

SinCos rotate_quadrant(double x, std::int64_t quadrant) {
    const double s = sin_kernel(x);
    const double c = cos_kernel(x);
    switch (quadrant & 3) {
        case 0: return {s, c};
        case 1: return {c, -s};
        case 2: return {-s, -c};
        default: return {-c, s};
    }
}

double scale_by_power_of_two(double value, int exponent) {
    // Split in two so that results near the ends of the range do not overflow half way.
    const int half = exponent / 2;
    const auto power = [](int e) { return std::bit_cast<double>(static_cast<std::uint64_t>(e + 1023) << 52); };
    return value * power(half) * power(exponent - half);
}

}  // namespace

SinCos sincos(double radians) {
    if (!(std::fabs(radians) <= kMaxAngle)) return {0.0, 1.0};
    const double n = std::floor(radians * (2.0 / kPi) + 0.5);
    // pi/2 in three parts; n times each of the first two is exact in this range.
    double x = radians - n * 1.57079632673412561417e+00;
    x -= n * 6.07710050630396597660e-11;
    x -= n * 2.02226624879595063154e-21;
    return rotate_quadrant(x, static_cast<std::int64_t>(n));
}

SinCos sincos_degrees(double degrees) {
    if (!(std::fabs(degrees) <= 1.0e12)) return {0.0, 1.0};
    const double n = std::floor(degrees / 90.0 + 0.5);
    return rotate_quadrant((degrees - n * 90.0) * (kPi / 180.0), static_cast<std::int64_t>(n));
}

double sin(double radians) { return sincos(radians).sin; }
double cos(double radians) { return sincos(radians).cos; }

double exp(double x) {
    if (x != x) return 0.0;
    if (x > 709.78) return std::numeric_limits<double>::max();
    if (x < -745.0) return 0.0;
    const double k = std::floor(x * 1.44269504088896338700e+00 + 0.5);
    const double hi = x - k * 6.93147180369123816490e-01;
    const double lo = k * 1.90821492927058770002e-10;
    const double r = hi - lo;
    const double t = r * r;
    const double c = r - t * (1.66666666666666019037e-01 +
                              t * (-2.77777777770155933842e-03 +
                                   t * (6.61375632143793436117e-05 +
                                        t * (-1.65339022054652515390e-06 + t * 4.13813679705723846039e-08))));
    const double y = 1.0 - ((lo - (r * c) / (2.0 - c)) - hi);
    return scale_by_power_of_two(y, static_cast<int>(k));
}

double log(double x) {
    if (!(x > 0.0) || x > std::numeric_limits<double>::max()) return 0.0;
    int k = 0;
    if (x < std::numeric_limits<double>::min()) {
        x *= 18014398509481984.0;  // 2^54
        k = -54;
    }
    auto bits = std::bit_cast<std::uint64_t>(x);
    k += static_cast<int>(bits >> 52) - 1023;
    bits = (bits & 0x000FFFFFFFFFFFFFull) | 0x3FF0000000000000ull;
    double m = std::bit_cast<double>(bits);
    if (m > 1.41421356237309504880) {
        m *= 0.5;
        ++k;
    }
    const double f = m - 1.0;
    const double s = f / (2.0 + f);
    const double z = s * s;
    const double r =
        z * (6.666666666666735130e-01 +
             z * (3.999999999940941908e-01 +
                  z * (2.857142874366239149e-01 +
                       z * (2.222219843214978396e-01 +
                            z * (1.818357216161805012e-01 +
                                 z * (1.531383769920937332e-01 + z * 1.479819860511658591e-01))))));
    const double half = 0.5 * f * f;
    const double dk = k;
    return dk * 6.93147180369123816490e-01 -
           ((half - (s * (half + r) + dk * 1.90821492927058770002e-10)) - f);
}

double pow(double base, double exponent) {
    if (exponent == 0.0 || base == 1.0) return 1.0;
    if (!(base > 0.0)) return 0.0;
    return exp(exponent * log(base));
}

}  // namespace ae::math
