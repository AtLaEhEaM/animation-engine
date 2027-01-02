// The read-only files that ship with the engine: schemas (built in), environments, theme and assets.
#pragma once

#include <map>
#include <optional>
#include <string>

#include "core/files.h"
#include "core/schema.h"
#include "rig/rig.h"
#include "visuals/sketch.h"

namespace ae {

struct AssetVersion {
    Json entry;  // One item of the manifest's "assets".
    fs::path file;
};

class Library {
public:
    // `home` holds templates/ and, unless `assets` is given, assets/. Problems are reported and give nothing.
    static std::optional<Library> load(const fs::path& home, const fs::path& assets, Diagnostics& diagnostics);
    // Walks up from `start` to the first folder that contains templates/theme.json.
    static std::optional<fs::path> find_home(fs::path start);

    const SchemaSet& schemas() const { return schemas_; }
    // By ID. A place has one layout for wide and one for vertical pictures.
    const std::map<std::string, Json>& environments(bool portrait = false) const { return portrait ? portraits_ : environments_; }
    // In their default look.
    const std::map<std::string, std::shared_ptr<const Rig>>& rigs() const { return rigs_; }
    // The characters without clothes and accessories have these on offer, by character.
    const std::map<std::string, Json>& wardrobes() const { return wardrobes_; }
    // A character in the look of a project's object. The names in the look must exist (rig/outfit.h). Null only if
    // the wardrobe itself is damaged, with the reasons in `diagnostics`.
    std::shared_ptr<const Rig> dressed(const std::string& character, const Json& look, Diagnostics& diagnostics) const;
    const Json& theme() const { return theme_; }
    // The theme's colours and the widths of its fonts, for technical visuals.
    const std::shared_ptr<const Theme>& look() const { return look_; }
    // The theme with some colours replaced.
    Json theme_in(const Json& colors) const;
    const fs::path& home() const { return home_; }
    const fs::path& assets_folder() const { return assets_folder_; }

    // Assets by ID, then version.
    const std::map<std::string, std::map<int, AssetVersion>>& assets() const { return assets_; }
    std::int64_t asset_revision() const { return asset_revision_; }

private:
    explicit Library(SchemaSet schemas) : schemas_(std::move(schemas)) {}

    SchemaSet schemas_;
    std::map<std::string, Json> environments_;
    std::map<std::string, Json> portraits_;
    std::map<std::string, Json> bare_;  // The rigs as they are in their files.
    std::map<std::string, Json> wardrobes_;
    std::map<std::string, std::shared_ptr<const Rig>> rigs_;
    Json theme_;
    std::shared_ptr<const Theme> look_;
    std::map<std::string, std::map<int, AssetVersion>> assets_;
    std::int64_t asset_revision_ = 0;
    fs::path home_;
    fs::path assets_folder_;
};

// The schemas compiled into this executable.
SchemaSet built_in_schemas();

}  // namespace ae
