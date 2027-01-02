// Technical visuals. A component is made once from its properties and all of its actions, which it plays
// through in order to find out what is there and when. After that, drawing any moment is a pure function.
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/json_doc.h"
#include "visuals/sketch.h"

namespace ae {

struct ComponentAction {
    std::string id;  // Of the clip.
    std::string pointer;
    std::string name;
    Json params;  // Valid, with defaults filled in.
    Ticks start = 0;
    Ticks end = 0;
};

// Where another object is, in the space of the component that asks. Nothing if it is not on this stage.
using Surroundings = std::function<std::optional<Box>(const std::string& ref)>;

class Component {
public:
    virtual ~Component() = default;
    virtual void draw(Ticks time, const Surroundings& surroundings, Sketch& sketch) const = 0;
};

struct ComponentProblem {
    const ComponentAction* action;  // Null for a problem of the properties.
    std::string code;
    std::string message;
    std::string wanted;  // An unknown name, if that is the problem, and the known ones.
    std::vector<std::string> known;
};

// What a component is made from.
struct ComponentPlan {
    const Json& props;
    const std::vector<ComponentAction>& actions;  // Sorted by start.
    const Theme& theme;
    std::function<void(ComponentProblem)> report;

    void wrong(const ComponentAction* action, std::string code, std::string message) const { report({action, std::move(code), std::move(message), "", {}}); }
    // Reports and returns false if `name` is not one of `known`.
    bool knows(const ComponentAction* action, const std::string& what, const std::string& name, const std::vector<std::string>& known) const;
};

struct ComponentActionType {
    std::string id;
    std::string description;
    Json params;   // A JSON Schema.
    Json example;  // Parameters that work on the component's example, after the examples listed before it.
    std::vector<std::string> events = {};
};

struct ComponentType {
    std::string id;
    std::string description;
    Json props;    // A JSON Schema.
    Json example;  // Properties.
    std::vector<std::string> parts;  // As patterns, such as "line_<number>".
    std::vector<ComponentActionType> actions;
    std::unique_ptr<const Component> (*make)(const ComponentPlan& plan);
    std::vector<std::string> refs = {};  // Properties that name other objects.
};

const std::vector<ComponentType>& component_types();
const ComponentType* find_component_type(const std::string& id);

// Checks `value` against one of the component's schemas and fills in the defaults. Problems have the code
// E_PARAMS and a pointer inside `value`. `action` is empty for the properties.
bool check_component_values(const std::string& component, const std::string& action, Json& value, std::vector<Diagnostic>& problems);

// A component with what is needed to ask it about its parts.
class PlacedComponent {
public:
    PlacedComponent(std::shared_ptr<const Theme> theme, std::vector<ComponentAction> actions, std::unique_ptr<const Component> component, bool follows_others);

    void draw(Ticks time, const Surroundings& surroundings, Sketch& sketch) const { component_->draw(time, surroundings, sketch); }
    const Theme& theme() const { return *theme_; }
    // The box of a part, or of everything for "". A part that is not there at `time` counts as being where
    // it is first seen.
    std::optional<Box> box(const std::string& part, Ticks time, const Surroundings& surroundings) const;
    // The parts there are at any time, sorted, without "".
    const std::vector<std::string>& parts() const { return parts_; }
    // Whether it takes its place from other objects, as a connector does.
    bool follows_others() const { return follows_others_; }
    // The moments between which nothing new appears.
    const std::vector<Ticks>& moments() const { return moments_; }

private:
    std::shared_ptr<const Theme> theme_;
    std::unique_ptr<const Component> component_;
    bool follows_others_;
    std::vector<Ticks> moments_;
    std::vector<std::string> parts_;
};

// ---- For the component files ----

inline std::string text_of(const Json& value) { return value.is_string() ? value.get<std::string>() : value.dump(); }
inline int int_of(const Json& value) { return static_cast<int>(value.get<double>()); }
// `prefix` and a number, as in "line_3".
inline std::string numbered(const char* prefix, std::size_t number) { return prefix + std::to_string(number); }
// The share of a clip that item `index` of `count` takes when they come one after another, overlapping a little.
struct Turnaround {
    Ticks start;
    Ticks end;
};
Turnaround stagger(const ComponentAction& action, std::size_t index, std::size_t count);

ComponentType code_window_type();
ComponentType code_terminal_type();
ComponentType diagram_box_type();
ComponentType diagram_connector_type();
ComponentType diagram_flowchart_type();
ComponentType diagram_table_type();
ComponentType diagram_graph_type();
ComponentType diagram_chart_type();
ComponentType diagram_steps_type();
ComponentType diagram_math_type();
ComponentType memory_stack_heap_type();
ComponentType memory_blocks_type();
ComponentType data_array_type();
ComponentType ui_clock_type();
ComponentType ui_meter_type();
ComponentType backdrop_pattern_type();

}  // namespace ae
