#include "render/resources.h"

#include <algorithm>
#include <cstdio>
#include <set>

#include "core/font_metrics.h"
#include "render/renderer.h"

namespace ae {
namespace {

std::string code_point_name(std::uint32_t code_point) {
    char text[16];
    std::snprintf(text, sizeof text, "U+%04X", code_point);
    return text;
}

}  // namespace

BLImage half_size(const BLImage& image) {
    BLImageData from;
    image.get_data(&from);
    const int width = std::max(1, (from.size.w + 1) / 2);
    const int height = std::max(1, (from.size.h + 1) / 2);
    BLImage out(width, height, BL_FORMAT_PRGB32);
    BLImageData to;
    out.make_mutable(&to);
    for (int y = 0; y < height; ++y) {
        const auto row = [&](int source_y) {
            return static_cast<const std::uint8_t*>(from.pixel_data) + std::min(source_y, from.size.h - 1) * from.stride;
        };
        const std::uint8_t* upper = row(2 * y);
        const std::uint8_t* lower = row(2 * y + 1);
        std::uint8_t* target = static_cast<std::uint8_t*>(to.pixel_data) + y * to.stride;
        for (int x = 0; x < width; ++x) {
            const int left = std::min(2 * x, from.size.w - 1) * 4;
            const int right = std::min(2 * x + 1, from.size.w - 1) * 4;
            for (int c = 0; c < 4; ++c)
                target[x * 4 + c] = static_cast<std::uint8_t>((upper[left + c] + upper[right + c] + lower[left + c] + lower[right + c] + 2) / 4);
        }
    }
    return out;
}

std::shared_ptr<const Resources> Resources::load(const CompiledProject& project, const ValidProject& valid, Diagnostics& diagnostics) {
    auto out = std::make_shared<Resources>();
    const auto fail = [&](const char* code, const std::string& message) { diagnostics.add(code, message); };

    // Files are read here and handed over as memory, because Blend2D's own file functions have different
    // rules for non-English paths on Windows.
    for (const auto& [id, file] : project.fonts) {
        const auto bytes = read_file(project.assets_folder / path_from_utf8(file));
        BLArray<std::uint8_t> copy;
        BLFontData data;
        BLFontFace face;
        if (!bytes) {
            fail("E_ASSET_MISSING", "The font file \"" + file + "\" is missing from the asset library.");
        } else if (copy.reserve(bytes->size()) != BL_SUCCESS ||  // The pinned Blend2D's assign_data overruns without this.
                   copy.assign_data(reinterpret_cast<const std::uint8_t*>(bytes->data()), bytes->size()) != BL_SUCCESS ||
                   data.create_from_data(copy) != BL_SUCCESS || face.create_from_data(data, 0) != BL_SUCCESS) {
            fail("E_ASSET_FORMAT", "The font file \"" + file + "\" cannot be read.");
        } else {
            out->fonts_.emplace(id, std::move(face));
        }
    }

    for (const auto& [id, asset] : project.images) {
        const auto file = asset.entry["path"].get<std::string>();
        const auto bytes = read_file(asset.file);
        BLImage image;
        if (!bytes) {
            fail("E_ASSET_MISSING", "The file \"" + file + "\" of \"" + id + "\" is missing.");
            continue;
        }
        if (!as_text(*bytes).starts_with("\x89PNG") || image.read_from_data(bytes->data(), bytes->size()) != BL_SUCCESS ||
            image.convert(BL_FORMAT_PRGB32) != BL_SUCCESS) {
            fail("E_ASSET_FORMAT", "\"" + file + "\" is not a readable PNG image.");
            continue;
        }
        if (image.width() != asset.entry["width"].get<double>() || image.height() != asset.entry["height"].get<double>()) {
            fail("E_ASSET_FORMAT", "\"" + file + "\" is " + std::to_string(image.width()) + " x " + std::to_string(image.height()) +
                                       " pixels, which is not what the manifest says about \"" + id + "\".");
            continue;
        }
        std::vector<BLImage> levels = {std::move(image)};
        while (std::min(levels.back().width(), levels.back().height()) > 1 && levels.size() < 8) levels.push_back(half_size(levels.back()));
        out->images_.emplace(id, std::move(levels));
    }

    std::set<std::string> grey_effects;
    for (const Stage& stage : project.stages)
        for (const Effect& effect : stage.effects) {
            if (effect.kind != Effect::Kind::grey_world || !grey_effects.insert(effect.id).second) continue;
            for (const auto& [id, levels] : out->images_)
                for (const BLImage& level : levels) out->greyed_.emplace(std::pair(effect.id, &level), grey_image(level, effect.keep, effect.tolerance));
        }
    const auto identify = [&](const BLImage& image) { out->identities_.emplace(&image, frame_hash(image)); };
    for (const auto& [id, levels] : out->images_) std::for_each(levels.begin(), levels.end(), identify);
    for (const auto& [key, image] : out->greyed_) identify(image);

    // Every text an object shows at any time must be in its font.
    const auto check_glyphs = [&](const std::string& id, const std::string& shown, const JsonDoc& doc, const std::string& at) {
        std::set<std::uint32_t> missing;
        for (const Stage& stage : project.stages)
            for (const Node& node : stage.nodes) {
                const auto* text = node.id == id ? std::get_if<TextData>(&node.content) : nullptr;
                const auto face = text ? out->fonts_.find(text->font) : out->fonts_.end();
                if (face == out->fonts_.end()) continue;
                BLBitSet coverage;
                face->second.get_character_coverage(&coverage);
                for (const std::uint32_t code_point : code_points(shown))
                    if (code_point != '\n' && code_point != '\r' && code_point != '\t' && !coverage.has_bit(code_point)) missing.insert(code_point);
            }
        for (const std::uint32_t code_point : missing)
            diagnostics.add(doc.at(at, "E_GLYPH_MISSING", "The font of this text has no glyph for " + code_point_name(code_point) + "."));
    };
    for (const auto& [id, component] : valid.components) {
        std::map<std::string, std::string> shown;  // By font.
        for (const Ticks moment : component->moments()) {
            Sketch sketch(component->theme());
            component->draw(moment, [](const std::string&) { return Box{}; }, sketch);
            for (const VisualItem& item : sketch.items)
                if (const auto* text = std::get_if<TextData>(&item.what)) shown[text->font] += text->text;
        }
        std::set<std::uint32_t> missing;
        for (const auto& [font, text] : shown) {
            const auto face = out->fonts_.find(font);
            if (face == out->fonts_.end()) continue;
            BLBitSet coverage;
            face->second.get_character_coverage(&coverage);
            for (const std::uint32_t code_point : code_points(text))
                if (!coverage.has_bit(code_point)) missing.insert(code_point);
        }
        const Json& all = valid.files.project.value()["objects"];
        std::size_t index = 0;
        while (index < all.size() && all[index]["id"] != id) ++index;
        for (const std::uint32_t code_point : missing)
            diagnostics.add(valid.files.project.at("/objects/" + std::to_string(index), "E_GLYPH_MISSING", "This component shows " + code_point_name(code_point) + ", for which its font has no glyph."));
    }
    const Json& objects = valid.files.project.value()["objects"];
    for (std::size_t i = 0; i < objects.size(); ++i)
        if (objects[i]["type"] == "text")
            check_glyphs(objects[i]["id"].get<std::string>(), objects[i]["text"].get<std::string>(), valid.files.project, "/objects/" + std::to_string(i) + "/text");
    for (const PrimitiveClip& clip : valid.clips) {
        if (clip.property != "text") continue;
        for (const PrimitiveClip::Key& key : clip.keys)
            if (key.value && key.value->is_string()) check_glyphs(clip.target, key.value->get<std::string>(), valid.files.timeline, clip.pointer);
    }
    return diagnostics.ok() ? out : nullptr;
}

}  // namespace ae
