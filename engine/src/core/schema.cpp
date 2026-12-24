#include "core/schema.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <regex>
#include <set>
#include <stdexcept>

namespace ae {
namespace {

// Longest string any pattern is tried on. Every patterned field is far shorter, and std::regex
// recurses once per character, so this also protects the stack.
constexpr std::size_t kMaxPatternLength = 1000;
constexpr double kMaxExactInteger = 9007199254740992.0;  // 2^53

const std::set<std::string, std::less<>> kAnnotations = {"$schema", "$id", "title", "description", "default", "definitions"};
const std::set<std::string, std::less<>> kAssertions = {
    "$ref", "type", "enum", "const", "minimum", "maximum", "exclusiveMinimum", "minLength", "maxLength", "pattern",
    "items", "minItems", "maxItems", "uniqueItems", "properties", "required", "additionalProperties", "propertyNames",
    "allOf", "anyOf", "oneOf", "not", "if", "then", "else"};

std::string in_quotes(std::string_view text) { return "\"" + std::string(text.substr(0, 80)) + "\""; }

std::string shown(const Json& value) {
    std::string text = value.dump(-1, ' ', false, Json::error_handler_t::replace);
    if (text.size() > 80) text = text.substr(0, 77) + "...";
    return text;
}

std::string number_text(const Json& value) { return value.dump(); }

std::string joined(const Json& names, std::string_view last) {
    std::string out;
    for (std::size_t i = 0; i < names.size(); ++i) {
        if (i > 0) out += i + 1 == names.size() ? " " + std::string(last) + " " : ", ";
        out += names[i].is_string() ? in_quotes(names[i].get<std::string>()) : shown(names[i]);
    }
    return out;
}

bool has_type(const Json& value, const std::string& type) {
    if (type == "object") return value.is_object();
    if (type == "array") return value.is_array();
    if (type == "string") return value.is_string();
    if (type == "boolean") return value.is_boolean();
    if (type == "null") return value.is_null();
    if (type == "number") return value.is_number();
    if (type == "integer") {
        if (!value.is_number()) return false;
        const double number = value.get<double>();
        return std::fabs(number) <= kMaxExactInteger && std::floor(number) == number;
    }
    return false;
}

std::size_t character_count(const std::string& text) {
    return static_cast<std::size_t>(
        std::count_if(text.begin(), text.end(), [](char c) { return (static_cast<unsigned char>(c) & 0xC0) != 0x80; }));
}

class Checker {
public:
    Checker(const std::map<std::string, Json>& schemas, const JsonDoc& doc)
        : schemas_(schemas), doc_(doc) {}

    void check(const Json& schema, const std::string& root, const Json& value, const std::string& at,
               std::vector<Diagnostic>& out) const {
        if (schema.is_boolean()) {
            if (!schema.get<bool>()) out.push_back(error(at, "This value is not allowed here."));
            return;
        }
        if (const auto ref = schema.find("$ref"); ref != schema.end()) {
            const auto [target, target_root] = resolve(ref->get<std::string>(), root);
            return check(*target, target_root, value, at, out);  // Draft-07 ignores the neighbours of $ref.
        }
        if (const auto type = schema.find("type"); type != schema.end() && !has_type(value, type->get<std::string>())) {
            const bool whole = *type == "integer" && value.is_number();
            out.push_back(error(at, whole ? "Expected a whole number, found " + shown(value) + "."
                                          : "Expected " + type->get<std::string>() + ", found " + shown(value) + "."));
            return;  // Everything else would only repeat this.
        }
        check_value(schema, value, at, out);
        if (value.is_string()) check_string(schema, value.get_ref<const std::string&>(), at, out);
        if (value.is_number()) check_number(schema, value, at, out);
        if (value.is_array()) check_array(schema, root, value, at, out);
        if (value.is_object()) check_object(schema, root, value, at, out);
        check_combinations(schema, root, value, at, out);
    }

private:
    Diagnostic error(const std::string& at, std::string message) const { return doc_.at(at, "E_SCHEMA", std::move(message)); }

