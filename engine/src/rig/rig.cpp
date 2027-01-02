#include "rig/rig.h"

#include <algorithm>
#include <cmath>
#include <set>

#include "compile/catalog.h"
#include "rig/character.h"

namespace ae {
namespace {

Vec2 vec2(const Json& value) { return {value[0].get<double>(), value[1].get<double>()}; }
Color color(const Json& value) { return parse_color(value.get<std::string>()); }

class RigReader {
public:
    RigReader(const JsonDoc& doc, Diagnostics& diagnostics) : doc_(doc), json_(doc.value()), diagnostics_(diagnostics) {}

    std::shared_ptr<const Rig> read() {
        rig_.id = json_["id"].get<std::string>();
        const catalog::Character* character = catalog::find_character(rig_.id);
        if (!character) {
            fail("/id", "E_REF_UNKNOWN", "The engine has no character called \"" + rig_.id + "\".");
            return nullptr;
        }
        read_ink();
        read_parts();
        read_chains();
        read_hands();
        read_tentacles();
        read_face(*character);
        if (!ok_) return nullptr;
        read_anchors();
        if (!ok_) return nullptr;
        return std::make_shared<const Rig>(std::move(rig_));
    }

private:
    void fail(const std::string& at, const char* code, const std::string& message) {
        ok_ = false;
        diagnostics_.add(doc_.at(at, code, message));
    }

    int part(const Json& name, const std::string& at) {
        const int found = rig_.find_part(name.get<std::string>());
        if (found < 0) fail(at, "E_REF_UNKNOWN", "The rig has no part called " + name.dump() + ".");
        return found;
    }

    void read_ink() {
        if (!json_.contains("ink")) return;
        const Json& ink = json_["ink"];
        rig_.ink.color = color(ink["color"]);
        rig_.ink.outline = ink["outline"].get<double>();
        if (!ink.contains("hatch")) return;
        const Json& hatch = ink["hatch"];
        rig_.ink.hatch = color(hatch["color"]);
        rig_.ink.spacing = hatch["spacing"].get<double>();
        rig_.ink.width = hatch["width"].get<double>();
    }

    void read_parts() {
        const Json& parts = json_["parts"];
        for (std::size_t i = 0; i < parts.size(); ++i) {
            const Json& from = parts[i];
            const std::string at = "/parts/" + std::to_string(i);
            RigPart out;
            out.id = from["id"].get<std::string>();
            if (rig_.find_part(out.id) >= 0) fail(at + "/id", "E_ID_DUPLICATE", "Another part already has this ID.");
            // Looking only at earlier parts also rules out loops.
            if (from.contains("parent")) out.parent = part(from["parent"], at + "/parent");
            out.position = vec2(from["position"]);
            out.z = static_cast<int>(std::clamp(from["z"].get<double>(), -1.0e6, 1.0e6));
            out.recolor = from.value("recolor", false);
            out.follow = from.value("follow", 0.0);
            out.on_face = from.value("on_face", false);
            if (from.contains("tentacle")) {
                if (from.contains("parent")) fail(at + "/tentacle", "E_VALUE_RANGE", "A part hangs either on a tentacle or on a parent.");
                out.tentacle = from["tentacle"].get<std::string>().back() - '1';
            } else if (out.parent >= 0) {
                out.tentacle = rig_.parts[static_cast<std::size_t>(out.parent)].tentacle;
            }
            out.sleeve = from.value("sleeve", 0.0);
            if (from.contains("while_free")) out.while_free = channel::from_name(from["while_free"].get<std::string>());
            if (from.contains("rotation_limits")) {
                out.lowest = from["rotation_limits"][0].get<double>();
                out.highest = from["rotation_limits"][1].get<double>();
                if (out.lowest > out.highest) fail(at + "/rotation_limits", "E_VALUE_RANGE", "The lower limit comes first.");
            }
            if (from.contains("placeholder")) read_art(from, at, out);
            if (from.value("continues", false)) read_cover(at, out);
            rig_.parts.push_back(std::move(out));
        }
    }

