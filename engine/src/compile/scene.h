// The compiled form of a project: plain, sorted, immutable data that any number of threads may read.
// Nodes hold their objects' own values and the tracks that change them.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <variant>
#include <vector>

#include "compile/animation.h"
#include "compile/project.h"
#include "compile/svg_path.h"
#include "core/time.h"

namespace ae {

struct Transform {
    Vec2 position;
    double rotation = 0.0;  // Degrees, clockwise.
    Vec2 scale{1.0, 1.0};
    double opacity = 1.0;
    bool visible = true;
};

struct ShapeData {
    enum class Kind { rect, ellipse, line, polyline, path };
    Kind kind = Kind::rect;
    Vec2 size;  // rect and ellipse, centred on the position.
    std::vector<Vec2> points;
    std::vector<PathCommand> path;
    double corner_radius = 0.0;
    std::optional<Color> fill;
    std::optional<Color> stroke;
    double stroke_width = 0.0;
    double trim_start = 0.0;  // The part of the outline that is stroked, as fractions of its length.
    double trim_end = 1.0;
};

struct TextData {
    enum class Align { left, center, right };
    std::string text;
    std::string font;
    double size = 0.0;
    double line_height = 0.0;  // World units.
    Color color;
    Align align = Align::center;
    double max_width = 0.0;  // 0 means no wrapping.
    double reveal = 1.0;     // Fraction of the characters shown.
};

struct SpriteData {
    std::string asset;
    int frame = 0;
    int frames = 1;
    int columns = 1;
    int rows = 1;
    Vec2 pivot;          // Artwork pixels.
    double scale = 1.0;  // World units per artwork pixel.
    std::optional<Color> tint;
};

// A box that belongs to the environment, drawn from its asset if the project pins it.
struct EnvironmentBox {
    enum class Role { background, prop, screen, decoration };
    Role role = Role::background;
    Vec2 size;
    Color color;
    std::string asset;
    Vec2 screen;  // Virtual size of the #screen slot, or 0, 0.
};

// Stands in for characters and components until Phases 3 and 4 draw them.
struct Placeholder {
    std::string label;
    Vec2 size;
    Vec2 center;  // Relative to the position, since a character's pivot is between the feet.
};

struct Group {};

using NodeContent = std::variant<Group, ShapeData, TextData, SpriteData, EnvironmentBox, Placeholder>;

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

    NodeState at(Ticks time) const;
};

// An effect clip, with its parameters or their defaults.
struct Effect {
    enum class Kind { particles_pop, glow_pulse, spotlight, vignette };
    Kind kind = Kind::vignette;
    std::string id;
    Ticks start = 0;
    Ticks end = 0;
    std::uint64_t seed = 0;
    std::size_t target = 0;  // Index of a node. A vignette does not use it.
    int count = 24;
    double pulses = 1.0;
    double spread = 260.0;
    double size = 16.0;
    double radius = 260.0;
    double strength = 0.6;
    Color color{0xFF5CC8FFu};
};

struct Layer {
    std::string id;
    int order = 0;
    bool screen_space = false;
    std::vector<std::size_t> nodes;  // Sorted by z, then ID.
};

struct Bounds {
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
};

struct Stage {
    std::string id;
    Bounds bounds;
    std::vector<Layer> layers;  // Sorted by order.
    std::vector<Node> nodes;
    std::vector<Effect> effects;  // Sorted by start, then ID.
};

struct Camera {
    Vec2 center;
    double zoom = 1.0;
};

struct Shot {
    std::string id;
    Ticks start = 0;
    std::size_t stage = 0;
    Camera camera;
};

struct CompiledProject {
    std::string id;
    double width = 1920.0;
    double height = 1080.0;
    FrameRate fps;
    std::int64_t duration_ms = 0;
    std::int64_t frames = 0;
    Color background;
    std::vector<Stage> stages;
    std::vector<Shot> shots;  // Sorted by start.
    std::map<std::string, AssetVersion> images;    // The image assets in use.
    std::map<std::string, std::string> fonts;      // Theme font ID to file, relative to the assets folder.
    fs::path assets_folder;
    std::vector<std::string> placeholders;         // IDs of objects drawn as stand-ins.
    std::vector<std::string> clips_not_drawn;      // Clips that need a later phase, in file order.

    const Shot& shot_at(Ticks time) const;
};

std::shared_ptr<const CompiledProject> compile_project(const ValidProject& valid, const Library& library);

// Raises the zoom if the view is larger than the bounds, then moves the centre so the view is inside.
Camera keep_inside(Camera camera, const Bounds& bounds, double view_width, double view_height);

}  // namespace ae
