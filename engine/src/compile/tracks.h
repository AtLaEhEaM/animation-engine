// Connects clips to the nodes they change.
#pragma once

#include <set>
#include <string>
#include <vector>

#include "compile/scene.h"

namespace ae {

// Adds a track to `node` for each of its `properties` that a clip changes and the renderer can show.
// `clips` must be sorted by start. The IDs of the clips that found a place go into `used`.
void add_tracks(Node& node, const std::vector<catalog::Property>& properties, const std::vector<PrimitiveClip>& clips, std::set<std::string>& used);

// The changes that `clips`, all of one target, make to one property. `own` is the object's own value.
Track make_track(const catalog::Property& property, const std::optional<Value>& own, const std::vector<const PrimitiveClip*>& clips, std::set<std::string>& used);

}  // namespace ae
