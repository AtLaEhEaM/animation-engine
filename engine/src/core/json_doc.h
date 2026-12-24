#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <nlohmann/json.hpp>

#include "core/diagnostics.h"

namespace ae {

using Json = nlohmann::json;

// A parsed JSON file that remembers where each value was, for error messages.
class JsonDoc {
public:
    static constexpr std::size_t kMaxBytes = 16u << 20;
    static constexpr int kMaxDepth = 64;

    // Reports E_JSON_SYNTAX and returns nothing if the text is not valid JSON. Also rejects repeated
    // keys, which most parsers silently accept, and nesting deeper than kMaxDepth.
    static std::optional<JsonDoc> parse(std::string_view text, std::string file, Diagnostics& diagnostics);
    // For values that did not come from a file, such as embedded schemas and tests.
    static JsonDoc from_value(Json value, std::string file);

    const Json& value() const { return value_; }
    const std::string& file() const { return file_; }

    // A diagnostic with file, pointer, line and column filled in, and object_id, clip_id or chunk_id if
    // the pointer is inside one.
    Diagnostic at(std::string pointer, std::string code, std::string message) const;

private:
    Json value_;
    std::string file_;
    std::map<std::string, std::pair<int, int>, std::less<>> positions_;
};

std::string pointer_escape(std::string_view key);

}  // namespace ae
