#include "rig/outfit.h"

#include <algorithm>

namespace ae {
namespace {

const Json* find_by_id(const Json& list, const std::string& id) {
    const auto found = std::find_if(list.begin(), list.end(), [&](const Json& each) { return each["id"] == id; });
    return found == list.end() ? nullptr : &*found;
}

std::vector<std::string> ids(const Json& list) {
    std::vector<std::string> out;
    for (const Json& each : list) out.push_back(each["id"].get<std::string>());
    return out;
}

// `limb` is the tentacle that holds the item, or empty for something worn.
void put_on(Json& rig, const Json& item, const std::string& limb) {
    if (item.contains("changes"))
        for (const auto& [id, change] : item["changes"].items()) {
            const auto part = std::find_if(rig["parts"].begin(), rig["parts"].end(), [&, name = id](const Json& each) { return each["id"] == name; });
            if (part == rig["parts"].end()) continue;  // Another item has taken it away.
            if (change.is_null()) rig["parts"].erase(part);
            else part->merge_patch(change);
        }
    if (item.contains("face")) rig["face"].merge_patch(item["face"]);
    if (!item.contains("parts")) return;
    // Two arms may hold the same thing, so its parts get the number of the arm.
    const std::string suffix = limb.empty() ? "" : "_" + limb.substr(limb.find('_') + 1);
    for (Json part : item["parts"]) {
        part["id"] = part["id"].get<std::string>() + suffix;
        if (part.contains("parent") && !limb.empty()) part["parent"] = part["parent"].get<std::string>() + suffix;
        else if (!limb.empty()) part["tentacle"] = limb;
        rig["parts"].push_back(std::move(part));
    }
}

}  // namespace

void check_look(const Json& wardrobe, const Json& look, const std::function<void(const LookProblem&)>& report) {
    const Json& slots = wardrobe["slots"];
    const auto check_item = [&](const Json& slot, const Json& item, const std::string& at) {
        const auto name = item.get<std::string>();
        if (!find_by_id(slot["items"], name)) report({at, "There is no \"" + name + "\" for the slot \"" + slot["id"].get<std::string>() + "\".", name, ids(slot["items"])});
    };
    for (const auto& [name, wanted] : look.items()) {
        const Json* slot = find_by_id(slots, name);
        if (!slot) {
            report({"/" + name, "This character has no slot called \"" + name + "\".", name, ids(slots)});
        } else if (name == "arms") {
            for (const auto& [limb, item] : wanted.items()) check_item(*slot, item, "/arms/" + limb);
        } else {
            check_item(*slot, wanted, "/" + name);
        }
    }
}

Json dress(const Json& rig, const Json& wardrobe, const Json& look) {
    Json out = rig;
    // In the order of the wardrobe, so that a look always means the same picture.
    for (const Json& slot : wardrobe["slots"]) {
        const auto name = slot["id"].get<std::string>();
        if (!look.contains(name)) continue;
        if (name != "arms") put_on(out, *find_by_id(slot["items"], look[name].get<std::string>()), "");
        else
            for (const auto& [limb, item] : look[name].items()) put_on(out, *find_by_id(slot["items"], item.get<std::string>()), limb);
    }
    return out;
}

}  // namespace ae
