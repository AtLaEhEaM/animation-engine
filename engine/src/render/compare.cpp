#include "render/compare.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <stdexcept>

namespace ae {

Difference compare(const BLImage& a, const BLImage& b) {
    BLImageData x;
    BLImageData y;
    a.get_data(&x);
    b.get_data(&y);
    if (x.size != y.size) throw std::logic_error("Images of different sizes cannot be compared.");
    Difference out;
    std::int64_t squares = 0;
    std::int64_t far = 0;
    for (int row = 0; row < x.size.h; ++row) {
        const auto* p = static_cast<const std::uint8_t*>(x.pixel_data) + row * x.stride;
        const auto* q = static_cast<const std::uint8_t*>(y.pixel_data) + row * y.stride;
        for (int column = 0; column < x.size.w; ++column) {
            int worst = 0;
            for (int channel = 0; channel < 3; ++channel) {
                const int apart = std::abs(p[column * 4 + channel] - q[column * 4 + channel]);
                squares += apart * apart;
                worst = std::max(worst, apart);
            }
            out.largest = std::max(out.largest, worst);
            far += worst > 8;
        }
    }
    const double pixels = static_cast<double>(x.size.w) * x.size.h;
    out.psnr = squares == 0 ? std::numeric_limits<double>::infinity() : 10.0 * std::log10(255.0 * 255.0 * 3.0 * pixels / static_cast<double>(squares));
    out.share_over_8 = static_cast<double>(far) / pixels;
    return out;
}

}  // namespace ae
