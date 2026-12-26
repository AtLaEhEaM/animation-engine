#include "compile/layout_check.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <tuple>

namespace ae {
namespace {

constexpr double kSmallestText = 24.0;    // Pixels of the final frame.
constexpr double kSafeArea = 0.05;        // Of the frame, on every side.
constexpr std::int64_t kSampleMs = 200;
constexpr double kReadable = 0.6;         // Fainter text is not meant to be read, or not yet.
constexpr double kReadingScreen = 500.0;  // Narrower monitors, such as the side ones, are decoration.
constexpr int kCoveredSamples = 3;        // Shorter than this, a character only passes by.

class PictureChecker {
public:
    PictureChecker(const CompiledProject& project, const ValidProject& valid, Diagnostics& diagnostics) : project_(project), diagnostics_(diagnostics), objects_(valid.files.project) {}

    void run() {
        for (std::int64_t ms = 0; ms < project_.duration_ms; ms += kSampleMs) {
            time_ = ticks_from_ms(ms);
            const Shot& shot = project_.shot_at(time_);
            if (time_ < shot.transition_end) continue;
            const Stage& stage = project_.stages[shot.stage];
            const Camera camera = project_.camera_at(shot, time_);
            // While the camera looks at a detail, the rest may well be cut off.
            framed_ = camera.zoom <= 1.25 && std::fabs(camera.zoom - shot.camera.base.zoom) < 0.01;
            wide_ = camera.zoom <= 1.25;
            shown_.clear();
            hidden_.clear();
            for (const Layer& layer : stage.layers) {
                if (layer.id == "background") continue;  // Scenery, not to be read, and it may run off the picture.
                const Affine view = layer.screen_space ? Affine{} : view_of(camera, project_.width, project_.height);
                for (const std::size_t node : layer.nodes) look(stage, node, view, 1.0, false);
            }
            for (auto& [id, samples] : covered_)
                if (!hidden_.contains(id)) samples = 0;
        }
    }

private:
    void look(const Stage& stage, std::size_t index, const Affine& outer, double opacity, bool on_screen) {
        const Node& node = stage.nodes[index];
        const NodeState state = node.at(time_);
        if (!state.transform.visible) return;
        opacity *= state.transform.opacity;
        if (opacity < kReadable) return;
        Affine at = outer * place(state.transform);
        const NodeContent& content = state.changed ? *state.changed : node.content;
        if (const auto* text = std::get_if<TextData>(&content)) {
            if (!text->text.empty() && text->reveal > 0.0) {
                judge_text(node, *text, at, opacity);
                const Box box = mapped(at, stage.box_of(index, "", time_));
                judge_place(node, box, on_screen);
                shown_.push_back({&node, "", box.center});
            }
        } else if (const auto* data = std::get_if<ComponentData>(&content)) {
            Sketch sketch(data->component->theme());
            data->component->draw(time_, stage.around(index, time_), sketch);
            for (const VisualItem& item : sketch.items)
                if (const auto* label = std::get_if<TextData>(&item.what)) judge_text(node, *label, at * item.at, opacity);
            const auto all = sketch.parts.find("");
            if (!sketch.items.empty() && all != sketch.parts.end()) judge_place(node, mapped(at, all->second), on_screen);
            for (const auto& [name, box] : sketch.parts)
                if (!name.empty()) shown_.push_back({&node, name, mapped(at, box).center});
        } else if (std::holds_alternative<CharacterData>(content)) {
            for (const char* place : {"head", "center"}) judge_cover(node, mapped(at, stage.box_of(index, place, time_)));
        } else if (const auto* box = std::get_if<EnvironmentBox>(&content); box && box->screen.x > 0.0) {
            if (box->size.x < kReadingScreen) return;
            at = at * slot_of(*box);
            on_screen = true;
        }
        for (const std::size_t child : node.children)
            if (stage.nodes[child].attached.empty()) look(stage, child, at, opacity, on_screen);
    }

    void judge_text(const Node& node, const TextData& text, const Affine& at, double opacity) {
        if (opacity * (text.color.argb >> 24) / 255.0 < kReadable) return;
        const Vec2 middle{at.tx, at.ty};
        if (middle.x < 0.0 || middle.y < 0.0 || middle.x > project_.width || middle.y > project_.height) return;
        const double size = text.size * std::sqrt(std::fabs(at.determinant()));
        if (size > kSmallestText - 0.5 || !small_.insert(node.id).second) return;
        warn(node, "W_TEXT_TOO_SMALL", "The text \"" + text.text.substr(0, 40) + "\" is only " + std::to_string(static_cast<int>(size)) + " pixels high in the final picture. At least 24 can be read.");
    }