    void read_art(const Json& from, const std::string& at, RigPart& out) {
        const Json& art = from["placeholder"];
        const double scale = from.value("art_scale", 1.0);
        const Vec2 pivot = vec2(from["pivot"]);
        ShapeData shape;
        shape.size = vec2(art["size"]);
        shape.fill = color(art["color"]);
        out.art_offset = {-pivot.x * scale, -pivot.y * scale};
        const auto kind = art["shape"].get<std::string>();
        if (kind == "path") {
            std::string problem = "A path needs \"path\"";
            auto path = art.contains("path") ? parse_svg_path(art["path"].get<std::string>(), problem) : std::nullopt;
            if (!path) return fail(at + "/placeholder", "E_VALUE_TYPE", problem + ".");
            shape.kind = ShapeData::Kind::path;
            shape.path = std::move(*path);
        } else {
            shape.kind = kind == "ellipse" ? ShapeData::Kind::ellipse : ShapeData::Kind::rect;
            if (kind == "capsule") shape.corner_radius = std::min(shape.size.x, shape.size.y) / 2.0;
            out.art_offset.x += shape.size.x / 2.0;
            out.art_offset.y += shape.size.y / 2.0;
        }
        if (const double width = from.value("outline", rig_.ink.outline); width > 0.0) {
            shape.stroke = rig_.ink.color;
            shape.stroke_width = width;
        }
        if (from.contains("shade") && rig_.ink.spacing > 0.0) out.hatch = hatching(shape, vec2(from["shade"]), rig_.ink);
        out.art = std::move(shape);
        out.shade = from.contains("shade") ? vec2(from["shade"]) : Vec2{};
    }

    // The end of the parent, from a little above the joint down to it. It hides the line around this part's
    // own round end, so the two look like one limb however they bend.
    void read_cover(const std::string& at, RigPart& out) {
        const RigPart* parent = out.parent < 0 ? nullptr : &rig_.parts[static_cast<std::size_t>(out.parent)];
        if (!parent || !parent->art || parent->art->kind != ShapeData::Kind::rect || !out.art)
            return fail(at + "/continues", "E_VALUE_RANGE", "Only a part with a shape can continue, and its parent must be a capsule or a rect.");
        const double line = parent->art->stroke_width;
        const double radius = std::max(parent->art->size.x, out.art->size.x) / 2.0;
        ShapeData piece;
        piece.kind = ShapeData::Kind::rect;
        piece.size = {parent->art->size.x - line, radius + line};
        piece.fill = parent->art->fill;
        const Vec2 middle{parent->art_offset.x, out.position.y - piece.size.y / 2.0};
        out.cover.push_back({std::move(piece), place(middle, 0.0)});
        if (parent->hatch) {
            const double bottom = out.position.y - parent->art_offset.y;
            out.cover.push_back({hatching(*parent->art, parent->shade, rig_.ink, {bottom - radius - line, bottom}), place(parent->art_offset, 0.0)});
        }
    }

