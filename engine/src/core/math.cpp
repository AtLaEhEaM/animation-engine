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

// For x from 0 up.
double atan_positive(double x) {
    constexpr double high[] = {0.0, 4.63647609000806093515e-01, 7.85398163397448278999e-01, 9.82793723247329054082e-01, 1.57079632679489655800e+00};
    constexpr double low[] = {0.0, 2.26987774529616870924e-17, 3.06161699786838301793e-17, 1.39033110312309984516e-17, 6.12323399573676603587e-17};
    if (x > 1.0e18) return high[4] + low[4];
    int base = 0;
    if (x >= 2.4375) {
        base = 4;
        x = -1.0 / x;
    } else if (x >= 1.1875) {
        base = 3;
        x = (x - 1.5) / (1.0 + 1.5 * x);
    } else if (x >= 0.6875) {
        base = 2;
        x = (x - 1.0) / (x + 1.0);
    } else if (x >= 0.4375) {
        base = 1;
        x = (2.0 * x - 1.0) / (2.0 + x);
    }
    const double z = x * x;
    const double w = z * z;
    const double odd = z * (3.33333333333329318027e-01 +
                            w * (1.42857142725034663711e-01 +
                                 w * (9.09088713343650656196e-02 +
                                      w * (6.66107313738753120669e-02 + w * (4.97687799461593236017e-02 + w * 1.62858201153657823623e-02)))));
    const double even = w * (-1.99999999998764832476e-01 +
                             w * (-1.11111104054623557880e-01 +
                                  w * (-7.69187620504482999495e-02 + w * (-5.83357013379057348645e-02 + w * -3.65315727442169155270e-02))));
    return high[base] - ((x * (odd + even) - low[base]) - x);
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

double atan2(double y, double x) {
    if (x != x || y != y || (x == 0.0 && y == 0.0)) return 0.0;
    const double angle = x == 0.0 ? kPi / 2.0 : atan_positive(std::fabs(y / x));
    const double turned = x < 0.0 ? kPi - angle : angle;
    return y < 0.0 ? -turned : turned;
}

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
