// JSON-RPC 2.0 over standard input and output, one message per line (SPEC.md section 10.3).
//
// The method is the name of an operation, and the result is the same envelope that the command line prints.
// A render answers as soon as it has an ID. It goes on in the background, reports itself with the
// notification "render.progress", and ends with "render.finished", whose parameters are its envelope.
#pragma once

#include <iosfwd>

#include "registry/operations.h"

namespace ae {

// Runs until `in` ends, and then stops a render that is still going. Returns the exit code of the program.
int serve(Session session, std::istream& in, std::ostream& out);

}  // namespace ae