    void read_chains() {
        if (json_.contains("ik_chains")) {
            const Json& chains = json_["ik_chains"];
            for (std::size_t i = 0; i < chains.size(); ++i) {
                const std::string at = "/ik_chains/" + std::to_string(i);
                RigChain out;
                out.upper = part(chains[i]["upper"], at + "/upper");
                out.lower = part(chains[i]["lower"], at + "/lower");
                out.end = part(chains[i]["end"], at + "/end");
                if (!ok_) return;
                const auto length = [&](int index) {
                    const Vec2 p = rig_.parts[static_cast<std::size_t>(index)].position;
                    return std::sqrt(p.x * p.x + p.y * p.y);
                };
                out.upper_length = length(out.lower);
                out.lower_length = length(out.end);
                out.bend = chains[i]["bend"] == "positive" ? 1.0 : -1.0;
                if (rig_.parts[static_cast<std::size_t>(out.lower)].parent != out.upper || rig_.parts[static_cast<std::size_t>(out.end)].parent != out.lower ||
                    !(out.upper_length > 1.0) || !(out.lower_length > 1.0))
                    fail(at, "E_VALUE_RANGE", "The three parts must hang from each other, with some length between them.");
                const auto id = chains[i]["id"].get<std::string>();
                if (id == "arm_left") rig_.arms[0] = out;
                else if (id == "arm_right") rig_.arms[1] = out;
                else if (id == "leg_left") rig_.legs[0] = out;
                else if (id == "leg_right") rig_.legs[1] = out;
                else fail(at + "/id", "E_REF_UNKNOWN", "Chains are called arm_left, arm_right, leg_left and leg_right.");
            }
        }
        const auto driven = [&](const char* channel) {
            const Json& channels = json_["channels"];
            return channels.contains(channel) && !channels[channel].empty() ? part(channels[channel][0], std::string("/channels/") + channel + "/0") : -1;
        };
        rig_.body = driven("body");
        rig_.head = driven("head");
        if (rig_.body < 0) return fail("/channels", "E_REF_UNKNOWN", "The channel \"body\" must name the part that leans.");
        const int below = rig_.parts[static_cast<std::size_t>(rig_.body)].parent;
        rig_.pelvis = below >= 0 ? below : rig_.body;
        const bool limbs = rig_.arms[0].upper >= 0 && rig_.arms[1].upper >= 0 && rig_.legs[0].upper >= 0 && rig_.legs[1].upper >= 0;
        if (rig_.id == "balthazar" && (!limbs || rig_.head < 0)) fail("", "E_REF_UNKNOWN", "Balthazar needs a head and the chains of both arms and both legs.");
    }

    void read_hands() {
        if (!json_.contains("hands")) return;
        if (rig_.arms[0].end < 0 || rig_.arms[1].end < 0) return fail("/hands", "E_REF_UNKNOWN", "Hands need the chains of both arms.");
        for (const RigChain& arm : rig_.arms)
            for (const int index : {arm.upper, arm.lower, arm.end})
                if (!rig_.parts[static_cast<std::size_t>(index)].art) return fail("/hands", "E_VALUE_RANGE", "The parts of an arm need a placeholder, which gives the limb its colour and width.");
        for (const char* name : {"relaxed", "open", "fist", "point"}) {
            const Json& from = json_["hands"][name];
            HandArt out;
            for (const auto& [field, shape] : {std::pair{"path", &out.shape}, std::pair{"lines", &out.lines}}) {
                std::string problem = "A hand needs a path";
                auto path = parse_svg_path(from[field].get<std::string>(), problem);
                if (!path) return fail(std::string("/hands/") + name + "/" + field, "E_VALUE_TYPE", problem + ".");
                shape->kind = ShapeData::Kind::path;
                shape->path = std::move(*path);
                shape->stroke = rig_.ink.color;
                shape->stroke_width = rig_.ink.outline * (shape == &out.shape ? 0.9 : 0.6);
            }
            rig_.hands.push_back(std::move(out));
        }
    }

    void read_tentacles() {
        if (json_.contains("tentacles")) {
            rig_.tentacles.resize(8);
            std::set<std::string> seen;
            const Json& all = json_["tentacles"];
            for (std::size_t i = 0; i < all.size(); ++i) {
                const Json& from = all[i];
                const std::string at = "/tentacles/" + std::to_string(i);
                const auto id = from["id"].get<std::string>();
                if (!seen.insert(id).second) {
                    fail(at + "/id", "E_ID_DUPLICATE", "Another tentacle already has this ID.");
                    continue;
                }
                RigTentacle& out = rig_.tentacles[static_cast<std::size_t>(id.back() - '1')];
                out.root = vec2(from["root"]);
                for (const Json& point : from["rest_points"]) out.points.push_back(vec2(point));
                if (out.points.size() != 6) fail(at + "/rest_points", "E_VALUE_RANGE", "A tentacle has exactly 6 points.");
                out.width_root = from["width_root"].get<double>();
                out.width_tip = from["width_tip"].get<double>();
                out.z = static_cast<int>(std::clamp(from["z"].get<double>(), -1.0e6, 1.0e6));
                out.phase = from["phase"].get<double>();
            }
        } else if (rig_.id == "octopus") {
            fail("", "E_REF_UNKNOWN", "The octopus needs its eight tentacles.");
        }
        for (std::size_t i = 0; i < rig_.parts.size(); ++i)
            if (rig_.parts[i].tentacle >= 0 && (rig_.tentacles.empty() || static_cast<int>(i) <= rig_.body)) fail("/parts/" + std::to_string(i) + "/tentacle", "E_REF_UNKNOWN", "Only a character with tentacles can hold this, and it comes after the body.");
        if (json_.contains("mood_palette"))
            for (const auto& [name, colors] : json_["mood_palette"].items()) rig_.moods[name] = {color(colors["shade"]), color(colors["base"]), color(colors["light"])};
        else if (rig_.id == "octopus") fail("", "E_REF_UNKNOWN", "The octopus needs a mood_palette.");
    }

