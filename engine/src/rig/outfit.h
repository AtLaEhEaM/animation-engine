// Clothes and accessories: puts what a "look" names on a bare rig. Both are JSON until the rig is read, so an
// item can be anything that a rig can say.
#pragma once

#include <functional>
#include <string>
#include <vector>

#include "core/json_doc.h"

namespace ae {

struct LookProblem {
    std::string pointer;  // Within the look.
    std::string message;
    std::string wanted;
    std::vector<std::string> known;
};

// Reports every name in the look that the wardrobe does not have.
void check_look(const Json& wardrobe, const Json& look, const std::function<void(const LookProblem&)>& report);

// The rig with the items of the look, which must have passed check_look. A slot that the look leaves out is empty.
Json dress(const Json& rig, const Json& wardrobe, const Json& look);

}  // namespace ae
