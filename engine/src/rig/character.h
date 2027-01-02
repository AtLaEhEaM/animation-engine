// A character of a project, compiled: its rig, what it does and when. Plain, immutable data.
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "core/time.h"
#include "rig/rig.h"

namespace ae {

struct ValidProject;
struct Stage;

// One bit per channel (SPEC.md section 7.1).
namespace channel {
using Mask = std::uint32_t;
inline constexpr Mask root = 1u << 0, body = 1u << 1, legs = 1u << 2, arm_left = 1u << 3, arm_right = 1u << 4, head = 1u << 5, face = 1u << 6, eyes = 1u << 7,
                      mouth = 1u << 8, mood = 1u << 9, tentacle_1 = 1u << 10;
Mask from_name(const std::string& name);
}  // namespace channel

// What a character points or looks at.
struct AimTarget {
    enum class Kind { ahead, viewer, point, node };
    Kind kind = Kind::ahead;  // Straight ahead, if the target is on another stage.
    Vec2 point;               // On the stage.
    std::size_t node = 0;
    std::string place;        // An anchor or part of that node, or empty.
};

struct TimedMouth {
    Ticks start = 0;
    Ticks end = 0;
    MouthShape shape;
};

struct RigAction {
    enum class Kind {
        walk_to, run_to, walk, run, float_to, floating, talk, look_at, point, wave, gesture, shrug, think, jump, react, check_watch, sit, lean, explain,
        nothing  // Idle, and actions that are only clips on properties.
    };
    enum class Reaction { surprised, annoyed, delighted, confused };

    std::string id;
    Kind kind = Kind::nothing;
    Ticks start = 0;
    Ticks end = 0;
    Ticks blend_in = 0;
    Ticks blend_out = 0;  // After the end.
    channel::Mask claimed = 0;
    channel::Mask spare = 0;  // Only while no other action claims them.

    AimTarget at;
    Reaction reaction = Reaction::surprised;
    int limb = 0;         // Arm 0 left, 1 right, 2 both; or tentacle 0 to 7.
    double amount = 0.0;  // Speed, height, amplitude or energy.
    std::optional<Grasp> grasp;  // How a gesture holds the hand.
    double period = 0.0;  // Seconds.
    std::vector<Ticks> beats;  // When gestures change.

    // Travel, in the space of the parent.
    Vec2 path;  // From start to end.
    Ticks travel = 0;
    double steps = 0.0;
    double stride = 0.0;  // Of one step, in the character's own units.
    Easing easing;

    // Speech
    std::vector<TimedMouth> mouths;
    Ticks line_start = 0;
    std::vector<double> loudness;
};

struct FaceChange {
    Ticks start = 0;
    Ticks end = 0;
    FacePose face;
};

struct Turn {
    Ticks start = 0;
    double side = 1.0;  // 1 faces right, -1 left.
};

// Direct clips on the rotation of a part.
struct PartTrack {
    int part = 0;
    Track track;
};

struct CharacterPlan {
    std::string object;
    std::uint64_t seed = 0;
    bool idle = true;
    std::vector<RigAction> actions;  // Sorted by start.
    std::vector<FaceChange> faces;   // The first one is the object's own expression.
    std::vector<Turn> turns;         // The first one is the object's own facing.
    std::vector<PartTrack> parts;
};

// The content of a character's node. The optional values are set only by clips.
struct CharacterData {
    std::shared_ptr<const Rig> rig;
    std::shared_ptr<const CharacterPlan> plan;
    double intensity = 1.0;
    std::optional<std::string> eye_shape;
    std::optional<Vec2> look;
    std::optional<double> eye_open;
    std::optional<std::string> mouth_shape;
    std::optional<double> mouth_open;
    Color mood;
    std::array<std::optional<Vec2>, 8> tentacle_root;
    std::array<std::optional<std::vector<Vec2>>, 8> tentacle_points;
};

CharacterData character_data(const Json& object, std::shared_ptr<const Rig> rig);

// Everything about `object` that changes over time and is not a track of its node. The stage must have all
// its nodes. The IDs of the clips it uses go into `used`.
std::shared_ptr<const CharacterPlan> make_plan(const Json& object, const Rig& rig, const Stage& stage, const ValidProject& valid, std::set<std::string>& used);

// 1 facing right, -1 facing left, in between while turning. Never 0.
double facing_at(const CharacterPlan& plan, Ticks time);

}  // namespace ae
