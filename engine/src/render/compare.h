#pragma once

#include <blend2d/blend2d.h>

namespace ae {

struct Difference {
    double psnr = 0.0;  // In dB. Infinite if every pixel is the same.
    int largest = 0;    // Of any colour channel, out of 255.
    double share_over_8 = 0.0;  // Of pixels with a channel more than 8 apart.
};

// Two images of the same size, 32 bits per pixel. Alpha is ignored.
Difference compare(const BLImage& a, const BLImage& b);

}  // namespace ae