    void read_face(const catalog::Character& character) {
        const Json& face = json_["face"];
        rig_.face = {vec2(face["eye"]),
                     vec2(face["eye_size"]),
                     face["pupil"].get<double>(),
                     face["brow_height"].get<double>(),
                     face["brow_width"].get<double>(),
                     face["brow_thickness"].get<double>(),
                     vec2(face["mouth"]),
                     vec2(face["mouth_size"]),
                     color(face["skin"]),
                     color(face["line"]),
                     color(face["iris"])};
        rig_.face.white = face.contains("white") ? color(face["white"]) : Color{0xFFFFFFFFu};
        rig_.face.outline = face.value("outline", 0.0);
        rig_.face.blink_apart = face.value("blink_apart", 0.0);
        if (face.contains("monocle")) {
            const Json& glass = face["monocle"];
            rig_.face.glass = Eyeglass{glass["radius"].get<double>(), glass["width"].get<double>(), color(glass["color"]), vec2(glass["chain"]), vec2(glass["drop"])};
        }
        const Json& all = json_["expressions"];
        for (std::size_t i = 0; i < all.size(); ++i) {
            const std::string at = "/expressions/" + std::to_string(i);
            const auto eye = all[i]["eye_shape"].get<std::string>();
            const auto mouth = all[i]["mouth_shape"].get<std::string>();
            const auto known = [&](const std::vector<std::string>& names, const std::string& name, const char* field) {
                if (std::find(names.begin(), names.end(), name) != names.end()) return true;
                Diagnostic problem = doc_.at(at + field, "E_REF_UNKNOWN", "There is no shape called \"" + name + "\".");
                suggest(problem, name, names);
                diagnostics_.add(std::move(problem));
                return ok_ = false;
            };
            if (known(eye_shape_names(), eye, "/eye_shape") && known(mouth_shape_names(), mouth, "/mouth_shape"))
                rig_.expressions[all[i]["id"].get<std::string>()] = {eye_shape(eye), all[i]["eye_open"].get<double>(), all[i]["brow"].get<double>(), mouth_shape(mouth)};
        }
        for (const std::string& name : character.expressions)
            if (!rig_.expressions.contains(name)) fail("/expressions", "E_REF_UNKNOWN", "The expression \"" + name + "\" is missing.");
        for (const catalog::Action& action : character.actions)
            if (std::find(json_["actions"].begin(), json_["actions"].end(), Json(action.id)) == json_["actions"].end())
                fail("/actions", "E_ACTION_UNKNOWN", "The action \"" + action.id + "\" is missing.");
    }

