// Looks at the compiled picture for text that is too small to read or too near the edge (SPEC.md section 9.1).
#pragma once

#include "compile/scene.h"

namespace ae {

// Adds at most one W_TEXT_TOO_SMALL and one W_OUTSIDE_SAFE_AREA per object, with the first time it happens.
void check_picture(const CompiledProject& project, const ValidProject& valid, Diagnostics& diagnostics);

}  // namespace ae
