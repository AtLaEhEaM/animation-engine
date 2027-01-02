// The pose of a character at one moment, and the shapes that draw it. Everything is a function of the
// compiled stage and the time, so any frame can be posed on its own.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "compile/scene.h"
#include "rig/character.h"

namespace ae {

struct CharacterPose {
    Affine figure;             // From the character's own space to its node, with facing and jumps.
    std::vector<Affine> parts;  // In the character's space.
    std::vector<std::vector<Vec2>> tentacles;  // Six points each, in the character's space.
    std::vector<double> scales;  // How far parts that come and go have grown, 0 to 1.
    struct Hand {
        Grasp grasp = Grasp::relaxed;
        bool mirrored = false;  // The thumb on the other side.
    };
    std::array<Hand, 2> hands;  // Left, right.
    bool far_arm_behind = false;  // The body hides the top of the left arm.
    FacePose face;
    Vec2 look;
    double turn = 0.0;

    // An anchor or part, in the space of the node.
    Affine place(const Rig& rig, const std::string& name) const;
};

CharacterPose pose_character(const Stage& stage, std::size_t node, const CharacterData& data, Ticks time);

// In drawing order, in the space of the node.
std::vector<PlacedShape> draw_character(const CharacterData& data, const CharacterPose& pose);

struct TwoBones {
    double upper = 0.0;  // Degrees from hanging straight down, clockwise.
    double lower = 0.0;  // Relative to the upper bone.
};
// Solves two bones hanging from the origin so that the end reaches `target`, or as near as it can.
TwoBones reach(double upper_length, double lower_length, double bend, Vec2 target);

// The smooth curve through the points of a tentacle: centripetal Catmull-Rom, sampled evenly.
std::vector<Vec2> smooth_curve(const std::vector<Vec2>& points, int samples);

}  // namespace ae
