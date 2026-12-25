// Every error and warning code there is, for the capability manifest and the reference documentation.
#pragma once

#include <vector>

namespace ae {

struct Code {
    const char* code;  // E_... is an error, W_... a warning.
    const char* description;
    const char* suggestion;
};

const std::vector<Code>& codes();

}  // namespace ae
