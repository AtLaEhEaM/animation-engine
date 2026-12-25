#include "compile/library.h"

#include "compile/catalog.h"
#include "compile/embedded_schemas.h"
#include "rig/outfit.h"

namespace ae {
namespace {

std::optional<JsonDoc> load_document(const fs::path& path, const std::string& name, const std::string& kind,
                                     const SchemaSet& schemas, Diagnostics& diagnostics) {
    const auto bytes = read_file(path);
    if (!bytes) {
        diagnostics.add("E_IO", "Cannot read the engine file " + path_to_utf8(path) + ".");
        return std::nullopt;
    }
    auto doc = JsonDoc::parse(as_text(*bytes), name, diagnostics);
    if (!doc || !schemas.validate(*doc, kind, diagnostics)) return std::nullopt;
    return doc;
}

}  // namespace

SchemaSet built_in_schemas() {
    std::map<std::string, Json> schemas;
    for (const EmbeddedFile& file : kEmbeddedSchemas) schemas.emplace(file.name, Json::parse(file.data, file.data + file.size));
    return SchemaSet(std::move(schemas));
}

std::optional<fs::path> Library::find_home(fs::path start) {
    std::error_code error;
    start = fs::weakly_canonical(start, error);
    for (;; start = start.parent_path()) {
        if (fs::is_regular_file(start / "templates" / "theme.json", error)) return start;
        if (!start.has_relative_path()) return std::nullopt;
    }
}

std::shared_ptr<const Rig> Library::dressed(const std::string& character, const Json& look, Diagnostics& diagnostics) const {
    const JsonDoc rig = JsonDoc::from_value(dress(bare_.at(character), wardrobes_.at(character), look), "templates/wardrobes/" + character + ".json");
    return schemas_.validate(rig, "rig", diagnostics) ? read_rig(rig, diagnostics) : nullptr;
}

std::optional<Library> Library::load(const fs::path& home, const fs::path& assets, Diagnostics& diagnostics) {
    Library library(built_in_schemas());
    library.home_ = home;
    library.assets_folder_ = assets.empty() ? home / "assets" : assets;

    auto theme = load_document(home / "templates" / "theme.json", "templates/theme.json", "theme", library.schemas_, diagnostics);
    if (!theme) return std::nullopt;
    library.theme_ = theme->value();
    for (const auto& [name, style] : library.theme_["text_styles"].items())
        if (!library.theme_["fonts"].contains(style["font"].get<std::string>()))
            diagnostics.add(theme->at("/text_styles/" + name + "/font", "E_REF_UNKNOWN", "The theme has no font with this ID."));

    // A missing or damaged font is reported when the project is opened for drawing.
    std::map<std::string, FontMetrics> metrics;
    for (const auto& [id, file] : library.theme_["fonts"].items())
        if (const auto bytes = read_file(library.assets_folder_ / path_from_utf8(file.get<std::string>())))
            if (auto widths = FontMetrics::read(*bytes)) metrics.emplace(id, std::move(*widths));
    library.look_ = std::make_shared<const Theme>(Theme::from(library.theme_, std::move(metrics)));

    std::error_code error;
    for (const auto& item : fs::directory_iterator(home / "templates" / "scenes", error)) {
        if (item.path().extension() != ".json") continue;
        const std::string name = "templates/scenes/" + path_to_utf8(item.path().filename());
        if (auto doc = load_document(item.path(), name, "scene_template", library.schemas_, diagnostics))
            (doc->value().value("orientation", "landscape") == "portrait" ? library.portraits_ : library.environments_).emplace(doc->value()["id"].get<std::string>(), doc->value());
    }
    if (error) diagnostics.add("E_IO", "Cannot list " + path_to_utf8(home / "templates" / "scenes") + ".");
    for (const catalog::Character& character : catalog::characters()) {
        const std::string name = character.id + ".json";
        auto doc = load_document(home / "templates" / "characters" / name, "templates/characters/" + name, "rig", library.schemas_, diagnostics);
        if (!doc) continue;
        if (doc->value()["id"] != character.id) diagnostics.add(doc->at("/id", "E_REF_UNKNOWN", "This file must hold the character \"" + character.id + "\"."));
        if (doc->value()["id"] != character.id || !read_rig(*doc, diagnostics)) continue;
        auto wardrobe = load_document(home / "templates" / "wardrobes" / name, "templates/wardrobes/" + name, "wardrobe", library.schemas_, diagnostics);
        if (!wardrobe) continue;
        bool known = true;
        check_look(wardrobe->value(), wardrobe->value()["default"], [&](const LookProblem& problem) {
            known = false;
            diagnostics.add(wardrobe->at("/default" + problem.pointer, "E_REF_UNKNOWN", problem.message));
        });
        library.bare_.emplace(character.id, doc->value());
        library.wardrobes_.emplace(character.id, wardrobe->value());
        if (!known) continue;
        if (auto rig = library.dressed(character.id, wardrobe->value()["default"], diagnostics)) library.rigs_.emplace(character.id, std::move(rig));
    }

    const fs::path manifest_path = library.assets_folder_ / "manifest.json";
    if (fs::exists(manifest_path, error)) {
        if (auto manifest = load_document(manifest_path, "assets/manifest.json", "asset_manifest", library.schemas_, diagnostics)) {
            library.asset_revision_ = static_cast<std::int64_t>(manifest->value()["revision"].get<double>());
            const Json& entries = manifest->value()["assets"];
            for (std::size_t i = 0; i < entries.size(); ++i) {
                const Json& entry = entries[i];
                const auto id = entry["id"].get<std::string>();
                const auto version = entry["version"].get<double>();
                const std::string at = "/assets/" + std::to_string(i);
                if (version > 1'000'000) {
                    diagnostics.add(manifest->at(at + "/version", "E_VALUE_RANGE", "Asset versions stop at 1000000."));
                    continue;
                }
                AssetVersion asset{entry, library.assets_folder_ / path_from_utf8(entry["path"].get<std::string>())};
                if (!library.assets_[id].emplace(static_cast<int>(version), std::move(asset)).second)
                    diagnostics.add(manifest->at(at, "E_ID_DUPLICATE", "Asset \"" + id + "\" lists this version twice."));
            }
        }
    }
    if (!diagnostics.ok()) return std::nullopt;
    return library;
}

}  // namespace ae