    void read_anchors() {
        // With every joint at rest nothing is turned, so positions simply add up.
        std::vector<Vec2> joints;
        const auto tip = [&](int index) {
            const RigTentacle& tentacle = rig_.tentacles[static_cast<std::size_t>(index)];
            const Vec2 body = joints[static_cast<std::size_t>(rig_.body)];
            return Vec2{body.x + tentacle.root.x + tentacle.points[5].x, body.y + tentacle.root.y + tentacle.points[5].y};
        };
        for (const RigPart& each : rig_.parts) {
            const Vec2 base = each.parent >= 0 ? joints[static_cast<std::size_t>(each.parent)] : each.tentacle >= 0 ? tip(each.tentacle) : Vec2{};
            joints.push_back({base.x + each.position.x, base.y + each.position.y});
        }
        if (rig_.walks()) rig_.ankle = -joints[static_cast<std::size_t>(rig_.legs[1].end)].y;
        const Json& all = json_["anchors"];
        for (std::size_t i = 0; i < all.size(); ++i) {
            RigAnchor out;
            out.position = vec2(all[i]["position"]);
            const auto name = all[i]["part"].get<std::string>();
            const std::string at = "/anchors/" + std::to_string(i) + "/part";
            if (name.starts_with("tentacle_") && rig_.tentacles.size() == 8 && name.size() == 10 && name[9] >= '1' && name[9] <= '8') {
                // Tentacles follow the parts in numbering. An anchor on one is at its tip.
                const std::size_t index = static_cast<std::size_t>(name[9] - '1');
                out.part = static_cast<int>(rig_.parts.size() + index);
                out.rest = tip(static_cast<int>(index));
            } else {
                out.part = part(all[i]["part"], at);
                if (out.part < 0) continue;
                const Vec2 joint = joints[static_cast<std::size_t>(out.part)];
                out.rest = {joint.x + out.position.x, joint.y + out.position.y};
            }
            rig_.anchors[all[i]["id"].get<std::string>()] = out;
        }
        for (const char* name : {"head", "face", "center", "feet"})
            if (!rig_.anchors.contains(name)) fail("/anchors", "E_REF_UNKNOWN", std::string("The anchor \"") + name + "\" is missing.");
        // Every part can be named too, unless an anchor already has its name.
        for (std::size_t i = 0; i < rig_.parts.size(); ++i) rig_.anchors.try_emplace(rig_.parts[i].id, RigAnchor{static_cast<int>(i), {}, joints[i]});
    }

    const JsonDoc& doc_;
    const Json& json_;
    Diagnostics& diagnostics_;
    Rig rig_;
    bool ok_ = true;
};

double tone(Color color, int shift) { return static_cast<double>((color.argb >> shift) & 0xFFu); }

}  // namespace

bool Rig::has_part_below(int part, int above) const {
    while (part >= 0 && part != above) part = parts[static_cast<std::size_t>(part)].parent;
    return part >= 0;
}

int Rig::find_part(const std::string& name) const {
    const auto found = std::find_if(parts.begin(), parts.end(), [&](const RigPart& part) { return part.id == name; });
    return found == parts.end() ? -1 : static_cast<int>(found - parts.begin());
}

std::vector<std::string> Rig::places() const {
    std::vector<std::string> out;
    for (const auto& [name, unused] : anchors) out.push_back(name);
    return out;
}

Vec2 Rig::rest_of(const std::string& place) const { return anchors.at(place.empty() ? "center" : place).rest; }

std::shared_ptr<const Rig> read_rig(const JsonDoc& doc, Diagnostics& diagnostics) { return RigReader(doc, diagnostics).read(); }

MoodColors mood_colors(const Rig& rig, Color base) {
    // The step from base to shade, and to light, is an average of the named moods, nearer ones counting more.
    double total = 0.0;
    double shade[3] = {};
    double light[3] = {};
    constexpr int shifts[3] = {16, 8, 0};
    for (const auto& [unused, mood] : rig.moods) {
        double distance = 0.0;
        for (const int shift : shifts) distance += (tone(base, shift) - tone(mood.base, shift)) * (tone(base, shift) - tone(mood.base, shift));
        if (distance == 0.0) return {mood.shade, base, mood.light};
        const double weight = 1.0 / distance;
        total += weight;
        for (int i = 0; i < 3; ++i) {
            shade[i] += weight * (tone(mood.shade, shifts[i]) - tone(mood.base, shifts[i]));
            light[i] += weight * (tone(mood.light, shifts[i]) - tone(mood.base, shifts[i]));
        }
    }
    if (!(total > 0.0)) return {base, base, base};
    const auto moved = [&](const double (&step)[3]) {
        std::uint32_t out = base.argb & 0xFF000000u;
        for (int i = 0; i < 3; ++i) out |= static_cast<std::uint32_t>(std::clamp(tone(base, shifts[i]) + step[i] / total, 0.0, 255.0) + 0.5) << shifts[i];
        return Color{out};
    };
    return {moved(shade), base, moved(light)};
}

}  // namespace ae
