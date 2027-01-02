#include "visuals/component.h"

#include <algorithm>
#include <set>

#include "core/schema.h"

namespace ae {

const std::vector<ComponentType>& component_types() {
    static const std::vector<ComponentType> all = [] {
        std::vector<ComponentType> out;
        for (const auto make : {code_window_type, code_terminal_type, diagram_box_type, diagram_connector_type, diagram_flowchart_type, diagram_table_type, diagram_graph_type,
                                diagram_chart_type, diagram_steps_type, diagram_math_type, memory_stack_heap_type, memory_blocks_type, data_array_type, ui_clock_type, ui_meter_type, backdrop_pattern_type})
            out.push_back(make());
        return out;
    }();
    return all;
}

const ComponentType* find_component_type(const std::string& id) {
    const auto& all = component_types();
    const auto found = std::find_if(all.begin(), all.end(), [&](const ComponentType& each) { return each.id == id; });
    return found == all.end() ? nullptr : &*found;
}

bool ComponentPlan::knows(const ComponentAction* action, const std::string& what, const std::string& name, const std::vector<std::string>& known) const {
    if (std::find(known.begin(), known.end(), name) != known.end()) return true;
    report({action, "E_COMPONENT_STATE", "There is no " + what + " called \"" + name + "\"" + (action ? " at this time." : "."), name, known});
    return false;
}

bool check_component_values(const std::string& component, const std::string& action, Json& value, std::vector<Diagnostic>& problems) {
    static const SchemaSet schemas = [] {
        std::map<std::string, Json> all;
        for (const ComponentType& type : component_types()) {
            all.emplace(type.id, type.props);
            for (const ComponentActionType& each : type.actions) all.emplace(type.id + "/" + each.id, each.params);
        }
        return SchemaSet(std::move(all));
    }();
    const std::string kind = action.empty() ? component : component + "/" + action;
    Diagnostics found;
    const bool ok = schemas.validate(JsonDoc::from_value(value, ""), kind, found);
    for (Diagnostic problem : found.errors()) {
        problem.code = "E_PARAMS";
        problems.push_back(std::move(problem));
    }
    if (!ok) return false;
    for (const auto& [name, schema] : schemas.all().at(kind)["properties"].items())
        if (schema.contains("default") && !value.contains(name)) value[name] = schema["default"];
    return true;
}

PlacedComponent::PlacedComponent(std::shared_ptr<const Theme> theme, std::vector<ComponentAction> actions, std::unique_ptr<const Component> component, bool follows_others)
    : theme_(std::move(theme)), component_(std::move(component)), follows_others_(follows_others) {
    std::set<Ticks> moments = {0};
    for (const ComponentAction& action : actions) {
        moments.insert(action.start + (action.end - action.start) / 2);
        moments.insert(action.end);
    }
    moments_.assign(moments.begin(), moments.end());
    std::set<std::string> parts;
    for (const Ticks moment : moments_) {
        Sketch sketch(*theme_);
        component_->draw(moment, [](const std::string&) { return Box{}; }, sketch);
        for (const auto& [name, unused] : sketch.parts) parts.insert(name);
    }
    parts.erase("");
    parts_.assign(parts.begin(), parts.end());
}

std::optional<Box> PlacedComponent::box(const std::string& part, Ticks time, const Surroundings& surroundings) const {
    const auto look = [&](Ticks moment) -> std::optional<Box> {
        Sketch sketch(*theme_);
        component_->draw(moment, surroundings, sketch);
        const auto found = sketch.parts.find(part);
        return found == sketch.parts.end() ? std::nullopt : std::optional(found->second);
    };
    if (const auto now = look(time)) return now;
    if (!std::binary_search(parts_.begin(), parts_.end(), part)) return std::nullopt;
    for (const Ticks moment : moments_)
        if (const auto then = look(moment)) return then;
    return std::nullopt;
}

Turnaround stagger(const ComponentAction& action, std::size_t index, std::size_t count) {
    // Each takes two shares and starts one share after the one before it.
    const auto length = action.end - action.start;
    const auto share = length / static_cast<Ticks>(count + 1);
    const Ticks start = action.start + share * static_cast<Ticks>(index);
    return {start, index + 1 == count ? action.end : start + 2 * share};
}

}  // namespace ae
