// Looks at the compiled picture for text that is too small to read, too near the edge or behind a character (SPEC.md section 9.1).
#pragma once

#include "compile/scene.h"

namespace ae {

// Adds at most one W_TEXT_TOO_SMALL and one W_OUTSIDE_SAFE_AREA per object, and a W_CHARACTER_COVERS_CONTENT each
// time it is covered for longer, with the first time it happens.
void check_picture(const CompiledProject& project, const ValidProject& valid, Diagnostics& diagnostics);

// Where the project's visible objects, and the parts of components, are on the picture at a time. In pixels of the
// canvas, as [{"id": ..., "box": [left, top, width, height], "parts": {name: box}}]. Leaves out the environment.
Json objects_on_picture(const CompiledProject& project, Ticks time);

}  // namespace ae
