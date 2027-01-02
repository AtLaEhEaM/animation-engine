#include "compile/scene.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <tuple>

#include "compile/tracks.h"

namespace ae {
namespace {

constexpr Vec2 kComponentSize{900.0, 500.0};

Vec2 vec2(const Json& value) { return {value[0].get<double>(), value[1].get<double>()}; }

int small_int(const Json& value) { return static_cast<int>(std::clamp(value.get<double>(), -1.0e6, 1.0e6)); }

ShapeData shape_data(const Json& object, const Json& colors) {
    ShapeData out;
    const auto kind = object["shape"].get<std::string>();
    using enum ShapeData::Kind;
    out.kind = kind == "rect" ? rect : kind == "ellipse" ? ellipse : kind == "line" ? line : kind == "polyline" ? polyline : path;
    if (object.contains("size")) out.size = vec2(object["size"]);
    if (object.contains("points"))
        for (const Json& point : object["points"]) out.points.push_back(vec2(point));
    if (object.contains("path")) {
        std::string unused;
        out.path = parse_svg_path(object["path"].get<std::string>(), unused).value();
    }
    out.corner_radius = object.value("corner_radius", 0.0);
    if (object.contains("fill")) out.fill = parse_color(object["fill"].get<std::string>());
    if (object.contains("stroke")) out.stroke = parse_color(object["stroke"].get<std::string>());

    const bool open = out.kind == line || out.kind == polyline;
    if (!out.fill && !out.stroke) {
        if (open) out.stroke = parse_color(colors["text"].get<std::string>());
        else out.fill = parse_color(colors["panel"].get<std::string>());
    }
    out.stroke_width = object.value("stroke_width", open ? 4.0 : 2.0);
    return out;
}

TextData text_data(const Json& object, const Json& theme) {
    const Json& style = theme["text_styles"][object["style"].get<std::string>()];
    TextData out;
    out.text = object["text"].get<std::string>();
    out.font = style["font"].get<std::string>();
    out.size = object.contains("size") ? object["size"].get<double>() : style["size"].get<double>();
    out.line_height = out.size * style["line_height"].get<double>();
    out.color = parse_color(object.contains("color") ? object["color"].get<std::string>()
                                                     : theme["colors"][style["color"].get<std::string>()].get<std::string>());
    const std::string align = object.value("align", "center");
    out.align = align == "left" ? TextData::Align::left : align == "right" ? TextData::Align::right : TextData::Align::center;
    out.max_width = object.value("max_width", 0.0);
    if (object.contains("stroke")) out.stroke = parse_color(object["stroke"].get<std::string>());
    out.stroke_width = object.value("stroke_width", 2.0);
    return out;
}

SpriteData sprite_data(const Json& object, const Json& asset) {
    SpriteData out;
    out.asset = object["asset"].get<std::string>();
    out.frame = object.contains("frame") ? small_int(object["frame"]) : 0;
    if (asset.contains("frames")) {
        out.frames = small_int(asset["frames"]["count"]);
        out.columns = small_int(asset["frames"]["columns"]);
        out.rows = small_int(asset["frames"]["rows"]);
    }
    out.pivot = vec2(asset["pivot"]);
    out.scale = asset["scale"].get<double>();
    if (asset.contains("width") && asset.contains("height")) out.size = {asset["width"].get<double>() / out.columns, asset["height"].get<double>() / out.rows};
    if (object.contains("tint")) out.tint = parse_color(object["tint"].get<std::string>());
    return out;
}

Placeholder placeholder(const Json& object) {
    const Json& props = object["props"];
    const auto side = [&](const char* name, double fallback) {
        return props.contains(name) && props[name].is_number() ? std::clamp(props[name].get<double>(), 1.0, 4000.0) : fallback;
    };
    return {object["component"].get<std::string>(), {side("width", kComponentSize.x), side("height", kComponentSize.y)}};
}

Transform transform_of(const Json& object, const Json& environment) {
    Transform out;
    if (!object.contains("transform")) return out;
    const Json& given = object["transform"];
    out.position = start_position(object, environment);
    out.rotation = given.value("rotation", 0.0);
    if (given.contains("scale")) out.scale = vec2(given["scale"]);
    out.opacity = given.value("opacity", 1.0);
    out.visible = given.value("visible", true);
    return out;
}

class StageBuilder {
public:
    StageBuilder(const ValidProject& valid, const Json& environment, const Library& library, CompiledProject& out, std::set<std::string>& used)
        : valid_(valid), project_(valid.files.project.value()), environment_(environment), library_(library), out_(out), used_(used) {}

