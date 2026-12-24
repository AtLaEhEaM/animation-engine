#include "core/json_doc.h"

#include <set>

namespace ae {
namespace {

using Positions = std::map<std::string, std::pair<int, int>, std::less<>>;

std::pair<int, int> line_and_column(std::string_view text, std::size_t offset) {
    int line = 1;
    int column = 1;
    for (std::size_t i = 0; i < offset && i < text.size(); ++i) {
        if (text[i] == '\n') {
            ++line;
            column = 1;
        } else if ((static_cast<unsigned char>(text[i]) & 0xC0) != 0x80) {
            ++column;  // Count characters, not UTF-8 bytes.
        }
    }
    return {line, column};
}

// Offset of the first bracket nested too deeply, or npos.
std::size_t find_too_deep(std::string_view text) {
    int depth = 0;
    bool in_string = false;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (in_string) {
            if (c == '\\') ++i;
            else if (c == '"') in_string = false;
        } else if (c == '"') {
            in_string = true;
        } else if (c == '{' || c == '[') {
            if (++depth > JsonDoc::kMaxDepth) return i;
        } else if (c == '}' || c == ']') {
            --depth;
        }
    }
    return std::string_view::npos;
}

// Walks text that is already known to be valid JSON and records where every value starts.
class PositionScanner {
public:
    PositionScanner(std::string_view text, Positions& out) : text_(text), out_(out) {
        if (text_.starts_with("\xEF\xBB\xBF")) pos_ = 3;
    }

    // Returns the offset of a repeated key, or npos.
    std::size_t run() {
        value("");
        return repeated_;
    }

    std::string repeated_key;

private:
    void advance() {
        const char c = text_[pos_++];
        if (c == '\n') {
            ++line_;
            column_ = 1;
        } else if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) {
            ++column_;
        }
    }
    char peek() {
        while (text_[pos_] == ' ' || text_[pos_] == '\t' || text_[pos_] == '\n' || text_[pos_] == '\r') advance();
        return text_[pos_];
    }
    std::string string() {
        const std::size_t start = pos_;
        advance();
        while (text_[pos_] != '"') {
            if (text_[pos_] == '\\') advance();
            advance();
        }
        advance();
        const std::string_view raw = text_.substr(start, pos_ - start);
        if (raw.find('\\') == std::string_view::npos) return std::string(raw.substr(1, raw.size() - 2));
        return Json::parse(raw).get<std::string>();
    }
    void value(const std::string& pointer) {
        const char c = peek();
        out_.emplace(pointer, std::pair{line_, column_});
        if (c == '{') {
            advance();
            std::set<std::string, std::less<>> keys;
            while (peek() != '}') {
                if (text_[pos_] == ',') {
                    advance();
                    peek();
                }
                const std::size_t key_offset = pos_;
                const std::string key = string();
                if (!keys.insert(key).second && repeated_ == std::string_view::npos) {
                    repeated_ = key_offset;
                    repeated_key = key;
                }
                peek();
                advance();  // The colon.
                value(pointer + "/" + pointer_escape(key));
            }
            advance();
        } else if (c == '[') {
            advance();
            for (std::size_t index = 0; peek() != ']'; ++index) {
                if (text_[pos_] == ',') advance();
                value(pointer + "/" + std::to_string(index));
            }
            advance();
        } else if (c == '"') {
            string();
        } else {
            while (pos_ < text_.size() && std::string_view(",]} \t\r\n").find(text_[pos_]) == std::string_view::npos) advance();
        }
    }

    std::string_view text_;
    Positions& out_;
    std::size_t pos_ = 0;
    std::size_t repeated_ = std::string_view::npos;
    int line_ = 1;
    int column_ = 1;
};

}  // namespace

std::string pointer_escape(std::string_view key) {
    std::string out;
    for (const char c : key) {
        if (c == '~') out += "~0";
        else if (c == '/') out += "~1";
        else out += c;
    }
    return out;
}

std::optional<JsonDoc> JsonDoc::parse(std::string_view text, std::string file, Diagnostics& diagnostics) {
    const auto fail = [&](std::size_t offset, std::string message) {
        Diagnostic diagnostic;
        diagnostic.code = "E_JSON_SYNTAX";
        diagnostic.message = std::move(message);
        diagnostic.file = file;
        std::tie(diagnostic.line, diagnostic.column) = line_and_column(text, offset);
        diagnostics.add(std::move(diagnostic));
        return std::nullopt;
    };
    if (text.size() > kMaxBytes) return fail(0, "The file is larger than 16 MB.");
    if (const std::size_t deep = find_too_deep(text); deep != std::string_view::npos)
        return fail(deep, "Values are nested more than 64 levels deep.");

    JsonDoc doc;
    try {
        doc.value_ = Json::parse(text);
    } catch (const Json::parse_error& error) {
        // "[json.exception.parse_error.101] parse error at line 1, column 2: <the useful part>"
        std::string message = error.what();
        if (const auto cut = message.find(": "); cut != std::string::npos) message = message.substr(cut + 2);
        return fail(error.byte > 0 ? error.byte - 1 : 0, "This is not valid JSON: " + message + ".");
    } catch (const Json::exception&) {
        return fail(0, "The file contains a number that is too large.");
    }
    PositionScanner scanner(text, doc.positions_);
    if (const std::size_t repeated = scanner.run(); repeated != std::string_view::npos)
        return fail(repeated, "The key \"" + scanner.repeated_key + "\" appears twice in the same object.");
    doc.file_ = std::move(file);
    return doc;
}

JsonDoc JsonDoc::from_value(Json value, std::string file) {
    JsonDoc doc;
    doc.value_ = std::move(value);
    doc.file_ = std::move(file);
    return doc;
}

Diagnostic JsonDoc::at(std::string pointer, std::string code, std::string message) const {
    Diagnostic out;
    out.code = std::move(code);
    out.message = std::move(message);
    out.file = file_;

    // The value itself, or the nearest container if the value is missing.
    for (std::string_view look = pointer;;) {
        if (const auto found = positions_.find(look); found != positions_.end()) {
            std::tie(out.line, out.column) = found->second;
            break;
        }
        const auto slash = look.rfind('/');
        if (slash == std::string_view::npos) break;
        look = look.substr(0, slash);
    }

    for (const auto& [prefix, field] : {std::pair{std::string_view("/objects/"), &Diagnostic::object_id},
                                        std::pair{std::string_view("/clips/"), &Diagnostic::clip_id},
                                        std::pair{std::string_view("/chunks/"), &Diagnostic::chunk_id}}) {
        if (!pointer.starts_with(prefix)) continue;
        const std::string item = pointer.substr(0, pointer.find('/', prefix.size()));
        const Json::json_pointer path(item);
        if (value_.contains(path)) {
            const Json& holder = value_.at(path);
            if (holder.is_object() && holder.contains("id") && holder["id"].is_string()) out.*field = holder["id"].get<std::string>();
        }
    }
    out.pointer = std::move(pointer);
    return out;
}

}  // namespace ae
