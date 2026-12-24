#include "core/diagnostics.h"

#include <algorithm>

namespace ae {

nlohmann::json Diagnostic::to_json() const {
    nlohmann::json out = {{"code", code}, {"severity", is_error() ? "error" : "warning"}, {"message", message}};
    const auto text = [&](const char* key, const std::string& value) {
        if (!value.empty()) out[key] = value;
    };
    text("file", file);
    if (pointer) out["pointer"] = *pointer;
    if (line > 0) {
        out["line"] = line;
        out["column"] = column;
    }
    text("object_id", object_id);
    text("chunk_id", chunk_id);
    text("clip_id", clip_id);
    if (time_ms) out["time_ms"] = *time_ms;
    if (!allowed_values.is_null()) out["allowed_values"] = allowed_values;
    text("suggestion", suggestion);
    return out;
}

void Diagnostics::add(Diagnostic diagnostic) {
    auto& list = diagnostic.is_error() ? errors_ : warnings_;
    if (list.size() >= kMaxErrors) return;
    const bool repeat = std::any_of(list.begin(), list.end(), [&](const Diagnostic& other) {
        return other.code == diagnostic.code && other.file == diagnostic.file && other.pointer == diagnostic.pointer &&
               other.message == diagnostic.message;
    });
    if (!repeat) list.push_back(std::move(diagnostic));
}

void Diagnostics::add(std::string code, std::string message) {
    Diagnostic diagnostic;
    diagnostic.code = std::move(code);
    diagnostic.message = std::move(message);
    add(std::move(diagnostic));
}

std::string closest_match(std::string_view wanted, const std::vector<std::string>& candidates) {
    if (wanted.size() > 200) return "";
    std::size_t best = std::max<std::size_t>(2, wanted.size() / 3) + 1;
    std::string result;
    for (const std::string& candidate : candidates) {
        std::vector<std::size_t> row(candidate.size() + 1);
        for (std::size_t j = 0; j < row.size(); ++j) row[j] = j;
        for (std::size_t i = 1; i <= wanted.size(); ++i) {
            std::size_t diagonal = row[0];
            row[0] = i;
            for (std::size_t j = 1; j < row.size(); ++j) {
                const std::size_t above = row[j];
                row[j] = std::min({above + 1, row[j - 1] + 1, diagonal + (wanted[i - 1] == candidate[j - 1] ? 0u : 1u)});
                diagonal = above;
            }
        }
        if (row.back() < best) {
            best = row.back();
            result = candidate;
        }
    }
    return result;
}

void suggest(Diagnostic& diagnostic, std::string_view wanted, const std::vector<std::string>& candidates) {
    diagnostic.allowed_values = candidates;
    if (const std::string match = closest_match(wanted, candidates); !match.empty())
        diagnostic.suggestion = "Use \"" + match + "\".";
}

}  // namespace ae
