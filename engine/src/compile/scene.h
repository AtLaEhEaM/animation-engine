// The compiled form of a project: plain, sorted, immutable data that any number of threads may read.
// Nodes hold their objects' own values and the tracks that change them.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <variant>
#include <vector>

#include "compile/animation.h"
#include "compile/camera.h"
#include "compile/project.h"
#include "compile/shape.h"
#include "core/time.h"
#include "rig/character.h"
#include "visuals/component.h"

namespace ae {

struct SpriteData {
    std::string asset;
    int frame = 0;
    int frames = 1;
    int columns = 1;
    int rows = 1;
    Vec2 pivot;          // Artwork pixels.
    double scale = 1.0;  // World units per artwork pixel.
    Vec2 size;           // Of one frame, in artwork pixels.
    std::optional<Color> tint;
};

// A shape painted on such a box. Its place counts from the middle of the box.
struct PlacedArt {
    Affine at;
    ShapeData shape;
};

// A box that belongs to the environment, drawn from its asset if the project pins it.
struct EnvironmentBox {
    enum class Role { background, prop, screen, decoration };
    Role role = Role::background;
    Vec2 size;
    Color color;
    Color ink;
    std::vector<PlacedArt> art;
    std::string asset;
    Vec2 screen;  // Virtual size of the #screen slot, or 0, 0.
};

// Stands in for components that a later phase draws.
struct Placeholder {
    std::string label;
    Vec2 size;
};

struct Group {};

struct ComponentData {
    std::shared_ptr<const PlacedComponent> component;
};

using NodeContent = std::variant<Group, ShapeData, TextData, SpriteData, EnvironmentBox, Placeholder, CharacterData, ComponentData>;

struct Binding;  // How a property is read and written, see tracks.cpp.
struct NodeTrack {
    const Binding* binding = nullptr;
    Track track;
};

// A node at one moment.
struct NodeState {
    Transform transform;
    std::optional<NodeContent> changed;  // Set only if a track has changed the content.
};

struct Node {
    std::string id;
    int z = 0;
    Transform transform;
    NodeContent content;
    std::vector<std::size_t> children;  // Sorted by z, then ID. Negative z draws behind this node.
    std::vector<NodeTrack> tracks;
    std::optional<std::size_t> parent;
    std::string attached;  // The anchor or part of the parent it hangs on, if the parent is a character or component.

    NodeState at(Ticks time) const;
    Transform transform_at(Ticks time) const;
};

// An effect clip, with its parameters or their defaults.
struct Effect {
    enum class Kind { particles_pop, glow_pulse, spotlight, vignette, grey_world, speed_lines, magnifier };
    Kind kind = Kind::vignette;
    std::string id;
    Ticks start = 0;
    Ticks end = 0;
    std::uint64_t seed = 0;
    std::optional<std::size_t> target;  // Index of a node. Always there for the kinds that need one.
    std::string place;       // An anchor or part of that node, or empty.
    // Only those that the kind has. Their defaults are in the catalogue.
    int count = 0;
    double pulses = 0.0;
    double spread = 0.0;
    double size = 0.0;
    double radius = 0.0;
    double strength = 0.0;
    double zoom = 1.0;
    double tolerance = 0.0;          // Degrees of hue.
    std::vector<Color> keep;
    std::optional<Vec2> position;    // On the picture. Without it, a magnifier lies over its target.
    Color color{0xFF5CC8FFu};
};

struct Layer {
    std::string id;
    int order = 0;
    bool screen_space = false;
    std::vector<std::size_t> nodes;  // Sorted by z, then ID.
};

struct Stage {
    std::string id;
    Bounds bounds;
    std::vector<Layer> layers;  // Sorted by order.
    std::vector<Node> nodes;
    std::vector<Effect> effects;  // Sorted by start, then ID.

    // From a node's own space to the stage. Characters count as resting, so that two characters may look at
    // each other, or at something they hold, without waiting for one another.
    Affine world_of(std::size_t node, Ticks time) const;
    // The middle of a node, or a named place on a character or component, in the same way.
    Vec2 point_of(std::size_t node, const std::string& place, Ticks time) const;
    // The room a node or a named place on it takes up, in the node's own space.
    Box box_of(std::size_t node, const std::string& place, Ticks time) const;
    std::optional<std::size_t> find(const std::string& id) const;
    // What the component at `node` sees when it asks for other objects.
    Surroundings around(std::size_t node, Ticks time) const;

    std::shared_ptr<const Theme> look;
};

struct Shot {
    std::string id;
    Ticks start = 0;
    std::size_t stage = 0;
    CameraPlan camera;
    enum class Transition { cut, dissolve, fade_black, wipe_left, wipe_right, zoom_through };
    Transition transition = Transition::cut;  // From the shot before.
    Ticks transition_end = 0;
};

// Redraws the finished picture in another style.
enum class Filter : std::uint8_t { hand_drawn, dots };

struct CompiledProject {
    std::string id;
    double width = 1920.0;
    double height = 1080.0;
    FrameRate fps;
    std::int64_t duration_ms = 0;
    std::int64_t frames = 0;
    Color background;
    std::vector<Filter> filters;  // In the order in which they work.
    std::vector<Stage> stages;
    std::vector<Shot> shots;  // Sorted by start.
    std::map<std::string, AssetVersion> images;    // The image assets in use.
    std::map<std::string, std::string> fonts;      // Theme font ID to file, relative to the assets folder.
    fs::path assets_folder;
    std::vector<std::string> placeholders;         // IDs of objects drawn as stand-ins.
    std::vector<std::string> clips_not_drawn;      // Clips that need a later phase, in file order.

    const Shot& shot_at(Ticks time) const;
    // What the camera of a shot shows, also after the shot has ended. `closer` multiplies the zoom.
    Camera camera_at(const Shot& shot, Ticks time, double closer = 1.0) const;
};

// The slot of a monitor has its own coordinates, from its top left corner.
Affine slot_of(const EnvironmentBox& monitor);
// Where an object starts, with its mark looked up.
Vec2 start_position(const Json& object, const Json& environment);

std::shared_ptr<const CompiledProject> compile_project(const ValidProject& valid, const Library& library);

}  // namespace ae
