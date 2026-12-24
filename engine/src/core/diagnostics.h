#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <nlohmann/json.hpp>

namespace ae {

// One problem, in the shape of common.schema.json#/definitions/diagnostic.
struct Diagnostic {
    std::string code;  // E_... is an error, W_... a warning.
    std::string message;
    std::string file;
    std::optional<std::string> pointer;
    int line = 0;
    int column = 0;
    std::string object_id;
    std::string chunk_id;
    std::string clip_id;
    std::optional<std::int64_t> time_ms;
    nlohmann::json allowed_values;
    std::string suggestion;

    bool is_error() const { return code.starts_with("E_"); }
    nlohmann::json to_json() const;
};

class Diagnostics {
public:
    static constexpr std::size_t kMaxErrors = 100;

    // Drops exact repeats, and everything of a severity past the limit.
    void add(Diagnostic diagnostic);
    void add(std::string code, std::string message);

    const std::vector<Diagnostic>& errors() const { return errors_; }
    const std::vector<Diagnostic>& warnings() const { return warnings_; }
    bool ok() const { return errors_.empty(); }

private:
    std::vector<Diagnostic> errors_;
    std::vector<Diagnostic> warnings_;
};

// The candidate with the smallest edit distance, or "" if none is reasonably close.
std::string closest_match(std::string_view wanted, const std::vector<std::string>& candidates);
// Sets allowed_values and, if something is close, suggestion.
void suggest(Diagnostic& diagnostic, std::string_view wanted, const std::vector<std::string>& candidates);

}  // namespace ae