    Stage build(const std::string& id) {
        stage_.id = id;
        stage_.look = valid_.look;
        const Json& bounds = environment_["bounds"];
        stage_.bounds = {bounds["x"].get<double>(), bounds["y"].get<double>(), bounds["width"].get<double>(), bounds["height"].get<double>()};
        for (const Json& layer : environment_["layers"])
            stage_.layers.push_back({layer["id"].get<std::string>(), small_int(layer["order"]), layer["space"] == "screen", {}});
        std::stable_sort(stage_.layers.begin(), stage_.layers.end(), [](const Layer& a, const Layer& b) { return a.order < b.order; });

        for (const Json& box : environment_["objects"]) add_box(box);
        for (const Json& object : project_["objects"])
            if (object.contains("stages") && std::find(object["stages"].begin(), object["stages"].end(), Json(id)) != object["stages"].end())
                layer(default_layer(object)).nodes.push_back(add_object(object));

        add_plans();
        add_effects();

        const auto in_order = [this](std::size_t a, std::size_t b) {
            const Node& x = stage_.nodes[a];
            const Node& y = stage_.nodes[b];
            return x.z != y.z ? x.z < y.z : x.id < y.id;
        };
        for (Layer& each : stage_.layers) std::sort(each.nodes.begin(), each.nodes.end(), in_order);
        for (Node& node : stage_.nodes) std::sort(node.children.begin(), node.children.end(), in_order);
        return std::move(stage_);
    }

private:
    Layer& layer(const std::string& id) {
        return *std::find_if(stage_.layers.begin(), stage_.layers.end(), [&](const Layer& each) { return each.id == id; });
    }

    // The pinned version of an image asset, registered for loading, or null if the project does not pin it.
    const Json* use_image(const std::string& id) {
        for (const Json& pin : project_["assets"]) {
            if (pin["id"] != id) continue;
            const AssetVersion& asset = library_.assets().at(id).at(small_int(pin["version"]));
            out_.images.emplace(id, asset);
            return &asset.entry;
        }
        return nullptr;
    }

    // What characters do may refer to any node, so this waits until all of them exist.
    void add_plans() {
        for (Node& node : stage_.nodes)
            if (auto* character = std::get_if<CharacterData>(&node.content))
                for (const Json& object : project_["objects"])
                    if (object["id"] == node.id) character->plan = make_plan(object, *character->rig, stage_, valid_, used_);
    }

    void add_effects() {
        for (const Json& clip : valid_.files.timeline.value()["clips"]) {
            if (clip["type"] != "effect") continue;
            Effect out;
            out.id = clip["id"].get<std::string>();
            const auto name = clip["effect"].get<std::string>();
            using enum Effect::Kind;
            out.kind = name == "particles_pop" ? particles_pop : name == "glow_pulse" ? glow_pulse : name == "spotlight" ? spotlight : name == "grey_world" ? grey_world : name == "speed_lines" ? speed_lines : name == "magnifier" ? magnifier : vignette;
            if (out.kind != vignette && clip.contains("target") && clip["target"] != "camera") {
                const auto [target, place] = split_ref(clip["target"].get<std::string>());
                out.place = place;
                const auto node = std::find_if(stage_.nodes.begin(), stage_.nodes.end(), [&, id = target](const Node& each) { return each.id == id; });
                if (node == stage_.nodes.end()) continue;  // On another stage.
                out.target = static_cast<std::size_t>(node - stage_.nodes.begin());
            }
            out.start = ticks_from_ms(valid_.start_ms.at(out.id));
            out.end = out.start + ticks_from_ms(valid_.length_ms.at(out.id));
            out.seed = static_cast<std::uint64_t>((clip.contains("seed") ? clip["seed"] : project_["seed"]).get<double>());
            const Json params = catalog::effect_params(clip);
            out.count = params.contains("count") ? small_int(params["count"]) : out.count;
            out.pulses = params.value("pulses", out.pulses);
            out.spread = params.value("spread", out.spread);
            out.size = params.value("size", out.size);
            out.radius = params.value("radius", out.radius);
            out.strength = params.value("strength", out.strength);
            out.zoom = params.value("zoom", out.zoom);
            out.tolerance = params.value("tolerance", out.tolerance);
            if (params.contains("position")) out.position = vec2(params["position"]);
            if (params.contains("keep"))
                for (const Json& color : params["keep"]) out.keep.push_back(parse_color(color.get<std::string>()));
            if (params.contains("color")) out.color = parse_color(params["color"].get<std::string>());
            stage_.effects.push_back(std::move(out));
        }
        std::sort(stage_.effects.begin(), stage_.effects.end(), [](const Effect& a, const Effect& b) { return std::tie(a.start, a.id) < std::tie(b.start, b.id); });
    }