    std::pair<const Json*, std::string> resolve(const std::string& ref, const std::string& root) const {
        const auto hash = ref.find('#');
        const std::string file = ref.substr(0, hash);
        const std::string target_root = file.empty() ? root : file.substr(0, file.find('.'));
        return {&schemas_.at(target_root).at(Json::json_pointer(ref.substr(hash + 1))), target_root};
    }

    bool matches(const Json& schema, const std::string& root, const Json& value, const std::string& at) const {
        std::vector<Diagnostic> ignored;
        check(schema, root, value, at, ignored);
        return ignored.empty();
    }

    void check_value(const Json& schema, const Json& value, const std::string& at, std::vector<Diagnostic>& out) const {
        if (const auto expected = schema.find("const"); expected != schema.end() && value != *expected)
            out.push_back(error(at, "Must be " + shown(*expected) + ", found " + shown(value) + "."));
        if (const auto options = schema.find("enum"); options != schema.end() && std::find(options->begin(), options->end(), value) == options->end()) {
            Diagnostic problem = error(at, shown(value) + " is not one of the allowed values.");
            problem.allowed_values = *options;
            if (value.is_string()) {
                std::vector<std::string> names;
                for (const Json& option : *options)
                    if (option.is_string()) names.push_back(option.get<std::string>());
                suggest(problem, value.get<std::string>(), names);
            }
            out.push_back(std::move(problem));
        }
    }

    void check_string(const Json& schema, const std::string& text, const std::string& at, std::vector<Diagnostic>& out) const {
        if (const auto limit = schema.find("minLength"); limit != schema.end() && character_count(text) < limit->get<std::size_t>())
            out.push_back(error(at, text.empty() ? "Must not be empty." : "Must have at least " + number_text(*limit) + " characters."));
        if (const auto limit = schema.find("maxLength"); limit != schema.end() && character_count(text) > limit->get<std::size_t>())
            out.push_back(error(at, "Must have at most " + number_text(*limit) + " characters."));
        if (const auto pattern = schema.find("pattern"); pattern != schema.end()) {
            const auto& source = pattern->get_ref<const std::string&>();
            const std::regex& compiled = patterns_.try_emplace(source, source, std::regex::ECMAScript).first->second;
            const bool ok = text.size() <= kMaxPatternLength && std::regex_search(text, compiled);
            if (!ok) {
                const auto about = schema.find("description");
                std::string message = in_quotes(text) + " does not have the right form. ";
                message += about != schema.end() ? "Expected: " + about->get<std::string>() : "Expected the pattern " + pattern->get<std::string>();
                out.push_back(error(at, message));
            }
        }
    }

    void check_number(const Json& schema, const Json& value, const std::string& at, std::vector<Diagnostic>& out) const {
        const double number = value.get<double>();
        if (const auto limit = schema.find("minimum"); limit != schema.end() && number < limit->get<double>())
            out.push_back(error(at, "Must be at least " + number_text(*limit) + ", found " + shown(value) + "."));
        if (const auto limit = schema.find("exclusiveMinimum"); limit != schema.end() && number <= limit->get<double>())
            out.push_back(error(at, "Must be more than " + number_text(*limit) + ", found " + shown(value) + "."));
        if (const auto limit = schema.find("maximum"); limit != schema.end() && number > limit->get<double>())
            out.push_back(error(at, "Must be at most " + number_text(*limit) + ", found " + shown(value) + "."));
    }

