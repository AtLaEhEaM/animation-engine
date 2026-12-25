// What a project may name: object properties, characters, actions and components.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/json_doc.h"

namespace ae::catalog {

enum class ValueType { number, angle, vec2, color, string, boolean, points, choice, colors };

struct Property {
    std::string path;
    ValueType type;
    std::optional<double> minimum;
    std::optional<double> maximum;
    std::vector<std::string> choices;  // For ValueType::choice.
    std::size_t point_count = 0;       // For ValueType::points; 0 means any.
    bool discrete = false;             // Jumps between values unless a clip asks for something else.
    // For the capability manifest.
    std::string description = {};
    Json fallback = nullptr;  // The value without any clip, if it is always the same.
    std::string unit = {};
};

struct Param {
    // What the value names, which needs the project to check.
    enum class Names { nothing, mark, line, place };
    Property property;
    bool required = false;
    Json fallback = nullptr;  // Null if leaving it out means something of its own.
    Names names = Names::nothing;
    bool whole = false;
};

// An action of a character or the camera. Two actions of one character may overlap only if they claim different channels.
struct Action {
    std::string id;
    std::vector<Param> params;
    // "arm" and "tentacle" stand for the limbs chosen by the parameter of that name.
    std::vector<std::string> channels;
    // Moved only while no other action claims them.
    std::vector<std::string> spare_channels;
    std::int64_t blend_ms = 150;  // In and out, unless the clip says otherwise.
    // For the capability manifest.
    std::string description = {};
    Json example = Json::object();  // Parameters.
    std::vector<std::string> events = {};
};

struct Character {
    std::string id;
    std::vector<std::string> expressions;
    std::vector<Action> actions;
};

struct Component {
    std::string id;
    std::vector<std::string> actions;  // Empty if not decided yet.
    bool drawn = false;                // Described in visuals/component.h. The others appear as labelled boxes.
};

const std::vector<Character>& characters();
const Character* find_character(std::string_view id);
// Null if the character has no such action.
const Action* find_action(const Character& character, std::string_view id);
const std::vector<Component>& components();
const Component* find_component(std::string_view id);
// Their channels are the camera's properties.
const std::vector<Action>& camera_actions();
struct Effect {
    std::string id;
    bool needs_target;
    std::vector<Param> params;  // All optional.
    std::string description;
    Json example;  // Parameters.
};
const std::vector<Effect>& effects();
// The parameters of an effect clip that has been checked, with defaults filled in.
Json effect_params(const Json& clip);

struct Named {
    std::string id;
    std::string description;
};
// The words of timeline.schema.json and common.schema.json, explained.
const std::vector<Named>& easings();
const std::vector<Named>& interpolations();
const std::vector<Named>& transitions();

// Animatable properties of an object type ("sprite", "shape", ..., or "camera"). `character` matters
// only for type "character".
std::vector<Property> properties(std::string_view type, std::string_view character);
// The properties one object of a project has. A shape has only those that its kind uses.
std::vector<Property> properties_of(const Json& object);

// A JSON Schema of the values a property takes, and of the parameters of an action or effect.
Json schema_of(const Property& property);
Json schema_of(const std::vector<Param>& params);

// Empty if `value` fits the property, otherwise a sentence saying what is wrong. `out_of_range` is set
// when the type is right but the size is not.
std::string value_problem(const Property& property, const Json& value, bool& out_of_range);

// Largest coordinate, size or angle accepted anywhere. Keeps geometry well inside safe arithmetic.
inline constexpr double kMaxMagnitude = 1.0e6;

}  // namespace ae::catalog