    void judge_place(const Node& node, const Box& box, bool on_screen) {
        // What is on a monitor may fill it, and the monitor belongs to the room.
        if (on_screen || !framed_ || outside_.contains(node.id)) return;
        if (box.right() < 0.0 || box.bottom() < 0.0 || box.left() > project_.width || box.top() > project_.height) return;
        const double x = project_.width * kSafeArea - 1.0;
        const double y = project_.height * kSafeArea - 1.0;
        if (box.left() >= x && box.top() >= y && box.right() <= project_.width - x && box.bottom() <= project_.height - y) return;
        outside_.insert(node.id);
        // The side where it is worst, in pixels, so that whoever mends it knows by how much.
        const std::tuple<double, double, const char*> sides[] = {{box.left(), x, "left"}, {box.top(), y, "top"}, {project_.width - box.right(), x, "right"}, {project_.height - box.bottom(), y, "bottom"}};
        const auto& [gap, needed, side] = *std::ranges::max_element(sides, {}, [](const auto& each) { return std::get<1>(each) - std::get<0>(each); });
        const auto pixels = std::lround(gap);
        warn(node, "W_OUTSIDE_SAFE_AREA", "\"" + node.id + "\" " + (pixels < 0 ? "goes " + std::to_string(-pixels) + " pixels beyond" : "is " + std::to_string(pixels) + " pixels from") + " the " + side + " edge of the picture. It has to stay " +
                 std::to_string(std::lround(needed + 1.0)) + " pixels away, because some players hide what is closer.");
    }

    // Everything in `shown_` was drawn before the character, so it is behind.
    void judge_cover(const Node& character, const Box& body) {
        if (!wide_) return;  // A close-up is about the character.
        for (const Shown& each : shown_) {
            if (each.middle.x < body.left() || each.middle.x > body.right() || each.middle.y < body.top() || each.middle.y > body.bottom()) continue;
            if (!hidden_.insert(each.node->id).second) continue;
            if (++covered_[each.node->id] != kCoveredSamples) continue;
            warn(*each.node, "W_CHARACTER_COVERS_CONTENT", "\"" + character.id + "\" stands in front of \"" + each.node->id + (each.part.empty() ? "" : "#" + each.part) + "\".");
        }
    }

    void warn(const Node& node, const char* code, std::string message) {
        const Json& all = objects_.value()["objects"];
        std::size_t index = 0;
        while (index < all.size() && all[index]["id"] != node.id) ++index;
        Diagnostic out = objects_.at("/objects/" + std::to_string(index), code, std::move(message));
        out.time_ms = time_ / kTicksPerMs;
        diagnostics_.add(std::move(out));
    }

    struct Shown {
        const Node* node;
        std::string part;
        Vec2 middle;  // On the picture.
    };

    const CompiledProject& project_;
    Diagnostics& diagnostics_;
    const JsonDoc& objects_;
    Ticks time_ = 0;
    bool framed_ = true;
    bool wide_ = true;
    std::vector<Shown> shown_;             // What can be read at this moment, as far as it is drawn yet.
    std::set<std::string> hidden_;         // What is covered at this moment.
    std::map<std::string, int> covered_;   // For how many moments in a row.
    std::set<std::string> small_;
    std::set<std::string> outside_;
};

Json box_json(const Box& box) {
    Json out = Json::array();
    for (const double value : {box.left(), box.top(), box.size.x, box.size.y}) out.push_back(std::llround(value));
    return out;
}

void list_objects(const Stage& stage, std::size_t index, const Affine& view, Ticks time, Json& out) {
    const Node& node = stage.nodes[index];
    const NodeState state = node.at(time);
    if (!state.transform.visible || state.transform.opacity <= 0.0) return;
    const NodeContent& content = state.changed ? *state.changed : node.content;
    if (!std::holds_alternative<EnvironmentBox>(content)) {
        const Affine at = view * stage.world_of(index, time);
        Json entry = {{"id", node.id}, {"box", box_json(mapped(at, stage.box_of(index, "", time)))}};
        if (const auto* data = std::get_if<ComponentData>(&content)) {
            Sketch sketch(data->component->theme());
            data->component->draw(time, stage.around(index, time), sketch);
            entry["parts"] = Json::object();
            for (const auto& [name, box] : sketch.parts)
                if (!name.empty()) entry["parts"][name] = box_json(mapped(at, box));
        }
        out.push_back(std::move(entry));
    }
    for (const std::size_t child : node.children) list_objects(stage, child, view, time, out);
}

}  // namespace

Json objects_on_picture(const CompiledProject& project, Ticks time) {
    const Shot& shot = project.shot_at(time);
    const Stage& stage = project.stages[shot.stage];
    const Affine camera = view_of(project.camera_at(shot, time), project.width, project.height);
    Json out = Json::array();
    for (const Layer& layer : stage.layers)
        for (const std::size_t node : layer.nodes) list_objects(stage, node, layer.screen_space ? Affine{} : camera, time, out);
    return out;
}

void check_picture(const CompiledProject& project, const ValidProject& valid, Diagnostics& diagnostics) { PictureChecker(project, valid, diagnostics).run(); }

}  // namespace ae