    void check_array(const Json& schema, const std::string& root, const Json& value, const std::string& at, std::vector<Diagnostic>& out) const {
        if (const auto limit = schema.find("minItems"); limit != schema.end() && value.size() < limit->get<std::size_t>())
            out.push_back(error(at, "Must have at least " + number_text(*limit) + " items, found " + std::to_string(value.size()) + "."));
        if (const auto limit = schema.find("maxItems"); limit != schema.end() && value.size() > limit->get<std::size_t>())
            out.push_back(error(at, "Must have at most " + number_text(*limit) + " items, found " + std::to_string(value.size()) + "."));
        if (const auto unique = schema.find("uniqueItems"); unique != schema.end() && unique->get<bool>()) {
            std::set<Json> seen;
            for (std::size_t i = 0; i < value.size(); ++i)
                if (!seen.insert(value[i]).second) out.push_back(error(at + "/" + std::to_string(i), shown(value[i]) + " is listed twice."));
        }
        if (const auto items = schema.find("items"); items != schema.end())
            for (std::size_t i = 0; i < value.size() && out.size() <= Diagnostics::kMaxErrors; ++i)
                check(*items, root, value[i], at + "/" + std::to_string(i), out);
    }

    void check_object(const Json& schema, const std::string& root, const Json& value, const std::string& at, std::vector<Diagnostic>& out) const {
        if (const auto required = schema.find("required"); required != schema.end())
            for (const Json& name : *required)
                if (!value.contains(name.get_ref<const std::string&>()))
                    out.push_back(error(at, "The field " + in_quotes(name.get<std::string>()) + " is missing."));

        const auto properties = schema.find("properties");
        const auto additional = schema.find("additionalProperties");
        const auto names = schema.find("propertyNames");
        for (const auto& [key, item] : value.items()) {
            const std::string where = at + "/" + pointer_escape(key);
            if (names != schema.end() && !matches(*names, root, Json(key), where))
                out.push_back(error(where, in_quotes(key) + " is not a valid name here."));
            if (properties != schema.end() && properties->contains(key)) {
                check(properties->at(key), root, item, where, out);
            } else if (additional != schema.end() && *additional == Json(false)) {
                Diagnostic problem = error(where, "Unknown field " + in_quotes(key) + ".");
                std::vector<std::string> known;
                if (properties != schema.end())
                    for (const auto& [name, unused] : properties->items()) known.push_back(name);
                suggest(problem, key, known);
                out.push_back(std::move(problem));
            } else if (additional != schema.end() && additional->is_object()) {
                check(*additional, root, item, where, out);
            }
        }
    }

    void check_combinations(const Json& schema, const std::string& root, const Json& value, const std::string& at,
                            std::vector<Diagnostic>& out) const {
        if (const auto all = schema.find("allOf"); all != schema.end())
            for (const Json& part : *all) check(part, root, value, at, out);
        if (const auto any = schema.find("anyOf"); any != schema.end()) check_any_of(*any, root, value, at, out);
        if (const auto one = schema.find("oneOf"); one != schema.end()) check_one_of(*one, root, value, at, out);
        if (const auto forbidden = schema.find("not"); forbidden != schema.end() && matches(*forbidden, root, value, at)) {
            const auto fields = forbidden->find("required");
            out.push_back(error(at, fields != forbidden->end() ? joined(*fields, "and") + " cannot be used together."
                                                               : "This combination of fields is not allowed."));
        }
        if (const auto condition = schema.find("if"); condition != schema.end()) {
            const auto branch = schema.find(matches(*condition, root, value, at) ? "then" : "else");
            if (branch != schema.end()) check(*branch, root, value, at, out);
        }
    }

    void check_any_of(const Json& options, const std::string& root, const Json& value, const std::string& at, std::vector<Diagnostic>& out) const {
        // If the value fits none, explain it against the one option that at least has the right type.
        std::vector<std::vector<Diagnostic>> plausible;
        for (const Json& option : options) {
            std::vector<Diagnostic> problems;
            check(option, root, value, at, problems);
            if (problems.empty()) return;
            const Json* target = &option;
            std::string target_root = root;
            while (target->contains("$ref")) std::tie(target, target_root) = resolve(target->at("$ref").get<std::string>(), target_root);
            if (!target->contains("type") || has_type(value, target->at("type").get<std::string>())) plausible.push_back(std::move(problems));
        }
        if (plausible.size() == 1)
            out.insert(out.end(), plausible[0].begin(), plausible[0].end());
        else
            out.push_back(error(at, shown(value) + " does not have any of the forms allowed here."));
    }