    // `slot` is "screen" for what is on a monitor.
    void add_children(std::size_t index, const std::string& parent, const std::string& slot) {
        for (const Json& object : project_["objects"]) {
            if (!object.contains("parent")) continue;
            const auto [name, part] = split_ref(object["parent"].get<std::string>());
            if (name != parent || (!slot.empty() && part != slot)) continue;
            const std::size_t child = add_object(object);
            if (std::holds_alternative<CharacterData>(stage_.nodes[index].content) || std::holds_alternative<ComponentData>(stage_.nodes[index].content)) stage_.nodes[child].attached = part;
            stage_.nodes[index].children.push_back(child);
            stage_.nodes[child].parent = index;
        }
    }

    void add_box(const Json& box) {
        const Json& area = box["box"];
        EnvironmentBox content;
        const auto role = box["role"].get<std::string>();
        using enum EnvironmentBox::Role;
        content.role = role == "background" ? background : role == "prop" ? prop : role == "screen" ? screen : decoration;
        content.size = {area["width"].get<double>(), area["height"].get<double>()};
        const Json& colors = valid_.theme["colors"];
        content.color = parse_color((box.contains("paint") ? colors.at(box["paint"].get<std::string>()) : box["placeholder_color"]).get<std::string>());
        content.ink = parse_color(colors["ink"].get<std::string>());
        for (Json art : box.value("art", Json::array())) {
            for (const char* paint : {"fill", "stroke"})
                if (art.contains(paint) && !art[paint].get_ref<const std::string&>().starts_with('#')) art[paint] = colors.at(art[paint].get<std::string>());
            const Vec2 at = art.contains("at") ? vec2(art["at"]) : Vec2{};
            content.art.push_back({place({at.x - content.size.x / 2.0, at.y - content.size.y / 2.0}, art.value("rotation", 0.0)), shape_data(art, colors)});
        }
        if (box.contains("asset") && use_image(box["asset"].get<std::string>())) content.asset = box["asset"].get<std::string>();
        if (box.contains("screen")) content.screen = {box["screen"]["virtual_width"].get<double>(), box["screen"]["virtual_height"].get<double>()};

        Node node;
        node.id = box["id"].get<std::string>();
        node.z = small_int(box["z"]);
        node.transform.position = {area["x"].get<double>() + content.size.x / 2.0, area["y"].get<double>() + content.size.y / 2.0};
        node.content = content;
        add_tracks(node, catalog::properties("group", ""), valid_.clips, used_);
        const std::size_t index = stage_.nodes.size();
        const std::string id = node.id;
        stage_.nodes.push_back(std::move(node));
        layer(box["layer"].get<std::string>()).nodes.push_back(index);
        add_children(index, id, "screen");
    }

    std::size_t add_object(const Json& object) {
        Node node;
        node.id = object["id"].get<std::string>();
        node.z = object.contains("z") ? small_int(object["z"]) : 0;
        node.transform = transform_of(object, environment_);
        const auto type = object["type"].get<std::string>();
        if (type == "shape") node.content = shape_data(object, valid_.theme["colors"]);
        if (type == "text") {
            TextData text = text_data(object, valid_.theme);
            out_.fonts.emplace(text.font, library_.theme()["fonts"][text.font].get<std::string>());
            node.content = std::move(text);
        }
        if (type == "sprite") node.content = sprite_data(object, *use_image(object["asset"].get<std::string>()));
        if (type == "character") node.content = character_data(object, valid_.rigs.at(node.id));
        if (type == "component") {
            if (const auto component = valid_.components.find(node.id); component != valid_.components.end()) {
                node.content = ComponentData{component->second};
                for (const auto& [font, file] : library_.theme()["fonts"].items()) out_.fonts.emplace(font, file.get<std::string>());
                for (const Json& clip : valid_.files.timeline.value()["clips"])
                    if (clip["type"] == "action" && clip["target"] == node.id) used_.insert(clip["id"].get<std::string>());
            } else {
                node.content = placeholder(object);
                out_.placeholders.push_back(node.id);
            }
        }
        add_tracks(node, catalog::properties_of(object), valid_.clips, used_);
        const std::size_t index = stage_.nodes.size();
        const std::string id = node.id;
        stage_.nodes.push_back(std::move(node));
        add_children(index, id, "");
        return index;
    }

