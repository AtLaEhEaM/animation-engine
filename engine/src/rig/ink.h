// The comic look: ink outlines, and hatching on the side of a shape that is away from the light.
#pragma once

#include <vector>

#include "compile/shape.h"

namespace ae {

struct Ink {
    Color color;
    double outline = 0.0;  // Width of the line around a part.
    Color hatch;
    double spacing = 0.0;  // Between hatch lines. 0 draws none.
    double width = 0.0;
};

struct Rows {
    double top = -1.0e9;
    double bottom = 1.0e9;
};

// Diagonal lines over the part of a shape that stays uncovered when a copy of it moves by -shade. They stay
// inside the shape without any clipping, and are fixed to it. Only what lies within `rows` is hatched.
ShapeData hatching(const ShapeData& shape, Vec2 shade, const Ink& ink, Rows rows = {});

}  // namespace ae
