#include "compile/scene.h"

#include <algorithm>
#include <set>
#include <tuple>

#include "compile/tracks.h"

namespace ae {
namespace {

// Space the stand-ins take, close to the size of the finished art.
constexpr Vec2 kBalthazarSize{230.0, 620.0};
constexpr double kBalthazarHeadHeight = 530.0;
constexpr Vec2 kOctopusSize{320.0, 320.0};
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
    if (object.contains("tint")) out.tint = parse_color(object["tint"].get<std::string>());
    return out;
}

Placeholder placeholder(const Json& object) {
    if (object["type"] == "component") {
        const Json& props = object["props"];
        const auto side = [&](const char* name, double fallback) {
            return props.contains(name) && props[name].is_number() ? std::clamp(props[name].get<double>(), 1.0, 4000.0) : fallback;
        };
        return {object["component"].get<std::string>(), {side("width", kComponentSize.x), side("height", kComponentSize.y)}, {}};
    }
    if (object["character"] == "balthazar") return {object["id"].get<std::string>(), kBalthazarSize, {0.0, -kBalthazarSize.y / 2.0}};
    return {object["id"].get<std::string>(), kOctopusSize, {}};
}

Transform transform_of(const Json& object, const Json& environment) {
    Transform out;
    if (!object.contains("transform")) return out;
    const Json& given = object["transform"];
    if (given.contains("position")) out.position = vec2(given["position"]);
    if (given.contains("mark"))
        for (const Json& mark : environment["marks"])
            if (mark["id"] == given["mark"]) out.position = vec2(mark["position"]);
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
        const Json& bounds = environment_["bounds"];
        stage_.bounds = {bounds["x"].get<double>(), bounds["y"].get<double>(), bounds["width"].get<double>(), bounds["height"].get<double>()};
        for (const Json& layer : environment_["layers"])
            stage_.layers.push_back({layer["id"].get<std::string>(), small_int(layer["order"]), layer["space"] == "screen", {}});
        std::stable_sort(stage_.layers.begin(), stage_.layers.end(), [](const Layer& a, const Layer& b) { return a.order < b.order; });

        for (const Json& box : environment_["objects"]) add_box(box);
        for (const Json& object : project_["objects"])
            if (object.contains("stages") && std::find(object["stages"].begin(), object["stages"].end(), Json(id)) != object["stages"].end())
                layer(default_layer(object)).nodes.push_back(add_object(object));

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

    void add_effects() {
        for (const Json& clip : valid_.files.timeline.value()["clips"]) {
            if (clip["type"] != "effect") continue;
            Effect out;
            out.id = clip["id"].get<std::string>();
            const auto name = clip["effect"].get<std::string>();
            using enum Effect::Kind;
            out.kind = name == "particles_pop" ? particles_pop : name == "glow_pulse" ? glow_pulse : name == "spotlight" ? spotlight : vignette;
            if (out.kind != vignette) {
                const std::string target = split_ref(clip["target"].get<std::string>()).first;
                const auto node = std::find_if(stage_.nodes.begin(), stage_.nodes.end(), [&](const Node& each) { return each.id == target; });
                if (node == stage_.nodes.end()) continue;  // On another stage.
                out.target = static_cast<std::size_t>(node - stage_.nodes.begin());
            }
            out.start = ticks_from_ms(valid_.start_ms.at(out.id));
            out.end = out.start + ticks_from_ms(valid_.length_ms.at(out.id));
            out.seed = static_cast<std::uint64_t>((clip.contains("seed") ? clip["seed"] : project_["seed"]).get<double>());
            const Json params = clip.value("params", Json::object());
            out.count = params.contains("count") ? small_int(params["count"]) : out.count;
            out.pulses = params.value("pulses", out.pulses);
            out.spread = params.value("spread", out.spread);
            out.size = params.value("size", out.size);
            out.radius = params.value("radius", out.radius);
            out.strength = params.value("strength", out.strength);
            if (params.contains("color")) out.color = parse_color(params["color"].get<std::string>());
            stage_.effects.push_back(std::move(out));
        }
        std::sort(stage_.effects.begin(), stage_.effects.end(), [](const Effect& a, const Effect& b) { return std::tie(a.start, a.id) < std::tie(b.start, b.id); });
    }

    void add_children(std::size_t index, const std::string& parent) {
        for (const Json& object : project_["objects"]) {
            if (!object.contains("parent") || object["parent"] != parent) continue;
            const std::size_t child = add_object(object);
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
        content.color = parse_color(box["placeholder_color"].get<std::string>());
        if (box.contains("asset") && use_image(box["asset"].get<std::string>())) content.asset = box["asset"].get<std::string>();
        if (box.contains("screen")) content.screen = {box["screen"]["virtual_width"].get<double>(), box["screen"]["virtual_height"].get<double>()};

        Node node;
        node.id = box["id"].get<std::string>();
        node.z = small_int(box["z"]);
        node.transform.position = {area["x"].get<double>() + content.size.x / 2.0, area["y"].get<double>() + content.size.y / 2.0};
        node.content = content;
        add_tracks(node, catalog::properties("group", ""), valid_.clips, used_);
        const std::size_t index = stage_.nodes.size();
        const std::string slot = node.id + "#screen";
        stage_.nodes.push_back(std::move(node));
        layer(box["layer"].get<std::string>()).nodes.push_back(index);
        add_children(index, slot);
    }

    std::size_t add_object(const Json& object) {
        Node node;
        node.id = object["id"].get<std::string>();
        node.z = object.contains("z") ? small_int(object["z"]) : 0;
        node.transform = transform_of(object, environment_);
        const auto type = object["type"].get<std::string>();
        if (type == "shape") node.content = shape_data(object, library_.theme()["colors"]);
        if (type == "text") {
            TextData text = text_data(object, library_.theme());
            out_.fonts.emplace(text.font, library_.theme()["fonts"][text.font].get<std::string>());
            node.content = std::move(text);
        }
        if (type == "sprite") node.content = sprite_data(object, *use_image(object["asset"].get<std::string>()));
        if (type == "character" || type == "component") {
            node.content = placeholder(object);
            out_.placeholders.push_back(node.id);
        }
        add_tracks(node, catalog::properties_of(object), valid_.clips, used_);
        const std::size_t index = stage_.nodes.size();
        const std::string id = node.id;
        stage_.nodes.push_back(std::move(node));
        add_children(index, id);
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

Vec2 find_subject(const Json& project, const std::string& ref, const Json& environment) {
    const std::string id = split_ref(ref).first;
    for (const Json& object : project["objects"]) {
        if (object["id"] != id) continue;
        Vec2 at = transform_of(object, environment).position;
        if (object["type"] == "character" && object["character"] == "balthazar") at.y -= kBalthazarHeadHeight;
        return at;
    }
    for (const Json& box : environment["objects"])
        if (box["id"] == id)
            return {box["box"]["x"].get<double>() + box["box"]["width"].get<double>() / 2.0, box["box"]["y"].get<double>() + box["box"]["height"].get<double>() / 2.0};
    return {960.0, 540.0};
}

}  // namespace

Camera keep_inside(Camera camera, const Bounds& bounds, double view_width, double view_height) {
    camera.zoom = std::max({camera.zoom, view_width / bounds.width, view_height / bounds.height});
    const double half_width = view_width / camera.zoom / 2.0;
    const double half_height = view_height / camera.zoom / 2.0;
    camera.center.x = std::max(bounds.x + half_width, std::min(camera.center.x, bounds.x + bounds.width - half_width));
    camera.center.y = std::max(bounds.y + half_height, std::min(camera.center.y, bounds.y + bounds.height - half_height));
    return camera;
}

const Shot& CompiledProject::shot_at(Ticks time) const {
    auto after = std::upper_bound(shots.begin(), shots.end(), time, [](Ticks t, const Shot& shot) { return t < shot.start; });
    return after == shots.begin() ? shots.front() : *std::prev(after);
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
    out->assets_folder = library.assets_folder();
    // Stand-ins are labelled in this font.
    out->fonts.emplace("inter_semibold", library.theme()["fonts"].value("inter_semibold", "fonts/Inter-SemiBold.ttf"));

    std::map<std::string, std::size_t> stage_index;
    std::set<std::string> used;  // IDs of the primitive clips some node has a track for.
    for (const Json& stage : project["stages"]) {
        const auto id = stage["id"].get<std::string>();
        const Json& environment = library.environments().at(stage["environment"].get<std::string>());
        stage_index[id] = out->stages.size();
        out->stages.push_back(StageBuilder(valid, environment, library, *out, used).build(id));
    }
    std::sort(out->placeholders.begin(), out->placeholders.end());
    out->placeholders.erase(std::unique(out->placeholders.begin(), out->placeholders.end()), out->placeholders.end());

    std::set<std::string> drawn;
    for (const PrimitiveClip& clip : valid.clips)
        if (used.contains(clip.id)) drawn.insert(clip.clip_id);
    for (const PrimitiveClip& clip : valid.clips)
        if (!used.contains(clip.id)) drawn.erase(clip.clip_id);
    for (const Stage& stage : out->stages)
        for (const Effect& effect : stage.effects) drawn.insert(effect.id);
    for (const Json& clip : timeline["clips"])
        if (!drawn.contains(clip["id"].get<std::string>())) out->clips_not_drawn.push_back(clip["id"].get<std::string>());

    for (const Json& shot : timeline["shots"]) {
        Shot each;
        each.id = shot["id"].get<std::string>();
        each.start = ticks_from_ms(valid.start_ms.at(each.id));
        each.stage = stage_index.at(shot["stage"].get<std::string>());
        const Json& stage = project["stages"][each.stage];
        const Json& environment = library.environments().at(stage["environment"].get<std::string>());
        for (const Json& framing : environment["framings"]) {
            if (framing["preset"] != shot["preset"]) continue;
            each.camera.zoom = framing["zoom"].get<double>();
            each.camera.center = framing.contains("center") ? vec2(framing["center"]) : Vec2{out->width / 2.0, out->height / 2.0};
            if (framing.contains("subject_anchor")) each.camera.center = find_subject(project, shot["subject"].get<std::string>(), environment);
        }
        each.camera = keep_inside(each.camera, out->stages[each.stage].bounds, out->width, out->height);
        out->shots.push_back(std::move(each));
    }
    return out;
}

}  // namespace ae