    const ValidProject& valid_;
    const Json& project_;
    const Json& environment_;
    const Library& library_;
    CompiledProject& out_;
    std::set<std::string>& used_;
    Stage stage_;
};

}  // namespace

Vec2 start_position(const Json& object, const Json& environment) {
    if (!object.contains("transform")) return {};
    const Json& given = object["transform"];
    if (given.contains("mark"))
        for (const Json& mark : environment["marks"])
            if (mark["id"] == given["mark"]) return vec2(mark["position"]);
    return given.contains("position") ? vec2(given["position"]) : Vec2{};
}

Affine slot_of(const EnvironmentBox& monitor) {
    return {monitor.size.x / monitor.screen.x, 0.0, 0.0, monitor.size.y / monitor.screen.y, -monitor.size.x / 2.0, -monitor.size.y / 2.0};
}

Affine Stage::world_of(std::size_t node, Ticks time) const {
    Affine out = place(nodes[node].transform_at(time));
    for (std::size_t at = node; nodes[at].parent; at = *nodes[at].parent) {
        const Node& parent = nodes[*nodes[at].parent];
        if (const auto* box = std::get_if<EnvironmentBox>(&parent.content)) out = slot_of(*box) * out;
        if (const auto* character = std::get_if<CharacterData>(&parent.content))
            if (!nodes[at].attached.empty())
                out = place({}, 0.0, {facing_at(*character->plan, time) >= 0.0 ? 1.0 : -1.0, 1.0}) * place(character->rig->rest_of(nodes[at].attached), 0.0) * out;
        if (std::holds_alternative<ComponentData>(parent.content) && !nodes[at].attached.empty()) out = place(box_of(*nodes[at].parent, nodes[at].attached, time).center, 0.0) * out;
        out = place(parent.transform_at(time)) * out;
    }
    return out;
}

Vec2 Stage::point_of(std::size_t node, const std::string& name, Ticks time) const {
    Vec2 middle;
    if (const auto* character = std::get_if<CharacterData>(&nodes[node].content)) {
        middle = character->rig->rest_of(name);
        if (facing_at(*character->plan, time) < 0.0) middle.x = -middle.x;
    }
    if (std::holds_alternative<ComponentData>(nodes[node].content)) middle = box_of(node, name, time).center;
    return world_of(node, time).map(middle);
}

std::optional<std::size_t> Stage::find(const std::string& name) const {
    const auto found = std::find_if(nodes.begin(), nodes.end(), [&](const Node& each) { return each.id == name; });
    return found == nodes.end() ? std::nullopt : std::optional(static_cast<std::size_t>(found - nodes.begin()));
}

Surroundings Stage::around(std::size_t node, Ticks time) const {
    return [this, node, time](const std::string& ref) -> std::optional<Box> {
        const auto [name, part] = split_ref(ref);
        const auto other = find(name);
        if (!other || *other == node) return std::nullopt;
        return mapped(world_of(node, time).inverse() * world_of(*other, time), box_of(*other, part, time));
    };
}

namespace {

// The smallest box around some points.
class Around {
public:
    void add(Vec2 p) {
        low_ = any_ ? Vec2{std::min(low_.x, p.x), std::min(low_.y, p.y)} : p;
        high_ = any_ ? Vec2{std::max(high_.x, p.x), std::max(high_.y, p.y)} : p;
        any_ = true;
    }
    void add(const Box& box) {
        add(Vec2{box.left(), box.top()});
        add(Vec2{box.right(), box.bottom()});
    }
    Box box() const { return Box::of(low_.x, low_.y, high_.x - low_.x, high_.y - low_.y); }

private:
    Vec2 low_;
    Vec2 high_;
    bool any_ = false;
};

Box box_of_shape(const ShapeData& shape) {
    if (shape.kind == ShapeData::Kind::rect || shape.kind == ShapeData::Kind::ellipse) return {{}, shape.size};
    Around out;
    for (const Vec2& point : shape.points) out.add(point);
    for (const PathCommand& command : shape.path) {
        const int numbers = command.kind == 'C' ? 6 : command.kind == 'Q' ? 4 : command.kind == 'Z' ? 0 : 2;
        for (int i = 0; i < numbers; i += 2) out.add(Vec2{command.v[i], command.v[i + 1]});
    }
    return out.box();
}

Box box_of_text(const TextData& text, const Theme& theme) {
    double width = 0.0;
    double lines = 0.0;
    for (std::size_t from = 0; from <= text.text.size();) {
        const std::size_t to = std::min(text.text.find('\n', from), text.text.size());
        const double line = theme.width(std::string_view(text.text).substr(from, to - from), text.font, text.size);
        // Not the exact number of lines after wrapping, but near enough to frame the text.
        lines += text.max_width > 0.0 ? std::max(1.0, std::ceil(line / text.max_width)) : 1.0;
        width = std::max(width, line);
        from = to + 1;
    }
    return {{}, {text.max_width > 0.0 ? std::min(width, text.max_width) : width, lines * text.line_height}};
}

}  // namespace

Box Stage::box_of(std::size_t index, const std::string& name, Ticks time) const {
    const Node& node = nodes[index];
    const NodeState state = node.at(time);
    const NodeContent& content = state.changed ? *state.changed : node.content;
    if (const auto* data = std::get_if<ComponentData>(&content)) return data->component->box(name, time, around(index, time)).value_or(Box{});
    if (const auto* character = std::get_if<CharacterData>(&content)) {
        const double side = facing_at(*character->plan, time) < 0.0 ? -1.0 : 1.0;
        const auto rest = [&](const std::string& place) {
            const Vec2 at = character->rig->rest_of(place);
            return Vec2{at.x * side, at.y};
        };
        if (!name.empty()) return {rest(name), {160.0, 160.0}};
        Around all;
        for (const auto& [place, unused] : character->rig->anchors) all.add(rest(place));
        return all.box().grown(70.0);
    }
    if (const auto* shape = std::get_if<ShapeData>(&content)) return box_of_shape(*shape);
    if (const auto* text = std::get_if<TextData>(&content)) return box_of_text(*text, *look);
    if (const auto* box = std::get_if<EnvironmentBox>(&content)) return {{}, box->size};
    if (const auto* stand_in = std::get_if<Placeholder>(&content)) return {{}, stand_in->size};
    if (const auto* sprite = std::get_if<SpriteData>(&content))
        return Box::of(-sprite->pivot.x * sprite->scale, -sprite->pivot.y * sprite->scale, sprite->size.x * sprite->scale, sprite->size.y * sprite->scale);
    // A group is as large as what is in it.
    Around all;
    for (const std::size_t child : node.children) {
        const auto* component = std::get_if<ComponentData>(&nodes[child].content);
        if (component && component->component->follows_others()) continue;  // It may lead to this very group.
        all.add(mapped(place(nodes[child].transform_at(time)), box_of(child, "", time)));
    }
    return all.box();
}

const Shot& CompiledProject::shot_at(Ticks time) const {
    auto after = std::upper_bound(shots.begin(), shots.end(), time, [](Ticks t, const Shot& shot) { return t < shot.start; });
    return after == shots.begin() ? shots.front() : *std::prev(after);
}

Camera CompiledProject::camera_at(const Shot& shot, Ticks time, double closer) const {
    const Stage& stage = stages[shot.stage];
    Camera out = shot.camera.at(time, stage);
    out.zoom *= closer;
    return keep_inside(out, stage.bounds, width, height);
}

std::shared_ptr<const CompiledProject> compile_project(const ValidProject& valid, const Library& library) {
    const Json& project = valid.files.project.value();
    const Json& timeline = valid.files.timeline.value();
    auto out = std::make_shared<CompiledProject>();
    out->id = project["id"].get<std::string>();
    out->width = project["canvas"]["width"].get<double>();
    out->height = project["canvas"]["height"].get<double>();
    out->fps = {small_int(project["canvas"]["fps"]["num"]), small_int(project["canvas"]["fps"]["den"])};
    out->duration_ms = static_cast<std::int64_t>(timeline["duration_ms"].get<double>());
    out->frames = frame_count(out->duration_ms, out->fps);
    out->background = parse_color(project["canvas"]["background"].get<std::string>());
    for (const Json& filter : project.value("filters", Json::array())) out->filters.push_back(filter == "dots" ? Filter::dots : Filter::hand_drawn);
    out->assets_folder = library.assets_folder();
    // Stand-ins are labelled in this font.
    out->fonts.emplace("inter_semibold", library.theme()["fonts"].value("inter_semibold", "fonts/Inter-SemiBold.ttf"));

    std::map<std::string, std::size_t> stage_index;
    std::set<std::string> used;  // IDs of the primitive clips some node has a track for.
    for (const Json& stage : project["stages"]) {
        const auto id = stage["id"].get<std::string>();
        const Json& environment = library.environments(out->height > out->width).at(stage["environment"].get<std::string>());
        stage_index[id] = out->stages.size();
        out->stages.push_back(StageBuilder(valid, environment, library, *out, used).build(id));
    }
    std::sort(out->placeholders.begin(), out->placeholders.end());
    out->placeholders.erase(std::unique(out->placeholders.begin(), out->placeholders.end()), out->placeholders.end());

    for (const Json& shot : timeline["shots"]) {
        Shot each;
        each.id = shot["id"].get<std::string>();
        each.start = ticks_from_ms(valid.start_ms.at(each.id));
        each.stage = stage_index.at(shot["stage"].get<std::string>());
        const Json& stage = project["stages"][each.stage];
        const Json& environment = library.environments(out->height > out->width).at(stage["environment"].get<std::string>());
        Camera framing_camera;
        for (const Json& framing : environment["framings"]) {
            if (framing["preset"] != shot["preset"]) continue;
            framing_camera.zoom = framing["zoom"].get<double>();
            framing_camera.center = framing.contains("center") ? vec2(framing["center"]) : Vec2{out->width / 2.0, out->height / 2.0};
            if (framing.contains("subject_anchor")) {
                // Where the subject is when the shot starts.
                const auto [id, place] = split_ref(shot["subject"].get<std::string>());
                const Stage& set = out->stages[each.stage];
                for (std::size_t i = 0; i < set.nodes.size(); ++i) {
                    if (set.nodes[i].id != id) continue;
                    const bool character = std::holds_alternative<CharacterData>(set.nodes[i].content);
                    framing_camera.center = set.point_of(i, character && place.empty() ? framing["subject_anchor"].get<std::string>() : place, each.start);
                }
            }
        }
        each.camera.base = framing_camera;
        if (shot.contains("transition_in")) {
            const auto type = shot["transition_in"]["type"].get<std::string>();
            using enum Shot::Transition;
            each.transition = type == "dissolve" ? dissolve : type == "fade_black" ? fade_black : type == "wipe_left" ? wipe_left : type == "wipe_right" ? wipe_right : type == "zoom_through" ? zoom_through : cut;
            each.transition_end = each.start + ticks_from_ms(static_cast<std::int64_t>(shot["transition_in"]["duration_ms"].get<double>()));
        }
        out->shots.push_back(std::move(each));
    }
    for (std::size_t i = 0; i < out->shots.size(); ++i) {
        Shot& shot = out->shots[i];
        const Ticks end = i + 1 < out->shots.size() ? out->shots[i + 1].start : ticks_from_ms(out->duration_ms) + 1;
        // The view starts inside the stage, so that a move does not first cover ground that was never seen.
        const Camera base = keep_inside(shot.camera.base, out->stages[shot.stage].bounds, out->width, out->height);
        std::vector<std::string> clips;
        shot.camera = plan_camera(base, {out->stages[shot.stage], shot.start, end, {out->width, out->height}}, valid, clips);
        used.insert(clips.begin(), clips.end());
    }

    std::set<std::string> drawn;
    for (const PrimitiveClip& clip : valid.clips)
        if (used.contains(clip.id)) drawn.insert(clip.clip_id);
    for (const PrimitiveClip& clip : valid.clips)
        if (!used.contains(clip.id)) drawn.erase(clip.clip_id);
    for (const Stage& stage : out->stages)
        for (const Effect& effect : stage.effects) drawn.insert(effect.id);
    for (const Json& clip : timeline["clips"]) {
        const auto id = clip["id"].get<std::string>();
        if (!drawn.contains(id) && !(clip["type"] == "action" && used.contains(id))) out->clips_not_drawn.push_back(id);
    }
    return out;
}

}  // namespace ae
