// Faces. Every named eye shape, mouth shape and expression is a set of numbers, so any two can be mixed.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "compile/shape.h"

namespace ae {

struct EyeShape {
    double upper = 0.0;   // How far the upper lid covers the eye, 0 to 1.
    double lower = 0.0;   // The same for the lower lid.
    double tilt = 0.0;    // Slope of the upper lid. Positive is angry, negative is worried.
    double size = 1.0;
    double uneven = 0.0;  // How much one brow is higher than the other.
};

struct MouthShape {
    double width = 0.6;
    double open = 0.0;
    double curve = 0.0;   // Positive smiles.
    double teeth = 0.0;
    double tongue = 0.0;
    double skew = 0.0;    // Raises one corner.
};

struct FacePose {
    EyeShape eye;
    double eye_open = 1.0;  // 0 to 1.5
    double brow = 0.0;      // -1 lowered, 1 raised.
    MouthShape mouth;
    // Of this moment only, never mixed.
    std::optional<double> right_open{};  // If the right eye blinks on its own.
    double startled = 0.0;             // 1 when the eyes are open far enough to drop a monocle.
};

EyeShape mix(const EyeShape& a, const EyeShape& b, double p);
MouthShape mix(const MouthShape& a, const MouthShape& b, double p);
FacePose mix(const FacePose& a, const FacePose& b, double p);

const std::vector<std::string>& eye_shape_names();
const std::vector<std::string>& mouth_shape_names();
// The name must be one of the above.
const EyeShape& eye_shape(std::string_view name);
const MouthShape& mouth_shape(std::string_view name);

// A monocle on the right eye. It falls when its owner is startled.
struct Eyeglass {
    double radius = 0.0;
    double width = 0.0;
    Color color;
    Vec2 chain;  // Where the chain ends, and how far the glass falls. Both from the middle of the eye.
    Vec2 drop;
};

// Where the features of one character are, relative to its "face" anchor.
struct FaceLayout {
    Vec2 eye;  // Of the right eye; the left one mirrors it.
    Vec2 eye_size;
    double pupil = 0.0;
    double brow_height = 0.0;
    double brow_width = 0.0;
    double brow_thickness = 0.0;
    Vec2 mouth;
    Vec2 mouth_size;
    Color skin;  // Of the lids. A recoloured character uses its mood instead.
    Color line;
    Color iris;
    Color white{};
    double outline = 0.0;      // Of the eyes and the mouth. 0 leaves the eyes without a line.
    double blink_apart = 0.0;  // Milliseconds the right eye blinks after the left one.
    std::optional<Eyeglass> glass{};

    // How far the features move sideways as the head turns.
    double shift(double turn) const { return turn * eye_size.x * 0.42; }
};

// A shape and where it is, in the space of the character.
struct PlacedShape {
    ShapeData shape;
    Affine at;
};

// Adds the shapes of a face. `look` is where the pupils point, from -1 to 1 on both axes, and `turn`
// moves the features sideways as the head turns.
void draw_face(const FaceLayout& layout, const FacePose& pose, Vec2 look, double turn, const Affine& at, std::vector<PlacedShape>& out);

}  // namespace ae