    void check_one_of(const Json& options, const std::string& root, const Json& value, const std::string& at, std::vector<Diagnostic>& out) const {
        int matched = 0;
        Json fields = Json::array();
        for (const Json& option : options) {
            matched += matches(option, root, value, at) ? 1 : 0;
            if (option.contains("required")) fields.insert(fields.end(), option["required"].begin(), option["required"].end());
        }
        if (matched == 1) return;
        out.push_back(error(at, fields.empty() ? "Must have exactly one of the allowed forms." : "Use exactly one of " + joined(fields, "or") + "."));
    }

    const std::map<std::string, Json>& schemas_;
    const JsonDoc& doc_;
    mutable std::map<std::string, std::regex> patterns_;
};

void check_keywords(const std::map<std::string, Json>& schemas, const Json& schema, const std::string& root) {
    if (schema.is_boolean()) return;
    for (const auto& [key, item] : schema.items()) {
        if (key == "properties" || key == "definitions") {
            for (const auto& [name, child] : item.items()) check_keywords(schemas, child, root);
        } else if (key == "allOf" || key == "anyOf" || key == "oneOf") {
            for (const Json& child : item) check_keywords(schemas, child, root);
        } else if (key == "items" || key == "additionalProperties" || key == "propertyNames" || key == "not" || key == "if" ||
                   key == "then" || key == "else") {
            check_keywords(schemas, item, root);
        } else if (key == "$ref") {
            const std::string ref = item.get<std::string>();
            const std::string file = ref.substr(0, ref.find('#'));
            const std::string target = file.empty() ? root : file.substr(0, file.find('.'));
            if (!schemas.contains(target) || !schemas.at(target).contains(Json::json_pointer(ref.substr(ref.find('#') + 1))))
                throw std::runtime_error("schema " + root + ": cannot resolve " + ref);
        } else if (key == "type" && !item.is_string()) {
            throw std::runtime_error("schema " + root + ": lists of types are not supported");
        } else if (!kAnnotations.contains(key) && !kAssertions.contains(key)) {
            throw std::runtime_error("schema " + root + ": unsupported keyword " + key);
        }
    }
}

// Splits "1.2" into numbers. Returns false for anything else.
bool parse_version(std::string_view text, int& major, int& minor) {
    const auto dot = text.find('.');
    if (dot == std::string_view::npos) return false;
    const auto whole = [](std::string_view part, int& out) {
        const auto [end, failure] = std::from_chars(part.data(), part.data() + part.size(), out);
        return failure == std::errc() && end == part.data() + part.size();
    };
    return whole(text.substr(0, dot), major) && whole(text.substr(dot + 1), minor);
}

}  // namespace

SchemaSet::SchemaSet(std::map<std::string, Json> schemas) : schemas_(std::move(schemas)) {
    for (const auto& [name, schema] : schemas_) check_keywords(schemas_, schema, name);
}

bool SchemaSet::validate(const JsonDoc& doc, const std::string& kind, Diagnostics& diagnostics) const {
    const Json& value = doc.value();
    if (value.is_object() && value.contains("schema_version") && value["schema_version"].is_string()) {
        const auto version = value["schema_version"].get<std::string>();
        int major = 0;
        int minor = 0;
        if (parse_version(version, major, minor) && (major != 1 || minor > 0)) {
            Diagnostic problem = doc.at("/schema_version", "E_SCHEMA_VERSION",
                                        "This file is version " + version + ". This engine reads version 1.0.");
            problem.allowed_values = Json::array({"1.0"});
            diagnostics.add(std::move(problem));
            return false;
        }
    }
    std::vector<Diagnostic> problems;
    Checker(schemas_, doc).check(schemas_.at(kind), kind, value, "", problems);
    for (Diagnostic& problem : problems) diagnostics.add(std::move(problem));
    return problems.empty();
}

}  // namespace ae
