// Loading and validation. Pass one checks the files against the JSON Schemas; pass two checks meaning:
// that names exist, values fit their properties, times resolve and media files are what they claim.
#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "compile/animation.h"
#include "compile/library.h"
#include "compile/speech.h"
#include "core/json_doc.h"
#include "visuals/component.h"

namespace ae {

struct ProjectFiles {
    fs::path folder;
    JsonDoc project;
    JsonDoc timeline;
};

// A clip that changes one property: a tween, keyframes, a set, or one part of a preset.
struct PrimitiveClip {
    enum class Kind { tween, keyframes, set };
    struct Key {
        std::int64_t time_ms = 0;
        std::optional<Json> value;  // Missing only for the start of a tween without "from".
        Json easing = "linear";     // Towards the next key.
    };
    std::string id;       // The clip's own ID, or "<clip id>/<part>" for a part of a preset.
    std::string clip_id;  // The timeline clip it comes from.
    std::string pointer;  // Where that clip is in the timeline file.
    Kind kind = Kind::set;
    std::string target;
    std::string property;
    std::int64_t start_ms = 0;
    std::int64_t end_ms = 0;
    std::vector<Key> keys;
    std::string interpolation = "auto";
};

// Lengths of one step in world units (SPEC.md section 7.2).
inline constexpr double kWalkStride = 130.0;
inline constexpr double kRunStride = 230.0;
// When a jump leaves the ground and lands, as fractions of the clip.
inline constexpr double kTakeOff = 0.24;
inline constexpr double kLanding = 0.72;

// An action of a character or the camera, checked, with defaults filled in. What it does to plain properties, such as
// "position", is in ValidProject::clips as "<clip id>/<part>".
struct ActionClip {
    std::string id;
    std::string pointer;
    std::string target;
    std::string action;
    Json params;
    std::int64_t start_ms = 0;
    std::int64_t end_ms = 0;
    std::int64_t blend_in_ms = 0;
    std::int64_t blend_out_ms = 0;
    std::vector<std::string> channels;
    std::vector<std::string> spare_channels;

    // For actions that go somewhere.
    std::int64_t travel_ms = 0;
    Vec2 from;
    Vec2 to;
    double steps = 0.0;
    double stride = 0.0;
    Easing easing;
};

struct Event {
    std::string name;
    std::int64_t time_ms = 0;
    std::string clip_id;
};

// A project that passed both passes.
struct ValidProject {
    ProjectFiles files;
    // The theme in the project's own colours.
    Json theme;
    std::shared_ptr<const Theme> look;
    // Start of every shot, clip and audio item in milliseconds, with references resolved.
    std::map<std::string, std::int64_t> start_ms;
    // Length of every clip and audio item. Shots last until the next one starts, and sounds have no length here.
    std::map<std::string, std::int64_t> length_ms;
    std::vector<PrimitiveClip> clips;  // Sorted by start, then end.
    std::vector<Event> events;         // Sorted by time, then clip.
    std::vector<ActionClip> actions;   // Of characters and the camera, sorted by start.
    std::map<std::string, Speech> speech;  // By dialogue line.
    std::map<std::string, std::shared_ptr<const PlacedComponent>> components;  // By object, with their actions.
    std::map<std::string, std::shared_ptr<const Rig>> rigs;  // Of the characters, by object, in their looks.
};

// Reads <folder>/project.json and the timeline it names, and runs pass one.
std::optional<ProjectFiles> load_project(const fs::path& folder, const Library& library, Diagnostics& diagnostics);
// Pass one for documents already in memory.
bool check_structure(const ProjectFiles& files, const Library& library, Diagnostics& diagnostics);
// Pass two.
std::optional<ValidProject> check_meaning(ProjectFiles files, const Library& library, Diagnostics& diagnostics);

// Both passes.
std::optional<ValidProject> validate_project(const fs::path& folder, const Library& library, Diagnostics& diagnostics);

// The layer an object is drawn on when it does not name one.
std::string default_layer(const Json& object);
// Splits "main_monitor#screen" into its object and part. The part is empty if there is none.
std::pair<std::string, std::string> split_ref(const std::string& ref);

}  // namespace ae
