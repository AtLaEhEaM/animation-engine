// What a project may name: object properties, characters, actions and components.
// Validation uses this now. Phases 2 to 4 attach behaviour to the same entries.
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/json_doc.h"

namespace ae::catalog {

enum class ValueType { number, angle, vec2, color, string, boolean, points, choice };

struct Property {
    std::string path;
    ValueType type;
    std::optional<double> minimum;
    std::optional<double> maximum;
    std::vector<std::string> choices;  // For ValueType::choice.
    std::size_t point_count = 0;       // For ValueType::points; 0 means any.
    bool discrete = false;             // Jumps between values unless a clip asks for something else.
};

struct Character {
    std::string id;
    std::vector<std::string> expressions;
    std::vector<std::string> actions;
};

struct Component {
    std::string id;
    std::vector<std::string> actions;  // Empty if not decided yet.
};

const std::vector<Character>& characters();
const Character* find_character(std::string_view id);
const std::vector<Component>& components();
const Component* find_component(std::string_view id);
const std::vector<std::string>& camera_actions();
struct Effect {
    std::string id;
    bool needs_target;
    std::vector<Property> params;  // All optional.
};
const std::vector<Effect>& effects();

// Animatable properties of an object type ("sprite", "shape", ..., or "camera"). `character` matters
// only for type "character".
std::vector<Property> properties(std::string_view type, std::string_view character);
// The properties one object of a project has. A shape has only those that its kind uses.
std::vector<Property> properties_of(const Json& object);

// Empty if `value` fits the property, otherwise a sentence saying what is wrong. `out_of_range` is set
// when the type is right but the size is not.
std::string value_problem(const Property& property, const Json& value, bool& out_of_range);

// Largest coordinate, size or angle accepted anywhere. Keeps geometry well inside safe arithmetic.
inline constexpr double kMaxMagnitude = 1.0e6;

}  // namespace ae::catalog
