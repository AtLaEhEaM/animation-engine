// A character's skeleton, stand-in artwork and expressions, read from templates/characters/<id>.json.
#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "compile/shape.h"
#include "core/json_doc.h"
#include "rig/face.h"
#include "rig/ink.h"

namespace ae {

struct RigPart {
    std::string id;
    int parent = -1;  // Always an earlier part.
    Vec2 position;    // Of the joint, in the parent's space.
    int z = 0;
    std::optional<ShapeData> art;
    std::optional<ShapeData> hatch;  // Lines over the art, in the same place.
    // For a limb that goes on from its parent without a line between them: a piece of the parent that is
    // drawn again over the joint, and its hatching, in the parent's space.
    std::vector<PlacedShape> cover;
    Vec2 shade;       // Towards the hatched side.
    Vec2 art_offset;  // From the joint to where the shape's own origin goes.
    bool recolor = false;
    int tentacle = -1;    // That holds it, or its parent. The position of the first part counts from the tip.
    double follow = 0.0;  // Degrees of follow-through per 100 units of lag.
    bool on_face = false;             // Moves sideways with the eyes and mouth as the head turns.
    double sleeve = 0.0;              // Share of the upper arm that it covers. It is drawn along the arm then.
    std::uint32_t while_free = 0;     // Channel bits. Shown only while no action other than walking uses them.
    double lowest = -1.0e6;  // Limits of the rotation.
    double highest = 1.0e6;
};

struct RigTentacle {
    Vec2 root;
    std::vector<Vec2> points;  // Six, from the root.
    double width_root = 0.0;
    double width_tip = 0.0;
    int z = 0;
    double phase = 0.0;
};

// Two bones and what hangs at their end, such as an arm.
struct RigChain {
    int upper = -1;
    int lower = -1;
    int end = -1;
    double upper_length = 0.0;
    double lower_length = 0.0;
    double bend = 1.0;  // Which way the middle joint goes.
};

// How a hand is held. The rig has a drawing of each, hanging from the wrist with the thumb in front.
enum class Grasp { relaxed, open, fist, point };

struct HandArt {
    ShapeData shape;
    ShapeData lines;  // Between the fingers.
};

struct RigAnchor {
    int part = 0;
    Vec2 position;
    Vec2 rest;  // In the character's space while nothing moves it.
};

struct MoodColors {
    Color shade;
    Color base;
    Color light;
};

struct Rig {
    std::string id;
    std::vector<RigPart> parts;
    std::vector<RigTentacle> tentacles;  // Eight or none.
    std::map<std::string, RigAnchor> anchors;
    std::map<std::string, FacePose> expressions;
    std::map<std::string, MoodColors> moods;
    FaceLayout face;
    Ink ink;
    int body = -1;    // The part that leans.
    int pelvis = -1;  // The part that carries the body and the legs, or the body itself.
    int head = -1;    // None for the octopus.
    std::array<RigChain, 2> arms;  // Left, right.
    std::array<RigChain, 2> legs;
    std::vector<HandArt> hands;  // One for each Grasp, or none. With them, each arm is drawn as one smooth limb.
    double ankle = 0.0;  // Height of the ankles above the ground.

    bool walks() const { return legs[0].upper >= 0; }
    bool has_part_below(int part, int above) const;  // Whether `part` is `above` or hangs from it.
    int find_part(const std::string& name) const;  // -1 if there is none.
    // Everything after the # of a reference: anchors and parts.
    std::vector<std::string> places() const;
    // Where an anchor or part rests. The name must be one of places(), or empty for the middle.
    Vec2 rest_of(const std::string& place) const;
};

// Reports what the schema cannot check and returns null if there is anything.
std::shared_ptr<const Rig> read_rig(const JsonDoc& doc, Diagnostics& diagnostics);

// The colours of any mood colour. A named mood gives exactly its own three.
MoodColors mood_colors(const Rig& rig, Color base);

}  // namespace ae
